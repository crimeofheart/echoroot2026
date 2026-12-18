#ifndef _GNU_SOURCE
#define _GNU_SOURCE                     /* getresgid on glibc */
#endif
#include <arpa/inet.h>
#include <ctype.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/fsuid.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include "logread.h"
#include "net.h"

/* An IPv4 address on an interface with a link (IFF_RUNNING: carrier), other than loopback.  The address alone says
 * nothing: dhcpcd runs with -K and keeps it on wlan0 when the network is gone (Dot 2 after a reset, 2026-10-07: no
 * network in wpa_supplicant, INACTIVE, carrier 0, flags 0x1003, the old address still there).  HASSMIC_FAKE_ONLINE
 * (tests): a file, online while it exists */
int net_online(void)
{
    const char *f = getenv("HASSMIC_FAKE_ONLINE");
    if (f) return access(f, F_OK) == 0;
    struct ifaddrs *ifs, *i; int on = 0;
    if (getifaddrs(&ifs)) return 1;                     /* cannot tell: assume it is fine (improv.c: never advertise for nothing) */
    for (i = ifs; i && !on; i = i->ifa_next)
        on = i->ifa_addr && i->ifa_addr->sa_family == AF_INET && (i->ifa_flags & IFF_UP) && (i->ifa_flags & IFF_RUNNING) && !(i->ifa_flags & IFF_LOOPBACK);
    freeifaddrs(ifs);
    return on;
}

/* ---------------------------------------------------------------- mDNS */

static int put_name(uint8_t *p, size_t cap, const char *name)
{
    size_t o = 0;
    while (*name) {
        const char *dot = strchr(name, '.'); size_t l = dot ? (size_t)(dot - name) : strlen(name);
        if (!l || l > 63 || o + l + 2 > cap) return -1;
        p[o++] = l; memcpy(p + o, name, l); o += l;
        name += l + (dot ? 1 : 0);
    }
    p[o++] = 0;
    return o;
}

/* Name at *off (compression pointers followed) as dotted text; *off moves past it.  -1 on a malformed packet. */
static int get_name(const uint8_t *m, size_t len, size_t *off, char *out, size_t outsz)
{
    size_t o = *off, n = 0; int jumps = 0, moved = 0;
    for (;;) {
        if (o >= len) return -1;
        uint8_t l = m[o];
        if ((l & 0xc0) == 0xc0) {
            if (o + 1 >= len || ++jumps > 16) return -1;
            if (!moved) { *off = o + 2; moved = 1; }
            o = (l & 0x3f) << 8 | m[o + 1];
            continue;
        }
        if (l & 0xc0) return -1;
        if (!l) { if (!moved) *off = o + 1; break; }
        if (o + 1 + l > len || n + l + 2 > outsz) return -1;
        if (n) out[n++] = '.';
        memcpy(out + n, m + o + 1, l); n += l; o += 1 + l;
    }
    out[n] = 0;
    return 0;
}

static unsigned parse_answer(const uint8_t *m, size_t len, const char *name)
{
    char rn[256]; size_t off = 12;
    if (len < 12 || !(m[2] & 0x80)) return 0;                                  /* responses only */
    unsigned qd = m[4] << 8 | m[5], rr = (m[6] << 8 | m[7]) + (m[8] << 8 | m[9]) + (m[10] << 8 | m[11]);
    for (unsigned i = 0; i < qd; i++) { if (get_name(m, len, &off, rn, sizeof rn)) return 0; off += 4; }
    for (unsigned i = 0; i < rr; i++) {
        if (get_name(m, len, &off, rn, sizeof rn) || off + 10 > len) return 0;
        unsigned type = m[off] << 8 | m[off + 1], cls = (m[off + 2] << 8 | m[off + 3]) & 0x7fff, rdlen = m[off + 8] << 8 | m[off + 9];
        off += 10;
        if (off + rdlen > len) return 0;
        if (type == 1 && cls == 1 && rdlen == 4 && !strcasecmp(rn, name)) { unsigned a; memcpy(&a, m + off, 4); return a; }
        off += rdlen;
    }
    return 0;
}

/* Sent from a port other than 5353, so responders answer by unicast to it (RFC 6762 5.1, 6.7) and the avahi-daemon that
 * owns 5353 on the Echo is not in the way.  Not an ephemeral port: those start at 32768, and the stock firewall admits
 * inbound UDP on 16384-32767 only.  The query goes out on every IPv4 interface: multicast has no route to follow. */
unsigned mdns_resolve4(const char *host)
{
    char name[256]; uint8_t q[300], r[1500]; unsigned addr = 0;
    snprintf(name, sizeof name, "%s", host);
    size_t nl = strlen(name); if (nl && name[nl - 1] == '.') name[nl - 1] = 0;
    memset(q, 0, 12); q[1] = 0x42;                                              /* id; flags 0: standard query */
    q[5] = 1;                                                                   /* one question */
    int l = put_name(q + 12, sizeof q - 16, name);
    if (l < 0) return 0;
    size_t qlen = 12 + l;
    q[qlen++] = 0; q[qlen++] = 1;                                               /* type A */
    q[qlen++] = 0x80; q[qlen++] = 1;                                            /* class IN, unicast response wanted */
    int s = socket(AF_INET, SOCK_DGRAM, 0), bound = 0;
    if (s < 0) return 0;
    struct sockaddr_in me = { .sin_family = AF_INET };
    for (int i = 0; i < 20 && !bound; i++) {
        me.sin_port = htons(16384 + ((unsigned)getpid() * 7919u + i * 104729u) % 16384);
        bound = !bind(s, (struct sockaddr *)&me, sizeof me);
    }
    if (!bound) { close(s); return 0; }
    unsigned char ttl = 255; setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl);
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(5353) };
    inet_pton(AF_INET, "224.0.0.251", &to.sin_addr);
    static const int wait_ms[] = { 250, 500, 1000 };
    for (int round = 0; round < 3 && !addr; round++) {
        struct ifaddrs *ifs = NULL; int sent = 0;
        if (!getifaddrs(&ifs)) {
            for (struct ifaddrs *i = ifs; i; i = i->ifa_next) {
                if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & IFF_LOOPBACK) ||
                    !(i->ifa_flags & IFF_UP) || !(i->ifa_flags & IFF_MULTICAST)) continue;
                struct in_addr via = ((struct sockaddr_in *)i->ifa_addr)->sin_addr;
                setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, &via, sizeof via);
                if (sendto(s, q, qlen, 0, (struct sockaddr *)&to, sizeof to) == (ssize_t)qlen) sent++;
            }
            freeifaddrs(ifs);
        }
        if (!sent) sendto(s, q, qlen, 0, (struct sockaddr *)&to, sizeof to);
        struct pollfd pfd = { .fd = s, .events = POLLIN };
        while (!addr && poll(&pfd, 1, wait_ms[round]) > 0) {
            ssize_t n = recv(s, r, sizeof r, 0);
            if (n > 0) addr = parse_answer(r, n, name);
        }
    }
    close(s);
    return addr;
}

/* _echoroot._tcp peers publish their name and mac in TXT.  The service
 * instance name is unique per MAC (echoroot-<mac>), so Avahi never renames
 * it and two devices can advertise the same satellite name while a boot race
 * is being settled. */
struct browse_entry {
    char inst[256], name[64], mac[16];
    int have_name, have_mac;
};
static struct browse_entry browse[64];
static int nbrowse;

static int browse_find(const char *inst)
{
    for (int i = 0; i < nbrowse; i++)
        if (!strcasecmp(browse[i].inst, inst))
            return i;
    if (nbrowse >= (int)(sizeof(browse) / sizeof(browse[0])))
        return -1;
    snprintf(browse[nbrowse].inst, sizeof(browse[nbrowse].inst), "%s", inst);
    return nbrowse++;
}

static void parse_echoroot(const uint8_t *m, size_t len)
{
    char rn[256], target[256];
    size_t off = 12;

    if (len < 12 || !(m[2] & 0x80))
        return;
    unsigned qd = m[4] << 8 | m[5];
    unsigned rr = (m[6] << 8 | m[7]) + (m[8] << 8 | m[9]) + (m[10] << 8 | m[11]);
    for (unsigned i = 0; i < qd; i++) {
        if (get_name(m, len, &off, rn, sizeof rn) || off + 4 > len)
            return;
        off += 4;
    }
    for (unsigned i = 0; i < rr; i++) {
        if (get_name(m, len, &off, rn, sizeof rn) || off + 10 > len)
            return;
        unsigned type = m[off] << 8 | m[off + 1];
        unsigned cls = (m[off + 2] << 8 | m[off + 3]) & 0x7fff;
        unsigned rdlen = m[off + 8] << 8 | m[off + 9];
        off += 10;
        if (off + rdlen > len)
            return;
        if (cls == 1 && type == 12 && !strcasecmp(rn, "_echoroot._tcp.local")) {
            size_t to = off;
            if (!get_name(m, len, &to, target, sizeof target))
                browse_find(target);
        } else if (cls == 1 && type == 16) {
            int idx = browse_find(rn);
            if (idx >= 0) {
                size_t p = 0;
                while (p < rdlen) {
                    uint8_t l = m[off + p];
                    if (!l || p + 1 + l > rdlen)
                        break;
                    const char *v = (const char *)m + off + p + 1;
                    if (l > 5 && !strncasecmp(v, "name=", 5)) {
                        size_t n = l - 5;
                        if (n >= sizeof browse[idx].name)
                            n = sizeof browse[idx].name - 1;
                        memcpy(browse[idx].name, v + 5, n);
                        browse[idx].name[n] = 0;
                        browse[idx].have_name = 1;
                    } else if (l > 4 && !strncasecmp(v, "mac=", 4)) {
                        size_t n = 0;
                        for (size_t j = 4; j < l && n < sizeof browse[idx].mac - 1; j++)
                            if (isxdigit((unsigned char)v[j]))
                                browse[idx].mac[n++] = (char)tolower((unsigned char)v[j]);
                        browse[idx].mac[n] = 0;
                        browse[idx].have_mac = n >= 4;
                    }
                    p += 1 + l;
                }
            }
        }
        off += rdlen;
    }
}

int mdns_browse_echoroot(struct mdns_peer *out, int max)
{
    static const char service[] = "_echoroot._tcp.local";
    uint8_t q[128], r[2000];
    memset(q, 0, 12);
    q[1] = 0x42;
    q[5] = 1;
    int l = put_name(q + 12, sizeof q - 16, service);
    if (l < 0)
        return 0;
    size_t qlen = 12 + l;
    q[qlen++] = 0; q[qlen++] = 12;       /* PTR */
    q[qlen++] = 0x80; q[qlen++] = 1;     /* IN, unicast response wanted */
    int s = socket(AF_INET, SOCK_DGRAM, 0), bound = 0;
    if (s < 0)
        return 0;
    struct sockaddr_in me = { .sin_family = AF_INET };
    for (int i = 0; i < 20 && !bound; i++) {
        me.sin_port = htons(16384 + ((unsigned)getpid() * 7919u + i * 104729u) % 16384);
        bound = !bind(s, (struct sockaddr *)&me, sizeof me);
    }
    if (!bound) {
        close(s);
        return 0;
    }
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(5353) };
    inet_pton(AF_INET, "224.0.0.251", &to.sin_addr);
    nbrowse = 0;
    static const int wait_ms[] = { 250, 500 };
    for (int round = 0; round < 2; round++) {
        struct ifaddrs *ifs = NULL;
        int sent = 0;
        if (!getifaddrs(&ifs)) {
            for (struct ifaddrs *i = ifs; i; i = i->ifa_next) {
                if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & IFF_LOOPBACK) ||
                    !(i->ifa_flags & IFF_UP) || !(i->ifa_flags & IFF_MULTICAST))
                    continue;
                struct in_addr via = ((struct sockaddr_in *)i->ifa_addr)->sin_addr;
                setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, &via, sizeof via);
                if (sendto(s, q, qlen, 0, (struct sockaddr *)&to, sizeof to) == (ssize_t)qlen)
                    sent++;
            }
            freeifaddrs(ifs);
        }
        if (!sent)
            sendto(s, q, qlen, 0, (struct sockaddr *)&to, sizeof to);
        struct pollfd pfd = { .fd = s, .events = POLLIN };
        while (poll(&pfd, 1, wait_ms[round]) > 0) {
            ssize_t n = recv(s, r, sizeof r, 0);
            if (n > 0)
                parse_echoroot(r, (size_t)n);
        }
    }
    close(s);
    int n = 0;
    for (int i = 0; i < nbrowse && n < max; i++) {
        if (!browse[i].have_name || !browse[i].have_mac)
            continue;
        int dup = 0;
        for (int j = 0; j < n; j++)
            if (!strcasecmp(out[j].mac, browse[i].mac)) {
                dup = 1;
                break;
            }
        if (dup)
            continue;
        snprintf(out[n].name, sizeof out[n].name, "%s", browse[i].name);
        snprintf(out[n].mac, sizeof out[n].mac, "%s", browse[i].mac);
        n++;
    }
    return n;
}

/* ---------------------------------------------------------------- TCP */

/* A socket owned by the real group, if runas -r gave us one: the egress lock lets that group reach any address, while
 * the effective group stays what the mixer wants.  The filesystem group is per thread and switched back at once. */
int net_socket(int family, int type, int protocol)
{
    gid_t r, e, s; int fd;
    if (getresgid(&r, &e, &s) || r == e) return socket(family, type, protocol);
    setfsgid(r);
    fd = socket(family, type, protocol);
    setfsgid(e);
    return fd;
}

int net_connect(const char *host, const char *port, int timeout_s)
{
    struct addrinfo hints = { 0 }, *ai = NULL, local = { 0 }, *list = NULL; struct sockaddr_in sin = { 0 };
    size_t hl = strlen(host);
    if (hl > 6 && !strcasecmp(host + hl - 6, ".local")) {
        unsigned a = mdns_resolve4(host);
        if (a) {
            sin.sin_family = AF_INET; sin.sin_port = htons(atoi(port)); sin.sin_addr.s_addr = a;
            local.ai_family = AF_INET; local.ai_addr = (struct sockaddr *)&sin; local.ai_addrlen = sizeof sin;
            list = &local;
        }
    }
    hints.ai_socktype = SOCK_STREAM;
    if (!list) {                                        /* also for ".local" that nobody answered: some DNS servers serve it */
        /* private: the host of a media or server address may be the household's own name (a DDNS name) */
        if (getaddrinfo(host, port, &hints, &ai)) { log_private("net: cannot resolve %s", host); return -1; }
        list = ai;
    }
    int fd = -1;
    for (struct addrinfo *p = list; p && fd < 0; p = p->ai_next) {
        struct timeval tv = { timeout_s, 0 };           /* connect() obeys the send timeout */
        if ((fd = net_socket(p->ai_family, SOCK_STREAM, 0)) < 0) continue;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        if (connect(fd, p->ai_addr, p->ai_addrlen)) { close(fd); fd = -1; }
    }
    if (ai) freeaddrinfo(ai);
    if (fd < 0) log_private("net: cannot connect to %s:%s (not a local address? see lockdown.sh)", host, port);
    return fd;
}
