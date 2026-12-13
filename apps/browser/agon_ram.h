#ifndef GB_BROWSER_AGON_RAM_H
#define GB_BROWSER_AGON_RAM_H

/* One 16 KiB page for rendered rows, links and images, and one for the
 * offline source copy. These offsets are within the current guest's private
 * 32 KiB, not within the shared MOS or GEOBENCH address space. */
#define BROWSER_AGON_RAM_SIZE 0x8000U
#define BROWSER_AGON_PAGE_SIZE 0x4000U
#define BROWSER_AGON_CACHE_OFF 0x0000U
#define BROWSER_AGON_SOURCE_OFF 0x4000U
#define BROWSER_AGON_IO_MAX 512U

/* A transfer never crosses this guest's 32 KiB boundary. Zero length is a
 * no-op. The caller must pass a buffer in the current 16 KiB app page. */
unsigned char browser_agon_ram_read(unsigned int off, void *dst, unsigned int len);
unsigned char browser_agon_ram_write(unsigned int off, const void *src, unsigned int len);

#endif
