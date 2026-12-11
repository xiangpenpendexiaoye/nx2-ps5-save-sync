/* PS5 discovery: threaded TCP scan of the local /24 on the Garlic port.
 *
 * Addresses are handed out from both ends of the range - one counter walking
 * up from xxx.1, one walking down from xxx.254 - so several worker threads
 * share the space and the first hosts appear almost immediately. Every host
 * that accepts the connection is then probed over HTTP, so the list only ever
 * contains real Garlic SaveMgr servers.
 *
 * The scan runs in worker threads; the UI keeps rendering and polls
 * discovery_poll() for progress.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "app.h"

#define DISCOVERY_THREADS 4

typedef struct {
    char ip[16];
    int port;
    int state; /* 0 = connecting, 1 = confirmed Garlic SaveMgr */
} DiscoveryHost;

typedef struct {
    int port;
    int total;
    int done;
    int found;
    bool running;
    bool finished;
    bool cancel;
    char local_ip[16];
    DiscoveryHost hosts[APP_MAX_SERVERS];
    void *internal;
} Discovery;

/* Starts the worker threads. net_init() must have succeeded already. */
bool discovery_start(Discovery *discovery, int port);

/* True while workers are still scanning. Safe to call every frame. */
bool discovery_poll(Discovery *discovery);

/* Requests cancellation and waits for the workers (bounded). */
void discovery_stop(Discovery *discovery);

/* Copies the confirmed servers into `out`; returns how many were written. */
int discovery_servers(Discovery *discovery, Ps5Server *out, int max);
