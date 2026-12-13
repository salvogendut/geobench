# Roadmap

GEOBENCH has four official targets: CPC, MSX2, PCW and
[AgonLight2](BUILDING.md#agonlight2-target). Completed platform and
format milestones belong in [Features](FEATURES.md) and the Git history rather
than in a growing checklist here.

## Current priorities

1. **Finish runtime hardening.** Continue converting user-visible long-running
   work to bounded root jobs or safe pure workers, and reduce unnecessary full
   desktop repaints. See [Preemptive multitasking](PREEMPTIVE_MULTITASKING.md)
   and the [application audit](PREEMPTIVE_APP_AUDIT.md).
2. **Application robustness.** Improve error reporting and resource lifecycle
   in Viewer, Browser, Paint, BASIC, and network applications. Viewer currently
   supports two simultaneous picture windows in the normal desktop flow; a
   third launch needs explicit resource handling and feedback.
3. **Desktop organization.** Add richer drawer/folder behavior and persistent
   spatial arrangement without enlarging the resident kernel unnecessarily.
4. **Modular configuration.** Add same-stem configuration modules only where a
   screensaver or application has useful options; keep Settings and the kernel
   independent of feature-specific controls.
5. **Platform validation.** Keep emulator tests paired with real-hardware checks
   for CPC storage/network boards, MSX mouse/joystick and UNAPI transports,
   PCW floppy/serial hardware and [AgonLight2 networking](AGON_NETWORK.md).
   On Agon, recheck DNS after Telnet disconnect and Browser window dragging
   on the board. Validate ESP-AT separately with passive receive firmware.

## Longer-term investigations

- Bring the [Agon Settings layout](BUILDING.md#agonlight2-target)
  to MSX2, CPC, and PCW. Prefer a compact window with everyday settings on
  the first page and related choices grouped on short pages such as
  Appearance, rather than one tall list. Keep each target's supported
  options and existing configuration files.
- A constrained MSX1 port, documented separately in [MSX1_port.md](MSX1_port.md).
- More app-carried 16-color icons and MSX Screen-7-aware application artwork.
- Additional external applications that use the reusable UI and document
  helpers without adding resident bytes.

This list is intentionally short. GitHub issues are the authority for scoped
implementation work and its acceptance criteria.
