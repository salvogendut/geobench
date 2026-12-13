#ifndef GB_BROWSER_AGON_IMAGE_H
#define GB_BROWSER_AGON_IMAGE_H

/* Decode a complete inline GBPC in the private image slot and define this
 * guest's VDP bitmap. Only the CPC-compatible 2-bit formats fit that slot. */
unsigned char browser_agon_image_upload(unsigned int len,
                                         unsigned char *width,
                                         unsigned char *height);
void browser_agon_image_clear(void);

#endif
