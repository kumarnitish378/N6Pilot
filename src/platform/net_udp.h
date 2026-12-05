/*
 * net_udp.h - minimal UDP socket API used by the UDP frame source and display.
 * Host: src/platform/host/net_udp_host.c (Winsock / BSD sockets)
 * Board: implement on the CubeN6 network stack (NetX Duo or lwIP).
 */
#ifndef NET_UDP_H
#define NET_UDP_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint32_t ip;    /* IPv4, network byte order */
    uint16_t port;  /* host byte order */
} net_addr_t;

/* Open a UDP socket bound to local_port (0 = any). Returns handle >= 0 or -1. */
int  net_udp_open(uint16_t local_port);

/* Wait up to timeout_ms. Returns bytes received, 0 on timeout, -1 on error. */
int  net_udp_recv(int h, void *buf, size_t cap, net_addr_t *from, uint32_t timeout_ms);

/* Returns bytes sent or -1. */
int  net_udp_send(int h, const void *buf, size_t len, const net_addr_t *to);

/* "a.b.c.d" + port -> net_addr_t. Returns 0 on success. */
int  net_addr_from_string(const char *ip, uint16_t port, net_addr_t *out);

void net_udp_close(int h);

#endif /* NET_UDP_H */
