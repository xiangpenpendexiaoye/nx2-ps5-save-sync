#include "discover.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net.h"
#include "ps5.h"

typedef struct {
    pthread_mutex_t lock;
    pthread_t threads[DISCOVERY_THREADS];
    int thread_count;
    int front;      /* next address from the start of the range */
    int back;       /* next address from the end of the range */
    uint32_t base;  /* first three octets of the local address, host order */
    int port;
    int timeout_ms;
    volatile bool cancel;
    volatile int done;
    volatile int found;
    DiscoveryHost hosts[APP_MAX_SERVERS];
    int host_count;
} Scan;

static void publish_host(Scan *scan, const char *ip, int state)
{
    pthread_mutex_lock(&scan->lock);
    if (scan->host_count < APP_MAX_SERVERS) {
        bool known = false;
        for (int i = 0; i < scan->host_count; ++i) {
            if (strcmp(scan->hosts[i].ip, ip) == 0) {
                if (state > scan->hosts[i].state) {
                    scan->hosts[i].state = state;
                    if (state == 1)
                        ++scan->found;
                }
                known = true;
                break;
            }
        }
        if (!known) {
            DiscoveryHost *host = &scan->hosts[scan->host_count++];
            snprintf(host->ip, sizeof(host->ip), "%s", ip);
            host->port = scan->port;
            host->state = state;
            if (state == 1)
                ++scan->found;
        }
    }
    pthread_mutex_unlock(&scan->lock);
}

static void format_ip(uint32_t address, char *out, size_t out_size)
{
    snprintf(out, out_size, "%u.%u.%u.%u", address >> 24, (address >> 16) & 0xFF,
             (address >> 8) & 0xFF, address & 0xFF);
}

/* Takes the next address to try: alternately one from the front and one from
 * the back, which is exactly the "one scan forwards, one backwards" behaviour
 * and still scales when more threads join. */
static bool next_address(Scan *scan, uint32_t *address)
{
    bool have = false;
    pthread_mutex_lock(&scan->lock);
    static bool take_front = true; /* only touched under the lock */
    for (int attempt = 0; attempt < 2 && !have; ++attempt) {
        if (take_front && scan->front <= scan->back) {
            *address = scan->base | (uint32_t)scan->front;
            ++scan->front;
            have = true;
        } else if (!take_front && scan->back >= scan->front) {
            *address = scan->base | (uint32_t)scan->back;
            --scan->back;
            have = true;
        }
        take_front = !take_front;
    }
    pthread_mutex_unlock(&scan->lock);
    return have;
}

static void *scan_worker(void *argument)
{
    Scan *scan = argument;
    for (;;) {
        if (scan->cancel)
            break;
        uint32_t address = 0;
        if (!next_address(scan, &address))
            break;

        char ip[16];
        format_ip(address, ip, sizeof(ip));

        ProbeResult result = net_probe_tcp(ip, scan->port, scan->timeout_ms);
        if (result == ProbeOpen) {
            publish_host(scan, ip, 0);
            /* Confirm it is Garlic SaveMgr before showing it as usable. */
            Ps5Server server;
            char error[64] = {0};
            if (ps5_probe_timeout(ip, scan->port, 2500, &server, error, sizeof(error)) == 0)
                publish_host(scan, ip, 1);
        }
        __atomic_add_fetch(&scan->done, 1, __ATOMIC_RELAXED);
    }
    return NULL;
}

bool discovery_start(Discovery *discovery, int port)
{
    memset(discovery, 0, sizeof(*discovery));
    discovery->port = port;
    discovery->total = 254;

    char local[32];
    if (!net_local_ip(local, sizeof(local)))
        return false;
    snprintf(discovery->local_ip, sizeof(discovery->local_ip), "%s", local);

    unsigned a = 0, b = 0, c = 0, d = 0;
    if (sscanf(local, "%u.%u.%u.%u", &a, &b, &c, &d) != 4)
        return false;

    Scan *scan = calloc(1, sizeof(Scan));
    if (!scan)
        return false;
    pthread_mutex_init(&scan->lock, NULL);
    scan->base = (a << 24) | (b << 16) | (c << 8);
    scan->front = 1;
    scan->back = 254;
    scan->port = port;
    scan->timeout_ms = 320;

    int created = 0;
    for (int i = 0; i < DISCOVERY_THREADS; ++i) {
        if (pthread_create(&scan->threads[i], NULL, scan_worker, scan) != 0)
            break;
        ++created;
    }
    scan->thread_count = created;
    discovery->internal = scan;
    if (created == 0) {
        pthread_mutex_destroy(&scan->lock);
        free(scan);
        discovery->internal = NULL;
        return false;
    }
    discovery->running = true;
    return true;
}

bool discovery_poll(Discovery *discovery)
{
    Scan *scan = discovery->internal;
    if (!scan)
        return false;

    discovery->done = __atomic_load_n(&scan->done, __ATOMIC_RELAXED);
    discovery->found = __atomic_load_n(&scan->found, __ATOMIC_RELAXED);
    pthread_mutex_lock(&scan->lock);
    for (int i = 0; i < scan->host_count; ++i)
        discovery->hosts[i] = scan->hosts[i];
    discovery->finished = scan->front > scan->back;
    pthread_mutex_unlock(&scan->lock);

    if (discovery->finished) {
        discovery->running = false;
        return false;
    }
    return true;
}

void discovery_stop(Discovery *discovery)
{
    Scan *scan = discovery->internal;
    if (!scan)
        return;
    scan->cancel = true;
    for (int i = 0; i < scan->thread_count; ++i)
        pthread_join(scan->threads[i], NULL);
    /* Drain whatever the workers found. */
    discovery->done = __atomic_load_n(&scan->done, __ATOMIC_RELAXED);
    discovery->found = __atomic_load_n(&scan->found, __ATOMIC_RELAXED);
    pthread_mutex_lock(&scan->lock);
    for (int i = 0; i < scan->host_count && i < APP_MAX_SERVERS; ++i)
        discovery->hosts[i] = scan->hosts[i];
    pthread_mutex_unlock(&scan->lock);

    pthread_mutex_destroy(&scan->lock);
    free(scan);
    discovery->internal = NULL;
    discovery->running = false;
    discovery->finished = true;
}

int discovery_servers(Discovery *discovery, Ps5Server *out, int max)
{
    int count = 0;
    for (int i = 0; i < APP_MAX_SERVERS && count < max; ++i) {
        if (discovery->hosts[i].state != 1)
            continue;
        Ps5Server *server = &out[count++];
        memset(server, 0, sizeof(*server));
        snprintf(server->ip, sizeof(server->ip), "%s", discovery->hosts[i].ip);
        server->port = discovery->hosts[i].port;
        server->reachable = true;
        snprintf(server->info, sizeof(server->info), "%s:%d",
             t("Garlic SaveMgr", "Garlic 存档服务"), server->port);
    }
    return count;
}
