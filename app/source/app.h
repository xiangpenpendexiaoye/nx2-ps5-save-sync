/* Shared configuration, paths and process-wide state. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "profile.h"

#define APP_TITLE_TEXT "PS5 SaveSync"
#define APP_ROOT_DIR   "sdmc:/ps5savesync"
#define APP_WORK_DIR   APP_ROOT_DIR "/work"
#define APP_BACKUP_DIR APP_ROOT_DIR "/backup"
#define APP_CONFIG_DIR "sdmc:/config/ps5savesync"
#define APP_PROFILE_PATH APP_CONFIG_DIR "/profiles.json"
#define APP_SETTINGS_PATH APP_CONFIG_DIR "/settings.json"
#define APP_PAIRS_PATH APP_CONFIG_DIR "/pairs.json"
#define APP_LOG_PATH APP_CONFIG_DIR "/ps5savesync.log"
/* The run before this one. A failure that happened on the console can only be
 * explained by the trace it left behind, so it survives the next launch. */
#define APP_PREV_LOG_PATH APP_CONFIG_DIR "/ps5savesync.prev.log"

#define APP_DEFAULT_PORT 8082

/* How many PS5 consoles the app remembers and shows. */
#define APP_MAX_SERVERS 8

typedef struct {
    char ip[16];
    int port;
    char info[96];      /* whatever /api/status reported, for the UI */
    bool reachable;
} Ps5Server;

typedef struct {
    char language[8];     /* "auto", "zh", "en" */
    char last_ip[16];
    int last_port;
    bool include_settings; /* also sync the optional options save */
    char ns2_uid[40];      /* account the user picked, as text */
    char ns2_name[64];
    char ps5_uid[32];      /* Garlic user id the user picked */
    char ps5_name[64];
    /* Consoles we already found, "ip:port". Tried before any network scan. */
    char known[APP_MAX_SERVERS][24];
    int known_count;
} Settings;

typedef enum { SyncPull = 0, SyncPush = 1 } SyncDirection;

typedef struct {
    ProfileSet profiles;
    Settings settings;
    Ps5Server servers[APP_MAX_SERVERS];
    int server_count;
    int server_selected;
} AppState;

/* ---- logging / progress, rendered by the UI ---------------------------- */
void app_log(const char *format, ...);
void app_progress(int percent, const char *label);
/* Keeps the current percentage, shows a byte counter instead (downloads). */
void app_progress_hint(const char *label, uint64_t bytes);
void app_status(const char *text);

/* ---- settings ---------------------------------------------------------- */
void settings_load(Settings *settings);
void settings_save(const Settings *settings);

/* ---- language ---------------------------------------------------------- */
/* Detects the console language once; returns true for Chinese. */
bool app_is_chinese(void);
/* t("English", "中文") - the pair is written next to each call site. */
const char *t(const char *english, const char *chinese);
