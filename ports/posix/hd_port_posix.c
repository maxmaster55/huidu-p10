#include "hd_port_posix.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <poll.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static int px_send(void *ctx, const uint8_t *buf, size_t len)
{
    hd_posix_t *p = (hd_posix_t *)ctx;
    size_t off = 0;
    if (p->is_udp) {
        ssize_t n = sendto(p->fd, buf, len, 0, (const struct sockaddr *)p->dst, p->dst_len);
        return n < 0 ? HD_ERR_IO : (int)n;
    }
    while (off < len) {
        ssize_t n = send(p->fd, buf + off, len - off, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return HD_ERR_IO;
        }
        off += (size_t)n;
    }
    return (int)len;
}

static int px_recv(void *ctx, uint8_t *buf, size_t cap, uint32_t timeout_ms, uint8_t src_ip[4])
{
    hd_posix_t *p = (hd_posix_t *)ctx;
    struct pollfd pfd;
    int r;
    ssize_t n;
    pfd.fd = p->fd; pfd.events = POLLIN; pfd.revents = 0;
    do { r = poll(&pfd, 1, (int)timeout_ms); } while (r < 0 && errno == EINTR);
    if (r < 0) return HD_ERR_IO;
    if (r == 0) return 0;
    if (p->is_udp) {
        struct sockaddr_in from;
        socklen_t fl = sizeof from;
        n = recvfrom(p->fd, buf, cap, 0, (struct sockaddr *)&from, &fl);
        if (n >= 0 && src_ip) memcpy(src_ip, &from.sin_addr.s_addr, 4);
        return n < 0 ? HD_ERR_IO : (int)n;
    }
    n = recv(p->fd, buf, cap, 0);
    if (n < 0) return HD_ERR_IO;
    if (n == 0 && !p->is_udp) return HD_ERR_IO; /* peer closed */
    return (int)n;
}

static int px_set_peer(void *ctx, const uint8_t ip[4])
{
    hd_posix_t *p = (hd_posix_t *)ctx;
    struct sockaddr_in *a = (struct sockaddr_in *)p->dst;
    if (!p->is_udp) return HD_ERR_ARG;
    memcpy(&a->sin_addr.s_addr, ip, 4);
    return HD_OK;
}

static uint32_t px_now(void *ctx)
{
    struct timespec ts;
    (void)ctx;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

static void px_sleep(void *ctx, uint32_t ms)
{
    struct timespec ts;
    (void)ctx;
    ts.tv_sec = (time_t)(ms / 1000); ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

static void fill(hd_posix_t *p, hd_transport_t *t)
{
    t->ctx = p; t->send = px_send; t->recv = px_recv; t->now_ms = px_now; t->set_peer = px_set_peer; t->sleep_ms = px_sleep;
}

static int resolve(const char *host, uint16_t port, int socktype, struct addrinfo **out)
{
    struct addrinfo hints;
    char ps[8];
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = socktype;
    snprintf(ps, sizeof ps, "%u", (unsigned)port);
    return getaddrinfo(host, ps, &hints, out) == 0 ? HD_OK : HD_ERR_IO;
}

int hd_posix_tcp_open(hd_posix_t *p, hd_transport_t *t, const char *host, uint16_t port)
{
    struct addrinfo *ai;
    if (!p || !t || !host) return HD_ERR_ARG;
    memset(p, 0, sizeof *p);
    if (resolve(host, port, SOCK_STREAM, &ai) != HD_OK) return HD_ERR_IO;
    p->fd = socket(ai->ai_family, SOCK_STREAM, 0);
    if (p->fd < 0 || connect(p->fd, ai->ai_addr, ai->ai_addrlen) != 0) {
        if (p->fd >= 0) close(p->fd);
        freeaddrinfo(ai);
        return HD_ERR_IO;
    }
    freeaddrinfo(ai);
    fill(p, t);
    return HD_OK;
}

int hd_posix_udp_open(hd_posix_t *p, hd_transport_t *t, const char *host, uint16_t port,
                      int broadcast, uint16_t local_port)
{
    struct addrinfo *ai;
    int on = 1;
    if (!p || !t || !host) return HD_ERR_ARG;
    memset(p, 0, sizeof *p);
    if (resolve(host, port, SOCK_DGRAM, &ai) != HD_OK) return HD_ERR_IO;
    if (ai->ai_addrlen > sizeof p->dst) { freeaddrinfo(ai); return HD_ERR_BUF; }
    memcpy(p->dst, ai->ai_addr, ai->ai_addrlen);
    p->dst_len = (unsigned)ai->ai_addrlen;
    freeaddrinfo(ai);
    p->is_udp = 1;
    p->fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (p->fd < 0) return HD_ERR_IO;
    setsockopt(p->fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    if (broadcast) setsockopt(p->fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof on);
    if (local_port) {
        struct sockaddr_in a;
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET; a.sin_port = htons(local_port); a.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(p->fd, (struct sockaddr *)&a, sizeof a) != 0) { close(p->fd); return HD_ERR_IO; }
    }
    fill(p, t);
    return HD_OK;
}

void hd_posix_close(hd_posix_t *p)
{
    if (p && p->fd > 0) { close(p->fd); p->fd = -1; }
}
