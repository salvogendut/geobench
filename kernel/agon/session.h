/* CPU-memory checkpoint core. Not yet connected to the native launcher.
 * Offsets/addresses are physical 32-bit values, never host or Z80 pointers.
 * The supervisor owns the I/O adapters and must run outside this RAM range. */
#ifndef AGON_SESSION_H
#define AGON_SESSION_H
#include <stdint.h>

#define AG_SESSION_BASE UINT32_C(0x40000)
#define AG_SESSION_BYTES UINT32_C(0x40000)
#define AG_SESSION_BLOCK 1024
#define AG_SESSION_HEADER 64
#define AG_SESSION_BLOCKS (AG_SESSION_BYTES / AG_SESSION_BLOCK)
#define AG_SESSION_FOOTER (AG_SESSION_HEADER + AG_SESSION_BLOCKS * (AG_SESSION_BLOCK + 4UL))
#define AG_SESSION_FILE_BYTES (AG_SESSION_FOOTER + 12UL)
#define AG_SESSION_TAG_BYTES 16

enum { AG_SESSION_OK, AG_SESSION_IO, AG_SESSION_FORMAT,
       AG_SESSION_BUILD, AG_SESSION_CORRUPT, AG_SESSION_NOT_EMPTY };

/* Return nonzero only for a complete transfer. One exclusively owned file;
 * no changing media, writes by other code or hardware callbacks during an
 * operation. Memory callbacks may only access the specified physical range. */
uint8_t ag_session_read(uint32_t offset, void *data, uint16_t size);
uint8_t ag_session_write(uint32_t offset, const void *data, uint16_t size);
uint8_t ag_session_size(uint32_t *size);
uint8_t ag_session_memory_read(uint32_t address, void *data, uint16_t size);
uint8_t ag_session_memory_write(uint32_t address, const void *data, uint16_t size);

/* Tag identifies the exact compatible kernel/module set, not just VERSION.
 * Save requires a NEW empty temporary file. Publish it only after successful
 * close/sync and verification. These routines neither rename nor delete it. */
uint8_t ag_session_save(const uint8_t tag[AG_SESSION_TAG_BYTES]);
uint8_t ag_session_check(const uint8_t tag[AG_SESSION_TAG_BYTES]);
/* Validates the entire file before touching RAM, then checks each block again
 * before copying. A failure during copying can leave RAM partly restored:
 * the supervisor MUST NOT resume GEOBENCH unless this returns OK. */
uint8_t ag_session_restore(const uint8_t tag[AG_SESSION_TAG_BYTES]);
/* Running CRC-32/ISO-HDLC: start at 0, pass each result back in. */
uint32_t ag_session_crc32(uint32_t crc, const uint8_t *p, uint16_t n);
#endif
