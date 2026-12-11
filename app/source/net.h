/* Minimal HTTP/1.1 client over the console's BSD sockets.
 *
 * Garlic SaveMgr speaks plain HTTP on port 8082 and answers with
 * Content-Length bodies, so no TLS stack and no curl are needed: a socket, a
 * request writer and a status/header parser are enough.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    NetOk = 0,
    NetErrResolve = -1,
    NetErrConnect = -2,
    NetErrSend = -3,
    NetErrReceive = -4,
    NetErrMalformed = -5,
    NetErrNoMemory = -6,
    NetErrAborted = -7,
} NetError;

/* Receives streamed body bytes; return false to abort early. */
typedef bool (*NetSink)(void *context, const void *data, size_t length);

/* Growable in-memory body. `limit` caps the allocation (0 = no cap). */
typedef struct {
    uint8_t *data;
    size_t length;
    size_t capacity;
    size_t limit;
} NetBuffer;

void net_buffer_init(NetBuffer *buffer, size_t limit);
void net_buffer_free(NetBuffer *buffer);
bool net_buffer_sink(void *context, const void *data, size_t length);

/* Brings up the socket driver and remembers the local IPv4 address. */
int net_init(char *error, size_t error_size);
void net_exit(void);

/* Local IPv4 address as "192.168.1.20"; false when Wi-Fi is not connected. */
bool net_local_ip(char *out, size_t out_size);

/* One request/response exchange. Returns the HTTP status code (100..599) or a
 * negative NetError. `sink` may be NULL when the body is uninteresting. */
int net_http(const char *ip, int port, const char *method, const char *path,
             const void *body, size_t body_length,
             NetSink sink, void *sink_context, size_t *received,
             int timeout_ms, char *error, size_t error_size);

/* GET into a NetBuffer (JSON endpoints). */
int net_http_buffer(const char *ip, int port, const char *path, NetBuffer *buffer,
                    int timeout_ms, char *error, size_t error_size);

/* Scans the local /24 for TCP `port` listeners.
 * `found` is called for every host that accepted the connection.
 * Returns the number of hosts found, or a negative NetError. */
int net_scan_port(int port, int timeout_ms, int *batch_size,
                  void (*found)(void *context, const char *ip), void *context,
                  void (*progress)(int done, int total),
                  bool (*cancel)(void), char *error, size_t error_size);

/* Renders a NetError (or an http status) for the log. */
const char *net_error_text(int code);

/* Single TCP connect probe, used by the threaded discovery scanner. */
typedef enum { ProbeClosed = 0, ProbeOpen = 1 } ProbeResult;
ProbeResult net_probe_tcp(const char *ip, int port, int timeout_ms);
