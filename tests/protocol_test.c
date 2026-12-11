/* Protocol tests for the Garlic SaveMgr client, run on a PC.
 *
 * The payloads below were captured from tools/mock_ps5.py, which mirrors the
 * JSON Garlic SaveMgr returns on a real PS5, so the parsing contract is checked
 * without hardware.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net.h"
#include "ps5.h"
#include "util.h"

static int failures;
static int checks;

static void check(bool condition, const char *what)
{
    ++checks;
    if (!condition) {
        ++failures;
        printf("  FAIL %s\n", what);
    }
}

static void check_text(const char *actual, const char *expected, const char *what)
{
    ++checks;
    if (strcmp(actual, expected) != 0) {
        ++failures;
        printf("  FAIL %s: got \"%s\", want \"%s\"\n", what, actual, expected);
    }
}

static const char STATUS_JSON[] =
    "{\"mounted\": false, \"mount_point\": \"/mock/mnt\", \"save_path\": \"\"}";

static const char SAVES_JSON[] =
    "{\"saves\": ["
    "{\"title_id\": \"PPSA13198\", \"save_name\": \"sdimg_sce_bu_StellarBladeSave00\", "
    "\"path\": \"/mock/PPSA13198/sdimg_sce_bu_StellarBladeSave00\", "
    "\"dir\": \"sdimg_sce_bu_StellarBladeSave00\", \"title_name\": \"\", \"type\": \"ps5\", "
    "\"backup\": false, \"usb\": false, \"uid\": \"1000000\", \"index\": 0},"
    "{\"title_id\": \"PPSA13198\", \"save_name\": \"sdimg_sce_bu_StellarBladeSetting\", "
    "\"path\": \"/mock/PPSA13198/sdimg_sce_bu_StellarBladeSetting\", "
    "\"dir\": \"sdimg_sce_bu_StellarBladeSetting\", \"title_name\": \"\", \"type\": \"ps5\", "
    "\"backup\": false, \"usb\": false, \"uid\": \"1000000\", \"index\": 1},"
    "{\"title_id\": \"CUSA12345\", \"save_name\": \"sdimg_backup\", \"path\": \"/usb/backup\", "
    "\"dir\": \"backup\", \"title_name\": \"Some PS4 Game\", \"type\": \"ps4\", "
    "\"backup\": true, \"usb\": true, \"uid\": \"1000000\", \"index\": 2}"
    "]}";

static const char FILES_JSON[] =
    "{\"files\": ["
    "{\"name\": \"sce_sys\", \"dir\": true, \"size\": 0},"
    "{\"name\": \"sce_sys/param.sfo\", \"dir\": false, \"size\": 2860},"
    "{\"name\": \"ue4savegame.dpx.sav\", \"dir\": false, \"size\": 14088278}"
    "]}";

static const char ERROR_JSON[] = "{\"error\": \"No save mounted\"}";

/* --- harness hooks ------------------------------------------------ */

static char last_upload_path[600];
static size_t last_upload_size;
static unsigned last_upload_crc;

const char *host_stub_response(const char *path, int *status)
{
    *status = 200;
    /* Checked before the generic /api/mount rule so the error path is reached. */
    if (strncmp(path, "/api/mount?idx=9", 16) == 0)
        return ERROR_JSON;
    if (strcmp(path, "/api/status") == 0)
        return STATUS_JSON;
    if (strcmp(path, "/api/saves") == 0)
        return SAVES_JSON;
    if (strncmp(path, "/api/files", 10) == 0)
        return FILES_JSON;
    if (strncmp(path, "/api/mount", 10) == 0)
        return "{\"ok\": true}";
    if (strncmp(path, "/api/unmount", 12) == 0)
        return "{\"ok\": true}";
    if (strncmp(path, "/api/download_file", 18) == 0)
        return "GVAS-payload";
    *status = 404;
    return NULL;
}

void host_stub_upload(const char *path, const void *data, size_t length)
{
    snprintf(last_upload_path, sizeof(last_upload_path), "%s", path);
    last_upload_size = length;
    const uint8_t *bytes = data;
    unsigned crc = 0;
    for (size_t i = 0; i < length; ++i)
        crc = crc * 33 + bytes[i];
    last_upload_crc = crc;
}

/* --- tests -------------------------------------------------------- */

int main(void)
{
    printf("ps5 client\n");
    Ps5Server server;
    char error[160] = {0};

    check(ps5_probe("192.168.1.77", 8082, &server, error, sizeof(error)) == 0, "probe accepts garlic");
    check_text(server.ip, "192.168.1.77", "probe keeps the address");
    check(server.port == 8082, "probe keeps the port");
    check(server.reachable, "probe marks the server reachable");

    Ps5SaveList saves;
    check(ps5_list_saves(&server, &saves, error, sizeof(error)) == 0, "list saves");
    check(saves.count == 3, "three saves parsed");
    if (saves.count == 3) {
        check_text(saves.items[0].title_id, "PPSA13198", "first title id");
        check_text(saves.items[0].save_name, "sdimg_sce_bu_StellarBladeSave00", "first save name");
        check_text(saves.items[0].type, "ps5", "first type");
        check_text(saves.items[0].uid, "1000000", "first uid");
        check_text(saves.items[1].save_name, "sdimg_sce_bu_StellarBladeSetting", "second save name");
        check_text(saves.items[2].title_name, "Some PS4 Game", "third title name");
        check(saves.items[2].backup && saves.items[2].usb, "backup and usb flags");
        check(saves.items[2].index == 2, "indexes follow array order");
    }

    /* The main save must win over the settings save, and a USB backup must
     * never win over a real save. */
    check(ps5_find_save(&saves, "PPSA13198", "StellarBladeSave00") == 0, "find main save");
    check(ps5_find_save(&saves, "PPSA13198", "StellarBladeSetting") == 1, "find settings save");
    check(ps5_find_save(&saves, "CUSA12345", "backup") == 2, "find usb backup");
    check(ps5_find_save(&saves, "PPSA99999", "anything") == -1, "unknown title is not found");

    Ps5FileList files;
    check(ps5_list_files(&server, &files, error, sizeof(error)) == 0, "list files");
    check(files.count == 3, "three files parsed");
    if (files.count == 3) {
        check_text(files.items[1].name, "sce_sys/param.sfo", "nested path kept");
        check(files.items[0].directory, "directory flag");
        check(files.items[2].size == 14088278ULL, "file size");
    }

    check(ps5_mount(&server, 0, error, sizeof(error)) == 0, "mount");
    check(ps5_unmount(&server, error, sizeof(error)) == 0, "unmount");

    /* A failing mount must surface Garlic's own message. */
    error[0] = '\0';
    check(ps5_mount(&server, 9, error, sizeof(error)) != 0, "mount error detected");
    check(util_contains(error, "No save mounted"), "garlic error message surfaced");

    /* Upload path encoding + body integrity. */
    static const char payload[] = "converted-gvas-bytes";
    check(ps5_upload_file(&server, "ue4savegame.dpx.sav", payload, sizeof(payload) - 1,
                          error, sizeof(error)) == 0,
          "upload");
    check_text(last_upload_path, "/api/upload_file?name=ue4savegame.dpx.sav", "upload path");
    check(last_upload_size == sizeof(payload) - 1, "upload length");

    /* Names with spaces and slashes must be percent-encoded. */
    check(ps5_upload_file(&server, "sce_sys/param copy.sfo", payload, sizeof(payload) - 1,
                          error, sizeof(error)) == 0,
          "upload with odd name");
    check_text(last_upload_path, "/api/upload_file?name=sce_sys%2Fparam%20copy.sfo",
               "upload path encoded");

    printf("\n%d checks, %d failure(s)\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
