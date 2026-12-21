# PS5 SaveSync

[简体中文](README.md) · **English**

A homebrew application (NRO) for the **Nintendo Switch 2 (NS2)**. It discovers a PS5 on
the local network and **syncs saves for the same cross-platform game in both directions** —
pull a PS5 save onto the Switch 2 to keep playing, or push Switch 2 progress back to the
PS5 — converting the save format along the way.

The tool only ever handles **plaintext game save files**: Garlic SaveMgr mounts and decrypts
the PS5 side and serves the files over HTTP, while the system `fs` service owns the save
container on the NS2 side. Conversion and transfer happen entirely inside this app.
The UI is bilingual (Chinese / English, following the system language) and includes a
cover grid, account avatars, a confirmation page, a progress bar, and a **full save backup
before every sync**.

```
┌────────────────────────────┐            ┌───────────────────────────────┐
│ PS5                        │            │ Nintendo Switch 2             │
│ Garlic SaveMgr (:8082)     │            │ ps5savesync.nro               │
│  · /api/saves /api/users   │  HTTP/1.1  │  · Multi-threaded 8082 scan    │
│  · /api/mount  (decrypt)    │◄──────────┼►│ · Account selection (avatars) │
│  · /api/files /api/icon    │ (plaintext)│  · Large cover grid            │
│  · /api/download_file      │            │  · GVAS header / JSON merge    │
│  · /api/upload_file        │            │  · Full backup + commit        │
│  · /api/unmount            │            │  · ZH/EN UI (16x16 bitmap font)│
└────────────────────────────┘            └───────────────────────────────┘
```

Current version **v0.10.2** ([download](https://github.com/xiangpenpendexiaoye/nx2-ps5-save-sync/releases/tag/v0.10.2)),
author **香喷喷的小野野**, licensed under [MIT](LICENSE).

## 1. Requirements (read before use)

| Item | Requirement | Notes |
| --- | --- | --- |
| **Garlic SaveMgr on the PS5** | **Required, version ≥ 2.0** | This is a **hard prerequisite**: the app talks to its `:8082` HTTP API (`/api/status`, `/api/saves`, `/api/users`, `/api/mount`, `/api/files`, `/api/download_file`, `/api/upload_file`, `/api/icon`, `/api/unmount`). Older versions lack parts of the API. Load `garlic-savemgr.elf` with elfldr; you are ready when `http://<ps5-ip>:8082` opens in a browser |
| **PS5 system / jailbreak firmware** | A firmware supported by Garlic SaveMgr 2.0 (e.g. 13.60) | Check the Garlic SaveMgr release notes; this app does not jailbreak anything |
| **kaiHEN on the NS2** | **kaiHEN required; 20261117b or newer recommended** (HEN protocol 7 / libounce) | The NRO relies on kaiHEN's loader-root handoff and the `libounce` runtime; older kaiHEN builds fail at startup. Built with `ounce-devkit 20261117` |
| **NS2 system version** | A system version supported by kaiHEN | kaiHEN notes that **21.0.0+** uses a compressed NACP name table, which this toolchain (`ounce-devkit 20261117`) handles; **check the kaiHEN release page** for the exact supported versions |
| **Network** | NS2 and PS5 on the **same LAN / subnet** | Scans the local `/24` on port 8082 by default. For other subnets use `X` to enter the PS5 address (it is remembered and probed first next time) |
| **Games on both consoles** | **Close the game on both** while syncing | `fsdevCommitDevice` fails if the NS2 save is in use |

> ⚠️ kaiHEN is an in-development homebrew environment with full system privileges.
> Read its own legal disclaimer and risk notes before use. This project ships no console
> keys, firmware, or jailbreak tools.

## 2. Real-hardware test results

Tested on a real NS2 + PS5 (Garlic SaveMgr):

| Game | Save type | Result |
| --- | --- | --- |
| **Stellar Blade** (PS5 `PPSA13198` ⇄ NS2 `0400341027e14000`) | UE4 / GVAS | ✅ **Both directions work**: PS5 → NS2 pull and NS2 → PS5 push succeed, and the game loads the other side's progress. This is the first verified built-in profile |
| **HITMAN World of Assassination** (PS5 `PPSA16388` ⇄ NS2 `04006CC0223D2000`) | Glacier (`index.save` header + zlib `data.save`), one folder per save | ✅ **Verified**: both sides use the same container, so a `raw` pair copy is enough; one placeholder rule covers 3 saves × 2 files (see [`docs/hitman-woa-save-check.md`](docs/hitman-woa-save-check.md)) |
| **The Adventures of Elliot: The Millennium Tales** (PS5 `PPSA32310` ⇄ NS2 `0400B6302227E000`) | the game's own `SaveDataVer` container (not GVAS), compressed payload | ✅ **Verified**: both sides share the same layout, so a `raw` pair copy works; the three PS5 saves are all called `ue4savegame.dpx.sav` while the NS2 names them `Game0`/`Game1`/`System`, and one placeholder rule `sdimg_{slot}` / `{slot}` covers them all (see [`docs/elliot-millennium-tales-check.md`](docs/elliot-millennium-tales-check.md)) |
| **PRAGMATA** (PS5 `PPSA01556` ⇄ NS2 `0400C76024710000`) | RE Engine / `DSSS` container | ❌ **Cannot be synced because the NS2 side is encrypted**: the NS2 save is an encrypted container (`DSSS` header `flags=0x10`, payload entropy 8.0) while the PS5 save is plaintext in the same container (`flags=0x0`, entropy ≈ 5). Without the game's key a PS5 file cannot be made readable by the NS2; overwriting blindly makes the game discard the file and reset its settings |

The full investigation of PRAGMATA (container structure, entropy, Blowfish clues, why the
key is not currently obtainable) is in
[`docs/pragmata-re-engine-saves.md`](docs/pragmata-re-engine-saves.md).
The app now detects such encrypted containers **before writing and refuses**, instead of
reporting a false success (see section 12).

Two non-GVAS games were also debugged on real hardware (the JSON save of *It Takes Two*
`PPSA02343` and a multi-slot game's mapping); the resulting principles are in 3.2 / 3.3.

## 3. How it works

### 3.1 UE4 / GVAS saves: swap the header

For the same UE4 game on PS5 and Switch 2, the save is **the same serialized UObject**
(e.g. `/Script/SB.SBSaveGame`): no encryption, no compression, no checksum. The only
difference is the GVAS **file header** (engine version + custom version list, with GUIDs
in a different order). Conversion is therefore one splice:

```
output = target-platform-header[0 .. marker) + source-save-data[marker .. end)
```

The marker is the save-class string (at `0x485` in Stellar Blade, but always **searched
dynamically**, never hardcoded). If the target has no save container yet, one is created;
when there is no local save to take a header from, a sibling GVAS file in the same save
supplies the platform header, and if even that is unavailable the file is written as-is
with a warning.

**No keys and no decryption logic are needed for these games**: Garlic SaveMgr decrypts the
PFS and serves plaintext files, and the NS2 `fs` service handles container encryption.

### 3.2 JSON saves: merge fields instead of replacing the file

Some games (such as *It Takes Two*) store the whole save as one JSON document, and the two
consoles write **different sets of fields** (one has only an account UID and subtitle
setting, the other carries chapter progress). Overwriting the file destroys data, so
`jsonsave.c` performs a **field-level merge** when both sides are JSON: source fields
override matching target fields, target-only fields are kept, and account-local fields
(`UID` and similar) always keep the target's own value.

### 3.3 Pairing and mapping

Pick **one game on each side and press "Next"**; saved pairings are a convenience, not a
requirement. Mapping is resolved in this order: built-in profile (`profiles.json`) →
automatic GVAS class-name detection → identical file names → a direct pairing when each
side has exactly one file. For multi-slot games **every slot is examined**, choosing a
file with the same name and size.

### 3.4 Safety

- **Switch 2 side**: before each sync the entire save is copied to
  `sdmc:/ps5savesync/backup/<NS2 title>/<account>/<timestamp>/`, keeping the save's own
  folder layout, with a `manifest.txt` (time, title, account, reason, every file and its
  size); the 10 most recent backups are kept per save.
- **PS5 side**: before uploading (NS2 → PS5) the bytes that are *about to be overwritten*
  are stored as `sdmc:/ps5savesync/backup/ps5/<PS5 title>/<timestamp>/<save>/`, 10 kept per
  game — Garlic replaces the file in place and the console has no undo.
- A **confirmation page** always comes before execution, showing direction, both saves,
  what will be overwritten, and the backup location.
- Any backup can be picked from a **backup list** and restored, nested folders included.
- Encrypted `DSSS` containers are detected and refused before writing (no false success).
- Every step (find/create container, mount, map, backup, per-file work) is logged, and the
  previous run's log survives as `ps5savesync.prev.log` instead of being truncated.

> The backup happens *after* the mapping exists. When even the mapping cannot be built
> (for example because the file names differ), the app stops before the backup — nothing
> has been written at that point either.

### 3.5 Host-side verification

```
== unit tests (util / json / gvas / pattern / profile) ==  114 checks, 0 failure(s)  (135 with real GVAS fixtures)
== protocol tests (Garlic SaveMgr client, stubs) ==        32 checks, 0 failure(s)
```

The GVAS tests use **real saves** for byte-for-byte verification (14,088,278-byte main
save + 76,818-byte options save): both directions match the samples under `memcmp`,
the 55 custom versions form the same set, the options save works with the
`SBGameOptionSaveData` marker, and a wrong marker is rejected.
Placeholder matching and profile `converter` parsing have their own unit tests
(including rollback on a failed match, shared same-name bindings, malformed patterns).
Glyph coverage and UI language have their own checks (`tools/check_font.py`,
`tools/check_ui_i18n.py`).

**Still inferred rather than verified per game on hardware**: `/24` scan timing on every
network, whether PS5 in-place replacement works for every game, and the correctness of
newly added UE4 profiles.

## 4. References

This repository **contains only this project's own code**, no third-party reference
sources. Upstream projects used as references, the toolchain, and the origin of the font
data are listed in [`CREDITS.md`](CREDITS.md):

| Reference | What it was used for |
| --- | --- |
| **Garlic SaveMgr** (PS5 payload) | The de-facto `/api/*` HTTP API; `app/source/ps5.c` is an independent client written from the observed protocol |
| **JKSV** | NS2 save I/O route (`fs` + `libounce`) and inspiration for the large cover grid |
| **Stellar Blade conversion skill** | Verified basis for the GVAS "platform header + payload" splice, rewritten in C here |
| **kaiHEN / OunceCake / ounce-devkit / libnx(libounce)** | Switch 2 homebrew toolchain and NACP handling |
| **devkitPro / zlib / libjpeg** | Toolchain and PNG/JPEG decoding libraries |

`app/source/font_cjk.c` is **third-party glyph data extracted from the 16×16 GB2312 bitmap
font bundled with kaiHEN**; see `CREDITS.md` for the licensing note.

## 5. Thanks

- **The developers and maintainers of kaiHEN / ouncebrew, libounce, ounce-devkit, and
  devkitPro / libnx** — without the Switch 2 homebrew environment and toolchain this
  project could not exist;
- **The author of Garlic SaveMgr** — for a complete, stable PS5 save HTTP API that makes
  cross-console syncing possible;
- **J-D-K (JK)** (original JKSV author) and **果冻扭扭** (maintainer of the JKSV-NS2 /
  Switch 2 · kaiHEN port, repository
  [Aster145/JKSV-NS2](https://github.com/Aster145/JKSV-NS2), Bilibili "果冻扭扭扭") —
  an important reference for save I/O, the large-icon UI, and SD-card FTP;
- **The author of the Stellar Blade save conversion skill** — for the verified GVAS
  splice principle;
- **Everyone who joined hardware testing and kept reporting UI and sync issues** — every
  improvement from the icons and layout to the Chinese UI and save safety came from
  hands-on feedback;
- And **everyone who tries it, opens issues, or contributes game profiles**.

---

## 6. Directory layout

```
app/                        Switch 2 NRO project (devkitA64 + libounce)
  Makefile
  icon.jpg
  source/
    main.c                  Service init, error fallback, enter UI
    ui.c / ui.h             Screens: consoles → accounts → pairing → sync → confirm → progress → result → backups
    gfx.c / gfx.h           1280x720 framebuffer + 16x16 bitmap font (ASCII from libnx)
    font_cjk.c / font_cjk.h GB2312 Chinese glyph table, 7461 glyphs
    net.c / net.h           BSD sockets, timed connect/send/receive, HTTP/1.1 client
    ps5.c / ps5.h           Garlic SaveMgr API client (saves / users / mount / download / upload / icon)
    discover.c / discover.h Multi-threaded /24 scan: bidirectional cursors, HTTP fingerprint, cancellable
    nxsave.c / nxsave.h     Accounts & avatars, save enumeration, container creation, mount, commit
    sync.c / sync.h         Sync orchestration: mapping (profile or auto), full backup, writes, restore
    icons.c / icons.h       Cover cache (PS5 icon0.png / NS2 NACP JPEG → 256x144, with "no icon" negative cache)
    image.c / image.h       JPEG(libjpeg) + PNG(zlib) decode, proportional scaling
    jsonsave.c / jsonsave.h Field-level merge for JSON saves
    assets.c / assets.h     Embedded PS5 / Switch 2 badges (decoded once at startup)
    assets_data.c           Image byte arrays generated by tools/make_assets.ps1
    pairs.c / pairs.h       Manual pairings (pairs.json)
    profile.c / profile.h   Game profiles (PS5 title id ⇄ NS2 title id ⇄ file rules ⇄ converter)
    pattern.c / pattern.h   Named placeholders (`{slot}`) in profile file names
    gvas.c / gvas.h         GVAS header splice, class-name detection, custom version set check
    json.c / json.h         Minimal JSON scanner (slice-based, no DOM)
    msg.c / msg.h           Chinese text for UI error messages (generated by make_messages.py)
    util.c / util.h         Files, paths, URL encoding, size formatting
    app.h                   Path constants, process state, log/progress hooks
tools/
  build.sh                  Build inside WSL (finds devkitpro automatically)
  mock_ps5.py               Fake Garlic on a PC (port 8082), for testing without a PS5
  make_assets.ps1           Generates the NRO icon + embedded PS5/NS2 badges
  make_messages.py          Extracts error strings from the sources, generates msg.c
  check_font.py / check_ui_i18n.py   Glyph coverage / UI language self-checks
tests/
  run.sh / host_test.c / protocol_test.c / host_net_stub.c   Host tests
  jsonsave.sh / jsonsave_test.c / fixtures/                   JSON merge test + anonymised samples
  image.sh / assets_test.c / image_test.c                     Decoder tests
docs/                       Save-format investigation notes
```

## 7. Building

Requires the **Switch 2 toolchain**: `ounce-devkit 20261117` (the libounce branch of
`libnx` plus `switch2_rules`).

```bash
bash tools/build.sh          # or: wsl -d devkit -- bash tools/build.sh
# manually:
export DEVKITPRO=/opt/devkitpro
cd app && make -j8
```

Output: `app/ps5savesync.nro` (~1.1 MB, put it in `sdmc:/switch/` and launch with kaiHEN /
a homebrew menu), `app/ps5savesync.nacp`, `app/ps5savesync.elf`.

## 8. Install and usage

SD card layout (config directories are created on first launch):

```
sdmc:/switch/ps5savesync.nro
sdmc:/config/ps5savesync/profiles.json     Game profiles (you can add your own)
sdmc:/config/ps5savesync/pairs.json        Manual pairings
sdmc:/config/ps5savesync/settings.json     Last console / accounts / language / options
sdmc:/config/ps5savesync/ps5savesync.log   Run log
sdmc:/ps5savesync/cache/icons/             Cover cache
sdmc:/ps5savesync/work/                    Files downloaded from the PS5
sdmc:/ps5savesync/backup/<NS2title>/<account>/<time>/   Full NS2 backup + manifest.txt before each sync
sdmc:/ps5savesync/backup/ps5/<PS5title>/<time>/<save>/  Copy of the PS5 file before it is overwritten
```

Flow:

1. **Startup**: splash + progress bar first, then networking; by default only the last
   known console is probed briefly — no network scan if it answers.
2. **PS5 consoles**: multi-threaded scan of the local 8082 (bidirectional cursors, 4
   threads), showing confirmed Garlic SaveMgr hosts as they appear. `Y` rescan,
   `X` enter IP manually, `B` exit.
3. **Accounts**: pick the NS2 account (real avatar + nickname), then the PS5 user
   (`/api/users`, used to filter saves).
4. **Game picker (large cover grid)**: `L/R` switch side, `↑↓` move a row, `←→` move,
   `A` select (a known game auto-selects its counterpart), **`X` Next**. Games with
   artwork come first. `Y` reload covers, `B` back.
5. **Sync screen**: `↑↓` choose Pull / Push / Restore from backup / Include options save
   / Back; `A` opens the confirmation page.
6. **Confirm**: shows both saves, direction, what gets overwritten and the backup path;
   `A` continue, `B` cancel.
7. **Progress / result**: progress bar + live log; the result screen shows the backup
   path, `B` returns to pairing, `X` to the console list.

A save is not required: if the target has no save container one is created (sized from
the game's NACP declaration when available), every run goes through the confirmation
page, and the target save is fully backed up before overwrite (10 backups kept).

### Testing without a PS5

```bash
python3 tools/mock_ps5.py --root ./mock-saves --port 8082 \
  --seed "ue4savegame.dpx.sav=/path/to/ps5/ue4savegame.dpx.sav" --title PPSA13198
```

`mock_ps5.py` implements the full `/api/*` set and really writes uploads back to disk,
so the whole "download → convert → upload" chain can be tested. Press `Y` in the NRO
to discover this "fake PS5".

## 9. Game profiles (how to add a game)

`sdmc:/config/ps5savesync/profiles.json`. **Adding a game means adding an entry — no C
code, no rebuild.**

```json
{
  "schema": 2,
  "games": [
    {
      "id": "stellar-blade",
      "name_en": "Stellar Blade",
      "name_zh": "剑星",
      "ps5_title": "PPSA13198",
      "ns2_title": "0400341027e14000",
      "files": [
        {"ps5_save": "StellarBladeSave00", "ps5_file": "ue4savegame.dpx.sav",
         "ns2_file": "StellarBladeSave00", "converter": "gvas",
         "marker": "/Script/SB.SBSaveGame"},
        {"ps5_save": "StellarBladeSetting", "ps5_file": "ue4savegame.dpx.sav",
         "ns2_file": "StellarBladeSetting", "converter": "gvas",
         "marker": "/Script/SB.SBGameOptionSaveData", "optional": true}
      ]
    }
  ]
}
```

- `ps5_title`: PS5 Title ID (the `title_id` in the Garlic list);
- `ns2_title`: NS2 Application ID (16 hex digits, e.g. `0400xxxxxxxxxxxx`);
- `ps5_save`: a **substring** of the save directory name in Garlic's `/api/saves`;
- `ps5_file` / `ns2_file`: the corresponding file names inside each save;
- `marker`: save class name (the GVAS splice point; only needed by `converter: gvas`);
- `converter`: how this file is converted, see below;
- `optional: true`: options/settings save, skipped when missing (and behind the
  "sync options save" switch).

### 9.1 `converter`: how each file is converted

| Value | Meaning | Fits |
|---|---|---|
| `gvas` | header splice: `target-header[0..marker) + source-data[marker..end)` | UE4 saves that differ only in the platform header |
| `json` | field merge: source fields win, target-only fields are kept, account keys (`UID`/`AccountId`/…) always stay the target's | games whose whole save is one JSON document |
| `raw` | byte copy, no conversion at all | files that are structurally identical on both sides |
| `auto` (default when omitted) | derived from the data: `marker` → `gvas`, both JSON → `json`, else `raw` | keeps older profiles working |

An explicit `converter` never falls back silently: mismatched data is reported in Chinese
and nothing is written. **Failing clearly beats looking successful** — copying a file the
game cannot read into a save has burned us before.

### 9.2 Placeholders: one rule per slot family

File names may contain `{slot}` (or `${slot}`). The same name **shares one capture on both
sides**, so a single rule covers every slot:

```json
{"ps5_save": "PRAGMATASave{slot}", "ps5_file": "data{slot}.bin",
 "ns2_file": "data{slot}.bin", "converter": "raw"}
```

- Pairing is enumerated from the files that actually exist: if both saves have
  `data000.bin` and `data00-1.bin`, two mappings are generated automatically;
- `{name}` is a wildcard, not a regex: one or more characters, stopping at the literal
  text around it. A name used twice (or on both sides) must bind the same text — that is
  what aligns the slots;
- `ps5_save` may carry placeholders too and is matched as a **substring** (no need to
  repeat the `sdimg_sce_bu_` prefix);
- **Folders are allowed on both sides**: `ns2_file` may be `SystemData/data.save`, so
  `{save}/{file}` covers a game that keeps one folder per save type (that is HITMAN);
- Limit: placeholder rules pair up files that already exist, so the very first sync
  (NS2 has no file yet) matches nothing — let the game save once on the NS2 first, or use
  a rule without placeholders.

### 9.3 Built-in profiles

| Game | PS5 | NS2 | converter | State |
|---|---|---|---|---|
| Stellar Blade | `PPSA13198` | `0400341027e14000` | `gvas` | ✅ verified both directions on hardware |
| HITMAN World of Assassination | `PPSA16388` | `04006CC0223D2000` | `raw` | ✅ verified on hardware |
| The Adventures of Elliot: The Millennium Tales | `PPSA32310` | `0400B6302227E000` | `raw` | ✅ verified on hardware |

Both HITMAN sides use the same container (`index.save` header + zlib `data.save`, Glacier
engine), so the rule copies the pairs as they are. On the NS2 each save is a folder
(`SystemData/`, `LocalProfile/`, `QuickSave0/`), which one placeholder rule
(`sdimg_{save}` / `{save}/{file}`) covers for all six files.

Elliot uses the game's own `SaveDataVer` container (not GVAS): on the PS5 every file is
the UE default `ue4savegame.dpx.sav`, on the NS2 the slots are `Game0` / `Game1` /
`System`, and both sides share the same layout. One placeholder rule `sdimg_{slot}` /
`{slot}` covers the three slots (see
[`docs/elliot-millennium-tales-check.md`](docs/elliot-millennium-tales-check.md)).

> Built-in entries are **merged into an existing `profiles.json`** on load (whatever is
> missing gets appended, matched by PS5 title id), so installing a new NRO makes a newly
> added game selectable without editing the file.

### 9.4 Adding a game

To add a game: ① export the save with the Garlic web UI to see `save_name` and the file
list; ② back up the NS2 save with JKSV or this app to see its file names; ③ decide the
converter (platform header only → `gvas`, one JSON document → `json`, byte-identical →
`raw`); ④ add the entry to `profiles.json`. The log prints how many files each rule
matched.

> Saves that are neither UE4/GVAS nor JSON and are not byte-identical (for example
> fixed-length binary structures with checksums) cannot be described by a rule and need a
> dedicated converter, which this version does not provide.
> RE Engine (`DSSS`-encrypted) saves are covered in section 12: no `converter` helps there,
> the app refuses to write.

Full reference (dispatch order, placeholder internals, the planned rule-suggester design):
[`docs/profile-rules.md`](docs/profile-rules.md).

## 10. Known limitations and risks

1. **PS5 writes are in-place replacements**: `/api/mount` → `POST /api/upload_file` →
   `/api/unmount`. If a converted file grows beyond the free space in the original PFS
   image the write fails and Garlic's error is printed; rebuilding the image needs the
   whole `create_pfs` + `import_finish` parameter set and is future work.
2. **NS2 writes must be committed**: the pull direction calls `fsdevCommitDevice`; the
   commit fails if the game is using the save.
3. **The scan is a brute-force TCP scan**: 4 threads with bidirectional cursors, 320 ms
   per address, typically 2–4 seconds for a `/24`. It cannot cross subnets/VLANs — use
   `X` to enter the address manually.
4. **Transfers still block the UI**: progress and log update live, but you cannot cancel
   mid-transfer.
5. **GVAS saves need closely matching game versions** on both sides; a mismatched custom
   version set warns but continues.
6. **First cover fetch is slow**: each PS5 game's cover needs a temporary save mount
   (~0.5–1 s each), then `cache/icons` makes it instant. Covers are now loaded lazily
   per visible page.
7. **No PS5 avatars**: Garlic has no avatar API, so PS5 users are shown as nickname +
   coloured initial; NS2 uses real avatars (`accountProfileLoadImage`).

## 11. Roadmap

- [ ] Background thread + cancel button; transfer queue
- [ ] PS5 "rebuild PFS + import_finish" path so larger files can be written
- [ ] Timestamp comparison (sync the newer side) and a one-tap two-way sync
- [ ] Profile rule **suggester**: read both file lists and emit the `profiles.json` entry
      (design in `docs/profile-rules.md` section 4), so adding a game needs two folders,
      not C code
- [ ] Online profile library / auto-detect NS2 file lists from JKSV backups
- [ ] More game profiles (test conversions with the mock and real saves before release)

## 12. Known unsupported: RE Engine (`DSSS`) saves

Games like PRAGMATA and Resident Evil Requiem (RE9) store the Switch 2 save in a
`DSSS` container with an **encrypted payload** (`flags=0x10`, entropy 8.0), while
the PS5 uses the same container in **plaintext** (`flags=0x0`, entropy ≈ 5). This
is a **generic RE Engine encryption layer on Switch 2**, reproduced on two different
games' real saves, not a game-specific quirk. Without the game's key they cannot be
converted; the app detects and refuses this case before writing instead of reporting a
false success. The full investigation, container structure, and open problems are in
[`docs/pragmata-re-engine-saves.md`](docs/pragmata-re-engine-saves.md),
[`docs/mandarin-encryption-findings.md`](docs/mandarin-encryption-findings.md) and
[`docs/re9-save-check.md`](docs/re9-save-check.md). Third-party tools MandarinJuice and ree-save-editor were both tested and cannot parse the NS2 saves (see [`docs/mandarinjuice-test.md`](docs/mandarinjuice-test.md)).

## 13. Known unsupported: the opaque layer on the other side (FATAL FRAME II)

The mirror image of section 12 also happens: the Switch 2 save is plaintext and the
**PS5** side is the encrypted one.

- FATAL FRAME II: Crimson Butterfly REMAKE (PS5 `PPSA32802` ⇄ NS2 `04005550254B8000`):
  the PS5 `APP.BIN` is `8 plaintext bytes + a fully incompressible payload` (entropy 8.00
  throughout, zlib ratio 1.000, no repeated aligned 16-byte blocks, no DEFLATE, no container
  magic), while the NS2 `SAVEDATA.BIN` is the same payload behind a 208-byte header
  (`WLCHR`/`WLSYS` + the same 8 bytes) - **identical payload length**, holding plaintext
  structure plus about 8 MB of zero padding;
- so Garlic already removed the console-level encryption and **the game adds another layer
  on PS5**. The NS2 padding turns into uniform noise on the PS5 side and the last 131,072
  aligned blocks are all distinct, so it is neither ECB nor a fixed-IV stream cipher and no
  keystream can be recovered;
- both directions therefore need the same algorithm and key (decrypt / encrypt). `raw` would
  write ciphertext into the NS2 save and a header splice cannot help either (the whole
  payload would have to be replaced), so the app refuses before writing.

Evidence and options: [`docs/fatal-frame-2-remake-check.md`](docs/fatal-frame-2-remake-check.md).
