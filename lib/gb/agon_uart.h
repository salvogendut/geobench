#ifndef GB_AGON_UART_H
#define GB_AGON_UART_H

/* UEXT UART1, shared by ESP-AT networking and raw RS232. A read returns
 * 0xffff when no byte is ready; writes have a bounded transmit wait. */
unsigned char gb_agon_uart_open(unsigned long baud);
void gb_agon_uart_close(void);
unsigned int gb_agon_uart_read(void);
unsigned char gb_agon_uart_write(unsigned char byte);
unsigned long gb_agon_uart_clock(void);

#endif
