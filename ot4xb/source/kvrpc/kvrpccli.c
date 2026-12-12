/*
 * kvrpccli.c - kvpack calls over a socket, from plain C. See kvrpccli.h.
 *
 * One file for Winsock and for BSD sockets. The socket is non-blocking and
 * every wait goes through wait_ready, which is where the timeout of a call
 * is kept: one deadline for connecting, sending and receiving.
 */
#ifdef _WIN32
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#ifdef _MSC_VER
#pragma comment(lib, "ws2_32.lib")
#endif
#else
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L
#endif
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <poll.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <limits.h>
#include <time.h>
#endif

#include <string.h>

#include "kvrpccli.h"

#ifdef _WIN32
typedef SOCKET sock_t;
#define SOCK_NONE        INVALID_SOCKET
#define sock_close(s)    closesocket(s)
#define sock_error()     WSAGetLastError()
#define SOCK_IN_PROGRESS(e) ((e) == WSAEWOULDBLOCK || (e) == WSAEINPROGRESS)
#define SOCK_AGAIN(e)    ((e) == WSAEWOULDBLOCK)
#define SEND_FLAGS       0
typedef int io_len;
#else
typedef int sock_t;
#define SOCK_NONE        (-1)
#define sock_close(s)    close(s)
#define sock_error()     errno
#define SOCK_IN_PROGRESS(e) ((e) == EINPROGRESS || (e) == EINTR)
#define SOCK_AGAIN(e)    ((e) == EAGAIN || (e) == EWOULDBLOCK || (e) == EINTR)
#ifdef MSG_NOSIGNAL
#define SEND_FLAGS       MSG_NOSIGNAL   /* a closed peer is an error, not a signal */
#else
#define SEND_FLAGS       0
#endif
typedef size_t io_len;
#endif

/* The most one send or recv is asked for: fits an int everywhere. */
#define IO_CHUNK 0x40000000

/* now_ms is a clock in milliseconds that only goes forward, of 64 bits: it
 * does not wrap. */
static uint64_t now_ms(void)
{
#ifdef _WIN32
    return (uint64_t)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
#endif
}

static int fail(kvrpccli *c, int error, int sys_error)
{
    c->error = error;
    c->sys_error = sys_error;
    return error;
}

#ifndef _WIN32
/* poll_ms is what poll is asked to wait for ms: with no limit when negative,
 * and no more than its int holds, after which whoever waits looks at the
 * clock again. */
static int poll_ms(long ms)
{
    if (ms < 0)
        return -1;
#if LONG_MAX > INT_MAX
    if (ms > INT_MAX)
        return INT_MAX;
#endif
    return (int)ms;
}
#endif

static void drop(kvrpccli *c)
{
    if (c->connected) {
        sock_close((sock_t)c->sock);
        c->connected = 0;
    }
}

/* wait_ready waits until s can be read (or written, when writing), or until
 * the deadline of the call that began at start. KVRPCCLI_OK, or
 * KVRPCCLI_E_TIMEOUT, or KVRPCCLI_E_IO. A socket in error counts as ready:
 * the operation that follows reports it. */
static int wait_ready(kvrpccli *c, sock_t s, int writing, uint64_t start)
{
    for (;;) {
        long left = -1;                 /* no limit */
        int n;
        if (c->timeout_ms > 0) {
            uint64_t gone = now_ms() - start;
            if (gone >= (uint64_t)c->timeout_ms)
                return fail(c, KVRPCCLI_E_TIMEOUT, 0);
            left = (long)((uint64_t)c->timeout_ms - gone);
        }
#ifdef _WIN32
        {
            fd_set fds = { 0 }, efds = { 0 };
            struct timeval tv = { 0 };
            FD_ZERO(&fds);
            FD_ZERO(&efds);
            FD_SET(s, &fds);
            FD_SET(s, &efds);           /* a refused connect shows up here */
            tv.tv_sec = left / 1000;
            tv.tv_usec = (left % 1000) * 1000;
            n = select(0, writing ? NULL : &fds, writing ? &fds : NULL, &efds, left < 0 ? NULL : &tv);
            if (n < 0)
                return fail(c, KVRPCCLI_E_IO, sock_error());
        }
#else
        {
            struct pollfd p;
            p.fd = s;
            p.events = (short)(writing ? POLLOUT : POLLIN);
            p.revents = 0;
            n = poll(&p, 1, poll_ms(left));
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                return fail(c, KVRPCCLI_E_IO, errno);
            }
        }
#endif
        if (n > 0)
            return KVRPCCLI_OK;
        /* n == 0: the wait ran out; the top of the loop says timeout */
    }
}

static int set_nonblocking(sock_t s)
{
#ifdef _WIN32
    u_long on = 1;
    return ioctlsocket(s, (long)FIONBIO, &on);
#else
    int fl = fcntl(s, F_GETFL, 0);
    if (fl < 0)
        return -1;
    return fcntl(s, F_SETFL, fl | O_NONBLOCK);
#endif
}

/* connect_one tries one address. KVRPCCLI_OK with the socket in *out, or the
 * error. */
static int connect_one(kvrpccli *c, const struct addrinfo *ai, uint64_t start, sock_t *out)
{
    sock_t s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    int rc, err = 0;
#ifdef _WIN32
    int errlen = (int)sizeof err;
#else
    socklen_t errlen = (socklen_t)sizeof err;
#endif
    if (s == SOCK_NONE)
        return fail(c, KVRPCCLI_E_CONNECT, sock_error());
#ifdef SO_NOSIGPIPE
    {
        int on = 1;
        setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, (const char *)&on, sizeof on);
    }
#endif
    if (set_nonblocking(s) != 0) {
        err = sock_error();
        sock_close(s);
        return fail(c, KVRPCCLI_E_CONNECT, err);
    }
#ifdef _WIN32
    rc = connect(s, ai->ai_addr, (int)ai->ai_addrlen);
#else
    rc = connect(s, ai->ai_addr, ai->ai_addrlen);
#endif
    if (rc != 0) {
        err = sock_error();
        if (!SOCK_IN_PROGRESS(err)) {
            sock_close(s);
            return fail(c, KVRPCCLI_E_CONNECT, err);
        }
        rc = wait_ready(c, s, 1, start);
        if (rc != KVRPCCLI_OK) {
            sock_close(s);
            return rc;
        }
        err = 0;
        if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&err, &errlen) != 0)
            err = sock_error();
        if (err != 0) {
            sock_close(s);
            return fail(c, KVRPCCLI_E_CONNECT, err);
        }
    }
    *out = s;
    return KVRPCCLI_OK;
}

/* connect_to resolves the host and connects to the first of its addresses
 * that answers. */
static int connect_to(kvrpccli *c, uint64_t start)
{
    struct addrinfo hints, *list = NULL, *ai;
    sock_t s = SOCK_NONE;
    int rc;

    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    rc = getaddrinfo(c->host, c->port, &hints, &list);
    if (rc != 0 || !list)
        return fail(c, KVRPCCLI_E_CONNECT, rc);

    rc = fail(c, KVRPCCLI_E_CONNECT, 0);
    for (ai = list; ai; ai = ai->ai_next) {
        rc = connect_one(c, ai, start, &s);
        if (rc == KVRPCCLI_OK || rc == KVRPCCLI_E_TIMEOUT)
            break;
    }
    freeaddrinfo(list);
    if (rc != KVRPCCLI_OK)
        return rc;
    c->sock = (size_t)s;
    c->connected = 1;
    return fail(c, KVRPCCLI_OK, 0);     /* not what an address that did not answer left */
}

static int send_all(kvrpccli *c, const uint8_t *p, size_t n, uint64_t start)
{
    sock_t s = (sock_t)c->sock;
    while (n > 0) {
        size_t ask = n > IO_CHUNK ? IO_CHUNK : n;
        long got = (long)send(s, (const char *)p, (io_len)ask, SEND_FLAGS);
        if (got > 0) {
            p += got;
            n -= (size_t)got;
            continue;
        }
        if (got < 0 && SOCK_AGAIN(sock_error())) {
            int rc = wait_ready(c, s, 1, start);
            if (rc != KVRPCCLI_OK)
                return rc;
            continue;
        }
        return fail(c, KVRPCCLI_E_IO, got < 0 ? sock_error() : 0);
    }
    return KVRPCCLI_OK;
}

/* recv_all reads exactly n bytes. The server closing the connection before
 * that is KVRPCCLI_E_IO. */
static int recv_all(kvrpccli *c, uint8_t *p, size_t n, uint64_t start)
{
    sock_t s = (sock_t)c->sock;
    while (n > 0) {
        size_t ask = n > IO_CHUNK ? IO_CHUNK : n;
        long got = (long)recv(s, (char *)p, (io_len)ask, 0);
        if (got > 0) {
            p += got;
            n -= (size_t)got;
            continue;
        }
        if (got < 0 && SOCK_AGAIN(sock_error())) {
            int rc = wait_ready(c, s, 0, start);
            if (rc != KVRPCCLI_OK)
                return rc;
            continue;
        }
        return fail(c, KVRPCCLI_E_IO, got < 0 ? sock_error() : 0);
    }
    return KVRPCCLI_OK;
}

/* exchange is the call itself, over a client already connected. */
static int exchange(kvrpccli *c, kvp_buffer *io, uint64_t start)
{
    kvp_message m;
    uint8_t *p;
    size_t max = c->max_size ? c->max_size : (size_t)KVRPCCLI_DEFAULT_MAX_SIZE;
    int rc;

    rc = send_all(c, io->data, io->size, start);
    if (rc != KVRPCCLI_OK)
        return rc;

    /* the request is gone: io is now the reply's */
    io->size = 0;
    p = kvp_buffer_lock_bytes(io, KVP_HEADER_SIZE);
    if (!p)
        return fail(c, KVRPCCLI_E_MEMORY, 0);
    rc = recv_all(c, p, KVP_HEADER_SIZE, start);
    if (rc != KVRPCCLI_OK)
        return rc;
    if (kvp_header(p, KVP_HEADER_SIZE, &m) != KVP_OK)
        return fail(c, KVRPCCLI_E_REPLY, 0);
    if (max < KVP_HEADER_SIZE || (size_t)m.size > max - KVP_HEADER_SIZE)
        return fail(c, KVRPCCLI_E_TOO_LARGE, 0);
    kvp_buffer_unlock_bytes(io, KVP_HEADER_SIZE);

    if (m.size > 0) {
        p = kvp_buffer_lock_bytes(io, m.size);
        if (!p)
            return fail(c, KVRPCCLI_E_MEMORY, 0);
        rc = recv_all(c, p, m.size, start);
        if (rc != KVRPCCLI_OK)
            return rc;
        kvp_buffer_unlock_bytes(io, m.size);
    }
    return KVRPCCLI_OK;
}

int kvrpccli_init(kvrpccli *c, const char *host, unsigned int port)
{
    size_t n;
    char digits[8] = { 0 };
    int i = 0, j = 0;

    if (!c)
        return KVRPCCLI_E_ARGUMENT;
    memset(c, 0, sizeof *c);
    if (!host || port == 0 || port > 65535)
        return fail(c, KVRPCCLI_E_ARGUMENT, 0);
    n = strlen(host);
    if (n == 0 || n >= sizeof c->host)
        return fail(c, KVRPCCLI_E_ARGUMENT, 0);
    memcpy(c->host, host, n + 1);
    while (port > 0) {
        digits[i++] = (char)('0' + port % 10);
        port /= 10;
    }
    while (i > 0)
        c->port[j++] = digits[--i];
    c->port[j] = '\0';
#ifdef _WIN32
    {
        WSADATA wsa;
        int rc = WSAStartup(MAKEWORD(2, 2), &wsa);
        if (rc != 0) {
            c->host[0] = '\0';          /* not started: nothing to close */
            return fail(c, KVRPCCLI_E_CONNECT, rc);
        }
    }
#endif
    return KVRPCCLI_OK;
}

int kvrpccli_call(void *transport, kvp_buffer *io)
{
    kvrpccli *c = (kvrpccli *)transport;
    uint64_t start;
    int rc;

    if (!c)
        return KVRPCCLI_E_ARGUMENT;
    if (!io || !io->data || io->size < KVP_HEADER_SIZE || c->host[0] == '\0')
        return fail(c, KVRPCCLI_E_ARGUMENT, 0);

    c->error = KVRPCCLI_OK;
    c->sys_error = 0;
    start = now_ms();
    if (!c->connected) {
        rc = connect_to(c, start);
        if (rc != KVRPCCLI_OK) {
            io->size = 0;
            return rc;
        }
    }
    rc = exchange(c, io, start);
    if (rc != KVRPCCLI_OK) {
        drop(c);            /* whatever is left in it belongs to this call */
        io->size = 0;
    }
    return rc;
}

void kvrpccli_close(kvrpccli *c)
{
    if (!c || c->host[0] == '\0')
        return;
    drop(c);
    c->host[0] = '\0';
#ifdef _WIN32
    WSACleanup();
#endif
}

const char *kvrpccli_error_text(int error)
{
    switch (error) {
    case KVRPCCLI_OK:          return "ok";
    case KVRPCCLI_E_ARGUMENT:  return "invalid argument";
    case KVRPCCLI_E_CONNECT:   return "cannot connect to the server";
    case KVRPCCLI_E_TIMEOUT:   return "timeout";
    case KVRPCCLI_E_IO:        return "the connection failed or was closed by the server";
    case KVRPCCLI_E_REPLY:     return "the reply is not a kvpack message";
    case KVRPCCLI_E_TOO_LARGE: return "the reply is too large";
    case KVRPCCLI_E_MEMORY:    return "no memory for the reply";
    }
    return "unknown error";
}
