/* Host stub for the socket layer, so the Garlic API client can be tested on a
 * PC. Every response comes from the test harness through these two hooks. */#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net.h"

/* Implemented by the test harness. */
const char *host_stub_response(const char *path, int *status);
void host_stub_upload(const char *path, const void *data, size_t length);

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
    buffer->data[buffer->length] = 0;
    return true;
}

const char *net_error_text(int code)
{
    switch (code) {
    case NetOk: return "ok";
    case NetErrResolve: return "resolve";
    case NetErrConnect: return "connect";
    case NetErrSend: return "send";
    case NetErrReceive: return "receive";
    case NetErrMalformed: return "malformed";
    case NetErrNoMemory: return "memory";
    case NetErrAborted: return "aborted";
    default: return "http";
    }
}

int net_http(const char *ip, int port, const char *method, const char *path,
             const void *body, size_t body_length,
             NetSink sink, void *sink_context, size_t *received,
             int timeout_ms, char *error, size_t error_size)
{
    (void)ip;
    (void)port;
    (void)timeout_ms;
    (void)body;
    (void)body_length;
    if (received)
        *received = 0;

    if (strcmp(method, "POST") == 0) {
        host_stub_upload(path, body, body_length);
        static const char reply[] = "{\"ok\":true}";
        if (sink)
            sink(sink_context, reply, sizeof(reply) - 1);
        if (received)
            *received = sizeof(reply) - 1;
        return 200;
    }

    int status = 500;
    const char *payload = host_stub_response(path, &status);
    if (!payload) {
        if (error && error_size)
            snprintf(error, error_size, "no stub for %s", path);
        return NetErrConnect;
    }
    if (sink && *payload)
        sink(sink_context, payload, strlen(payload));
    if (received)
        *received = strlen(payload);
    return status;
}

int net_http_buffer(const char *ip, int port, const char *path, NetBuffer *buffer,
                    int timeout_ms, char *error, size_t error_size)
{
    size_t received = 0;
    return net_http(ip, port, "GET", path, NULL, 0, net_buffer_sink, buffer, &received,
                    timeout_ms, error, error_size);
}

int net_scan_port(int port, int timeout_ms, int *batch_size,
                  void (*found)(void *context, const char *ip), void *context,
                  void (*progress)(int done, int total),
                  bool (*cancel)(void), char *error, size_t error_size)
{
    (void)port;
    (void)timeout_ms;
    (void)batch_size;
    (void)error;
    (void)error_size;
    if (cancel && cancel())
        return 0;
    if (found)
        found(context, "192.168.1.77");
    if (progress)
        progress(254, 254);
    return 1;
}

bool net_local_ip(char *out, size_t out_size)
{
    snprintf(out, out_size, "192.168.1.10");
    return true;
}

/* The app's language helper lives in the UI; the host tests only need the English
 * branch, so a minimal stub keeps ps5.c linkable here. */
const char *t(const char *english, const char *chinese)
{
    (void)chinese;
    return english;
}