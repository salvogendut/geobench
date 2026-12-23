"""Run the destructive checkpoint diagnostic on a private Fab card, never QA.

Requires the same Flatpak/Xvfb setup as test-agon-boot. The guest writes a result
file, then a second MOS command proves the supervisor returned to MOS normally.
"""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import zlib

from agon_native_smoke import program


def main():
    build = Path(sys.argv[1]).resolve()
    host = sys.argv[2:]
    with tempfile.TemporaryDirectory(prefix="agon-session-") as temp:
        card = Path(temp)
        (card / "mos").mkdir()
        shutil.copy2(build / "SUPTEST.BIN", card / "mos/SUPTEST.BIN")
        shutil.copy2(build / "SUPTEST.BIN", card / "MISLOAD.BIN")
        shutil.copy2(build / "GUARD.BIN", card / "GUARD.BIN")
        shutil.copy2(build / "CLOBBER.BIN", card / "CLOBBER.BIN")
        (card / "RETURN.BIN").write_bytes(program("RETURN", 0))
        # GUARD explicitly checks error 21 from a copy loaded at 50000.
        (card / "autoexec.txt").write_bytes(b"guard\r\nsuptest\r\nreturn\r\n")
        image = None
        if os.environ.get("AGON_SESSION_FAT"):
            files = list(card.iterdir())
            image = card / "card.img"
            subprocess.run(["mkfs.fat", "-F", "16", "-C", str(image), "32768"],
                           check=True, stdout=subprocess.DEVNULL)
            subprocess.run(["mcopy", "-s", "-i", str(image), *map(str, files), "::/"], check=True)

        def read(name):
            if image:
                result = subprocess.run(["mtype", "-i", str(image), f"::/{name}"],
                                        stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
                return result.stdout if result.returncode == 0 else None
            path = card / name
            return path.read_bytes() if path.exists() else None

        command = [*host, "env", f"DISPLAY={os.environ['DISPLAY']}",
                   f"XAUTHORITY={os.environ['XAUTHORITY']}", "flatpak", "run",
                   "--socket=x11", "--nosocket=wayland", "--env=SDL_VIDEODRIVER=x11",
                   "--env=SDL_AUDIODRIVER=dummy", f"--filesystem={card}:rw",
                   "io.github.tomm.fab_agon_emulator", "--renderer", "sw",
                   "--sdcard-img" if image else "--sdcard", str(image or card)]
        if firmware := os.environ.get("AGON_FIRMWARE"):
            command += ["--firmware", firmware]
        with (card / "emulator.log").open("w") as log:
            process = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT)
            try:
                deadline = time.monotonic() + 600
                while read("RETURN.OK") is None:
                    result = read("SUPTEST.LOG")
                    if result and result.startswith(b"FAIL"):
                        raise AssertionError(result.decode())
                    assert process.poll() is None, "Fab exited before completing the diagnostic"
                    assert time.monotonic() < deadline, "Supervisor diagnostic timed out"
                    time.sleep(1)
                result = read("SUPTEST.LOG").decode()
                assert result.startswith("PASS:"), result
                assert read("RETURN.OK") == b"ran\r\n"
                data = read("SUPTEST.TMP")
                assert len(data) == 263244
                assert data[:8] == b"GBSNAP1\0" and data[-12:-4] == b"GBDONE1\0"
                assert int.from_bytes(data[60:64], "little") == zlib.crc32(data[:60])
                assert data[-4:] == data[60:64]
                for block in range(256):
                    offset = 64 + block * 1028
                    payload = data[offset:offset+1024]
                    address = 0x40000 + block * 1024
                    expected = bytes((a ^ (a >> 8) ^ (a >> 16)) & 255
                                     for a in range(address, address+1024))
                    assert payload == expected, f"Snapshot block {block} differs"
                    assert int.from_bytes(data[offset+1024:offset+1028], "little") == (zlib.crc32(payload) ^ offset)
                print(result.strip())
                print("PASS: independent checkpoint validation and normal return to MOS")
            except BaseException:
                # Preserve evidence only on failure; never alter a user's card.
                evidence = Path(tempfile.mkdtemp(prefix="failed-card-", dir=build))
                try:
                    subprocess.run(["import", "-window", "root", str(card / "screen.png")],
                                   timeout=5, check=False)
                except (OSError, subprocess.TimeoutExpired):
                    pass
                shutil.copytree(card, evidence, dirs_exist_ok=True)
                print(f"Failure evidence: {evidence}", file=sys.stderr)
                raise
            finally:
                process.terminate()
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()


if __name__ == "__main__":
    main()
