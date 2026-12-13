#ifndef GB_BROWSER_AGON_IO_H
#define GB_BROWSER_AGON_IO_H

extern unsigned char browser_agon_io_info[288];
extern unsigned char browser_agon_io_data[256];

unsigned char browser_agon_io_begin_spool(unsigned int len);
unsigned char browser_agon_io_finish_spool(unsigned char handle,
                                           unsigned long expected);
unsigned char browser_agon_io_local(void);
unsigned char browser_agon_io_image_file(unsigned int *length);
unsigned char browser_agon_io_save(void);

#endif
