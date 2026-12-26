/*
 * Network for DOS programs through the USB modem (ZiModem on an ESP32).
 *
 *   DOS program -- INT 60h, Ethernet frames -- this file -- PPP -- ZiModem
 *
 * To DOS this is a packet driver of class 1 (Ethernet), as in the PC/TCP packet
 * driver specification 1.09, so mTCP and other programs work with it unchanged.
 * There is no Ethernet behind it: the modem carries IP only and lends the PC
 * its own Wi-Fi address. Therefore the driver itself answers ARP (every host
 * has the same made-up hardware address) and DHCP (the address that PPP gave).
 *
 * The bytes go past COM1: usbserial.c hands them over in bulk, and the speed
 * is not limited to what a UART of the PC can do. Received frames are parsed
 * by netdrv_service(), which runs with the emulated devices. A complete one
 * raises IRQ 4 - COM1 does not need it while the driver has the modem - and
 * the handler calls the program's receiver, as the interrupt of a real card
 * would.
 *
 * All buffers are in PSRAM, nothing here takes SRAM.
 */
#include <string.h>

#include "netdrv.h"
#include "timezone.h"
#include "misc.h"
#include "pc.h"
#include "mem.h"
#include "286/cpu.h"
#include "bios/bios.h"
#include "usbserial.h"

int snprintf(char *s, size_t n, const char *fmt, ...);
extern PC *pc;
/* fdos: synchronous guest far call; PSP of the running program */
extern void cpu_far_call(CPU *cpu, uint16_t seg, uint16_t off);
extern uint16_t fdos_dos_cu_psp(void);

#define NET_INT         0x60u
#define NET_IRQ         4u
#define NET_IRQ_INT     0x0Cu
#define NET_MTU         1500u
#define NET_HANDLES     8u
#define NET_CLASS       1u              /* DIX Ethernet */
#define NET_TYPE        1u
#define PROBE_PORT      0xC386u         /* our own questions: DNS and the time */
#define DNS_ID          0x386Du
#define DNS_QUESTION    18u             /* pool.ntp.org, type and class */
#define TIME_SERVERS    4u
#define TIME_COOKIE     0x6D333836u

/* Entry of INT 60h for the guest: a jump to the native stub, the signature that
 * programs look for at offset 3, the name and the statistics. The place is
 * free, between the BIOS name (F000:C600) and the stubs (F000:C700). */
#define GUEST_SEG       0xF000u
#define GUEST_ENTRY     0xC650u
#define GUEST_NAME      0xC660u
#define GUEST_STATS     0xC670u

#define TX_SIZE         8192u           /* a power of two */
#define ETH_HEADER      14u

enum { PPP_IP = 0x0021, PPP_IPCP = 0x8021, PPP_LCP = 0xC021 };
enum { CONF_REQ = 1, CONF_ACK, CONF_NAK, CONF_REJ, TERM_REQ, TERM_ACK,
       ECHO_REQ = 9, ECHO_REPLY };
enum { IPCP_IP = 3, IPCP_DNS = 129 };

/* What the bytes from the modem are */
enum { MODE_AT = 0, MODE_PPP };

/* The answer that the driver waits for */
enum { PROBE_NONE = 0, PROBE_DNS, PROBE_TIME };

struct handle {
    bool used;
    uint8_t type_len;
    uint8_t type[2];
    uint16_t seg, off;                  /* the program's receiver */
    uint16_t psp;
};

static struct netdrv {
    uint8_t tx[TX_SIZE];                /* encoded frames on their way out */
    uint8_t rx[NET_MTU + 100u];         /* the frame that is being received */
    uint8_t local[640];                 /* Ethernet frame from the driver itself */
    char line[160];                     /* a line of the modem's answer */
    char text[80];                      /* the line before OK */
    char command[140];
    char ssid[36], version[24];

    uint32_t tx_head, tx_tail;          /* free-running */
    uint32_t rx_len, line_len, local_len;
    uint32_t ip_offset, ip_len;         /* packet in rx, while rx_ready */
    uint16_t rx_fcs;
    uint8_t rx_escape;                  /* 0x20 after the escape character */
    bool rx_ready;                      /* rx waits for the program's receiver */

    uint8_t mode;
    bool lcp_ours, lcp_theirs, ipcp_ours;
    bool answered;                      /* to the last IPCP request */
    uint8_t probing;
    uint8_t request_id;
    uint8_t ip[4], dns[4], mac[6];
    uint8_t modem_dns[4];               /* what the modem says, or 0.0.0.0 */
    uint32_t baud;

    uint8_t time_server[TIME_SERVERS][4];
    uint8_t time_servers;               /* how many */
    uint32_t time_asked, time_received; /* get_uticks() */
    uint32_t time_utc, time_fraction;   /* Unix time, and its 1/2^32 s */

    struct handle handles[NET_HANDLES];
    uint16_t receive_mode;
    uint32_t packets_in, packets_out, bytes_in, bytes_out;
    uint32_t damaged, dropped;
    uint16_t old_vector[2][2];          /* INT 60h and INT 0Ch: offset, segment */
} *net;

_Static_assert(sizeof(struct netdrv) <= NETDRV_MEMORY_SIZE, "netdrv memory");

volatile bool netdrv_active;

/* The hardware address of everybody else */
static const uint8_t peer_mac[6] = { 0x02, 0x4D, 0x33, 0x38, 0x36, 0x01 };

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) << 16 | get16(p + 2); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v >> 16); put16(p + 2, v & 0xFFFFu); }

/* ---- PPP frames --------------------------------------------------------- */

/* CRC-16/X.25, one byte */
static uint16_t fcs_add(uint16_t fcs, uint8_t c)
{
    c ^= (uint8_t)fcs;
    c ^= (uint8_t)(c << 4);
    return (uint16_t)((fcs >> 8 | c << 8) ^ c >> 4 ^ c << 3);
}

static void tx_pump(void)
{
    while (net->tx_tail != net->tx_head) {
        const uint32_t offset = net->tx_tail % TX_SIZE;
        uint32_t len = net->tx_head - net->tx_tail;
        if (len > TX_SIZE - offset)
            len = TX_SIZE - offset;
        len = usbserial_net_write(net->tx + offset, len);
        if (!len)
            break;
        net->tx_tail += len;
    }
}

/* Every byte may need an escape. A full queue is up to 0.4 s of line time. */
static bool tx_room(uint32_t len)
{
    const uint32_t start = get_uticks();
    len = 2u * len + 16u;
    for (;;) {
        tx_pump();
        if (TX_SIZE - (net->tx_head - net->tx_tail) >= len)
            return true;
        if (!usbserial_net_link() || get_uticks() - start > 500000u)
            return false;
    }
}

static void tx_byte(uint8_t c)
{
    net->tx[net->tx_head++ % TX_SIZE] = c;
}

static uint16_t tx_data(uint16_t fcs, const uint8_t *data, uint32_t len)
{
    while (len--) {
        uint8_t c = *data++;
        fcs = fcs_add(fcs, c);
        if (c == 0x7E || c == 0x7D) {
            tx_byte(0x7D);
            c ^= 0x20;
        }
        tx_byte(c);
    }
    return fcs;
}

/* ZiModem accepts the long header only */
static uint16_t tx_begin(uint16_t protocol)
{
    const uint8_t header[4] = { 0xFF, 0x03, (uint8_t)(protocol >> 8), (uint8_t)protocol };
    tx_byte(0x7E);
    return tx_data(0xFFFF, header, 4);
}

static void tx_end(uint16_t fcs)
{
    const uint8_t tail[2] = { (uint8_t)~fcs, (uint8_t)(~fcs >> 8) };
    tx_data(0, tail, 2);
    tx_byte(0x7E);
    tx_pump();
}

static void send_control(uint16_t protocol, uint8_t code, uint8_t id,
                         const uint8_t *data, uint32_t len)
{
    const uint8_t header[4] = { code, id, (uint8_t)((len + 4u) >> 8), (uint8_t)(len + 4u) };
    if (!tx_room(len + 4u))
        return;
    uint16_t fcs = tx_begin(protocol);
    fcs = tx_data(fcs, header, 4);
    tx_end(tx_data(fcs, data, len));
}

static void request_lcp(void)
{
    /* The short header: protocol and address field compression */
    static const uint8_t options[4] = { 7, 2, 8, 2 };
    send_control(PPP_LCP, CONF_REQ, ++net->request_id, options, sizeof(options));
}

static void request_ipcp(void)
{
    /* 0.0.0.0 asks the modem for its value. Before version 4.0.3.4 it does not
     * know the DNS option and confirms that as it is. */
    uint8_t options[12] = { IPCP_IP, 6, 0, 0, 0, 0, IPCP_DNS, 6 };
    memcpy(options + 2, net->ip, 4);
    memcpy(options + 8, net->modem_dns, 4);
    send_control(PPP_IPCP, CONF_REQ, ++net->request_id, options, sizeof(options));
}

static void rx_control(uint16_t protocol, const uint8_t *p, uint32_t len)
{
    if (len < 4 || get16(p + 2) < 4 || get16(p + 2) > len)
        return;
    len = get16(p + 2) - 4u;
    const uint8_t code = p[0], id = p[1];
    p += 4;

    if (code == CONF_REQ) {
        send_control(protocol, CONF_ACK, id, p, len);
        if (protocol == PPP_LCP)
            net->lcp_theirs = true;
    } else if (protocol == PPP_LCP) {
        if (code == CONF_ACK && id == net->request_id && !net->lcp_ours) {
            net->lcp_ours = true;
            request_ipcp();
        } else if (code == ECHO_REQ) {
            send_control(PPP_LCP, ECHO_REPLY, id, p, len);
        }
    } else if (id == net->request_id) {
        net->answered = true;
        if (code == CONF_ACK) {
            net->ipcp_ours = true;
        } else if (code == CONF_NAK) {
            while (len >= 6 && p[1] == 6) {
                if (p[0] == IPCP_IP)
                    memcpy(net->ip, p + 2, 4);
                else if (p[0] == IPCP_DNS)
                    memcpy(net->modem_dns, p + 2, 4);
                p += 6;
                len -= 6;
            }
            request_ipcp();
        }
    }
}

/* The answer to our own question to a DNS server */
/* The addresses in the answer to ask_dns() */
static void rx_time_servers(const uint8_t *p, uint32_t len)
{
    uint32_t at = 12 + DNS_QUESTION;
    for (unsigned i = get16(p + 6); i && net->time_servers < TIME_SERVERS; --i) {
        /* The name: labels, and the end or a reference to another name */
        while (at < len && p[at] && p[at] < 0xC0u)
            at += p[at] + 1u;
        at += at < len && p[at] ? 2u : 1u;
        if (at + 10u > len)
            return;
        const uint8_t *record = p + at;
        const uint32_t size = get16(record + 8);
        at += 10u + size;
        if (at > len)
            return;
        if (get16(record) == 1 && get16(record + 2) == 1 && size == 4)
            memcpy(net->time_server[net->time_servers++], record + 10, 4);
    }
}

/* An answer of the time server: SNTP, RFC 4330 */
static void rx_time(const uint8_t *p, uint32_t len)
{
    /* No synchronous clock, or "ask somebody else": stratum 0 */
    if (len < 48 || (p[0] & 7u) != 4 || p[0] >> 6 == 3 || !p[1] || p[1] > 15 ||
        get32(p + 24) != TIME_COOKIE || get32(p + 28) != net->time_asked)
        return;
    /* Seconds since 1900; since 2036 they start again, and this still fits */
    net->time_utc = get32(p + 40) - 2208988800u;
    net->time_fraction = get32(p + 44);
    net->time_received = get_uticks();
    net->probing = PROBE_NONE;
}

/* What the driver itself has asked for */
static bool rx_probe(const uint8_t *p, uint32_t len)
{
    const uint32_t header = (p[0] & 15u) * 4u;
    if (net->probing == PROBE_NONE || p[9] != 17 || (get16(p + 6) & 0x3FFFu) ||
        len < header + 20u)
        return false;
    const uint8_t *udp = p + header;
    if (get16(udp + 2) != PROBE_PORT)
        return false;
    const uint16_t port = get16(udp);
    udp += 8;
    len -= header + 8u;
    if (port == 53 && net->probing == PROBE_DNS && get16(udp) == DNS_ID) {
        const uint8_t result = udp[3] & 15u;
        if (result == 0 || result == 3) {
            memcpy(net->dns, p + 12, 4);
            rx_time_servers(udp, len);
            net->probing = PROBE_NONE;
        }
    } else if (port == 123 && net->probing == PROBE_TIME) {
        rx_time(udp, len);
    }
    return true;
}

static bool handles_open(void)
{
    for (unsigned i = 0; i < NET_HANDLES; ++i)
        if (net->handles[i].used)
            return true;
    return false;
}

static void rx_frame(void)
{
    uint32_t len = net->rx_len;
    const uint8_t *p = net->rx;
    if (len < 5 || len > sizeof(net->rx) || net->rx_fcs != 0xF0B8) {
        /* Between frames, and before the first one, there may be anything */
        if (len && net->ipcp_ours)
            net->damaged++;
        return;
    }
    len -= 2;
    if (p[0] == 0xFF && p[1] == 0x03) {
        p += 2;
        len -= 2;
    }
    uint16_t protocol = *p++;
    len--;
    if (!(protocol & 1u) && len) {
        protocol = (uint16_t)(protocol << 8 | *p++);
        len--;
    }

    if (protocol == PPP_LCP || protocol == PPP_IPCP) {
        rx_control(protocol, p, len);
        return;
    }
    if (protocol != PPP_IP || len < 20 || p[0] >> 4 != 4)
        return;
    if (get16(p + 2) < len)
        len = get16(p + 2);
    if (len < 20 || len > NET_MTU || rx_probe(p, len))
        return;
    net->packets_in++;
    net->bytes_in += len + ETH_HEADER;
    if (!handles_open())
        return;
    net->ip_offset = (uint32_t)(p - net->rx);
    net->ip_len = len;
    net->rx_ready = true;
}

/* Up to the next packet for a DOS program: rx holds one, the others wait in
 * the ring of usbserial.c. */
static void rx_decode(void)
{
    const uint8_t *data;
    uint32_t count;
    while (!net->rx_ready && (count = usbserial_net_rx(&data)) != 0) {
        uint32_t i = 0;
        while (i < count && !net->rx_ready) {
            uint8_t c = data[i++];
            if (c == 0x7E) {
                rx_frame();
                net->rx_len = 0;
                net->rx_fcs = 0xFFFF;
                net->rx_escape = 0;
            } else if (c == 0x7D) {
                net->rx_escape = 0x20;
            } else {
                c ^= net->rx_escape;
                net->rx_escape = 0;
                net->rx_fcs = fcs_add(net->rx_fcs, c);
                if (net->rx_len < sizeof(net->rx))
                    net->rx[net->rx_len] = c;
                net->rx_len++;
            }
        }
        usbserial_net_rx_done(i);
    }
}

void netdrv_service(void)
{
    if (!usbserial_net_link())
        return;
    tx_pump();
    if (net->mode != MODE_PPP)
        return;
    rx_decode();
    if (net->rx_ready || net->local_len) {
        /* The PIC sees edges only */
        i8259_set_irq(pc->pic, NET_IRQ, 0);
        i8259_set_irq(pc->pic, NET_IRQ, 1);
    }
}

/* ---- Answers of the driver itself --------------------------------------- */

static uint16_t ip_checksum(const uint8_t *p, unsigned len)
{
    uint32_t sum = 0;
    for (unsigned i = 0; i < len; i += 2)
        sum += get16(p + i);
    while (sum >> 16)
        sum = (sum & 0xFFFFu) + (sum >> 16);
    return (uint16_t)~sum;
}

/* The router, for programs that want to know one. Where it is does not matter:
 * a packet for the router's hardware address goes to the modem like any other,
 * and the modem knows the real one. */
static void router_address(uint8_t router[4])
{
    memcpy(router, net->dns, 4);
    if (memcmp(net->dns, net->ip, 3)) {
        memcpy(router, net->ip, 3);
        router[3] = net->ip[3] == 1 ? 254 : 1;
    }
}

/* net->local holds a request of `len` bytes; makes the reply of it */
static void answer_arp(uint32_t len)
{
    uint8_t *arp = net->local + ETH_HEADER;
    static const uint8_t request[8] = { 0, 1, 8, 0, 6, 4, 0, 1 };
    /* Nobody else has our address: programs ask for it to find that out */
    if (len < ETH_HEADER + 28u || memcmp(arp, request, 8) || !memcmp(arp + 24, net->ip, 4))
        return;
    uint8_t target[4];
    memcpy(target, arp + 24, 4);
    memcpy(net->local, arp + 8, 6);
    memcpy(net->local + 6, peer_mac, 6);
    arp[7] = 2;
    memcpy(arp + 18, arp + 8, 10);      /* the sender becomes the target */
    memcpy(arp + 8, peer_mac, 6);
    memcpy(arp + 14, target, 4);
    net->local_len = ETH_HEADER + 28u;
}

static uint8_t *dhcp_option(uint8_t *p, uint8_t code, const uint8_t *value, uint8_t len)
{
    *p++ = code;
    *p++ = len;
    memcpy(p, value, len);
    return p + len;
}

static void answer_dhcp(uint32_t len)
{
    uint8_t *ip = net->local + ETH_HEADER;
    uint8_t *udp = ip + 20;
    uint8_t *bootp = udp + 8;
    static const uint8_t magic[4] = { 99, 130, 83, 99 };
    static const uint8_t mask[4] = { 255, 255, 255, 0 };
    static const uint8_t lease[4] = { 0, 1, 0x51, 0x80 };   /* a day */
    static const uint8_t ip_header[12] = { 0x45, 0, 0, 0, 0, 0, 0, 0, 64, 17, 0, 0 };
    const uint8_t *end = net->local + len;
    if (bootp + 240 > end || bootp[0] != 1 || memcmp(bootp + 236, magic, 4))
        return;

    uint8_t type = 0;
    for (const uint8_t *p = bootp + 240; p + 2 < end && *p != 255; ) {
        if (*p == 0) {
            ++p;
            continue;
        }
        if (*p == 53)
            type = p[2];
        p += 2u + p[1];
    }
    /* DISCOVER: OFFER; REQUEST: ACK */
    if ((type != 1 && type != 3) || !net->ip[0])
        return;
    type = type == 1 ? 2 : 5;

    uint8_t router[4];
    router_address(router);

    /* The transaction, the flags and the client's hardware address stay */
    bootp[0] = 2;
    bootp[3] = 0;
    memset(bootp + 8, 0, 2);
    memcpy(bootp + 16, net->ip, 4);
    memcpy(bootp + 20, router, 4);
    memset(bootp + 24, 0, 4);
    memset(bootp + 44, 0, 192);
    memcpy(bootp + 236, magic, 4);
    uint8_t *p = dhcp_option(bootp + 240, 53, &type, 1);
    p = dhcp_option(p, 54, router, 4);
    p = dhcp_option(p, 51, lease, 4);
    p = dhcp_option(p, 1, mask, 4);
    p = dhcp_option(p, 3, router, 4);
    if (net->dns[0])
        p = dhcp_option(p, 6, net->dns, 4);
    *p++ = 255;

    memset(net->local, 0xFF, 6);
    memcpy(net->local + 6, peer_mac, 6);
    memcpy(ip, ip_header, sizeof(ip_header));
    memcpy(ip + 12, router, 4);
    memset(ip + 16, 0xFF, 4);
    put16(ip + 2, (unsigned)(p - ip));
    put16(ip + 10, ip_checksum(ip, 20));
    put16(udp, 67);
    put16(udp + 2, 68);
    put16(udp + 4, (unsigned)(p - udp));
    put16(udp + 6, 0);                  /* no checksum */
    net->local_len = (uint32_t)(p - net->local);
}

/* ---- INT 60h ------------------------------------------------------------- */

enum { BAD_HANDLE = 1, NO_CLASS, NO_TYPE, NO_NUMBER, BAD_TYPE, NO_MULTICAST,
       CANT_TERMINATE, BAD_MODE, NO_SPACE, TYPE_INUSE, BAD_COMMAND, CANT_SEND };

/* Returns 0 or an error */
static uint8_t net_send(uint32_t address, uint32_t len)
{
    uint8_t part[64];
    if (len < ETH_HEADER || len > ETH_HEADER + NET_MTU || !usbserial_net_link())
        return CANT_SEND;
    guest_read_block(address, part, len < sizeof(part) ? len : sizeof(part));
    const uint16_t type = get16(part + 12);
    const uint8_t *ip = part + ETH_HEADER;
    const uint8_t *udp = ip + (ip[0] & 15u) * 4u;
    const bool dhcp = type == 0x0800 && len >= ETH_HEADER + 28u && ip[0] == 0x45 &&
                      ip[9] == 17 && get16(udp + 2) == 67;

    if (type == 0x0806 || dhcp) {
        /* If the last answer still waits, this request is asked again */
        if (!net->local_len) {
            if (len > sizeof(net->local))
                len = sizeof(net->local);
            guest_read_block(address, net->local, len);
            if (dhcp)
                answer_dhcp(len);
            else
                answer_arp(len);
        }
        return 0;
    }
    /* Nobody else would hear it */
    if (type != 0x0800 || len < ETH_HEADER + 20u)
        return 0;

    address += ETH_HEADER;
    len -= ETH_HEADER;
    if (get16(ip + 2) < len)
        len = get16(ip + 2);            /* without the padding of a short frame */
    if (!tx_room(len))
        return CANT_SEND;
    net->packets_out++;
    net->bytes_out += len + ETH_HEADER;
    uint16_t fcs = tx_begin(PPP_IP);
    while (len) {
        const uint32_t n = len < sizeof(part) ? len : sizeof(part);
        guest_read_block(address, part, n);
        fcs = tx_data(fcs, part, n);
        address += n;
        len -= n;
    }
    tx_end(fcs);
    return 0;
}

static uint8_t net_access(CPU *cpu)
{
    if (CPU_AL != NET_CLASS)
        return NO_CLASS;
    if (CPU_BX != 0xFFFF && CPU_BX != NET_TYPE)
        return NO_TYPE;
    if (CPU_DL != 0)
        return NO_NUMBER;
    /* Longer types are those of IEEE 802.3, which do not come from here */
    if (CPU_CX > 8)
        return BAD_TYPE;
    struct handle h = { .used = true, .type_len = CPU_CX > 2 ? 2 : (uint8_t)CPU_CX,
                        .seg = CPU_ES, .off = CPU_DI, .psp = fdos_dos_cu_psp() };
    guest_read_block(((uint32_t)CPU_DS << 4) + CPU_SI, h.type, h.type_len);
    struct handle *place = NULL;
    for (unsigned i = NET_HANDLES; i--; ) {
        struct handle *other = &net->handles[i];
        if (!other->used)
            place = other;
        else if (!memcmp(other->type, h.type,
                         other->type_len < h.type_len ? other->type_len : h.type_len))
            return TYPE_INUSE;
    }
    if (!place)
        return NO_SPACE;
    *place = h;
    CPU_AX = (uint16_t)(place - net->handles + 1);
    return 0;
}

static uint8_t net_call(CPU *cpu)
{
    struct handle *h = CPU_BX - 1u < NET_HANDLES && net->handles[CPU_BX - 1u].used
        ? &net->handles[CPU_BX - 1u] : NULL;

    switch (CPU_AH) {
    case 1:     /* driver_info */
        if (CPU_AL != 0xFF)
            return BAD_COMMAND;
        CPU_BX = 1;
        CPU_CX = NET_CLASS << 8;
        CPU_DX = NET_TYPE;
        SET_DS(GUEST_SEG);
        CPU_SI = GUEST_NAME;
        CPU_AL = 2;                     /* basic and extended functions */
        return 0;
    case 2:
        return net_access(cpu);
    case 4:
        return net_send(((uint32_t)CPU_DS << 4) + CPU_SI, CPU_CX);
    case 3: case 5: case 6: case 7: case 20: case 21: case 24:
        break;
    default:
        return BAD_COMMAND;
    }

    if (!h)
        return BAD_HANDLE;
    switch (CPU_AH) {
    case 3:     /* release_type */
        h->used = false;
        return 0;
    case 5:     /* terminate: WIFI OFF does it */
        return CANT_TERMINATE;
    case 6:     /* get_address */
        if (CPU_CX < 6)
            return NO_SPACE;
        guest_note_write_range(((uint32_t)CPU_ES << 4) + CPU_DI, 6);
        guest_write_block(((uint32_t)CPU_ES << 4) + CPU_DI, net->mac, 6);
        CPU_CX = 6;
        return 0;
    case 20:    /* set_rcv_mode: whatever it is, the modem sends what is for us */
        if (CPU_CX < 1 || CPU_CX > 6)
            return BAD_MODE;
        net->receive_mode = CPU_CX;
        return 0;
    case 21:    /* get_rcv_mode */
        CPU_AX = net->receive_mode;
        return 0;
    case 24: {  /* get_statistics */
        const uint32_t stats[7] = { net->packets_in, net->packets_out, net->bytes_in,
                                    net->bytes_out, net->damaged, 0, net->dropped };
        guest_write_block((GUEST_SEG << 4) + GUEST_STATS, stats, sizeof(stats));
        SET_DS(GUEST_SEG);
        CPU_SI = GUEST_STATS;
        return 0;
    }
    default:    /* reset_interface */
        return 0;
    }
}

static bool net_int(CPU *cpu)
{
    const uint8_t error = netdrv_active ? net_call(cpu) : CANT_SEND;
    const uint32_t flags = ((uint32_t)CPU_SS << 4) + (uint16_t)(CPU_SP + 4u);
    uint16_t value = readw86(flags) & (uint16_t)~1u;
    if (error) {
        CPU_DH = error;
        value |= 1u;
    }
    writew86(flags, value);
    return true;
}

/* ---- IRQ 4 --------------------------------------------------------------- */

static void deliver(CPU *cpu, const uint8_t *header, const uint8_t *data, uint32_t len)
{
    const struct handle *h = NULL;
    for (unsigned i = 0; i < NET_HANDLES && !h; ++i)
        if (net->handles[i].used &&
            !memcmp(net->handles[i].type, header + 12, net->handles[i].type_len))
            h = &net->handles[i];
    if (!h) {
        net->dropped++;
        return;
    }

    const uint16_t handle = (uint16_t)(h - net->handles + 1), seg = h->seg, off = h->off;
    const uint16_t ss = CPU_SS;
    CPU_regs regs;
    cpu_save_regs(cpu, &regs);

    /* AX=0: a buffer, please. AX=1: it is filled. */
    CPU_AX = 0;
    CPU_BX = handle;
    CPU_CX = (uint16_t)(len + ETH_HEADER);
    SET_ES(0);                          /* the call does not run if the program ends */
    CPU_DI = 0;
    cpu_far_call(cpu, seg, off);
    const uint16_t buffer_seg = CPU_ES, buffer_off = CPU_DI;
    if (buffer_seg | buffer_off) {
        const uint32_t buffer = ((uint32_t)buffer_seg << 4) + buffer_off;
        guest_note_write_range(buffer, len + ETH_HEADER);
        guest_write_block(buffer, header, ETH_HEADER);
        guest_write_block(buffer + ETH_HEADER, data, len);
        CPU_AX = 1;
        CPU_BX = handle;
        CPU_CX = (uint16_t)(len + ETH_HEADER);
        SET_DS(buffer_seg);
        CPU_SI = buffer_off;
        cpu_far_call(cpu, seg, off);
    } else {
        net->dropped++;
    }

    SET_SS(ss);
    cpu_restore_regs(cpu, &regs);
}

static bool net_irq(CPU *cpu)
{
    if (netdrv_active) {
        if (net->local_len) {
            deliver(cpu, net->local, net->local + ETH_HEADER, net->local_len - ETH_HEADER);
            net->local_len = 0;
        }
        /* More of them raise the interrupt again */
        for (unsigned i = 0; i < 4 && net->rx_ready; ++i) {
            uint8_t header[ETH_HEADER];
            memcpy(header, net->mac, 6);
            memcpy(header + 6, peer_mac, 6);
            put16(header + 12, 0x0800);
            deliver(cpu, header, net->rx + net->ip_offset, net->ip_len);
            net->rx_ready = false;
            rx_decode();
        }
    }
    cpu_portout8(0x20, 0x20);
    return true;
}

/* ---- Installation -------------------------------------------------------- */

static void swap_vector(unsigned intno, uint16_t *off, uint16_t *seg)
{
    const uint16_t old_off = pload16(intno * 4u), old_seg = pload16(intno * 4u + 2u);
    pstore16(intno * 4u, *off);
    pstore16(intno * 4u + 2u, *seg);
    *off = old_off;
    *seg = old_seg;
}

static void install(CPU *cpu)
{
    static const char signature[] = "PKT DRVR", name[] = "ZiModem";
    const uint32_t entry = (GUEST_SEG << 4) + GUEST_ENTRY;
    pstore8(entry, 0xE9);               /* JMP NEAR to the native stub */
    pstore16(entry + 1, (uint16_t)(NATIVE_BIOS_STUB_OFF_FOR(NET_INT) - (GUEST_ENTRY + 3u)));
    guest_write_block(entry + 3, signature, sizeof(signature));
    guest_write_block((GUEST_SEG << 4) + GUEST_NAME, name, sizeof(name));

    handlers[NET_INT] = net_int;
    handlers[NET_IRQ_INT] = net_irq;
    net->old_vector[0][0] = GUEST_ENTRY;
    net->old_vector[0][1] = GUEST_SEG;
    net->old_vector[1][0] = NATIVE_BIOS_STUB_OFF_FOR(NET_IRQ_INT);
    net->old_vector[1][1] = NATIVE_BIOS_STUB_SEG;
    swap_vector(NET_INT, &net->old_vector[0][0], &net->old_vector[0][1]);
    swap_vector(NET_IRQ_INT, &net->old_vector[1][0], &net->old_vector[1][1]);
    cpu_portout8(0x21, cpu_portin8(0x21) & (uint8_t)~(1u << NET_IRQ));
}

static bool connected(void)
{
    return netdrv_active && net->ipcp_ours;
}

static void stop(void)
{
    if (!netdrv_active)
        return;
    /* Unless they were not set, or a program has taken them since */
    if (pload32(NET_INT * 4u) == (GUEST_SEG << 16 | GUEST_ENTRY))
        swap_vector(NET_INT, &net->old_vector[0][0], &net->old_vector[0][1]);
    if (pload32(NET_IRQ_INT * 4u) ==
        (NATIVE_BIOS_STUB_SEG << 16 | NATIVE_BIOS_STUB_OFF_FOR(NET_IRQ_INT)))
        swap_vector(NET_IRQ_INT, &net->old_vector[1][0], &net->old_vector[1][1]);
    netdrv_active = false;
    usbserial_net_end();
}

void netdrv_set_memory(void *memory)
{
    net = memory;
}

void netdrv_reset(void)
{
    netdrv_active = false;
    usbserial_net_end();
}

void netdrv_process_end(uint16_t psp)
{
    if (!netdrv_active)
        return;
    for (unsigned i = 0; i < NET_HANDLES; ++i)
        if (net->handles[i].psp == psp)
            net->handles[i].used = false;
}

/* ---- The WIFI command ---------------------------------------------------- */

enum { DONE = 0, FAILED, TIMEOUT, CANCELLED };

static uint32_t deadline(uint32_t ms) { return get_uticks() + ms * 1000u; }
static bool expired(uint32_t when) { return (int32_t)(get_uticks() - when) >= 0; }

#define print(text) shell->print(shell->context, (text))
#define print_format(...) \
    do { snprintf(net->line, sizeof(net->line), __VA_ARGS__); print(net->line); } while (0)

static int pause_ms(const struct netdrv_shell *shell, uint32_t ms)
{
    const uint32_t end = deadline(ms);
    while (!expired(end))
        if (shell->wait(shell->context))
            return CANCELLED;
    return DONE;
}

/* A line of the modem's answer, in net->line */
static bool next_line(void)
{
    const uint8_t *data;
    uint32_t count, i;
    while ((count = usbserial_net_rx(&data)) != 0) {
        for (i = 0; i < count; ) {
            const char c = (char)data[i++];
            if (c == '\r' || c == '\n') {
                net->line[net->line_len] = 0;
                net->line_len = 0;
                usbserial_net_rx_done(i);
                return true;
            }
            if (net->line_len < sizeof(net->line) - 1u)
                net->line[net->line_len++] = c;
        }
        usbserial_net_rx_done(i);
    }
    return false;
}

/* Sends net->command and reads the answer up to OK or ERROR. The modem may
 * echo the command. `list` prints every other line, otherwise the last one
 * stays in net->text. */
static int at_command(const struct netdrv_shell *shell, uint32_t ms, bool list)
{
    const uint32_t end = deadline(ms);
    const char *command = net->command;
    const char *echo = command + (*command == '\r');
    uint32_t left = (uint32_t)strlen(command);
    net->text[0] = 0;
    net->line_len = 0;
    for (;;) {
        if (left) {
            const uint32_t n = usbserial_net_write((const uint8_t *)command, left);
            command += n;
            left -= n;
        }
        while (next_line()) {
            const size_t len = strlen(net->line);
            if (!strcmp(net->line, "OK"))
                return DONE;
            if (!strcmp(net->line, "ERROR"))
                return FAILED;
            if (!len || (!strncmp(net->line, echo, len) && echo[len] == '\r'))
                continue;
            if (list) {
                print("  ");
                print(net->line);
                print("\n");
            } else if (len < sizeof(net->text)) {
                memcpy(net->text, net->line, len + 1);
            }
        }
        if (!usbserial_net_link() || expired(end))
            return TIMEOUT;
        if (shell->wait(shell->context))
            return CANCELLED;
    }
}

#define AT(ms, ...) \
    (snprintf(net->command, sizeof(net->command), __VA_ARGS__), at_command(shell, (ms), false))

/* What the modem still says to earlier questions must not pass for the answer
 * to the next one: waits until it is silent */
static int until_silence(const struct netdrv_shell *shell)
{
    const uint32_t end = deadline(5000);
    uint32_t silent = deadline(200);
    while (!expired(silent) && !expired(end)) {
        const uint8_t *data;
        const uint32_t count = usbserial_net_rx(&data);
        if (count) {
            usbserial_net_rx_done(count);
            silent = deadline(200);
        }
        if (shell->wait(shell->context))
            return CANCELLED;
    }
    return DONE;
}

/* The modem answers at this speed. The first CR ends what a try at another
 * speed has left in its command line; Q0 and V1 are for words as answers. */
static int try_speed(const struct netdrv_shell *shell, uint32_t baud)
{
    usbserial_net_set_baudrate(baud);
    const uint32_t end = deadline(1000);
    while (!usbserial_net_ready() && !expired(end))
        if (shell->wait(shell->context))
            return CANCELLED;
    /* At 1200 the echo and the answer alone take 0.2 s, and the modem may
     * still have its greeting to send */
    const uint32_t ms = baud < 9600u ? 1200u : 350u;
    int result = AT(ms, "\rATQ0V1\r");
    if (result == FAILED) {             /* that was for the garbage */
        net->command[0] = 0;
        result = at_command(shell, ms, false);
    }
    if (result == DONE)
        return until_silence(shell);
    return result == CANCELLED ? result : FAILED;
}

static int find_modem(const struct netdrv_shell *shell)
{
    /* 1200 after a reset, or what AT&W has stored; the others are what a
     * program or this driver has left */
    static const uint32_t speeds[] = { 1200, 115200, 230400, 9600, 57600 };
    for (unsigned pass = 0; pass < 2; ++pass) {
        unsigned round = 0;
        /* After a reset the modem first joins the network that it has stored,
         * and does not answer until then */
        do {
            for (unsigned i = 0; i < sizeof(speeds) / sizeof(speeds[0]); ++i) {
                const int result = try_speed(shell, speeds[i]);
                if (result != FAILED) {
                    net->baud = speeds[i];
                    return result;
                }
                if (!usbserial_net_link())
                    return FAILED;
            }
        } while (++round < 2 || usbserial_modem_uptime() < 20000u);
        if (!pass)
            usbserial_modem_reset();
    }
    return FAILED;
}

/* The modem gives a network 10 s, for the address, too. With a weak signal the
 * first try is sometimes not enough. ATC joins the network that is stored: the
 * modem has done that at its start, and repeats it only a minute later. */
static int join(const struct netdrv_shell *shell, const char *name, const char *password)
{
    int result = FAILED;
    for (unsigned i = 0; i < 2 && result == FAILED; ++i) {
        if (i)
            print("No connection yet, trying once more...\n");
        result = name ? AT(20000, "ATW\"%s,%s\"\r", name, password) : AT(20000, "ATC\r");
    }
    return result;
}

static int start_ppp(const struct netdrv_shell *shell)
{
    int result = AT(400, "AT+PPP\r");
    if (result == FAILED || result == CANCELLED)
        return result;
    /* It throws away what comes in the first second */
    if (pause_ms(shell, 1100))
        return CANCELLED;
    net->rx_len = 0;
    net->rx_fcs = 0xFFFF;
    net->rx_escape = 0;
    net->mode = MODE_PPP;
    const uint32_t end = deadline(10000);
    uint32_t again = get_uticks();
    while (!net->ipcp_ours || !net->lcp_theirs) {
        if (!usbserial_net_link() || expired(end))
            return FAILED;
        if (expired(again)) {
            again = deadline(1000);
            if (net->lcp_ours)
                request_ipcp();
            else
                request_lcp();
        }
        if (shell->wait(shell->context))
            return CANCELLED;
    }
    return net->ip[0] ? DONE : FAILED;
}

static void send_udp(const uint8_t to[4], uint16_t port, const uint8_t *data, uint32_t len)
{
    uint8_t p[20 + 8] = { 0x45 };
    put16(p + 2, sizeof(p) + len);
    p[8] = 64;
    p[9] = 17;
    memcpy(p + 12, net->ip, 4);
    memcpy(p + 16, to, 4);
    put16(p + 10, ip_checksum(p, 20));
    put16(p + 20, PROBE_PORT);
    put16(p + 22, port);
    put16(p + 24, 8 + len);
    if (tx_room(sizeof(p) + len))
        tx_end(tx_data(tx_data(tx_begin(PPP_IP), p, sizeof(p)), data, len));
}

/* Asks for the addresses of pool.ntp.org, the time servers */
static void ask_dns(const uint8_t server[4])
{
    static const uint8_t question[12 + DNS_QUESTION] = {
        DNS_ID >> 8, DNS_ID & 0xFFu, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0,
        4, 'p', 'o', 'o', 'l', 3, 'n', 't', 'p', 3, 'o', 'r', 'g', 0, 0, 1, 0, 1
    };
    send_udp(server, 53, question, sizeof(question));
}

/* An older modem does not tell its DNS server. At home that is mostly the
 * router, and the router is the first address or the last one. If the server
 * does not answer, the public ones 1.1.1.1 and 8.8.8.8 are left. */
static int find_dns(const struct netdrv_shell *shell, const uint8_t wanted[4])
{
    net->time_servers = 0;
    net->probing = PROBE_DNS;
    for (unsigned i = 0; i < 4 && net->probing; ++i) {
        for (unsigned j = 0; j < 2; ++j) {
            uint8_t server[4];
            if (wanted[0]) {
                memcpy(server, wanted, 4);
            } else if (i < 2 && net->modem_dns[0]) {
                memcpy(server, net->modem_dns, 4);
            } else if (i < 2) {
                memcpy(server, net->ip, 3);
                server[3] = j ? 254 : 1;
            } else {
                memset(server, j ? 8 : 1, 4);
            }
            if (memcmp(server, net->ip, 4))
                ask_dns(server);
        }
        const uint32_t end = deadline(1000);
        while (net->probing && !expired(end))
            if (shell->wait(shell->context))
                return CANCELLED;
    }
    const bool found = !net->probing;
    net->probing = PROBE_NONE;
    if (!found)
        memcpy(net->dns, wanted[0] ? wanted : net->modem_dns, 4);
    return found ? DONE : FAILED;
}

/* Sets the clock of the PC. Right after connecting the time servers are known
 * from find_dns(). */
static bool set_clock(const struct netdrv_shell *shell)
{
    int32_t offset;
    if (!shell->time_zone || !*shell->time_zone) {
        print("The clock is not set: the variable TZ is to name the time zone.\n"
              "UTC+2 with summer time is SET TZ=EET-2EEST, without it SET TZ=EET-2.\n");
        return false;
    }
    if (!timezone_offset(shell->time_zone, 0, &offset)) {
        print("The clock is not set: TZ is not a time zone like EET-2EEST.\n");
        return false;
    }
    if (!net->time_servers) {
        uint8_t dns[4];
        memcpy(dns, net->dns, 4);
        if (find_dns(shell, dns) == CANCELLED)
            return false;
    }

    const unsigned servers = net->time_servers;
    net->time_servers = 0;
    net->time_received = 0;
    net->probing = servers ? PROBE_TIME : PROBE_NONE;
    for (unsigned i = 0; i < 3 && net->probing; ++i) {
        uint8_t request[48] = { 0x23 };             /* version 4, a client */
        net->time_asked = get_uticks();
        put32(request + 40, TIME_COOKIE);           /* the answer repeats them */
        put32(request + 44, net->time_asked);
        send_udp(net->time_server[i % servers], 123, request, sizeof(request));
        const uint32_t end = deadline(1000);
        while (net->probing && !expired(end))
            if (shell->wait(shell->context)) {
                net->probing = PROBE_NONE;
                print("The clock is not set.\n");
                return false;
            }
    }
    const bool answered = servers && !net->probing;
    net->probing = PROBE_NONE;
    if (!answered) {
        print("No time server answers. The clock is not set.\n");
        return false;
    }

    /* Half of the way there and back, and what has passed since */
    const uint32_t microseconds = (uint32_t)((uint64_t)net->time_fraction * 1000000u >> 32) +
                                  (net->time_received - net->time_asked) / 2u +
                                  (get_uticks() - net->time_received);
    const uint32_t utc = net->time_utc + microseconds / 1000000u;
    timezone_offset(shell->time_zone, utc, &offset);
    const int64_t local = (int64_t)utc + offset;
    const uint32_t second = (uint32_t)(local % 86400);
    struct netdrv_clock clock = {
        .hour = (uint8_t)(second / 3600u), .minute = (uint8_t)(second / 60u % 60u),
        .second = (uint8_t)(second % 60u),
        .hundredth = (uint8_t)(microseconds % 1000000u / 10000u)
    };
    int32_t year;
    uint32_t month, day;
    rtc_civil_from_days((int32_t)(local / 86400), &year, &month, &day);
    clock.year = (uint16_t)year;
    clock.month = (uint8_t)month;
    clock.day = (uint8_t)day;
    if (!shell->set_clock(shell->context, &clock)) {
        print("DOS does not take the time.\n");
        return false;
    }
    const uint32_t minutes = (uint32_t)(offset < 0 ? -offset : offset) / 60u;
    print_format("The clock is set: %04u-%02u-%02u %02u:%02u:%02u, UTC%c%02u:%02u.\n",
                 clock.year, clock.month, clock.day, clock.hour, clock.minute, clock.second,
                 offset < 0 ? '-' : '+', (unsigned)(minutes / 60u), (unsigned)(minutes % 60u));
    return true;
}

/* ZiModem confirms our address at any time, or tells the one it has now:
 * 0.0.0.0 without Wi-Fi. (It has no answer to an LCP echo.) */
static bool modem_answers(const struct netdrv_shell *shell)
{
    net->answered = false;
    for (unsigned i = 0; i < 3 && !net->answered && usbserial_net_link(); ++i) {
        request_ipcp();
        const uint32_t end = deadline(500);
        while (!net->answered && !expired(end))
            if (shell->wait(shell->context))
                return false;
    }
    return net->answered;
}

static int show_state(const struct netdrv_shell *shell)
{
    if (!connected()) {
        print("Not connected. WIFI /? shows how to connect.\n");
        return 1;
    }
    const bool alive = modem_answers(shell);
    print_format("Network: %s\n", net->ssid);
    print_format("IP address: %u.%u.%u.%u\n", net->ip[0], net->ip[1], net->ip[2], net->ip[3]);
    if (net->dns[0])
        print_format("DNS server: %u.%u.%u.%u\n",
                     net->dns[0], net->dns[1], net->dns[2], net->dns[3]);
    print_format("Packet driver: INT 60h, %02X:%02X:%02X:%02X:%02X:%02X\n",
                 net->mac[0], net->mac[1], net->mac[2], net->mac[3], net->mac[4], net->mac[5]);
    print_format("Modem: ZiModem %s, %u baud\n", net->version, (unsigned)net->baud);
    print_format("Packets: %u in, %u out, %u damaged, %u dropped\n",
                 (unsigned)net->packets_in, (unsigned)net->packets_out,
                 (unsigned)net->damaged, (unsigned)net->dropped);
    if (!alive)
        print("The modem does not answer any more. Connect again.\n");
    else if (!net->ip[0])
        print("The modem has lost the Wi-Fi network.\n");
    return alive && net->ip[0] ? 0 : 1;
}

struct options {
    const char *name, *password;        /* no name: the stored network */
    bool list, store, clock;
    uint8_t dns[4];
    uint32_t baud;
};

static int connect(const struct netdrv_shell *shell, const struct options *o, uint32_t baud)
{
    print("Looking for the modem... ESC stops.\n");
    int result = find_modem(shell);
    if (result) {
        if (result == FAILED)
            print("The modem does not answer. It needs ZiModem: Win+F12, USB modem.\n");
        return result;
    }
    if (AT(1000, "ATI4\r") == DONE)
        snprintf(net->version, sizeof(net->version), "%.23s", net->text);
    print_format("ZiModem %s\n", net->version);

    if (o->list) {
        snprintf(net->command, sizeof(net->command), "ATW\r");
        result = at_command(shell, 30000, true);
        if (result == DONE || result == CANCELLED)
            return result;
        print("The modem cannot list the networks.\n");
        return FAILED;
    }

    if (o->name) {
        print_format("Joining \"%s\"...\n", o->name);
        result = join(shell, o->name, o->password);
    } else {
        result = AT(1000, "ATI3\r");
        if (result == DONE && !net->text[0]) {
            print("The modem has no network stored: WIFI name password /S\n");
            return FAILED;
        }
        snprintf(net->ssid, sizeof(net->ssid), "%.35s", net->text);
        print_format("Joining \"%s\"...\n", net->ssid);
        if (result == DONE)
            result = AT(1000, "ATI2\r");
        if (result == DONE && !strcmp(net->text, "0.0.0.0"))
            result = join(shell, NULL, NULL);
    }
    if (result == CANCELLED)
        return result;
    if (result) {
        print("No connection. Check the name, the password and the signal (WIFI /L).\n");
        return FAILED;
    }
    /* Before the speed changes: AT&W stores that, too */
    if (o->store && (result = AT(10000, "AT&W\r")) != DONE) {
        if (result == CANCELLED)
            return result;
        print("The modem could not store the network.\n");
    }

    if (net->baud != baud) {
        /* It changes its speed half a second later, then says OK */
        if (AT(200, "ATB%u\r", (unsigned)baud) == CANCELLED || pause_ms(shell, 500))
            return CANCELLED;
        result = FAILED;
        for (unsigned i = 0; i < 6 && result == FAILED; ++i)
            result = try_speed(shell, baud);
        if (result == FAILED)
            return TIMEOUT;
        if (result)
            return result;
        net->baud = baud;
    }

    result = start_ppp(shell);
    if (result) {
        if (result != CANCELLED)
            print("The modem does not start PPP.\n");
        return result == CANCELLED ? result : FAILED;
    }
    net->mac[0] = 0x02;
    net->mac[1] = 0x4D;
    memcpy(net->mac + 2, net->ip, 4);
    print_format("Connected at %u baud, IP address %u.%u.%u.%u.\n", (unsigned)baud,
                 net->ip[0], net->ip[1], net->ip[2], net->ip[3]);

    result = find_dns(shell, o->dns);
    if (result == DONE)
        print_format("DNS server %u.%u.%u.%u.\n",
                     net->dns[0], net->dns[1], net->dns[2], net->dns[3]);
    else if (result == FAILED)
        print(net->dns[0] ? "The DNS server does not answer.\n"
                        : "No DNS server found. Give its address: /D:address\n");
    return result == CANCELLED ? result : DONE;
}

/* Takes the modem from COM1 and starts with a clean state */
static bool begin(const struct netdrv_shell *shell)
{
    const uint32_t end = deadline(4000);
    while (!usbserial_net_begin()) {
        if (expired(end)) {
            print("There is no USB modem.\n");
            return false;
        }
        if (shell->wait(shell->context))
            return false;
    }
    memset(net, 0, sizeof(*net));
    net->receive_mode = 3;
    netdrv_active = true;
    return true;
}

static void disconnect(const struct netdrv_shell *shell)
{
    if (netdrv_active && net->mode == MODE_PPP && usbserial_net_link()) {
        send_control(PPP_LCP, TERM_REQ, ++net->request_id, NULL, 0);
        pause_ms(shell, 100);
    }
    stop();
}

/* A word, or a text in quotes. Returns its end, and whether it was in quotes. */
static char *next_word(char *p, char **word, bool *quoted)
{
    while (*p == ' ' || *p == '\t')
        ++p;
    *quoted = *p == '"';
    if (*quoted)
        ++p;
    *word = p;
    while (*p && (*quoted ? *p != '"' : *p != ' ' && *p != '\t'))
        ++p;
    if (*p)
        *p++ = 0;
    return p;
}

static bool parse_number(const char **p, uint32_t max, uint32_t *value)
{
    uint32_t v = 0;
    const char *start = *p;
    while (**p >= '0' && **p <= '9' && v <= max)
        v = v * 10u + (uint32_t)(*(*p)++ - '0');
    *value = v;
    return *p != start && v <= max;
}

static bool parse_option(const char *p, struct options *o)
{
    const char option = (char)(p[1] & ~0x20);
    uint32_t value;
    if (option == 'S' && !p[2])
        return o->store = true;
    if (option == 'L' && !p[2])
        return o->list = true;
    if (option == 'T' && !p[2])
        return o->clock = true;
    if (p[1] == 0 || (p[2] != ':' && p[2] != '='))
        return false;
    p += 3;
    if (option == 'B')
        return parse_number(&p, 230400, &o->baud) && !*p && o->baud >= 1200;
    if (option != 'D')
        return false;
    for (unsigned i = 0; i < 4; ++i) {
        if ((i && *p++ != '.') || !parse_number(&p, 255, &value))
            return false;
        o->dns[i] = (uint8_t)value;
    }
    return !*p && o->dns[0];
}

int netdrv_command(CPU *cpu, const struct netdrv_shell *shell, char *args)
{
    struct options o = { .baud = 230400 };
    bool on = false, off = false, valid = true;
    for (;;) {
        char *word;
        bool quoted;
        args = next_word(args, &word, &quoted);
        if (!*word && !quoted)
            break;
        if (!quoted && *word == '/')
            valid = parse_option(word, &o) && valid;
        else if (!quoted && !o.name && !on && !strcasecmp(word, "ON"))
            on = true;
        else if (!quoted && !o.name && !off && !strcasecmp(word, "OFF"))
            off = true;
        else if (!o.name)
            o.name = word;
        else if (!o.password)
            o.password = word;
        else
            valid = false;
    }
    if (!o.password)
        o.password = "";
    /* The modem's command is ATW"name,password" */
    if (!valid || on + off + o.list + (o.name != NULL) > 1 || (o.store && !o.name) ||
        (o.clock && (off || o.list)) ||
        (o.name && (!*o.name || strlen(o.name) > 32 || strlen(o.password) > 64 ||
                    strpbrk(o.name, ",\"") || strchr(o.password, '"')))) {
        print("Invalid parameters. WIFI /? shows them.\n");
        return 1;
    }
    if (!net) {
        print("Set the USB modem to COM1 in the settings, Win+F11. It needs PSRAM.\n");
        return 1;
    }
    if (off) {
        disconnect(shell);
        print("Disconnected. COM1 has the modem again.\n");
        return 0;
    }
    if (!on && !o.list && !o.name) {
        if (o.clock && connected() && modem_answers(shell) && net->ip[0])
            return set_clock(shell) ? 0 : 1;
        return show_state(shell);
    }
    if (o.list && connected()) {
        print("Disconnect first: WIFI OFF\n");
        return 1;
    }
    if (on && connected() && modem_answers(shell) && net->ip[0]) {
        const int result = show_state(shell);
        if (o.clock)
            set_clock(shell);
        return result;
    }

    int result;
    uint32_t baud = o.baud;
    for (;;) {
        disconnect(shell);
        if (!begin(shell))
            return 1;
        result = connect(shell, &o, baud);
        if (result != TIMEOUT || baud <= 115200u)
            break;
        /* Lost at the high speed: only a reset brings it back */
        baud = 115200;
        print("No answer at the high speed, trying 115200.\n");
    }
    if (result == DONE && !o.list) {
        if (o.name)
            snprintf(net->ssid, sizeof(net->ssid), "%.35s", o.name);
        install(cpu);
        print("The packet driver is at INT 60h.\n");
        if (o.clock)
            set_clock(shell);
        net->time_servers = 0;          /* others the next time */
        return 0;
    }
    if (result == TIMEOUT)
        print("The modem is lost after the change of speed. Try /B:57600.\n");
    if (result == CANCELLED)
        print("Stopped.\n");
    stop();                             /* it resets the modem */
    return result == DONE ? 0 : 1;
}
