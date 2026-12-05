/* net_udp_host.c - PC implementation of net_udp.h (Winsock2 or BSD sockets) */
#include "net_udp.h"
#include <string.h>

#ifdef _WIN32
  #define WIN32_LEAN_AND_MEAN
  #include <winsock2.h>
  #include <ws2tcpip.h>
  typedef SOCKET sock_t;
  #define SOCK_BAD   INVALID_SOCKET
  #define sock_close closesocket
  #ifndef SIO_UDP_CONNRESET
  #define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
  #endif
#else
  #include <sys/types.h>
  #include <sys/socket.h>
  #include <sys/select.h>
  #include <netinet/in.h>
  #include <arpa/inet.h>
  #include <unistd.h>
  typedef int sock_t;
  #define SOCK_BAD   (-1)
  #define sock_close close
#endif

#define NET_MAX_SOCKS 4

static sock_t s_socks[NET_MAX_SOCKS];
static int    s_used[NET_MAX_SOCKS];
static int    s_init;

static int net_init_once(void)
{
    if (s_init) return 0;
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return -1;
#endif
    s_init = 1;
    return 0;
}

static int valid(int h) { return h >= 0 && h < NET_MAX_SOCKS && s_used[h]; }

int net_udp_open(uint16_t local_port)
{
    int slot = -1;
    if (net_init_once() != 0) return -1;
    for (int i = 0; i < NET_MAX_SOCKS; i++) {
        if (!s_used[i]) { slot = i; break; }
    }
    if (slot < 0) return -1;

    sock_t s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == SOCK_BAD) return -1;

    /* Large receive buffer: a VGA frame is ~660 datagrams arriving in a burst. */
    int rcvbuf = 8 * 1024 * 1024;
    setsockopt(s, SOL_SOCKET, SO_RCVBUF, (const char *)&rcvbuf, sizeof rcvbuf);

#ifdef _WIN32
    /* Stop ICMP "port unreachable" from making later recvfrom() calls fail. */
    BOOL report = FALSE;
    DWORD ret = 0;
    WSAIoctl(s, SIO_UDP_CONNRESET, &report, sizeof report, NULL, 0, &ret, NULL, NULL);
#endif

    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(local_port);
    if (bind(s, (struct sockaddr *)&a, sizeof a) != 0) {
        sock_close(s);
        return -1;
    }
    s_socks[slot] = s;
    s_used[slot] = 1;
    return slot;
}

int net_udp_recv(int h, void *buf, size_t cap, net_addr_t *from, uint32_t timeout_ms)
{
    if (!valid(h)) return -1;
    sock_t s = s_socks[h];

    fd_set rd;
    FD_ZERO(&rd);
    FD_SET(s, &rd);
    struct timeval tv;
    tv.tv_sec  = (long)(timeout_ms / 1000u);
    tv.tv_usec = (long)((timeout_ms % 1000u) * 1000u);
    int r = select((int)(s + 1), &rd, NULL, NULL, &tv);
    if (r == 0) return 0;
    if (r < 0) return -1;

    struct sockaddr_in a;
    socklen_t alen = sizeof a;
    int n = (int)recvfrom(s, (char *)buf, (int)cap, 0, (struct sockaddr *)&a, &alen);
    if (n < 0) return -1;
    if (from) {
        from->ip = a.sin_addr.s_addr;
        from->port = ntohs(a.sin_port);
    }
    return n;
}

int net_udp_send(int h, const void *buf, size_t len, const net_addr_t *to)
{
    if (!valid(h) || !to) return -1;
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = to->ip;
    a.sin_port = htons(to->port);
    int n = (int)sendto(s_socks[h], (const char *)buf, (int)len, 0, (struct sockaddr *)&a, sizeof a);
    return n < 0 ? -1 : n;
}

int net_addr_from_string(const char *ip, uint16_t port, net_addr_t *out)
{
    struct in_addr in;
    if (net_init_once() != 0) return -1;
    if (inet_pton(AF_INET, ip, &in) != 1) return -1;
    out->ip = in.s_addr;
    out->port = port;
    return 0;
}

void net_udp_close(int h)
{
    if (!valid(h)) return;
    sock_close(s_socks[h]);
    s_used[h] = 0;
}
