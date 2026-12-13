#include "ui.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <switch.h>

#include "discover.h"
#include "gfx.h"
#include "icons.h"
#include "msg.h"
#include "image.h"
#include "json.h"
#include "net.h"
#include "nxsave.h"
#include "pairs.h"
#include "profile.h"
#include "ps5.h"
#include "sync.h"
#include "util.h"

#define LOG_LINES 8
#define LOG_BYTES 200
#define MAX_GAMES 96
#define ROW_HEIGHT 78
#define VISIBLE_ROWS 6
#define ROW_ICON 52
#define TILE_W ICON_WIDTH
#define TILE_H ICON_HEIGHT
#define AVATAR_SIZE 64
/* App chooser: a grid of big tiles, like the console's own home screen. */
#define GRID_COLUMNS 4
#define GRID_ROWS 2
#define TILE_WIDTH 288
#define TILE_HEIGHT 206
#define TILE_GAP_X 12
#define GRID_TOP 178

typedef enum {
    ScreenSplash = 0,
    ScreenServers,
    ScreenNsAccount,
    ScreenPsAccount,
    ScreenPairs,
    ScreenActions,
    ScreenConfirm,
    ScreenRunning,
    ScreenResult,
    ScreenBackups,
} Screen;

enum { ActionPull = 0, ActionPush, ActionRestore, ActionToggleSettings, ActionBack, ActionCount };

typedef struct {
    char title_id[17];
    char name[128];
    char detail[56];
    int save_index;
    int save_count;
    bool icon_tried;
    GameIcon icon;
} Ps5Game;

typedef struct {
    Screen screen;
    int selected;
    int scroll_ps5;
    int scroll_ns2;
    int column;      /* 0 = PS5 list, 1 = Switch 2 list */
    int sel_ps5;     /* chosen PS5 row, -1 = none */
    int sel_ns2;     /* chosen Switch 2 row, -1 = none */

    char status[160];
    char log[LOG_LINES][LOG_BYTES];
    int log_count;

    int percent;
    char progress_label[128];
    char progress_hint[96];
    int spinner;

    char result_title[160];
    char result_text[420];
    bool result_ok;
    char backup_dir[192];

    Ps5SaveList saves;
    Ps5Game ps5[MAX_GAMES];
    int ps5_count;
    NxTitleList ns2;
    GameIcon ns2_icon[NX_MAX_TITLES];
    NxAccountList accounts;
    Ps5UserList users;
    PairList pairs;

    char server_label[96];

    char ps5_title[17];
    char ns2_title[17];
    const GameProfile *profile;
    AccountUid uid;

    char confirm_text[512];
    SyncDirection confirm_direction;
    bool confirm_restore;
    char restore_dir[128];
    int backup_count;
    char backup_labels[SYNC_MAX_BACKUPS][96];
    char backup_dirs[SYNC_MAX_BACKUPS][128];
    bool include_settings;
} Ui;

static Ui ui;
static AppState *state;
static bool chinese;
static FILE *log_file;
static PadState pad;
static Discovery discovery;
static u64 last_repeat;

/* ------------------------------------------------------------- language */

static bool is_chinese_language(SetLanguage language)
{
    return language == SetLanguage_ZHCN || language == SetLanguage_ZHTW ||
           language == SetLanguage_ZHHANS || language == SetLanguage_ZHHANT;
}

/* Chinese system language means Chinese UI, everything else English. The applet
 * API is tried first because it does not depend on the set:sys service. */
static void detect_language(void)
{
    chinese = false;
    u64 code = 0;
    SetLanguage language = SetLanguage_ENUS;

    /* appletGetDesiredLanguage returns the language code the system would use
     * for this app; set:sys is the fallback when the applet service is absent. */
    bool have_language = R_SUCCEEDED(appletGetDesiredLanguage(&code)) &&
                         R_SUCCEEDED(setMakeLanguage(code, &language));
    if (!have_language) {
        if (R_SUCCEEDED(setGetSystemLanguage(&code)))
            have_language = R_SUCCEEDED(setMakeLanguage(code, &language));
    }
    if (have_language)
        chinese = is_chinese_language(language);
    app_log("system language: code=0x%llx zh=%d", (unsigned long long)code,
            chinese ? 1 : 0);
}

bool app_is_chinese(void)
{
    const char *override = state ? state->settings.language : "auto";
    if (strcmp(override, "zh") == 0)
        return true;
    if (strcmp(override, "en") == 0)
        return false;
    return chinese;
}

const char *t(const char *english, const char *chinese_text)
{
    return app_is_chinese() && chinese_text ? chinese_text : english;
}

/* ------------------------------------------------------------- settings */

void settings_load(Settings *settings)
{
    memset(settings, 0, sizeof(*settings));
    snprintf(settings->language, sizeof(settings->language), "auto");
    settings->last_port = APP_DEFAULT_PORT;

    size_t size = 0;
    char *text = (char *)util_read_file(APP_SETTINGS_PATH, &size);
    if (!text || size == 0) {
        free(text);
        return;
    }
    const char *end = text + size;
    const char *root = json_document_object(text, size);
    if (root) {
        json_object_string(root, end, "language", settings->language, sizeof(settings->language));
        json_object_string(root, end, "last_ip", settings->last_ip, sizeof(settings->last_ip));
        json_object_string(root, end, "ns2_uid", settings->ns2_uid, sizeof(settings->ns2_uid));
        json_object_string(root, end, "ns2_name", settings->ns2_name, sizeof(settings->ns2_name));
        json_object_string(root, end, "ps5_uid", settings->ps5_uid, sizeof(settings->ps5_uid));
        json_object_string(root, end, "ps5_name", settings->ps5_name, sizeof(settings->ps5_name));
        long long port = APP_DEFAULT_PORT;
        if (json_object_int(root, end, "last_port", &port))
            settings->last_port = (int)port;
        json_object_bool(root, end, "include_settings", &settings->include_settings);

        char known[APP_MAX_SERVERS * 24] = {0};
        if (json_object_string(root, end, "known", known, sizeof(known))) {
            char *save = NULL;
            for (char *token = strtok_r(known, ",", &save);
                 token && settings->known_count < APP_MAX_SERVERS;
                 token = strtok_r(NULL, ",", &save)) {
                snprintf(settings->known[settings->known_count],
                         sizeof(settings->known[0]), "%s", token);
                ++settings->known_count;
            }
        }
    }
    free(text);
    if (settings->last_port <= 0 || settings->last_port > 65535)
        settings->last_port = APP_DEFAULT_PORT;

    /* An older settings file only has last_ip: keep it as a known console. */
    if (settings->known_count == 0 && settings->last_ip[0]) {
        snprintf(settings->known[0], sizeof(settings->known[0]), "%s:%d", settings->last_ip,
                 settings->last_port);
        settings->known_count = 1;
    }
}

void settings_save(const Settings *settings)
{
    char known[APP_MAX_SERVERS * 24] = {0};
    size_t used = 0;
    for (int i = 0; i < settings->known_count && i < APP_MAX_SERVERS; ++i) {
        int written = snprintf(known + used, sizeof(known) - used, "%s%s", i > 0 ? "," : "",
                               settings->known[i]);
        if (written <= 0 || (size_t)written >= sizeof(known) - used)
            break;
        used += (size_t)written;
    }

    char text[1024];
    snprintf(text, sizeof(text),
             "{\n  \"language\": \"%s\",\n  \"last_ip\": \"%s\",\n  \"last_port\": %d,\n"
             "  \"known\": \"%s\",\n"
             "  \"ns2_uid\": \"%s\",\n  \"ns2_name\": \"%s\",\n"
             "  \"ps5_uid\": \"%s\",\n  \"ps5_name\": \"%s\",\n"
             "  \"include_settings\": %s\n}\n",
             settings->language, settings->last_ip, settings->last_port, known,
             settings->ns2_uid, settings->ns2_name, settings->ps5_uid, settings->ps5_name,
             settings->include_settings ? "true" : "false");
    util_mkdir_p(APP_CONFIG_DIR);
    util_write_file(APP_SETTINGS_PATH, text, strlen(text));
}

/* ------------------------------------------------------ log / progress -- */

static void log_file_line(const char *line)
{
    if (!log_file)
        return;
    fputs(line, log_file);
    fputc('\n', log_file);
    fflush(log_file);
}

static void push_log_line(const char *line)
{
    if (ui.log_count == LOG_LINES) {
        memmove(ui.log[0], ui.log[1], sizeof(ui.log[0]) * (LOG_LINES - 1));
        --ui.log_count;
    }
    snprintf(ui.log[ui.log_count], LOG_BYTES, "%s", line);
    ++ui.log_count;
    log_file_line(line);
}

void app_log(const char *format, ...)
{
    char line[LOG_BYTES];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(line, sizeof(line), format, arguments);
    va_end(arguments);
    push_log_line(line);
}

/* ------------------------------------------------------------ drawing --- */

static void draw_header(const char *title, const char *subtitle)
{
    gfx_fill(0, 0, GFX_WIDTH, 4, COLOR_ACCENT);
    gfx_text(48, 28, 2, COLOR_TEXT, title);
    if (subtitle && subtitle[0])
        gfx_text(48, 76, 1, COLOR_MUTED, subtitle);
    if (ui.status[0])
        gfx_text_right(GFX_WIDTH - 48, 40, 1, COLOR_ACCENT, ui.status);
    gfx_fill(48, 106, GFX_WIDTH - 96, 1, COLOR_LINE);
}

static void draw_footer(const char *hints)
{
    gfx_fill(48, GFX_HEIGHT - 62, GFX_WIDTH - 96, 1, COLOR_LINE);
    gfx_text(48, GFX_HEIGHT - 46, 1, COLOR_MUTED, hints);
}

static void draw_log_tail(int x, int y, int width_cells, int lines)
{
    int start = ui.log_count > lines ? ui.log_count - lines : 0;
    for (int i = start; i < ui.log_count; ++i)
        gfx_text_tail(x, y + (i - start) * 26, 1, width_cells, COLOR_MUTED, ui.log[i]);
}

static void draw_row_background(int x, int y, int width, bool selected)
{
    gfx_round(x, y, width, ROW_HEIGHT - 8, 12, selected ? COLOR_ROW_ON : COLOR_ROW);
    if (selected)
        gfx_fill(x, y + 8, 4, ROW_HEIGHT - 24, COLOR_ACCENT);
}

static void render_splash(void)
{
    gfx_ps5_badge(GFX_WIDTH / 2 - 60, 140, 120);
    gfx_text_center(GFX_WIDTH / 2, 300, 2, COLOR_TEXT, APP_TITLE_TEXT);
    gfx_text_center(GFX_WIDTH / 2, 356, 1, COLOR_MUTED,
                    t("save sync between PS5 and Nintendo Switch 2",
                      "PS5 与 Switch 2 的存档同步"));
    if (ui.progress_label[0])
        gfx_text_center(GFX_WIDTH / 2, 448, 1, COLOR_TEXT, ui.progress_label);
    if (ui.percent >= 0)
        gfx_bar(340, 486, 600, 14, ui.percent);
    else
        gfx_spinner(GFX_WIDTH / 2, 492, 26, ui.spinner);
    gfx_text_center(GFX_WIDTH / 2, 600, 1, COLOR_MUTED, APP_VERSION);
}

static void render_servers(void)
{
    char subtitle[192];
    if (discovery.running) {
        snprintf(subtitle, sizeof(subtitle),
                 t("Scanning this network for port %d - %d/%d, %d console(s) found",
                   "正在扫描本网络 %d 端口 — %d/%d，已找到 %d 台"),
                 discovery.port, discovery.done, discovery.total, discovery.found);
    } else {
        snprintf(subtitle, sizeof(subtitle),
                 t("Garlic SaveMgr consoles on this network: %d",
                   "本网络上的 Garlic SaveMgr 主机：%d 台"), state->server_count);
    }
    draw_header(t("PS5 console", "PS5 主机"), subtitle);

    if (discovery.running) {
        gfx_bar(48, 126, GFX_WIDTH - 96, 8,
                discovery.total > 0 ? discovery.done * 100 / discovery.total : 0);
    }

    if (state->server_count == 0 && !discovery.running) {
        gfx_text(48, 186, 1, COLOR_WARN,
                 t("No PS5 answered. Start Garlic SaveMgr, then press Y.",
                   "没有 PS5 响应。请先在 PS5 上运行 Garlic SaveMgr，然后按 Y。"));
        char local[32];
        if (net_local_ip(local, sizeof(local))) {
            char line[128];
            snprintf(line, sizeof(line), t("This console: %s", "本机地址：%s"), local);
            gfx_text(48, 218, 1, COLOR_MUTED, line);
        }
    }

    int shown = 0;
    for (int i = ui.scroll_ps5; i < state->server_count && shown < VISIBLE_ROWS; ++i, ++shown) {
        int y = 160 + shown * ROW_HEIGHT;
        bool selected = i == ui.selected;
        draw_row_background(48, y, GFX_WIDTH - 96, selected);
        gfx_ps5_badge(60, y + 8, ROW_ICON);
        char right[24];
        snprintf(right, sizeof(right), ":%d", state->servers[i].port);
        gfx_text(60 + ROW_ICON + 18, y + 8, 2, COLOR_TEXT, state->servers[i].ip);
        gfx_text(60 + ROW_ICON + 18, y + 46, 1, COLOR_MUTED, state->servers[i].info);
        gfx_text_right(GFX_WIDTH - 100, y + 22, 1, COLOR_MUTED, right);
        gfx_arrow(GFX_WIDTH - 74, y + 20, 22, COLOR_ACCENT);
    }

    draw_footer(t("A connect   Y rescan   X type an IP   B exit",
                  "A 连接   Y 重新扫描   X 手动输入 IP   B 退出"));
}

static void render_accounts(bool ps5_side)
{
    if (ps5_side) {
        draw_header(t("PS5 account", "PS5 账户"),
                    t("Which account's saves should be used?",
                      "要使用 PS5 上哪个账户的存档？"));
        for (int i = 0; i < ui.users.count && i < VISIBLE_ROWS; ++i) {
            int y = 150 + i * ROW_HEIGHT;
            bool selected = i == ui.selected;
            draw_row_background(48, y, GFX_WIDTH - 96, selected);
            gfx_avatar(60, y + 6, AVATAR_SIZE, ui.users.items[i].name, i + 3);
            gfx_text_max(132, y + 12, 1, 40, COLOR_TEXT, ui.users.items[i].name);
            gfx_text(132, y + 42, 1, COLOR_MUTED, ui.users.items[i].id);
            if (selected)
                gfx_arrow(GFX_WIDTH - 74, y + 20, 22, COLOR_ACCENT);
        }
        if (ui.users.count == 0)
            gfx_text(48, 190, 1, COLOR_WARN, t("No account reported.", "没有读到账户。"));
        draw_footer(t("Up/Down choose   A confirm   B back", "上下选择   A 确认   B 返回"));
        return;
    }

    draw_header(t("Switch 2 account", "Switch 2 账户"),
                t("Which local account should the save be written to?",
                  "存档要写入本机哪个账户？"));
    for (int i = 0; i < ui.accounts.count && i < VISIBLE_ROWS; ++i) {
        int y = 150 + i * ROW_HEIGHT;
        bool selected = i == ui.selected;
        draw_row_background(48, y, GFX_WIDTH - 96, selected);
        gfx_avatar_image(60, y + 6, AVATAR_SIZE,
                         ui.accounts.items[i].has_avatar ? ui.accounts.items[i].avatar : NULL);
        gfx_text_max(132, y + 12, 1, 40, COLOR_TEXT, ui.accounts.items[i].nickname);
        char uid[40];
        nx_uid_text(ui.accounts.items[i].uid, uid, sizeof(uid));
        gfx_text_max(132, y + 42, 1, 32, COLOR_MUTED, uid);
        if (selected)
            gfx_arrow(GFX_WIDTH - 74, y + 20, 22, COLOR_ACCENT);
    }
    if (ui.accounts.count == 0)
        gfx_text(48, 190, 1, COLOR_WARN, t("No user account found.", "没有找到用户账户。"));
    draw_footer(t("Up/Down choose   A confirm   B back", "上下选择   A 确认   B 返回"));
}

static int ns2_index_of(const char *app_id_text)
{
    for (int i = 0; i < ui.ns2.count; ++i) {
        char text[17];
        snprintf(text, sizeof(text), "%016llX", (unsigned long long)ui.ns2.items[i].application_id);
        if (strcmp(text, app_id_text) == 0)
            return i;
    }
    return -1;
}

static void ns2_id_text(int index, char *out, size_t out_size)
{
    if (index < 0 || index >= ui.ns2.count) {
        out[0] = '\0';
        return;
    }
    snprintf(out, out_size, "%016llX", (unsigned long long)ui.ns2.items[index].application_id);
}

static const char *paired_ns2_for(const char *ps5_title)
{
    const GameProfile *profile = profiles_find_by_ps5(&state->profiles, ps5_title);
    if (profile)
        return profile->ns2_title;
    return pairs_ps5_to_ns2(&ui.pairs, ps5_title);
}

/* One app tile: big icon, name underneath, selection/paired marks. */
static void draw_tile(int x, int y, int width, const uint32_t *pixels, bool ps5_side,
                      const char *name, const char *sub, bool active, bool chosen)
{
    /* Cursor = teal frame, picked game = green frame. No extra text or tick:
     * the frame plus the header line already say which game is chosen. */
    gfx_round(x, y, width, TILE_HEIGHT, 14, (chosen || active) ? COLOR_ROW_ON : COLOR_ROW);
    if (chosen)
        gfx_border_round(x, y, width, TILE_HEIGHT, 14, 4, COLOR_OK);
    else if (active)
        gfx_border_round(x, y, width, TILE_HEIGHT, 14, 2, COLOR_ACCENT);

    int icon_x = x + (width - TILE_W) / 2;
    int icon_y = y + 12;
    if (pixels)
        gfx_blit_round(icon_x, icon_y, TILE_W, TILE_H, pixels, 10);
    else if (ps5_side)
        gfx_ps5_badge(icon_x + (TILE_W - TILE_H) / 2, icon_y, TILE_H);
    else
        gfx_ns2_badge(icon_x + (TILE_W - TILE_H) / 2, icon_y, TILE_H);

    /* Name: one centred line, cut to the tile width. */
    int cells = gfx_text_width(name) / 16;
    int max_cells = (width - 16) / 16;
    if (cells > max_cells)
        cells = max_cells;
    gfx_text_max(x + (width - cells * 16) / 2, icon_y + TILE_H + 10, 1, cells,
                 chosen ? COLOR_OK : (active ? COLOR_TEXT : COLOR_MUTED), name);

    if (sub && sub[0])
        gfx_text_center(x + width / 2, icon_y + TILE_H + 30, 1, COLOR_MUTED, sub);
}

static void render_pairs(void)
{
    char subtitle[200];
    snprintf(subtitle, sizeof(subtitle),
             t("%s   pick one game on each side, then press X to continue",
               "%s   左右各选一个游戏，然后按 X 进入下一步"), ui.server_label);
    draw_header(t("Choose the two games", "选择两个游戏"), subtitle);

    /* Which side is being browsed, and what is already chosen. */
    bool ps5_side = ui.column == 0;
    int count = ps5_side ? ui.ps5_count : ui.ns2.count;
    int scroll = ps5_side ? ui.scroll_ps5 : ui.scroll_ns2;

    gfx_round(48, 112, GFX_WIDTH - 96, 54, 12, COLOR_PANEL);
    gfx_ps5_badge(60, 119, 40);
    gfx_text(112, 120, 1, ps5_side ? COLOR_ACCENT : COLOR_MUTED, t("PS5 games", "PS5 游戏"));
    gfx_text(112, 142, 1, COLOR_MUTED,
             ui.sel_ps5 >= 0 && ui.sel_ps5 < ui.ps5_count ? ui.ps5[ui.sel_ps5].name
                                                          : t("nothing chosen", "未选择"));
    gfx_ns2_badge(GFX_WIDTH - 100, 119, 40);
    gfx_text_right(GFX_WIDTH - 120, 120, 1, ps5_side ? COLOR_MUTED : COLOR_ACCENT,
                   t("Switch 2 games", "Switch 2 游戏"));
    gfx_text_right(GFX_WIDTH - 120, 142, 1, COLOR_MUTED,
                   ui.sel_ns2 >= 0 && ui.sel_ns2 < ui.ns2.count ? ui.ns2.items[ui.sel_ns2].name
                                                                : t("nothing chosen", "未选择"));

    bool ready = ui.sel_ps5 >= 0 && ui.sel_ns2 >= 0;
    gfx_round(GFX_WIDTH / 2 - 130, 120, 260, 38, 10, ready ? COLOR_ROW_ON : COLOR_ROW);
    if (ready)
        gfx_border_round(GFX_WIDTH / 2 - 130, 120, 260, 38, 10, 2, COLOR_OK);
    gfx_text_center(GFX_WIDTH / 2, 131, 1, ready ? COLOR_TEXT : COLOR_MUTED,
                    ready ? t("Next  [X]", "下一步  [X]")
                          : t("pick both sides", "两侧各选一个"));

    /* The grid itself. */
    int total_width = GRID_COLUMNS * TILE_WIDTH + (GRID_COLUMNS - 1) * TILE_GAP_X;
    int left_x = (GFX_WIDTH - total_width) / 2;

    for (int row = 0; row < GRID_ROWS; ++row) {
        for (int column = 0; column < GRID_COLUMNS; ++column) {
            int index = scroll + row * GRID_COLUMNS + column;
            if (index >= count)
                break;
            int x = left_x + column * (TILE_WIDTH + TILE_GAP_X);
            int y = GRID_TOP + row * TILE_HEIGHT;
            bool active = index == ui.selected;

            if (ps5_side) {
                const Ps5Game *game = &ui.ps5[index];
                char sub[24];
                snprintf(sub, sizeof(sub), "%s", game->title_id);
                draw_tile(x, y, TILE_WIDTH, game->icon.pixels, true, game->name, sub,
                          active, index == ui.sel_ps5);
            } else {
                char id_text[17];
                ns2_id_text(index, id_text, sizeof(id_text));
                draw_tile(x, y, TILE_WIDTH,
                          ui.ns2_icon[index].pixels, false,
                          ui.ns2.items[index].name, id_text, active, index == ui.sel_ns2);
            }
        }
    }

    if (count == 0) {
        gfx_text_center(GFX_WIDTH / 2, GRID_TOP + 80, 1, COLOR_WARN,
                        ps5_side ? t("No usable save on this PS5.",
                                     "这台 PS5 上没有可用存档。")
                                 : t("No game save here yet - you can still continue.",
                                     "本机这个账户还没有存档——仍然可以继续。"));
    }

    draw_footer(t("L/R switch side   Up/Down row   Left/Right move   A choose   X next   Y reload   B back",
                  "L/R 切换左右   ↑↓ 换行   ←→ 移动   A 选择   X 下一步   Y 重读封面   B 返回"));
}
static void render_actions(void)
{
    char subtitle[192];
    snprintf(subtitle, sizeof(subtitle), "PS5 %s      Switch 2 %s", ui.ps5_title, ui.ns2_title);
    draw_header(ui.profile ? profile_name(ui.profile, app_is_chinese()) : t("Sync", "同步"),
                subtitle);

    /* Declared without a size and checked against ActionCount, so adding an
     * action without a label is a compile error instead of a NULL text pointer. */
    static const char *const labels[][2] = {
        {"Pull: PS5 -> Switch 2 (convert and write)", "拉取：PS5 到 Switch 2（转换并写入）"},
        {"Push: Switch 2 -> PS5 (convert and upload)", "推送：Switch 2 到 PS5（转换并上传）"},
        {"Restore the newest backup of the Switch 2 save", "用最新备份恢复 Switch 2 存档"},
        {"Also sync the options save", "同时同步设置存档"},
        {"Back", "返回"},
    };
    _Static_assert(sizeof(labels) / sizeof(labels[0]) == ActionCount,
                   "every action needs a label row");

    for (int i = 0; i < ActionCount; ++i) {
        int y = 150 + i * ROW_HEIGHT;
        bool selected = i == ui.selected;
        draw_row_background(48, y, GFX_WIDTH - 96, selected);
        if (i == ActionPull) {
            gfx_ps5_badge(60, y + 8, ROW_ICON);
        } else if (i == ActionPush) {
            gfx_ps5_badge(60, y + 8, ROW_ICON);
        } else if (i == ActionRestore) {
            gfx_ns2_badge(60, y + 8, ROW_ICON);
        } else {
            gfx_round(60, y + 12, ROW_ICON, ROW_ICON - 10, 10, COLOR_PANEL);
        }
        gfx_text_max(60 + ROW_ICON + 24, y + 22, 1, 46, COLOR_TEXT,
                     app_is_chinese() ? labels[i][1] : labels[i][0]);
        if (i == ActionToggleSettings)
            gfx_text_right(GFX_WIDTH - 96, y + 22, 1,
                           ui.include_settings ? COLOR_OK : COLOR_MUTED,
                           ui.include_settings ? t("ON", "开") : t("OFF", "关"));
    }

    gfx_text(48, 556, 1, COLOR_WARN,
             t("Close the game on both consoles. The Switch 2 save is backed up first.",
               "请在两台机器上都关闭游戏。同步前会自动备份 Switch 2 现有存档。"));

    draw_footer(t("Up/Down choose   A next   Y toggle options save   B back",
                  "上下选择   A 下一步   Y 切换设置存档   B 返回"));
}

static void render_backups(void)
{
    char uuid[40];
    nx_uid_text(ui.uid, uuid, sizeof(uuid));
    draw_header(t("Restore a backup", "从备份恢复"),
                t("Pick the backup to put back into the Switch 2 save",
                  "选择要恢复回 Switch 2 存档的备份"));

    if (ui.backup_count == 0) {
        gfx_text_center(GFX_WIDTH / 2, 300, 1, COLOR_WARN,
                        t("No backup of this save yet.", "这个存档还没有任何备份。"));
    }

    for (int i = 0; i < ui.backup_count && i < VISIBLE_ROWS; ++i) {
        int index = ui.scroll_ps5 + i;
        if (index >= ui.backup_count)
            break;
        int y = 150 + i * ROW_HEIGHT;
        bool selected = index == ui.selected;
        draw_row_background(48, y, GFX_WIDTH - 96, selected);
        gfx_round(60, y + 12, ROW_ICON, ROW_ICON - 10, 10, COLOR_PANEL);
        gfx_text_max(60 + ROW_ICON + 24, y + 22, 1, 60, COLOR_TEXT, ui.backup_labels[index]);
    }

    gfx_text(48, 556, 1, COLOR_WARN,
             t("The Save is replaced by the files of that backup. Nothing is sent to the PS5.",
               "会用该备份的文件覆盖当前存档，不会动 PS5。"));

    draw_footer(t("Up/Down choose   A restore   B back", "上下选择   A 恢复   B 返回"));
}

static void render_confirm(void)
{
    draw_header(t("Confirm", "确认"), t("The current Switch 2 save is backed up first",
                                        "会先备份 Switch 2 现有存档"));
    int lines = gfx_text_wrap(48, 140, 1, 72, 30, 10, COLOR_TEXT, ui.confirm_text);
    int y = 140 + lines * 30 + 24;

    gfx_round(48, y, 320, 64, 14, COLOR_ROW_ON);
    gfx_text_center(208, y + 24, 1, COLOR_TEXT, t("A  continue", "A  继续"));
    gfx_round(392, y, 320, 64, 14, COLOR_ROW);
    gfx_text_center(552, y + 24, 1, COLOR_TEXT, t("B  cancel", "B  取消"));

    draw_log_tail(48, y + 92, 72, 4);
    draw_footer(t("A continue   B cancel", "A 继续   B 取消"));
}

static void render_running(void)
{
    draw_header(t("Working", "正在同步"), ui.progress_label);
    gfx_bar(48, 156, GFX_WIDTH - 96, 20, ui.percent < 0 ? -1 : ui.percent);
    char percent_text[16];
    snprintf(percent_text, sizeof(percent_text), "%d%%", ui.percent < 0 ? 0 : ui.percent);
    gfx_text(48, 188, 1, COLOR_MUTED, ui.progress_hint);
    gfx_text_right(GFX_WIDTH - 48, 188, 1, COLOR_ACCENT, percent_text);
    draw_log_tail(48, 236, 72, LOG_LINES);
    draw_footer(t("Please wait, do not start the game.", "请稍候，不要启动游戏。"));
}

static void render_result(void)
{
    draw_header(t("Done", "结果"), ui.result_title);
    int lines = gfx_text_wrap(48, 136, 1, 72, 30, 6, ui.result_ok ? COLOR_OK : COLOR_ERR,
                              ui.result_text);
    int y = 136 + lines * 30 + 12;
    if (ui.backup_dir[0]) {
        gfx_text(48, y, 1, COLOR_MUTED, t("backup:", "备份："));
        gfx_text_tail(48, y + 26, 1, 72, COLOR_MUTED, ui.backup_dir);
        y += 58;
    }
    draw_log_tail(48, y + 8, 72, 5);
    draw_footer(t("B back to pairing   X back to consoles", "B 返回配对   X 返回主机"));
}

static void render(void)
{
    if (!gfx_begin())
        return;
    switch (ui.screen) {
    case ScreenSplash: render_splash(); break;
    case ScreenServers: render_servers(); break;
    case ScreenNsAccount: render_accounts(false); break;
    case ScreenPsAccount: render_accounts(true); break;
    case ScreenPairs: render_pairs(); break;
    case ScreenBackups: render_backups(); break;
    case ScreenActions: render_actions(); break;
    case ScreenConfirm: render_confirm(); break;
    case ScreenRunning: render_running(); break;
    case ScreenResult: render_result(); break;
    }
    gfx_end();
}

/* Live redraw hooks used by the network and sync layers. */
void app_status(const char *text)
{
    snprintf(ui.status, sizeof(ui.status), "%s", text ? text : "");
    if (ui.screen == ScreenRunning)
        render();
}

void app_progress(int percent, const char *label)
{
    if (percent >= 0) {
        ui.percent = percent > 100 ? 100 : percent;
        ui.screen = ScreenRunning;
    }
    if (label && label[0])
        snprintf(ui.progress_label, sizeof(ui.progress_label), "%s", label);
    render();
}

void app_progress_hint(const char *label, uint64_t bytes)
{
    char size_text[32];
    util_format_size(size_text, sizeof(size_text), bytes);
    if (label && label[0])
        snprintf(ui.progress_hint, sizeof(ui.progress_hint), "%s  %s", label, size_text);
    else
        snprintf(ui.progress_hint, sizeof(ui.progress_hint), "%s", size_text);
    render();
}

/* ------------------------------------------------------------- input ---- */

static void wait_release(void)
{
    for (;;) {
        if (!appletMainLoop())
            return;
        padUpdate(&pad);
        bool held = padGetButtons(&pad) != 0;
        HidAnalogStickState stick = padGetStickPos(&pad, 0);
        if (!held && stick.y < 12000 && stick.y > -12000)
            break;
        svcSleepThread(16000000ULL);
    }
}

/* D-pad, face buttons, or a stick flick (with a repeat delay). */
static u64 wait_button(void)
{
    for (;;) {
        if (!appletMainLoop())
            return 0;
        padUpdate(&pad);
        u64 down = padGetButtonsDown(&pad);
        u64 table[] = {HidNpadButton_Up, HidNpadButton_Down, HidNpadButton_Left,
                       HidNpadButton_Right, HidNpadButton_A, HidNpadButton_B,
                       HidNpadButton_X, HidNpadButton_Y, HidNpadButton_L, HidNpadButton_R,
                       HidNpadButton_Plus};
        for (int i = 0; i < (int)(sizeof(table) / sizeof(table[0])); ++i) {
            if (down & table[i]) {
                wait_release();
                return table[i];
            }
        }

        HidAnalogStickState stick = padGetStickPos(&pad, 0);
        u64 now = armGetSystemTick();
        if (now - last_repeat > armNsToTicks(220000000ULL)) {
            u64 synthetic = 0;
            if (stick.y > 14000)
                synthetic = HidNpadButton_Down;
            else if (stick.y < -14000)
                synthetic = HidNpadButton_Up;
            else if (stick.x < -14000)
                synthetic = HidNpadButton_Left;
            else if (stick.x > 14000)
                synthetic = HidNpadButton_Right;
            if (synthetic) {
                last_repeat = now;
                return synthetic;
            }
        }
        svcSleepThread(16000000ULL);
    }
}

static bool ask_for_ip(char *out, size_t out_size)
{
    SwkbdConfig config;
    if (R_FAILED(swkbdCreate(&config, 0)))
        return false;
    swkbdConfigMakePresetDefault(&config);
    swkbdConfigSetGuideText(&config, t("PS5 address, for example 192.168.1.50",
                                       "PS5 地址，例如 192.168.1.50"));
    swkbdConfigSetInitialText(&config, out);
    Result rc = swkbdShow(&config, out, out_size);
    swkbdClose(&config);
    return R_SUCCEEDED(rc) && out[0] != '\0';
}

static void clamp_list_n(int count, int *scroll, int rows)
{
    if (count <= 0) {
        ui.selected = 0;
        *scroll = 0;
        return;
    }
    if (ui.selected < 0)
        ui.selected = 0;
    if (ui.selected > count - 1)
        ui.selected = count - 1;
    if (ui.selected < *scroll)
        *scroll = ui.selected;
    if (ui.selected >= *scroll + rows)
        *scroll = ui.selected - rows + 1;
    if (*scroll < 0)
        *scroll = 0;
}

static void clamp_list(int count, int *scroll)
{
    clamp_list_n(count, scroll, VISIBLE_ROWS);
}

/* The app chooser scrolls a whole row at a time. */
static void clamp_grid(int count, int *scroll)
{
    if (count <= 0) {
        ui.selected = 0;
        *scroll = 0;
        return;
    }
    if (ui.selected < 0)
        ui.selected = 0;
    if (ui.selected > count - 1)
        ui.selected = count - 1;

    int row = ui.selected / GRID_COLUMNS;
    int first_row = *scroll / GRID_COLUMNS;
    if (row < first_row)
        first_row = row;
    if (row >= first_row + GRID_ROWS)
        first_row = row - GRID_ROWS + 1;
    if (first_row < 0)
        first_row = 0;
    *scroll = first_row * GRID_COLUMNS;
}

static void clamp_current(void)
{
    switch (ui.screen) {
    case ScreenServers: clamp_list(state->server_count, &ui.scroll_ps5); break;
    case ScreenNsAccount: clamp_list(ui.accounts.count, &ui.scroll_ps5); break;
    case ScreenPsAccount: clamp_list(ui.users.count, &ui.scroll_ps5); break;
    case ScreenPairs:
        if (ui.column == 0)
            clamp_grid(ui.ps5_count, &ui.scroll_ps5);
        else
            clamp_grid(ui.ns2.count, &ui.scroll_ns2);
        break;
    case ScreenActions: clamp_list(ActionCount, &ui.scroll_ps5); break;
    case ScreenBackups: clamp_list(ui.backup_count, &ui.scroll_ps5); break;
    default: break;
    }
}

/* Games that have artwork first, then the ones not checked yet, then the ones
 * known to have none. Keeps the grid looking tidy instead of mixing placeholders
 * in between real covers. */
static int ps5_cover_rank(int index)
{
    if (ui.ps5[index].icon.pixels)
        return 0;
    return 2 - icons_ps5_state(ui.ps5[index].title_id);
}

static void sort_ps5_games(void)
{
    for (int i = 1; i < ui.ps5_count; ++i) {
        Ps5Game key = ui.ps5[i];
        int key_rank = ps5_cover_rank(i);
        int j = i - 1;
        while (j >= 0) {
            int rank = ps5_cover_rank(j);
            if (rank < key_rank || (rank == key_rank && strcmp(ui.ps5[j].name, key.name) <= 0))
                break;
            ui.ps5[j + 1] = ui.ps5[j];
            --j;
        }
        ui.ps5[j + 1] = key;
    }
}

static void sort_ns2_titles(void)
{
    for (int i = 1; i < ui.ns2.count; ++i) {
        NxTitle key = ui.ns2.items[i];
        GameIcon key_icon = ui.ns2_icon[i];
        int key_rank = key_icon.pixels ? 0 : 2;
        int j = i - 1;
        while (j >= 0) {
            int rank = ui.ns2_icon[j].pixels ? 0 : 2;
            if (rank < key_rank || (rank == key_rank && strcmp(ui.ns2.items[j].name, key.name) <= 0))
                break;
            ui.ns2.items[j + 1] = ui.ns2.items[j];
            ui.ns2_icon[j + 1] = ui.ns2_icon[j];
            --j;
        }
        ui.ns2.items[j + 1] = key;
        ui.ns2_icon[j + 1] = key_icon;
    }
}

/* --------------------------------------------------------- discovery ---- */

static void remember_server(const char *ip, int port)
{
    char entry[24];
    snprintf(entry, sizeof(entry), "%s:%d", ip, port);

    for (int i = 0; i < state->settings.known_count; ++i) {
        if (strcmp(state->settings.known[i], entry) == 0)
            return;
    }
    if (state->settings.known_count < APP_MAX_SERVERS) {
        snprintf(state->settings.known[state->settings.known_count],
                 sizeof(state->settings.known[0]), "%s", entry);
        ++state->settings.known_count;
    } else {
        /* Keep the newest addresses. */
        memmove(state->settings.known[0], state->settings.known[1],
                sizeof(state->settings.known[0]) * (APP_MAX_SERVERS - 1));
        snprintf(state->settings.known[APP_MAX_SERVERS - 1],
                 sizeof(state->settings.known[0]), "%s", entry);
    }
}

static void add_server(const Ps5Server *server)
{
    for (int i = 0; i < state->server_count; ++i) {
        if (strcmp(state->servers[i].ip, server->ip) == 0 &&
            state->servers[i].port == server->port)
            return;
    }
    if (state->server_count >= APP_MAX_SERVERS)
        return;
    state->servers[state->server_count++] = *server;
    snprintf(state->settings.last_ip, sizeof(state->settings.last_ip), "%s", server->ip);
    state->settings.last_port = server->port;
    remember_server(server->ip, server->port);
    settings_save(&state->settings);
    app_log(t("found a PS5 at %s:%d", "发现 PS5：%s:%d"), server->ip, server->port);
}

static void scan_tick(void)
{
    if (!discovery.running)
        return;
    bool running = discovery_poll(&discovery);
    Ps5Server found[APP_MAX_SERVERS];
    int count = discovery_servers(&discovery, found, APP_MAX_SERVERS);
    for (int i = 0; i < count; ++i)
        add_server(&found[i]);
    if (!running) {
        discovery_stop(&discovery);
        if (state->server_count == 0)
            app_log(t("nothing answered on port %d", "端口 %d 上没有任何响应"), discovery.port);
        else
            app_log(t("%d console(s) ready", "%d 台主机可用"), state->server_count);
    }
}

static void start_scan(void)
{
    state->server_count = 0;
    ui.selected = 0;
    ui.scroll_ps5 = 0;
    int port = state->settings.last_port > 0 ? state->settings.last_port : APP_DEFAULT_PORT;
    if (!discovery_start(&discovery, port))
        app_log(t("cannot start the network scan (no IPv4 address?)",
                  "无法启动网络扫描（没有 IPv4 地址？）"));
}

/* Tries the consoles remembered from earlier runs, one short round trip each.
 * A normal start therefore does not touch the rest of the network at all. */
static bool connect_known_servers(void)
{
    for (int i = 0; i < state->settings.known_count && i < APP_MAX_SERVERS; ++i) {
        char ip[16] = {0};
        int port = APP_DEFAULT_PORT;
        const char *text = state->settings.known[i];
        const char *colon = strrchr(text, ':');
        if (colon) {
            size_t length = (size_t)(colon - text);
            if (length >= sizeof(ip))
                length = sizeof(ip) - 1;
            memcpy(ip, text, length);
            ip[length] = '\0';
            port = atoi(colon + 1);
        } else {
            snprintf(ip, sizeof(ip), "%s", text);
        }
        if (!ip[0] || port <= 0 || port > 65535)
            continue;

        Ps5Server server;
        char error[64] = {0};
        if (ps5_probe_timeout(ip, port, 900, &server, error, sizeof(error)) == 0) {
            add_server(&server);
            state->server_selected = state->server_count - 1;
            return true;
        }
    }
    return false;
}

/* ------------------------------------------------------------- loading -- */

static void load_ps5_games(void)
{
    for (int i = 0; i < ui.ps5_count; ++i)
        icons_free(&ui.ps5[i].icon);
    ui.ps5_count = 0;

    bool filter_uid = false;
    if (state->settings.ps5_uid[0]) {
        for (int i = 0; i < ui.saves.count; ++i) {
            if (strcmp(ui.saves.items[i].uid, state->settings.ps5_uid) == 0) {
                filter_uid = true;
                break;
            }
        }
    }

    for (int i = 0; i < ui.saves.count && ui.ps5_count < MAX_GAMES; ++i) {
        const Ps5Save *save = &ui.saves.items[i];
        if (save->backup || save->usb)
            continue;
        if (filter_uid && strcmp(save->uid, state->settings.ps5_uid) != 0)
            continue;

        int slot = -1;
        for (int g = 0; g < ui.ps5_count; ++g) {
            if (strcmp(ui.ps5[g].title_id, save->title_id) == 0) {
                slot = g;
                break;
            }
        }
        if (slot < 0) {
            slot = ui.ps5_count++;
            Ps5Game *game = &ui.ps5[slot];
            memset(game, 0, sizeof(*game));
            snprintf(game->title_id, sizeof(game->title_id), "%s", save->title_id);
            game->save_index = save->index;
            const GameProfile *profile = profiles_find_by_ps5(&state->profiles, save->title_id);
            if (profile)
                snprintf(game->name, sizeof(game->name), "%s",
                         profile_name(profile, app_is_chinese()));
            else if (save->title_name[0])
                snprintf(game->name, sizeof(game->name), "%s", save->title_name);
            else
                snprintf(game->name, sizeof(game->name), "%s", save->title_id);
        }
        ui.ps5[slot].save_count++;
    }

    for (int i = 0; i < ui.ps5_count; ++i)
        snprintf(ui.ps5[i].detail, sizeof(ui.ps5[i].detail), "%s  %d", ui.ps5[i].title_id,
                 ui.ps5[i].save_count);

    /* Covers are fetched lazily for the tiles that are actually on screen:
     * mounting 100+ saves up front took minutes. */
    icons_reset_stats();
    sort_ps5_games();
}

/* Loads the covers of the visible grid page. Each PS5 mount takes a moment, so
 * this runs once per new page instead of for the whole list. */
static void pairs_fetch_visible_icons(void)
{
    const Ps5Server *server = &state->servers[state->server_selected];
    bool fetched = false;

    for (int row = 0; row < GRID_ROWS; ++row) {
        for (int column = 0; column < GRID_COLUMNS; ++column) {
            int index = ui.scroll_ps5 + row * GRID_COLUMNS + column;
            if (index >= ui.ps5_count)
                break;
            if (ui.ps5[index].icon_tried)
                continue;
            ui.ps5[index].icon_tried = true;
            fetched = true;
            snprintf(ui.progress_label, sizeof(ui.progress_label),
                     t("Reading cover: %s", "正在读取封面：%s"), ui.ps5[index].name);
            ui.screen = ScreenRunning;
            render();
            icons_load_ps5(server, ui.ps5[index].title_id, ui.ps5[index].save_index,
                           &ui.ps5[index].icon);
            ui.screen = ScreenPairs;
        }
    }
    if (fetched)
        render();
}

static void load_ns2_titles(NxAccount *account)
{
    for (int i = 0; i < ui.ns2.count; ++i)
        icons_free(&ui.ns2_icon[i]);
    ui.ns2.count = 0;
    if (!account)
        return;

    char error[160] = {0};
    int count = nx_titles_load(&ui.ns2, account->uid, error, sizeof(error));
    if (count < 0)
        app_log("%s", error);
    else if (count == 0)
        app_log(t("this account has no game saves yet", "这个账户还没有游戏存档"));

    /* A game we ship a profile for belongs in the list even before it has a
     * save: pulling into it creates the container. */
    for (int i = 0; i < state->profiles.count && ui.ns2.count < NX_MAX_TITLES; ++i) {
        const GameProfile *profile = &state->profiles.games[i];
        bool id_ok = false;
        uint64_t app_id = util_parse_title_id(profile->ns2_title, &id_ok);
        if (!id_ok)
            continue;
        bool present = false;
        for (int j = 0; j < ui.ns2.count; ++j) {
            if (ui.ns2.items[j].application_id == app_id) {
                present = true;
                break;
            }
        }
        if (present || !nx_app_installed(app_id))
            continue;
        NxTitle *title = &ui.ns2.items[ui.ns2.count++];
        memset(title, 0, sizeof(*title));
        title->application_id = app_id;
        title->has_save = false;
        snprintf(title->name, sizeof(title->name), "%s", profile_name(profile, app_is_chinese()));
    }

    for (int i = 0; i < ui.ns2.count; ++i) {
        char label[128];
        snprintf(label, sizeof(label),
                 t("Reading console cover %d/%d", "正在读取本机封面 %d/%d"), i + 1, ui.ns2.count);
        ui.percent = 70 + i * 20 / (ui.ns2.count > 0 ? ui.ns2.count : 1);
        snprintf(ui.progress_label, sizeof(ui.progress_label), "%s", label);
        render();
        icons_load_ns2(ui.ns2.items[i].application_id, ui.ns2.items[i].name,
                       sizeof(ui.ns2.items[i].name), &ui.ns2_icon[i]);
        ui.ns2.items[i].name_loaded = true;
    }
    sort_ns2_titles();
}

static void auto_pair_known(void)
{
    ui.pairs.count = 0;
    for (int i = 0; i < ui.ps5_count; ++i) {
        const GameProfile *profile = profiles_find_by_ps5(&state->profiles, ui.ps5[i].title_id);
        if (profile && ns2_index_of(profile->ns2_title) >= 0)
            pairs_set(&ui.pairs, profile->ps5_title, profile->ns2_title);
    }
}

static void open_pairs(void)
{
    ui.screen = ScreenRunning;
    ui.percent = 20;
    snprintf(ui.progress_label, sizeof(ui.progress_label), "%s",
             t("Reading the PS5 save list", "正在读取 PS5 存档列表"));
    render();

    const Ps5Server *server = &state->servers[state->server_selected];
    snprintf(ui.server_label, sizeof(ui.server_label), "%s:%d", server->ip, server->port);

    char error[192] = {0};
    if (ps5_list_saves(server, &ui.saves, error, sizeof(error)) != 0)
        push_log_line(error);

    NxAccount *account = NULL;
    for (int i = 0; i < ui.accounts.count; ++i) {
        char text[40];
        nx_uid_text(ui.accounts.items[i].uid, text, sizeof(text));
        if (strcmp(text, state->settings.ns2_uid) == 0) {
            account = &ui.accounts.items[i];
            break;
        }
    }
    if (!account && ui.accounts.count > 0)
        account = &ui.accounts.items[0];
    ui.uid = account ? account->uid : (AccountUid){0};

    load_ps5_games();
    load_ns2_titles(account);
    auto_pair_known();

    ui.screen = ScreenPairs;
    ui.column = 0;
    ui.selected = 0;
    ui.scroll_ps5 = 0;
    ui.scroll_ns2 = 0;
    ui.sel_ps5 = -1;
    ui.sel_ns2 = -1;
    ui.status[0] = '\0';
    ui.percent = 100;

    /* Preselect the first game that already has a partner on the other side,
     * so a known game is two key presses away. */
    for (int i = 0; i < ui.ps5_count && ui.sel_ps5 < 0; ++i) {
        const char *partner = paired_ns2_for(ui.ps5[i].title_id);
        int index = partner ? ns2_index_of(partner) : -1;
        if (index >= 0) {
            ui.sel_ps5 = i;
            ui.sel_ns2 = index;
            ui.selected = i;
        }
    }

    int cached = 0, fetched = 0;
    icons_stats(&cached, &fetched);
    if (cached || fetched)
        app_log(t("covers: %d from cache, %d read now", "封面：缓存 %d 个，新读 %d 个"),
                cached, fetched);
}

/* ---------------------------------------------------------------- sync -- */

static void choose_pair(const char *ps5_title, const char *ns2_title)
{
    snprintf(ui.ps5_title, sizeof(ui.ps5_title), "%s", ps5_title);
    snprintf(ui.ns2_title, sizeof(ui.ns2_title), "%s", ns2_title);
    ui.profile = profiles_find_by_ps5(&state->profiles, ps5_title);
    ui.screen = ScreenActions;
    ui.selected = 0;
}

/* Builds the request that describes the current pair; a sync and a restore both
 * start from it. */
static void build_request(SyncRequest *request)
{
    memset(request, 0, sizeof(*request));
    request->server = &state->servers[state->server_selected];
    snprintf(request->target.ps5_title, sizeof(request->target.ps5_title), "%s", ui.ps5_title);
    snprintf(request->target.ns2_title, sizeof(request->target.ns2_title), "%s", ui.ns2_title);
    request->target.profile = ui.profile;
    request->target.uid = ui.uid;
    request->include_settings = ui.include_settings;
}

/* Fills the backup list for the current pair, newest first. */
static void open_backups(void)
{
    SyncRequest request;
    build_request(&request);
    request.direction = SyncPull;
    ui.backup_count = sync_backup_list(&request, ui.backup_labels, ui.backup_dirs,
                                       SYNC_MAX_BACKUPS);
    ui.selected = 0;
    ui.scroll_ps5 = 0;
    ui.screen = ScreenBackups;
}

/* Confirmation for one specific backup directory. */
static void begin_restore_at(const char *dir)
{
    SyncRequest request;
    build_request(&request);
    request.direction = SyncPull;
    char error[192] = {0};
    if (sync_preview_restore_at(&request, dir, ui.confirm_text, sizeof(ui.confirm_text), error,
                                sizeof(error)) != 0)
        snprintf(ui.confirm_text, sizeof(ui.confirm_text), "%s", tr_message(error));
    snprintf(ui.restore_dir, sizeof(ui.restore_dir), "%s", dir ? dir : "");
    ui.confirm_restore = true;
    ui.confirm_direction = SyncPull;
    ui.screen = ScreenConfirm;
}

static void begin_sync(SyncDirection direction)
{
    ui.confirm_direction = direction;

    SyncRequest request;
    memset(&request, 0, sizeof(request));
    request.server = &state->servers[state->server_selected];
    snprintf(request.target.ps5_title, sizeof(request.target.ps5_title), "%s", ui.ps5_title);
    snprintf(request.target.ns2_title, sizeof(request.target.ns2_title), "%s", ui.ns2_title);
    request.target.profile = ui.profile;
    request.target.uid = ui.uid;
    request.direction = direction;
    request.include_settings = ui.include_settings;

    char error[192] = {0};
    if (sync_preview(&request, ui.confirm_text, sizeof(ui.confirm_text), error,
                     sizeof(error)) != 0)
        snprintf(ui.confirm_text, sizeof(ui.confirm_text), "%s", tr_message(error));
    ui.confirm_restore = false;
    ui.restore_dir[0] = '\0';
    ui.screen = ScreenConfirm;
}

static void run_sync(void)
{
    ui.screen = ScreenRunning;
    ui.percent = 0;
    ui.progress_hint[0] = '\0';
    ui.backup_dir[0] = '\0';
    snprintf(ui.progress_label, sizeof(ui.progress_label), "%s",
             ui.confirm_direction == SyncPull ? t("PS5 to Switch 2", "PS5 到 Switch 2")
                                              : t("Switch 2 to PS5", "Switch 2 到 PS5"));
    render();

    SyncRequest request;
    memset(&request, 0, sizeof(request));
    request.server = &state->servers[state->server_selected];
    snprintf(request.target.ps5_title, sizeof(request.target.ps5_title), "%s", ui.ps5_title);
    snprintf(request.target.ns2_title, sizeof(request.target.ns2_title), "%s", ui.ns2_title);
    request.target.profile = ui.profile;
    request.target.uid = ui.uid;
    request.direction = ui.confirm_direction;
    request.include_settings = ui.include_settings;

    SyncResult result;
    char error[256] = {0};
    int status = ui.confirm_restore
                     ? sync_restore_backup_at(&request, ui.restore_dir, &result, error,
                                              sizeof(error))
                     : sync_run(&request, &result, error, sizeof(error));

    ui.result_ok = status == 0;
    snprintf(ui.result_title, sizeof(ui.result_title), "PS5 %s   Switch 2 %s", ui.ps5_title,
             ui.ns2_title);
    snprintf(ui.backup_dir, sizeof(ui.backup_dir), "%s", result.backup_dir);
    if (status == 0) {
        snprintf(ui.result_text, sizeof(ui.result_text), "%s%s", result.summary,
                 result.save_created ? t("\nA new Switch 2 save was created.",
                                         "\n已新建 Switch 2 存档。")
                                     : "");
    } else {
        snprintf(ui.result_text, sizeof(ui.result_text), "%s", tr_message(error));
    }
    ui.screen = ScreenResult;
}

/* -------------------------------------------------------------- setup -- */

static void enter_accounts(void)
{
    ui.screen = ScreenRunning;
    ui.percent = 10;
    snprintf(ui.progress_label, sizeof(ui.progress_label), "%s",
             t("Reading this console's accounts", "正在读取本机账户"));
    render();

    char error[160] = {0};
    if (nx_accounts_load(&ui.accounts, error, sizeof(error)) != 0)
        push_log_line(error);

    ui.selected = 0;
    for (int i = 0; i < ui.accounts.count; ++i) {
        char text[40];
        nx_uid_text(ui.accounts.items[i].uid, text, sizeof(text));
        if (strcmp(text, state->settings.ns2_uid) == 0) {
            ui.selected = i;
            break;
        }
    }
    ui.scroll_ps5 = 0;
    ui.screen = ScreenNsAccount;
}

static void enter_ps_users(void)
{
    ui.screen = ScreenRunning;
    ui.percent = 10;
    snprintf(ui.progress_label, sizeof(ui.progress_label), "%s",
             t("Reading the PS5 accounts", "正在读取 PS5 账户"));
    render();

    const Ps5Server *server = &state->servers[state->server_selected];
    char error[128] = {0};
    if (ps5_list_users(server, &ui.users, error, sizeof(error)) != 0) {
        ui.users.count = 1;
        snprintf(ui.users.items[0].id, sizeof(ui.users.items[0].id), "default");
        snprintf(ui.users.items[0].name, sizeof(ui.users.items[0].name), "%s",
                 t("Console user", "主机用户"));
    }

    ui.selected = 0;
    for (int i = 0; i < ui.users.count; ++i) {
        if (strcmp(ui.users.items[i].id, state->settings.ps5_uid) == 0) {
            ui.selected = i;
            break;
        }
    }
    ui.scroll_ps5 = 0;
    ui.screen = ScreenPsAccount;
}

void ui_prepare(AppState *app_state)
{
    state = app_state;
    detect_language();
    settings_load(&state->settings);

    util_mkdir_p(APP_CONFIG_DIR);
    util_mkdir_p(APP_ROOT_DIR);
    util_mkdir_p(APP_WORK_DIR);
    util_mkdir_p(APP_BACKUP_DIR);

    /* Keep the run before this one. When a sync fails on the console, its own
     * trace is the only evidence, and the user runs the app again to retry. */
    remove(APP_PREV_LOG_PATH);
    rename(APP_LOG_PATH, APP_PREV_LOG_PATH);
    log_file = fopen(APP_LOG_PATH, "wb");

    profiles_load(&state->profiles, APP_PROFILE_PATH);
    if (!state->profiles.from_file)
        profiles_write_default(APP_PROFILE_PATH);

    pairs_load(&ui.pairs);
    ui.include_settings = state->settings.include_settings;
    ui.sel_ps5 = -1;
    ui.sel_ns2 = -1;
    ui.percent = -1;
}

int ui_run(AppState *app_state)
{
    state = app_state;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);

    /* First frame right away: nothing slow happens before it. */
    ui.screen = ScreenSplash;
    ui.percent = -1;
    snprintf(ui.progress_label, sizeof(ui.progress_label), "%s",
             t("Connecting to the network", "正在连接网络"));
    render();

    char error[160] = {0};
    if (net_init(error, sizeof(error)) != 0) {
        push_log_line(error);
        snprintf(ui.status, sizeof(ui.status), "%s", tr_message(error));
    } else {
        char local[32];
        if (net_local_ip(local, sizeof(local))) {
            char line[96];
            snprintf(line, sizeof(line), t("this console is %s", "本机地址 %s"), local);
            push_log_line(line);
        }
    }

    snprintf(ui.progress_label, sizeof(ui.progress_label), "%s",
             t("Looking for the PS5", "正在寻找 PS5"));
    ui.percent = 5;
    render();
    /* Only scan the network when the consoles we already know do not answer:
     * the remembered addresses make a normal start cost one round trip. */
    if (!connect_known_servers()) {
        snprintf(ui.progress_label, sizeof(ui.progress_label), "%s",
                 t("Scanning the network", "正在扫描网络"));
        render();
        start_scan();
    } else {
        app_log(t("connected to the console from last time (Y rescans)",
                  "已连接上次的主机（按 Y 重新扫描）"));
    }

    ui.screen = ScreenServers;
    ui.percent = 100;

    for (;;) {
        scan_tick();
        clamp_current();

        /* Fetch the covers of the page that is about to be drawn. */
        if (ui.screen == ScreenPairs)
            pairs_fetch_visible_icons();

        ui.spinner = (ui.spinner + 1) % 8;
        render();

        if (discovery.running) {
            /* Keep the scan threads going but still respect an applet exit. */
            if (!appletMainLoop())
                break;
            svcSleepThread(80000000ULL);
            continue;
        }

        u64 button = wait_button();
        if (button == 0)
            break;

        switch (ui.screen) {
        case ScreenServers:
            if (button == HidNpadButton_B) {
                goto done;
            } else if (button == HidNpadButton_Up) {
                if (ui.selected > 0)
                    --ui.selected;
            } else if (button == HidNpadButton_Down) {
                if (ui.selected + 1 < state->server_count)
                    ++ui.selected;
            } else if (button == HidNpadButton_A && state->server_count > 0) {
                state->server_selected = ui.selected;
                enter_accounts();
            } else if (button == HidNpadButton_Y) {
                start_scan();
            } else if (button == HidNpadButton_X) {
                char address[64] = {0};
                if (state->settings.last_ip[0])
                    snprintf(address, sizeof(address), "%s", state->settings.last_ip);
                if (ask_for_ip(address, sizeof(address))) {
                    Ps5Server server;
                    char probe_error[96] = {0};
                    int port = state->settings.last_port > 0 ? state->settings.last_port
                                                             : APP_DEFAULT_PORT;
                    if (ps5_probe(address, port, &server, probe_error, sizeof(probe_error)) == 0)
                        add_server(&server);
                    else
                        app_log(t("%s is not Garlic SaveMgr: %s", "%s 不是 Garlic SaveMgr：%s"),
                                address, probe_error);
                }
            }
            break;

        case ScreenNsAccount:
            if (button == HidNpadButton_B) {
                ui.screen = ScreenServers;
                ui.selected = state->server_selected;
            } else if (button == HidNpadButton_Up) {
                if (ui.selected > 0)
                    --ui.selected;
            } else if (button == HidNpadButton_Down) {
                if (ui.selected + 1 < ui.accounts.count)
                    ++ui.selected;
            } else if (button == HidNpadButton_A && ui.accounts.count > 0) {
                NxAccount *account = &ui.accounts.items[ui.selected];
                nx_uid_text(account->uid, state->settings.ns2_uid,
                            sizeof(state->settings.ns2_uid));
                snprintf(state->settings.ns2_name, sizeof(state->settings.ns2_name), "%s",
                         account->nickname);
                settings_save(&state->settings);
                enter_ps_users();
            }
            break;

        case ScreenPsAccount:
            if (button == HidNpadButton_B) {
                ui.screen = ScreenNsAccount;
            } else if (button == HidNpadButton_Up) {
                if (ui.selected > 0)
                    --ui.selected;
            } else if (button == HidNpadButton_Down) {
                if (ui.selected + 1 < ui.users.count)
                    ++ui.selected;
            } else if (button == HidNpadButton_A && ui.users.count > 0) {
                Ps5User *user = &ui.users.items[ui.selected];
                snprintf(state->settings.ps5_uid, sizeof(state->settings.ps5_uid), "%s", user->id);
                snprintf(state->settings.ps5_name, sizeof(state->settings.ps5_name), "%s",
                         user->name);
                settings_save(&state->settings);
                open_pairs();
            }
            break;

        case ScreenPairs: {
            int count = ui.column == 0 ? ui.ps5_count : ui.ns2.count;
            if (button == HidNpadButton_B) {
                /* B clears the current side's choice first, then steps back. */
                if (ui.column == 0 && ui.sel_ps5 >= 0) {
                    ui.sel_ps5 = -1;
                } else if (ui.column == 1 && ui.sel_ns2 >= 0) {
                    ui.sel_ns2 = -1;
                } else if (ui.column == 1) {
                    ui.column = 0;
                    ui.selected = ui.sel_ps5 >= 0 ? ui.sel_ps5 : 0;
                } else {
                    ui.screen = ScreenPsAccount;
                }
            } else if (button == HidNpadButton_Up) {
                if (ui.selected - GRID_COLUMNS >= 0)
                    ui.selected -= GRID_COLUMNS;
            } else if (button == HidNpadButton_Down) {
                if (ui.selected + GRID_COLUMNS < count)
                    ui.selected += GRID_COLUMNS;
            } else if (button == HidNpadButton_Left) {
                if (ui.selected > 0)
                    --ui.selected;
            } else if (button == HidNpadButton_Right) {
                if (ui.selected + 1 < count)
                    ++ui.selected;
            } else if (button == HidNpadButton_L && ui.column == 1) {
                ui.column = 0;
                ui.selected = ui.sel_ps5 >= 0 ? ui.sel_ps5 : 0;
            } else if (button == HidNpadButton_R && ui.column == 0) {
                ui.column = 1;
                ui.selected = ui.sel_ns2 >= 0 ? ui.sel_ns2 : 0;
            } else if (button == HidNpadButton_Y) {
                /* Force a reload: forget "no icon" markers and the per-game
                 * attempt flags, then rebuild both lists. */
                icons_retry_missing();
                for (int i = 0; i < ui.ps5_count; ++i)
                    ui.ps5[i].icon_tried = false;
                open_pairs();
            } else if (button == HidNpadButton_A && count > 0) {
                if (ui.column == 0) {
                    ui.sel_ps5 = ui.selected;
                    /* A known partner is selected for you; the user can still
                     * pick any other game on the right afterwards. */
                    const char *partner = paired_ns2_for(ui.ps5[ui.selected].title_id);
                    int partner_index = partner ? ns2_index_of(partner) : -1;
                    if (partner_index >= 0)
                        ui.sel_ns2 = partner_index;
                } else {
                    ui.sel_ns2 = ui.selected;
                }
            } else if (button == HidNpadButton_X) {
                /* "Next": no pairing bookkeeping required, just the two picks. */
                if (ui.sel_ps5 < 0 || ui.sel_ns2 < 0) {
                    app_log(t("choose one game on each side first (A)",
                              "请先在左右两侧各选一个游戏（A）"));
                    if (ui.sel_ps5 < 0)
                        ui.column = 0;
                    else
                        ui.column = 1;
                } else {
                    char ps5_title[17];
                    char ns2_text[17];
                    snprintf(ps5_title, sizeof(ps5_title), "%s", ui.ps5[ui.sel_ps5].title_id);
                    ns2_id_text(ui.sel_ns2, ns2_text, sizeof(ns2_text));
                    /* Remember the choice so the next visit preselects it. */
                    if (pairs_set(&ui.pairs, ps5_title, ns2_text))
                        pairs_save(&ui.pairs);
                    choose_pair(ps5_title, ns2_text);
                }
            }
            break;
        }

        case ScreenBackups:
            if (button == HidNpadButton_B) {
                ui.screen = ScreenActions;
            } else if (button == HidNpadButton_Up) {
                if (ui.selected > 0)
                    --ui.selected;
            } else if (button == HidNpadButton_Down) {
                if (ui.selected + 1 < ui.backup_count)
                    ++ui.selected;
            } else if (button == HidNpadButton_A && ui.backup_count > 0) {
                begin_restore_at(ui.backup_dirs[ui.selected]);
            }
            break;

        case ScreenActions:
            if (button == HidNpadButton_B) {
                ui.screen = ScreenPairs;
            } else if (button == HidNpadButton_Up) {
                if (ui.selected > 0)
                    --ui.selected;
            } else if (button == HidNpadButton_Down) {
                if (ui.selected + 1 < ActionCount)
                    ++ui.selected;
            } else if (button == HidNpadButton_Y ||
                       (button == HidNpadButton_A && ui.selected == ActionToggleSettings)) {
                ui.include_settings = !ui.include_settings;
                state->settings.include_settings = ui.include_settings;
                settings_save(&state->settings);
            } else if (button == HidNpadButton_A) {
                if (ui.selected == ActionPull)
                    begin_sync(SyncPull);
                else if (ui.selected == ActionPush)
                    begin_sync(SyncPush);
                else if (ui.selected == ActionRestore)
                    open_backups();
                else if (ui.selected == ActionBack)
                    ui.screen = ScreenPairs;
            }
            break;

        case ScreenConfirm:
            if (button == HidNpadButton_B) {
                ui.screen = ScreenActions;
            } else if (button == HidNpadButton_A) {
                run_sync();
                render();
            }
            break;

        case ScreenResult:
            if (button == HidNpadButton_B) {
                ui.screen = ScreenPairs;
                ui.selected = 0;
                ui.log_count = 0;
                ui.status[0] = '\0';
            } else if (button == HidNpadButton_X) {
                ui.screen = ScreenServers;
                ui.selected = 0;
                ui.log_count = 0;
                ui.status[0] = '\0';
            }
            break;

        default:
            break;
        }
    }

done:
    discovery_stop(&discovery);
    if (log_file) {
        fclose(log_file);
        log_file = NULL;
    }
    return 0;
}
