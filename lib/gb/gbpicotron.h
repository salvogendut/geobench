/* CPC GB_NET extensions. These operations only apply to the PerryNet module;
 * the ordinary INIT operation remains a boolean probe for existing clients. */
#ifndef GB_PICOTRON_H
#define GB_PICOTRON_H
#define PT_WIFI_STATUS 10
#define PT_WIFI_REJOIN 11
#define PT_SERIAL_OPEN 12  /* GBNET_LEN: baud index in PicoTerm order, 0..7 */
enum { PT_NO_BOARD, PT_ONLINE, PT_JOINING, PT_NO_AP, PT_AUTH_FAILED,
       PT_OFFLINE, PT_NO_SSID, PT_BUSY, PT_BAD_REPLY };
#endif
