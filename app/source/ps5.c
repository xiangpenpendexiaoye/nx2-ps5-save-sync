#include "ps5.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json.h"
#include "util.h"

#define PS5_JSON_TIMEOUT_MS 15000
#define PS5_TRANSFER_TIMEOUT_MS 30000

static void set_error(char *error, size_t error_size, const char *text)
{
    if (error && error_size)
        snprintf(error, error_size, "%s", text);
}

static bool body_error(const NetBuffer *body, char *error, size_t error_size)
{
    if (!body->data || body->length == 0)
        return false;
    const char *text = (const char *)body->data;
    const char *end = text + body->length;
    const char *root = json_document_object(text, body->length);
    if (!root)
        return false;
    char message[192];
    if (!json_object_string(root, end, "error", message, sizeof(message)))
        return false;
    set_error(error, error_size, message);
    return true;
}

static int request_json_timeout(const Ps5Server *server, const char *path, NetBuffer *body,
                                int timeout_ms, char *error, size_t error_size)
{
    net_buffer_init(body, 8u * 1024u * 1024u);
    int status = net_http_buffer(server->ip, server->port, path, body, timeout_ms,
                                 error, error_size);
    if (status < 0)
        return status;
    if (status != 200) {
        char text[96];
        const char *http_format = t("HTTP %d from %s", "服务器返回 HTTP %d（%s）");
        snprintf(text, sizeof(text), http_format, status, path);
        set_error(error, error_size, text);
        return -1;
    }
    if (body_error(body, error, error_size))
        return -1;
    return 0;
}

static int request_json(const Ps5Server *server, const char *path, NetBuffer *body,
                        char *error, size_t error_size)
{
    return request_json_timeout(server, path, body, PS5_JSON_TIMEOUT_MS, error, error_size);
}

int ps5_probe_timeout(const char *ip, int port, int timeout_ms, Ps5Server *server,
                      char *error, size_t error_size)
{
    NetBuffer body;
    Ps5Server candidate;
    memset(&candidate, 0, sizeof(candidate));
    snprintf(candidate.ip, sizeof(candidate.ip), "%s", ip);
    candidate.port = port;

    net_buffer_init(&body, 64 * 1024);
    int status = net_http_buffer(candidate.ip, port, "/api/status", &body, timeout_ms,
                                 error, error_size);
    bool is_garlic = status == 200 && body.data &&
                     util_contains((const char *)body.data, "mount_point");
    net_buffer_free(&body);

    if (!is_garlic) {
        if (error && error_size && error[0] == '\0')
            set_error(error, error_size, "not Garlic SaveMgr");
        return -1;
    }

    candidate.reachable = true;
    const char *info_format = t("Garlic SaveMgr :%d", "Garlic 存档服务 :%d");
    snprintf(candidate.info, sizeof(candidate.info), info_format, port);
    if (server)
        *server = candidate;
    return 0;
}

int ps5_probe(const char *ip, int port, Ps5Server *server, char *error, size_t error_size)
{
    return ps5_probe_timeout(ip, port, PS5_JSON_TIMEOUT_MS, server, error, error_size);
}

typedef struct {
    char ips[32][16];
    int count;
} ScanContext;

static void scan_found(void *context, const char *ip)
{
    ScanContext *scan = context;
    if (scan->count >= 32)
        return;
    snprintf(scan->ips[scan->count], 16, "%s", ip);
    ++scan->count;
}

int ps5_discover(Ps5Server *servers, int max_servers, int *found, int port,
                 void (*progress)(int done, int total), bool (*cancel)(void),
                 char *error, size_t error_size)
{
    *found = 0;
    ScanContext scan;
    memset(&scan, 0, sizeof(scan));

    int batch = 12;
    int listeners = net_scan_port(port, 350, &batch, scan_found, &scan,
                                  progress, cancel, error, error_size);
    if (listeners < 0)
        return listeners;

    for (int i = 0; i < scan.count && *found < max_servers; ++i) {
        Ps5Server server;
        char probe_error[96] = {0};
        if (ps5_probe(scan.ips[i], port, &server, probe_error, sizeof(probe_error)) == 0)
            servers[(*found)++] = server;
    }
    return 0;
}

int ps5_list_saves(const Ps5Server *server, Ps5SaveList *list, char *error, size_t error_size)
{
    list->count = 0;
    NetBuffer body;
    int result = request_json(server, "/api/saves", &body, error, error_size);
    if (result != 0) {
        net_buffer_free(&body);
        return result;
    }

    const char *text = (const char *)body.data;
    const char *end = text + body.length;
    const char *root = json_document_object(text, body.length);
    const char *saves = root ? json_object_array(root, end, "saves") : NULL;
    if (!saves) {
        set_error(error, error_size, "unexpected /api/saves response");
        net_buffer_free(&body);
        return -1;
    }

    const char *cursor = saves;
    const char *element_end = NULL;
    const char *element;
    while (list->count < PS5_MAX_SAVES &&
           (element = json_array_next(&cursor, end, &element_end)) != NULL) {
        if (*element != '{')
            continue;
        Ps5Save *save = &list->items[list->count];
        memset(save, 0, sizeof(*save));
        save->index = list->count;

        json_object_string(element, element_end, "title_id", save->title_id, sizeof(save->title_id));
        json_object_string(element, element_end, "save_name", save->save_name, sizeof(save->save_name));
        json_object_string(element, element_end, "title_name", save->title_name, sizeof(save->title_name));
        json_object_string(element, element_end, "type", save->type, sizeof(save->type));
        json_object_string(element, element_end, "uid", save->uid, sizeof(save->uid));
        json_object_bool(element, element_end, "backup", &save->backup);
        json_object_bool(element, element_end, "usb", &save->usb);
        if (!save->title_id[0]) {
            /* Keep the index honest even for entries we cannot use. */
            list->count++;
            continue;
        }
        ++list->count;
    }

    net_buffer_free(&body);
    return 0;
}

int ps5_mount(const Ps5Server *server, int index, char *error, size_t error_size)
{
    char path[64];
    snprintf(path, sizeof(path), "/api/mount?idx=%d", index);
    NetBuffer body;
    int result = request_json(server, path, &body, error, error_size);
    net_buffer_free(&body);
    return result;
}

int ps5_unmount(const Ps5Server *server, char *error, size_t error_size)
{
    NetBuffer body;
    int result = request_json(server, "/api/unmount", &body, error, error_size);
    net_buffer_free(&body);
    return result;
}

int ps5_list_files(const Ps5Server *server, Ps5FileList *list, char *error, size_t error_size)
{
    list->count = 0;
    NetBuffer body;
    int result = request_json(server, "/api/files", &body, error, error_size);
    if (result != 0) {
        net_buffer_free(&body);
        return result;
    }

    const char *text = (const char *)body.data;
    const char *end = text + body.length;
    const char *root = json_document_object(text, body.length);
    const char *files = root ? json_object_array(root, end, "files") : NULL;
    if (!files) {
        set_error(error, error_size, "unexpected /api/files response");
        net_buffer_free(&body);
        return -1;
    }

    const char *cursor = files;
    const char *element_end = NULL;
    const char *element;
    while (list->count < PS5_MAX_FILES &&
           (element = json_array_next(&cursor, end, &element_end)) != NULL) {
        if (*element != '{')
            continue;
        Ps5File *file = &list->items[list->count];
        memset(file, 0, sizeof(*file));
        if (!json_object_string(element, element_end, "name", file->name, sizeof(file->name)))
            continue;
        json_object_bool(element, element_end, "dir", &file->directory);
        long long size = 0;
        json_object_int(element, element_end, "size", &size);
        file->size = size > 0 ? (unsigned long long)size : 0;
        ++list->count;
    }

    net_buffer_free(&body);
    return 0;
}

int ps5_download_file(const Ps5Server *server, const char *name, NetSink sink, void *context,
                      size_t *received, char *error, size_t error_size)
{
    char encoded[512];
    util_url_encode(name, encoded, sizeof(encoded));
    char path[600];
    snprintf(path, sizeof(path), "/api/download_file?name=%s", encoded);

    int status = net_http(server->ip, server->port, "GET", path, NULL, 0, sink, context,
                          received, PS5_TRANSFER_TIMEOUT_MS, error, error_size);
    if (status != 200) {
        if (status > 0) {
            char text[96];
            const char *dl_format = t("HTTP %d while downloading %s",
                                      "下载时服务器返回 HTTP %d（%s）");
            snprintf(text, sizeof(text), dl_format, status, name);
            set_error(error, error_size, text);
        }
        return -1;
    }
    return 0;
}

int ps5_upload_file(const Ps5Server *server, const char *name, const void *data, size_t length,
                    char *error, size_t error_size)
{
    char encoded[512];
    util_url_encode(name, encoded, sizeof(encoded));
    char path[600];
    snprintf(path, sizeof(path), "/api/upload_file?name=%s", encoded);

    NetBuffer body;
    net_buffer_init(&body, 1024 * 1024);
    size_t received = 0;
    int status = net_http(server->ip, server->port, "POST", path, data, length,
                          net_buffer_sink, &body, &received,
                          PS5_TRANSFER_TIMEOUT_MS, error, error_size);
    int result = 0;
    if (status != 200) {
        if (status > 0) {
            char text[96];
            const char *ul_format = t("HTTP %d while uploading %s",
                                      "上传时服务器返回 HTTP %d（%s）");
            snprintf(text, sizeof(text), ul_format, status, name);
            set_error(error, error_size, text);
        }
        result = -1;
    } else if (body_error(&body, error, error_size)) {
        result = -1;
    }
    net_buffer_free(&body);
    return result;
}

int ps5_find_save(const Ps5SaveList *list, const char *title_id, const char *save_name_part)
{
    int fallback = -1;
    for (int i = 0; i < list->count; ++i) {
        const Ps5Save *save = &list->items[i];
        if (strcmp(save->title_id, title_id) != 0)
            continue;
        if (!util_contains(save->save_name, save_name_part))
            continue;
        if (save->backup || save->usb) {
            if (fallback < 0)
                fallback = save->index;
            continue;
        }
        return save->index;
    }
    return fallback;
}

int ps5_list_users(const Ps5Server *server, Ps5UserList *list, char *error, size_t error_size)
{
    list->count = 0;
    NetBuffer body;
    if (request_json(server, "/api/users", &body, error, error_size) != 0) {
        net_buffer_free(&body);
        return -1;
    }

    const char *text = (const char *)body.data;
    const char *end = text + body.length;
    const char *root = json_document_object(text, body.length);
    const char *users = root ? json_object_array(root, end, "users") : NULL;
    if (users) {
        const char *cursor = users;
        const char *element_end = NULL;
        const char *element;
        while (list->count < 8 && (element = json_array_next(&cursor, end, &element_end)) != NULL) {
            if (*element != '{')
                continue;
            Ps5User *user = &list->items[list->count];
            memset(user, 0, sizeof(*user));
            json_object_string(element, element_end, "id", user->id, sizeof(user->id));
            json_object_string(element, element_end, "name", user->name, sizeof(user->name));
            if (!user->id[0])
                continue;
            if (!user->name[0]) {
                char fallback[64];
                snprintf(fallback, sizeof(fallback), "User %s", user->id);
                snprintf(user->name, sizeof(user->name), "%s", fallback);
            }
            ++list->count;
        }
    }
    net_buffer_free(&body);
    return list->count > 0 ? 0 : -1;
}

int ps5_icon(const Ps5Server *server, uint8_t **data, size_t *size,
             char *error, size_t error_size)
{
    *data = NULL;
    *size = 0;

    NetBuffer body;
    net_buffer_init(&body, 4u * 1024u * 1024u);
    size_t received = 0;
    int status = net_http(server->ip, server->port, "GET", "/api/icon", NULL, 0,
                          net_buffer_sink, &body, &received, PS5_JSON_TIMEOUT_MS,
                          error, error_size);
    if (status == 404) {
        /* The payload answered properly: this save really has no icon. */
        net_buffer_free(&body);
        if (error && error_size)
            snprintf(error, error_size, "this save has no icon");
        return 1;
    }
    if (status != 200) {
        if (error && error_size && error[0] == '\0')
            snprintf(error, error_size, status > 0 ? "icon request failed (HTTP %d)"
                                                   : "icon request failed",
                     status);
        net_buffer_free(&body);
        return -1;
    }
    *data = body.data;
    *size = body.length;
    return 0;
}
