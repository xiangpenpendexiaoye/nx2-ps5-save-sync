/* Garlic SaveMgr client: discovery plus the HTTP API of the PS5 payload.
 *
 * The payload (github: garlic-savemgr) serves a web UI and a JSON API on port
 * 8082. The endpoints this app uses are the same ones the web UI uses:
 *
 *   GET  /api/status                      -> {"mounted":...}
 *   GET  /api/saves                       -> {"saves":[{title_id,save_name,...}]}
 *   GET  /api/mount?idx=N                 -> mount (decrypt) a save
 *   GET  /api/files                       -> {"files":[{name,dir,size}]} (recursive)
 *   GET  /api/download_file?name=<rel>    -> raw decrypted file bytes
 *   POST /api/upload_file?name=<rel>      -> write a file into the mounted save
 *   GET  /api/unmount                     -> persist and unmount
 *
 * A typical in-place replace is: mount -> upload_file -> unmount.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "app.h"
#include "net.h"

/* A busy console easily reports 250+ save entries (multiple slots and backups
 * per game), so the list has to be generous: truncating it made whole games
 * invisible and un-syncable. */
#define PS5_MAX_SAVES 512
#define PS5_MAX_FILES 128

typedef struct {
    int index;              /* index in /api/saves, used by /api/mount */
    char title_id[17];
    char save_name[96];
    char title_name[128];
    char type[8];           /* "ps5" or "ps4" */
    char uid[16];
    bool backup;
    bool usb;
} Ps5Save;

typedef struct {
    int count;
    Ps5Save items[PS5_MAX_SAVES];
} Ps5SaveList;

typedef struct {
    char name[256];         /* path relative to the mounted save root */
    bool directory;
    unsigned long long size;
} Ps5File;

typedef struct {
    int count;
    Ps5File items[PS5_MAX_FILES];
} Ps5FileList;

/* Confirms that a listening port is really Garlic SaveMgr. */
int ps5_probe(const char *ip, int port, Ps5Server *server, char *error, size_t error_size);

/* Same, with an explicit timeout: startup probing and the scanner must not wait
 * 15 seconds on a host that accepts the connection but never answers. */
int ps5_probe_timeout(const char *ip, int port, int timeout_ms, Ps5Server *server,
                      char *error, size_t error_size);

/* Scans the local /24 on `port` and probes every host that answers. */
int ps5_discover(Ps5Server *servers, int max_servers, int *found, int port,
                 void (*progress)(int done, int total), bool (*cancel)(void),
                 char *error, size_t error_size);

int ps5_list_saves(const Ps5Server *server, Ps5SaveList *list, char *error, size_t error_size);
int ps5_mount(const Ps5Server *server, int index, char *error, size_t error_size);
int ps5_unmount(const Ps5Server *server, char *error, size_t error_size);
int ps5_list_files(const Ps5Server *server, Ps5FileList *list, char *error, size_t error_size);
int ps5_download_file(const Ps5Server *server, const char *name, NetSink sink, void *context,
                      size_t *received, char *error, size_t error_size);
int ps5_upload_file(const Ps5Server *server, const char *name, const void *data, size_t length,
                    char *error, size_t error_size);

/* Index of the save of `title_id` whose folder name contains `save_name_part`. */
int ps5_find_save(const Ps5SaveList *list, const char *title_id, const char *save_name_part);

/* ---- accounts ---------------------------------------------------------- */

typedef struct {
    char id[32];   /* Garlic reports the home directory name, e.g. 1000000 */
    char name[64];
} Ps5User;

typedef struct {
    int count;
    Ps5User items[8];
} Ps5UserList;

/* GET /api/users */
int ps5_list_users(const Ps5Server *server, Ps5UserList *list, char *error, size_t error_size);

/* ---------------------------------------------------------------- icons */

/* GET /api/icon - the PNG icon of the save that is currently mounted.
 * Returns 0 on success, 1 when the payload says the save has no icon, and -1 on
 * a transport error (which must not be remembered as "no icon"). */
int ps5_icon(const Ps5Server *server, uint8_t **data, size_t *size,
             char *error, size_t error_size);
