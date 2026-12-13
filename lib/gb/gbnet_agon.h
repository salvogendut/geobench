#ifndef GB_NET_AGON_H
#define GB_NET_AGON_H

#define GB_AGON_NET_OK          0
#define GB_AGON_NET_NO_AT       1
#define GB_AGON_NET_NO_PASSIVE  2
#define GB_AGON_NET_NO_WIFI     3
#define GB_AGON_NET_COMMAND     4
#define GB_AGON_NET_NO_SLOT     5
#define GB_AGON_NET_TIMEOUT     6
#define GB_AGON_NET_NO_PERRYNET GB_AGON_NET_NO_AT

#define GB_AGON_PROBE_LINES 4
#define GB_AGON_PROBE_TEXT  32
#define GB_AGON_PROBE_SAMPLE 16

typedef struct {
    unsigned long baud;
    char version[GB_AGON_PROBE_LINES][GB_AGON_PROBE_TEXT];
    char uart[GB_AGON_PROBE_TEXT];
    unsigned char passive; /* 0 = no reply, 1 = active, 2 = passive, 3 = unsupported */
    unsigned char gmr_sent, gmr_bytes;
    unsigned char gmr_sample[GB_AGON_PROBE_SAMPLE];
} gb_agon_probe_t;

unsigned char gb_agon_net_error(void);
#if defined(GB_AGON_RUNTIME) || defined(BROWSER_AGON_HOST)
static inline const char *gb_agon_connect_error(const char *stage)
{
    switch (gb_agon_net_error()) {
    case GB_AGON_NET_NO_WIFI: return "Wi-Fi offline";
    case GB_AGON_NET_NO_SLOT: return "No free TCP channel";
    case GB_AGON_NET_TIMEOUT: return "Adapter timeout";
    default: return stage;
    }
}
#else
#define gb_agon_connect_error(stage) (stage)
#endif
unsigned char gb_agon_net_backend(void); /* 0=PerryNet, 1=ESP-AT */
unsigned long gb_agon_net_baud(void);
unsigned char gb_agon_net_rejoin(void);
unsigned char gb_agon_net_probe(gb_agon_probe_t *result);
void gb_agon_net_shutdown(void);

#endif
