#include "net.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>


#include <switch.h>

#define NET_USER_AGENT "ps5savesync/0.1"

/* Wide receive buffers so a 14 MiB save download is not limited by the socket
 * pool, but small enough that a 20-way port scan still fits. */
static const SocketInitConfig g_socket_config = {
    .tcp_tx_buf_size = 0x2000,
    .tcp_rx_buf_size = 0x4000,
    .tcp_tx_buf_max_size = 0x20000,
    .tcp_rx_buf_max_size = 0x40000,
    .udp_tx_buf_size = 0x2400,
    .udp_rx_buf_size = 0xA500,
    .sb_efficiency = 8,
    .num_bsd_sessions = 3,
    .bsd_service_type = BsdServiceType_User,
};

static bool g_socket_ready;
static bool g_nifm_ready;
static uint32_t g_local_ip; /* host byte order */

void net_buffer_init(NetBuffer *buffer, size_t limit)
{
    memset(buffer, 0, sizeof(*buffer));
    buffer->limit = limit;
}

void net_buffer_free(NetBuffer *buffer)
{
    free(buffer->data);
    memset(buffer, 0, sizeof(*buffer));
}

bool net_buffer_sink(void *context, const void *data, size_t length)
{
    NetBuffer *buffer = context;
    if (buffer->limit && buffer->length + length > buffer->limit)
        return false;

    if (buffer->length + length + 1 > buffer->capacity) {
        size_t capacity = buffer->capacity ? buffer->capacity : 4096;
        while (capacity < buffer->length + length + 1)
            capacity *= 2;
        uint8_t *grown = realloc(buffer->data, capacity);
        if (!grown)
            return false;
        buffer->data = grown;
        buffer->capacity = capacity;
    }
    memcpy(buffer->data + buffer->length, data, length);
    buffer->length += length;
    buffer->data[buffer->length] = 0; /* callers treat JSON as C text */
    return true;
}

const char *net_error_text(int code)
{
    switch (code) {
    case NetOk: return "ok";
    case NetErrResolve: return "could not resolve host";
    case NetErrConnect: return "connection failed";
    case NetErrSend: return "send failed";
    case NetErrReceive: return "receive failed";
    case NetErrMalformed: return "malformed response";
    case NetErrNoMemory: return "out of memory";
    case NetErrAborted: return "cancelled";
    default: return "http error";
    }
}

static void set_error(char *error, size_t error_size, const char *text)
{
    if (error && error_size)
        snprintf(error, error_size, "%s", text);
}

int net_init(char *error, size_t error_size)
{
    if (!g_socket_ready) {
        Result rc = socketInitialize(&g_socket_config);
        if (R_FAILED(rc)) {
            char buffer[96];
            snprintf(buffer, sizeof(buffer), "socketInitialize failed: 0x%08X", rc);
            set_error(error, error_size, buffer);
            return -1;
        }
        g_socket_ready = true;
    }

    if (!g_nifm_ready) {
        if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User)))
            g_nifm_ready = true;
    }

    g_local_ip = 0;
    if (g_nifm_ready) {
        /* The wireless link can take a moment after launch; keep the wait short
         * (six tries) and let the discovery scan report "no address" instead of
         * holding the splash screen hostage. */
        for (int attempt = 0; attempt < 6 && g_local_ip == 0; ++attempt) {
            u32 address = 0;
            if (R_SUCCEEDED(nifmGetCurrentIpAddress(&address)))
                g_local_ip = (uint32_t)ntohl(address);
            if (g_local_ip == 0)
                svcSleepThread(250000000ULL);
        }
    }

    if (g_local_ip == 0) {
        set_error(error, error_size, "no IPv4 address yet (connect Wi-Fi and retry)");
        return -1;
    }
    return 0;
}

void net_exit(void)
{
    if (g_nifm_ready) {
        nifmExit();
        g_nifm_ready = false;
    }
    if (g_socket_ready) {
        socketExit();
        g_socket_ready = false;
    }
}

bool net_local_ip(char *out, size_t out_size)
{
    if (g_local_ip == 0)
        return false;
    snprintf(out, out_size, "%u.%u.%u.%u", g_local_ip >> 24, (g_local_ip >> 16) & 0xFF,
             (g_local_ip >> 8) & 0xFF, g_local_ip & 0xFF);
    return true;
}

static bool make_address(const char *ip, int port, struct sockaddr_in *out)
{
    memset(out, 0, sizeof(*out));
    out->sin_family = AF_INET;
    out->sin_port = htons((uint16_t)port);

    unsigned parts[4];
    if (sscanf(ip, "%u.%u.%u.%u", &parts[0], &parts[1], &parts[2], &parts[3]) != 4)
        return false;
    for (int i = 0; i < 4; ++i) {
        if (parts[i] > 255)
            return false;
    }
    uint32_t address = (parts[0] << 24) | (parts[1] << 16) | (parts[2] << 8) | parts[3];
    out->sin_addr.s_addr = htonl(address);
    return true;
}

static int wait_socket(int fd, bool readable, int timeout_ms)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    struct timeval timeout;
    timeout.tv_sec = timeout_ms / 1000;
    timeout.tv_usec = (timeout_ms % 1000) * 1000;
    int result = select(fd + 1, readable ? &set : NULL, readable ? NULL : &set, NULL, &timeout);
    return result; /* >0 ready, 0 timeout, <0 error */
}

static int connect_with_timeout(const struct sockaddr_in *address, int timeout_ms)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;

    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);

    int result = connect(fd, (const struct sockaddr *)address, sizeof(*address));
    if (result != 0 && errno != EINPROGRESS && errno != EWOULDBLOCK) {
        close(fd);
        return -1;
    }
    if (result != 0) {
        result = wait_socket(fd, false, timeout_ms);
        if (result <= 0) {
            close(fd);
            return -1;
        }
        int socket_error = 0;
        socklen_t length = sizeof(socket_error);
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &socket_error, &length) != 0 ||
            socket_error != 0) {
            close(fd);
            return -1;
        }
    }

    fcntl(fd, F_SETFL, flags);
    return fd;
}

static bool send_all(int fd, const void *data, size_t length, int timeout_ms)
{
    const uint8_t *bytes = data;
    while (length > 0) {
        ssize_t written = send(fd, bytes, length, 0);
        if (written < 0) {
            if (errno == EINTR)
                continue;
            if ((errno == EAGAIN || errno == EWOULDBLOCK) && wait_socket(fd, false, timeout_ms) > 0)
                continue;
            return false;
        }
        bytes += written;
        length -= (size_t)written;
    }
    return true;
}

/* Blocking read with a select() based timeout, so a stalled console cannot
 * freeze the UI forever. */
static int recv_timeout(int fd, void *buffer, size_t length, int timeout_ms)
{
    for (;;) {
        int ready = wait_socket(fd, true, timeout_ms);
        if (ready == 0)
            return -2; /* timeout */
        if (ready < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        ssize_t got = recv(fd, buffer, length, 0);
        if (got < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            return -1;
        }
        return (int)got;
    }
}

/* Reads one CRLF-terminated line for the chunked decoder. */
static int read_line(int fd, char *out, size_t out_size, int timeout_ms)
{
    size_t used = 0;
    while (used + 1 < out_size) {
        char c;
        int got = recv_timeout(fd, &c, 1, timeout_ms);
        if (got <= 0)
            return -1;
        if (c == '\n') {
            if (used > 0 && out[used - 1] == '\r')
                --used;
            out[used] = '\0';
            return (int)used;
        }
        out[used++] = c;
    }
    out[out_size - 1] = '\0';
    return (int)(out_size - 1);
}

static bool consume_stream(int fd, size_t length, NetSink sink, void *context,
                           size_t *received, int timeout_ms, bool until_close)
{
    static uint8_t buffer[32768];
    while (until_close || length > 0) {
        size_t want = until_close ? sizeof(buffer) : (length < sizeof(buffer) ? length : sizeof(buffer));
        int got = recv_timeout(fd, buffer, want, timeout_ms);
        if (got == -2)
            return false; /* timeout */
        if (got <= 0)
            return until_close && got == 0;
        if (sink && !sink(context, buffer, (size_t)got))
            return false;
        if (received)
            *received += (size_t)got;
        if (!until_close)
            length -= (size_t)got;
    }
    return true;
}

static bool dechunk(int fd, NetSink sink, void *context, size_t *received, int timeout_ms)
{
    static uint8_t buffer[16384];
    for (;;) {
        char line[64];
        if (read_line(fd, line, sizeof(line), timeout_ms) < 0)
            return false;
        unsigned long size = strtoul(line, NULL, 16);
        if (size == 0) {
            /* Trailer until the empty line. */
            while (read_line(fd, line, sizeof(line), timeout_ms) > 0) { }
            return true;
        }
        while (size > 0) {
            size_t want = size < sizeof(buffer) ? (size_t)size : sizeof(buffer);
            int got = recv_timeout(fd, buffer, want, timeout_ms);
            if (got <= 0)
                return false;
            if (sink && !sink(context, buffer, (size_t)got))
                return false;
            if (received)
                *received += (size_t)got;
            size -= (size_t)got;
        }
        char crlf[4];
        if (read_line(fd, crlf, sizeof(crlf), timeout_ms) < 0)
            return false;
    }
}

int net_http(const char *ip, int port, const char *method, const char *path,
             const void *body, size_t body_length,
             NetSink sink, void *sink_context, size_t *received,
             int timeout_ms, char *error, size_t error_size)
{
    if (received)
        *received = 0;

    struct sockaddr_in address;
    if (!make_address(ip, port, &address)) {
        set_error(error, error_size, "bad address");
        return NetErrResolve;
    }

    int fd = connect_with_timeout(&address, timeout_ms);
    if (fd < 0) {
        set_error(error, error_size, "connect failed");
        return NetErrConnect;
    }

    char header[512];
    int header_length = snprintf(header, sizeof(header),
                                 "%s %s HTTP/1.1\r\n"
                                 "Host: %s:%d\r\n"
                                 "User-Agent: " NET_USER_AGENT "\r\n"
                                 "Accept: */*\r\n"
                                 "Connection: close\r\n"
                                 "Content-Length: %zu\r\n"
                                 "\r\n",
                                 method, path, ip, port, body_length);
    if (header_length <= 0 || (size_t)header_length >= sizeof(header)) {
        close(fd);
        set_error(error, error_size, "request too long");
        return NetErrMalformed;
    }

    bool sent = send_all(fd, header, (size_t)header_length, timeout_ms);
    if (sent && body_length > 0)
        sent = send_all(fd, body, body_length, timeout_ms);
    if (!sent) {
        close(fd);
        set_error(error, error_size, "send failed");
        return NetErrSend;
    }

    /* Response head. */
    char response[2048];
    size_t used = 0;
    size_t head_end = 0;
    while (used < sizeof(response) - 1) {
        int got = recv_timeout(fd, response + used, sizeof(response) - 1 - used, timeout_ms);
        if (got <= 0)
            break;
        used += (size_t)got;
        response[used] = '\0';
        char *marker = strstr(response, "\r\n\r\n");
        if (marker) {
            head_end = (size_t)(marker - response) + 4;
            break;
        }
    }
    if (head_end == 0) {
        close(fd);
        set_error(error, error_size, "no response head");
        return NetErrMalformed;
    }

    int status = 0;
    if (sscanf(response, "HTTP/%*d.%*d %d", &status) != 1) {
        close(fd);
        set_error(error, error_size, "bad status line");
        return NetErrMalformed;
    }

    long long content_length = -1;
    bool chunked = false;
    for (char *line = strtok(response, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        if (strncasecmp(line, "Content-Length:", 15) == 0)
            content_length = strtoll(line + 15, NULL, 10);
        else if (strncasecmp(line, "Transfer-Encoding:", 18) == 0 &&
                 strcasestr(line, "chunked"))
            chunked = true;
    }

    /* Bytes that arrived together with the head. */
    const uint8_t *extra = (const uint8_t *)response + head_end;
    size_t extra_length = used - head_end;
    if (sink && extra_length > 0) {
        size_t to_deliver = extra_length;
        if (!chunked && content_length >= 0 && (long long)to_deliver > content_length)
            to_deliver = (size_t)content_length;
        if (!sink(sink_context, extra, to_deliver)) {
            close(fd);
            return NetErrAborted;
        }
        if (received)
            *received += to_deliver;
        if (!chunked && content_length >= 0)
            content_length -= (long long)to_deliver;
    }

    int result = status;
    if (chunked) {
        if (!dechunk(fd, sink, sink_context, received, timeout_ms)) {
            set_error(error, error_size, "truncated chunked body");
            result = NetErrReceive;
        }
    } else if (content_length >= 0) {
        if (!consume_stream(fd, (size_t)content_length, sink, sink_context, received,
                            timeout_ms, false)) {
            set_error(error, error_size, "truncated body");
            result = NetErrReceive;
        }
    } else {
        consume_stream(fd, 0, sink, sink_context, received, timeout_ms, true);
    }

    close(fd);
    return result;
}

int net_http_buffer(const char *ip, int port, const char *path, NetBuffer *buffer,
                    int timeout_ms, char *error, size_t error_size)
{
    size_t received = 0;
    int status = net_http(ip, port, "GET", path, NULL, 0, net_buffer_sink, buffer,
                          &received, timeout_ms, error, error_size);
    return status;
}

ProbeResult net_probe_tcp(const char *ip, int port, int timeout_ms)
{
    struct sockaddr_in address;
    if (!make_address(ip, port, &address))
        return ProbeClosed;
    int fd = connect_with_timeout(&address, timeout_ms);
    if (fd < 0)
        return ProbeClosed;
    close(fd);
    return ProbeOpen;
}

int net_scan_port(int port, int timeout_ms, int *batch_size,
                  void (*found)(void *context, const char *ip), void *context,
                  void (*progress)(int done, int total),
                  bool (*cancel)(void), char *error, size_t error_size)
{
    if (g_local_ip == 0) {
        set_error(error, error_size, "no local IPv4 address");
        return NetErrResolve;
    }

    /* 12 concurrent probes stay inside the default BSD socket budget; the loop
     * halves it again if socket() starts failing. */
    int batch = batch_size && *batch_size > 0 ? *batch_size : 12;
    unsigned base = g_local_ip & 0xFFFFFF00u;
    int total = 254;
    int found_count = 0;

    int *sockets = malloc(sizeof(int) * (size_t)batch);
    char (*addresses)[16] = malloc(sizeof(char[16]) * (size_t)batch);
    if (!sockets || !addresses) {
        free(sockets);
        free(addresses);
        set_error(error, error_size, "out of memory");
        return NetErrNoMemory;
    }

    for (int start = 1; start <= total; start += batch) {
        if (cancel && cancel())
            break;

        int count = 0;
        for (int i = 0; i < batch && start + i <= total; ++i) {
            unsigned host = base | (unsigned)(start + i);
            char ip[16];
            snprintf(ip, sizeof(ip), "%u.%u.%u.%u", host >> 24, (host >> 16) & 0xFF,
                     (host >> 8) & 0xFF, host & 0xFF);

            struct sockaddr_in address;
            if (!make_address(ip, port, &address))
                continue;

            int fd = socket(AF_INET, SOCK_STREAM, 0);
            if (fd < 0) {
                /* Socket pool exhausted: shrink the batch and restart this one. */
                if (count == 0) {
                    if (batch > 4) {
                        batch /= 2;
                        if (batch_size)
                            *batch_size = batch;
                        start -= batch; /* retry the same range smaller */
                        break;
                    }
                }
                continue;
            }
            int flags = fcntl(fd, F_GETFL, 0);
            fcntl(fd, F_SETFL, flags | O_NONBLOCK);
            int result = connect(fd, (struct sockaddr *)&address, sizeof(address));
            if (result == 0 || errno == EINPROGRESS || errno == EWOULDBLOCK) {
                sockets[count] = fd;
                snprintf(addresses[count], 16, "%s", ip);
                ++count;
            } else {
                close(fd);
            }
        }

        if (count > 0) {
            fd_set writable;
            FD_ZERO(&writable);
            int highest = 0;
            for (int i = 0; i < count; ++i) {
                FD_SET(sockets[i], &writable);
                if (sockets[i] > highest)
                    highest = sockets[i];
            }
            struct timeval timeout;
            timeout.tv_sec = timeout_ms / 1000;
            timeout.tv_usec = (timeout_ms % 1000) * 1000;
            int ready = select(highest + 1, NULL, &writable, NULL, &timeout);
            if (ready > 0) {
                for (int i = 0; i < count; ++i) {
                    if (!FD_ISSET(sockets[i], &writable))
                        continue;
                    int socket_error = 0;
                    socklen_t length = sizeof(socket_error);
                    if (getsockopt(sockets[i], SOL_SOCKET, SO_ERROR, &socket_error, &length) == 0 &&
                        socket_error == 0) {
                        ++found_count;
                        if (found)
                            found(context, addresses[i]);
                    }
                }
            }
            for (int i = 0; i < count; ++i)
                close(sockets[i]);
        }

        if (progress) {
            int done = start + batch - 1;
            progress(done > total ? total : done, total);
        }
    }

    free(sockets);
    free(addresses);
    return found_count;
}
