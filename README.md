# PS5 SaveSync

**简体中文** · [English](README.en.md)

在 **Nintendo Switch 2（NS2）** 上运行的自制程序（NRO）：自动发现局域网里的 PS5，
把**两边同款跨平台游戏的存档双向同步**——既能把 PS5 存档拉到 NS2 上接着玩，
也能把 NS2 的进度推回 PS5，并在搬运时完成平台存档格式转换。

程序本身只处理**明文游戏存档文件**：PS5 侧由 Garlic SaveMgr 负责挂载解密并给出明文，
NS2 侧由系统 `fs` 服务负责存档容器，中间的转换与搬运全部在本工具里完成。
界面为中文/英文双语（跟随系统语言），带封面网格、账户头像、确认页、进度条，
以及**每次同步前的整份存档备份**。

```
┌────────────────────────────┐            ┌───────────────────────────────┐
│ PS5                        │            │ Nintendo Switch 2             │
│ Garlic SaveMgr (:8082)     │            │ ps5savesync.nro               │
│  · /api/saves /api/users   │  HTTP/1.1  │  · 多线程扫描 8082 找 PS5      │
│  · /api/mount  (解密挂载)   │◄──────────┼►│ · 账户选择（头像）             │
│  · /api/files /api/icon    │  (明文)    │  · 大图标网格配对界面           │
│  · /api/download_file      │            │  · GVAS 头拼接 / JSON 字段合并  │
│  · /api/upload_file        │            │  · 全量备份 + commit           │
│  · /api/unmount            │            │  · 中/英 UI（16x16 位图字体）   │
└────────────────────────────┘            └───────────────────────────────┘
```

当前版本 **v0.10.2**（[下载](https://github.com/xiangpenpendexiaoye/nx2-ps5-save-sync/releases/tag/v0.10.2)），
作者 **香喷喷的小野野**，许可 [MIT](LICENSE)。

## 1. 环境要求（使用前必读）

| 项目 | 要求 | 说明 |
| --- | --- | --- |
| **PS5 端 Garlic SaveMgr** | **必须安装，且版本 ≥ 2.0** | 这是整个工具的**硬性前置**：本程序通过它的 `:8082` HTTP 接口（`/api/status`、`/api/saves`、`/api/users`、`/api/mount`、`/api/files`、`/api/download_file`、`/api/upload_file`、`/api/icon`、`/api/unmount`）读写 PS5 存档。2.0 以下版本的接口不完整，无法工作。把 `garlic-savemgr.elf` 送进 elfldr 后，浏览器能打开 `http://<ps5-ip>:8082` 即就绪 |
| **PS5 系统/破解固件** | 需为 Garlic SaveMgr 2.0 所支持的破解固件（如 13.60） | 以 Garlic SaveMgr 发布说明为准；本程序不参与 PS5 破解 |
| **NS2 端 kaiHEN** | **需要 kaiHEN 环境，建议 20261117b 或更新**（HEN protocol 7 / libounce） | 本 NRO 走 kaiHEN 的 loader-root 交接与 `libounce` 运行时，更旧的 kaiHEN 会在启动阶段就失败；构建链为 `ounce-devkit 20261117` |
| **NS2 系统版本** | 需为 kaiHEN 支持的系统版本 | kaiHEN 文档特别提到 **21.0.0+** 的 NACP 名称表改为压缩格式，本工具链（`ounce-devkit 20261117`）已处理；具体支持哪些系统版本请 **以 kaiHEN 发布页为准** |
| **网络** | NS2 与 PS5 在**同一局域网 / 同一网段** | 默认扫描本机 `/24` 的 8082 端口；跨网段用 `X` 手动输入 PS5 地址（会记住，下次先单独探一次） |
| **两台主机上的游戏** | 同步时**都关闭游戏** | NS2 存档被占用时 `fsdevCommitDevice` 会失败 |

> ⚠️ kaiHEN 是拥有完整系统权限、仍在开发中的 homebrew 环境，使用前请阅读其自带的法律免责声明与风险说明。
> 本程序不提供、也不包含任何主机密钥、固件或破解工具。

## 2. 真机实测情况

在真实 NS2 + PS5（Garlic SaveMgr）上做过针对性验证：

| 游戏 | 存档类型 | 结果 |
| --- | --- | --- |
| **剑星 / Stellar Blade**（PS5 `PPSA13198` ⇄ NS2 `0400341027e14000`） | UE4 / GVAS | ✅ **双向同步都正常**：PS5 → NS2 拉取、NS2 → PS5 推送均成功，游戏能正常读取对侧进度。这是首个已实测可用的内置档案 |
| **杀手 暗杀世界 / HITMAN World of Assassination**（PS5 `PPSA16388` ⇄ NS2 `04006CC0223D2000`） | Glacier（`index.save` 头 + zlib `data.save`），每个存档一个子目录 | ✅ **实测通过**：两边容器同构，按 `raw` 成对复制即可；一条占位符规则管 3 个存档 × 2 个文件（取证见 [`docs/hitman-woa-save-check.md`](docs/hitman-woa-save-check.md)） |
| **冒险家艾略特的千年奇谭 / The Adventures of Elliot: The Millennium Tales**（PS5 `PPSA32310` ⇄ NS2 `0400B6302227E000`） | 自研 `SaveDataVer` 容器（非 GVAS），压缩载荷 | ✅ **实测通过**：两边容器结构一致，`raw` 成对复制即可；PS5 三个存档都叫 `ue4savegame.dpx.sav`，NS2 叫 `Game0`/`Game1`/`System`，一条占位符规则 `sdimg_{slot}` / `{slot}` 全部覆盖（取证见 [`docs/elliot-millennium-tales-check.md`](docs/elliot-millennium-tales-check.md)） |
| **PRAGMATA**（PS5 `PPSA01556` ⇄ NS2 `0400C76024710000`） | RE Engine / `DSSS` 容器 | ❌ **由于 NS2 端加密，无法同步**：NS2 侧是加密容器（`DSSS` 头 `flags=0x10`，负载熵 8.0），PS5 侧是同容器的明文（`flags=0x0`，熵≈5）。没有游戏的密钥就无法把 PS5 文件写进去让 NS2 读出来；强行覆盖只会让游戏丢弃该文件并重置设置 |

PRAGMATA 的完整取证（容器结构、熵、Blowfish 线索、为什么密钥暂时拿不到）见
[`docs/pragmata-re-engine-saves.md`](docs/pragmata-re-engine-saves.md)。
程序现在会在写入前识别出这类加密容器并**明确拒绝**，不会假装成功（见第 12 节）。

另有两款非 GVAS 游戏的实机调试经历（双人成行 `PPSA02343` 的 JSON 存档按字段合并、
多存档槽游戏的映射），原理见第 3.2 / 3.3 节。

## 3. 核心原理

### 3.1 UE4 / GVAS 存档：换一个头

PS5 与 Switch 2 版的同一个 UE4 游戏，存档是**同一个 UObject 序列化结果**
（如 `/Script/SB.SBSaveGame`）：不加密、不压缩、无校验和。两边唯一的差别是 GVAS
**文件头**（引擎版本 + custom version 列表，GUID 顺序不同）。所以转换就是一次拼接：

```
输出 = 目标平台头[0 .. marker) + 源存档数据[marker .. 末尾)
```

marker 是存档类名字符串（《剑星》在 `0x485`，但程序始终**动态搜索**，不写死）。
目标侧还没有存档容器时会自动创建；没有可直接参照的本机存档时，会从同目录的兄弟
GVAS 文件借一份平台头，实在借不到就原样写入并给出警告。

**因此这类游戏不需要任何密钥、不需要解密逻辑**：PS5 侧 Garlic SaveMgr 负责 PFS 解密并
给出明文文件，NS2 侧系统 `fs` 服务负责存档容器的加解密，程序只处理明文游戏文件。

### 3.2 JSON 存档：按字段合并而不是覆盖

有些游戏（如《双人成行》）把整份存档写成一个 JSON 文档，而且**两台主机写入的字段集不同**
（一边只有账号 UID 和字幕设置，另一边带章节进度）。整文件覆盖会抹掉数据，所以本程序
新增了 `jsonsave.c`：两边都是 JSON 时做**字段级合并**——源的字段覆盖目标同名字段、
目标独有的字段保留、账号类字段（`UID` 等）永远保留目标自己的值。

### 3.3 配对与映射

选游戏时**左右两侧各选一个再按「下一步」**即可，配对记录只是便利、不是同步前提。
映射的确定顺序：内置档案（`profiles.json`）→ GVAS 类名自动识别 → 同名文件 →
两边各只有一个文件时的直接配对。多存档槽游戏会**遍历所有槽位**挑"同名且体积相同"的文件；
NS2 存档里带子目录（每个存档一个文件夹）也能正常枚举、备份与写入（深度 4 层）。

### 3.4 安全机制

- **NS2 侧**：每次同步前把整份存档备份到 `sdmc:/ps5savesync/backup/<NS2标题ID>/<账户ID>/<时间戳>/`，
  保持存档里的目录结构，并写 `manifest.txt`（记录时间、标题 ID、账户、原因、每个文件与体积），
  每个存档只保留最近 10 份；
- **PS5 侧**：往 PS5 上传（NS2 → PS5）前，先把**即将被覆盖的 PS5 原文件**存到
  `sdmc:/ps5savesync/backup/ps5/<PS5标题ID>/<时间戳>/<存档名>/`，每个游戏保留最近 10 份
  —— 因为 Garlic 的写入是就地替换，主机上没有撤销；
- 执行前一律经过**确认页**，列出方向、两侧存档情况、会覆盖什么；
- 可从**备份列表**里选任意一次备份恢复（备份里是嵌套目录也能原样还原）；
- 写入前检查是否为加密 `DSSS` 容器，是则拒绝，避免"假成功"；
- 每一步（查存档/建容器/挂载/映射/备份/逐文件）都写日志，失败必定留痕；
  日志每次启动会把上一份改名成 `ps5savesync.prev.log` 而不是直接删掉，方便事后排查。

> 注意：备份发生在**映射建立之后**。如果连映射都建不起来（例如两边文件名对不上），
> 程序会在备份之前就退出——那种情况下也确实没有任何写入，存档没被改。

### 3.5 主机侧验证

```
== unit tests (util / json / gvas / pattern / profile) ==  114 checks, 0 failure(s)  (有真实 GVAS 样本时 135)
== protocol tests (Garlic SaveMgr client, stubs) ==        32 checks, 0 failure(s)
```

GVAS 部分用**真实存档**做逐字节校验（14,088,278 字节主存档 + 76,818 字节设置存档）：
两个方向结果与样本 `memcmp` 全等、55 条 custom version 集合相等、设置存档
`SBGameOptionSaveData` 同样成立、错误 marker 会被拒绝。
占位符匹配与档案 `converter` 解析有独立单测（含失败回滚、同名绑定、非法模式）。
字形与界面语言也有自检（`tools/check_font.py`、`tools/check_ui_i18n.py`）。

**仍然只是推断、未逐个游戏真机验证的部分**：`/24` 扫描在所有网络环境下的耗时、
PS5 端就地替换是否适用于所有游戏、以及新增 UE4 游戏时档案映射的正确性。

## 4. 参考资料

本仓库**只包含本工程自己的代码**，不含任何第三方参考项目的源码。开发时参考过的
上游项目与工具链、字体数据来源，统一列在 [`CREDITS.md`](CREDITS.md)：

| 参考 | 用途 |
| --- | --- |
| **Garlic SaveMgr**（PS5 payload） | `/api/*` HTTP API 的事实标准；`app/source/ps5.c` 是基于实测协议独立实现的客户端 |
| **JKSV** | NS2 存档读写路线（`fs` 服务 + `libounce`）、大图标网格界面的灵感 |
| **剑星转换 skill** | GVAS「平台头 + 负载」拼接原理的实测依据，本工程用 C 重写 |
| **kaiHEN / OunceCake / ounce-devkit / libnx(libounce)** | Switch 2 自制程序构建链与 NACP 处理 |
| **devkitPro / zlib / libjpeg** | 工具链与 PNG/JPEG 解码库 |

`app/source/font_cjk.c` 是**从 kaiHEN 附带的 16×16 GB2312 位图字体提取的第三方字形数据**，
许可注意事项见 `CREDITS.md`。

## 5. 感谢

- **kaiHEN / ouncebrew、libounce、ounce-devkit、devkitPro / libnx 的开发者与维护者** ——
  没有 Switch 2 自制程序环境与工具链，这个项目不可能存在；
- **Garlic SaveMgr 的作者** —— 提供了完整、稳定的 PS5 存档 HTTP 接口，让跨主机同步变得可行；
- **J-D-K（JK）**（JKSV 原作者）与 **果冻扭扭**（JKSV-NS2 / Switch 2 · kaiHEN 移植的维护者，
  仓库 [Aster145/JKSV-NS2](https://github.com/Aster145/JKSV-NS2)，B 站「果冻扭扭扭」）——
  存档读写路线、大图标界面与 SD 卡 FTP 的重要参考；
- **剑星存档转换 skill 的作者** —— GVAS 拼接原理的实测依据；
- **所有参与实机测试、反复反馈界面与同步问题的朋友们** —— 从图标、排版、中文界面到
  存档安全的每一处改进，都来自真机上的一条条反馈；
- 以及 **所有愿意试用、提 issue、补游戏档案的人**。

---

## 6. 目录结构

```
app/                        Switch 2 NRO 工程（devkitA64 + libounce）
  Makefile
  icon.jpg
  source/
    main.c                  服务初始化、错误兜底、进入 UI
    ui.c / ui.h             界面：主机 → 账户 → 配对 → 同步 → 确认 → 进度 → 结果 → 备份列表
    gfx.c / gfx.h           1280x720 帧缓冲绘制 + 16x16 位图字体（ASCII 来自 libnx）
    font_cjk.c / font_cjk.h 中文 GB2312 字形表，7461 个字形
    net.c / net.h           BSD socket、带超时的 connect/收发、HTTP/1.1 客户端
    ps5.c / ps5.h           Garlic SaveMgr API 客户端（存档 / 用户 / 挂载 / 下载 / 上传 / 封面）
    discover.c / discover.h 多线程 /24 扫描：前后双向取址、HTTP 指纹确认、可取消
    nxsave.c / nxsave.h     账户与头像、存档枚举、容器创建、挂载、commit
    sync.c / sync.h         同步编排：映射（档案或自动识别）、全量备份、写入、备份恢复
    icons.c / icons.h       封面缓存（PS5 icon0.png / NS2 NACP JPEG → 256×144，含"无图标"负缓存）
    image.c / image.h       JPEG(libjpeg) + PNG(zlib) 解码、等比缩放
    jsonsave.c / jsonsave.h JSON 存档的字段级合并
    assets.c / assets.h     编译进固件的 PS5 / Switch 2 标识（启动解码一次）
    assets_data.c           由 tools/make_assets.ps1 生成的图片字节数组
    pairs.c / pairs.h       手工配对库（pairs.json）
    profile.c / profile.h   游戏档案（PS5 title id ⇄ NS2 title id ⇄ 文件映射 ⇄ converter 类型）
    pattern.c / pattern.h   档案文件名里的命名占位符（`{slot}`）匹配与展开
    gvas.c / gvas.h         GVAS 头拼接、class 名自动识别、custom version 集合校验
    json.c / json.h         极简 JSON 扫描器（切片式，不建 DOM）
    msg.c / msg.h           界面错误文案的中文对照表（由 make_messages.py 生成）
    util.c / util.h         文件、路径、URL 编码、大小格式化
    app.h                   路径常量、进程级状态、日志/进度钩子
tools/
  build.sh                  在 WSL 里用它编译（自动找 devkitpro）
  mock_ps5.py               PC 上的假 Garlic（默认 8082），无 PS5 也能联调
  make_assets.ps1           生成 NRO 图标 + 内嵌的 PS5/NS2 标识
  make_messages.py          从源码抽取错误文案，生成 msg.c 的中文对照表
  check_font.py / check_ui_i18n.py   字形覆盖 / 界面语言自检
tests/
  run.sh / host_test.c / protocol_test.c / host_net_stub.c   主机测试
  jsonsave.sh / jsonsave_test.c / fixtures/                  JSON 合并测试与匿名样本
  image.sh / assets_test.c / image_test.c                    解码器测试
docs/                       存档格式调查记录
```

## 7. 构建

需要 **Switch 2 工具链**：`ounce-devkit 20261117`（含 `libnx` 的 libounce 分支 + `switch2_rules`）。

```bash
bash tools/build.sh          # 或 wsl -d devkit -- bash tools/build.sh
# 也可以手动：
export DEVKITPRO=/opt/devkitpro
cd app && make -j8
```

产物：`app/ps5savesync.nro`（约 1.1 MB，放进 `sdmc:/switch/` 由 kaiHEN / 启动器加载）、
`app/ps5savesync.nacp`、`app/ps5savesync.elf`。

## 8. 安装与使用

SD 卡布局（首次启动自动生成配置目录）：

```
sdmc:/switch/ps5savesync.nro
sdmc:/config/ps5savesync/profiles.json     游戏档案（可自己加游戏）
sdmc:/config/ps5savesync/pairs.json        手工配对结果
sdmc:/config/ps5savesync/settings.json     上次的主机 / 账户 / 语言 / 选项
sdmc:/config/ps5savesync/ps5savesync.log   运行日志
sdmc:/config/ps5savesync/ps5savesync.prev.log  上一次运行的日志（不会被下次启动冲掉）
sdmc:/ps5savesync/cache/icons/             封面缓存
sdmc:/ps5savesync/work/                    从 PS5 下载的中间文件
sdmc:/ps5savesync/backup/<NS2title>/<账户>/<时间>/   每次同步前的整份 NS2 备份 + manifest.txt
sdmc:/ps5savesync/backup/ps5/<PS5title>/<时间>/<存档名>/  上传前那份 PS5 原文件
```

操作流程：

1. **启动**：先出封面页与进度条，再联网/找主机；默认只对上次记住的主机做短探测，命中就不扫网。
2. **PS5 主机页**：多线程扫描本网段 8082（前后双向取址，4 线程），边扫边显示已确认的
   Garlic SaveMgr。`Y` 重扫、`X` 手动输 IP、`B` 退出。
3. **账户页**：先选 NS2 账户（真实头像 + 昵称），再选 PS5 用户（`/api/users`，按所选用户过滤存档）。
4. **选游戏页（大图标网格）**：`L/R` 切换左右侧、`↑↓` 换行、`←→` 移动、`A` 选择（已知游戏会自动
   选中对侧同一个）、**`X` 下一步**；有封面的游戏排在前面。`Y` 重读封面、`B` 返回。
5. **同步页**：`↑↓` 选「拉取 / 推送 / 从备份恢复 / 是否带设置存档 / 返回」，`A` 进入确认页。
6. **确认页**：列出两侧存档情况、方向、会覆盖什么、备份位置；`A` 继续、`B` 取消。
7. **执行/结果页**：进度条 + 实时日志；结果页显示备份路径，`B` 回配对页、`X` 回主机页。

没有存档也能同步：目标侧还没有存档容器时会自动创建（尺寸优先取游戏 NACP 声明值），
执行前一律经过确认页，覆盖前把目标侧整份存档备份（默认保留最近 10 份）。

### 无 PS5 也能联调

```bash
python3 tools/mock_ps5.py --root ./mock-saves --port 8082 \
  --seed "ue4savegame.dpx.sav=/path/to/ps5/ue4savegame.dpx.sav" --title PPSA13198
```

`mock_ps5.py` 实现了全套 `/api/*` 并把上传内容真的写回目录，可完整验证
「下载 → 转换 → 上传」链路；在 NRO 里按 `Y` 重新扫描即可发现这台"假 PS5"。

## 9. 游戏档案（新增游戏的方法）

`sdmc:/config/ps5savesync/profiles.json`。**加一个游戏 = 加一段 JSON，不用改 NRO、不用重新编译。**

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

- `ps5_title`：PS5 的 Title ID（Garlic 列表里的 `title_id`）；
- `ns2_title`：NS2 的 Application ID（16 位十六进制，形如 `0400xxxxxxxxxxxx`）；
- `ps5_save`：Garlic `/api/saves` 里存档目录名的**子串**（多个存档里挑对的那个）；
- `ps5_file` / `ns2_file`：两边存档内部对应的文件名；
- `marker`：存档类名（GVAS 拼接点，只有 `converter: gvas` 需要）；
- `converter`：这个文件怎么转换，见下；
- `optional: true`：设置/选项类存档，缺失时跳过（受"同步选项存档"开关控制）。

### 9.1 `converter`：每个文件怎么转

| 值 | 含义 | 适用 |
|---|---|---|
| `gvas` | 换头拼接：`目标平台头[0..marker) + 源存档数据[marker..末尾)` | UE4 存档，两边只有平台头不同 |
| `json` | 字段级合并：源字段覆盖目标，目标独有的字段保留，账号字段（`UID`/`AccountId` 等）永远用目标自己的 | 整份存档是一个 JSON 文档的游戏 |
| `raw` | 原样复制，不做任何转换 | 两边文件本来就同构，只是换了容器 |
| `auto`（不写就是它） | 按数据自动判断：有 `marker` → `gvas`，两边都是 JSON → `json`，否则 `raw` | 兼容旧档案 |

写了明确的 `converter` 就不会悄悄降级：数据对不上时直接报错（中文提示），
不会把一个游戏读不出来的文件写进去。**明确失败比"看起来成功"安全。**

### 9.2 占位符：一个槽位一条规则

文件名里可以写 `{slot}`（或 `${slot}`），两边**共享同名捕获值**，一条规则覆盖所有槽位：

```json
{"ps5_save": "PRAGMATASave{slot}", "ps5_file": "data{slot}.bin",
 "ns2_file": "data{slot}.bin", "converter": "raw"}
```

- 匹配时按两边**真实存在的文件**配对：NS2 有 `data000.bin` / `data00-1.bin`，
  PS5 也有同名文件 → 自动生成两条映射，不用手写两遍；
- `{name}` 是通配符（不是正则）：匹配 1 个以上字符，遇到旁边的字面量就停；
  同一个名字在两边必须绑定同一段文字，这正是"槽位对齐"的来源；
- `ps5_save` 也可以带占位符，且按**子串**匹配（`sdimg_sce_bu_` 前缀不用写）；
- **两侧都可以带目录**：`ns2_file` 允许写成 `SystemData/data.save`，
  `{save}/{file}` 这种写法可以一条规则覆盖"每个存档一个文件夹"的游戏（HITMAN 就是这样）；
- 限制：占位符规则靠两边已有的文件推导配对，所以**首次同步**（NS2 还没有文件）时
  这条规则匹配不到东西——先让游戏在 NS2 上存一次档，或者用不带占位符的规则。

### 9.3 内置档案一览

| 游戏 | PS5 | NS2 | converter | 状态 |
|---|---|---|---|---|
| 剑星 / Stellar Blade | `PPSA13198` | `0400341027e14000` | `gvas` | ✅ 双向真机验证 |
| 杀手 暗杀世界 / HITMAN World of Assassination | `PPSA16388` | `04006CC0223D2000` | `raw` | ✅ 真机验证 |
| 冒险家艾略特的千年奇谭 / The Adventures of Elliot | `PPSA32310` | `0400B6302227E000` | `raw` | ✅ 真机验证 |

HITMAN 两边格式同构（`index.save` 头 + zlib 的 `data.save`，Glacier 引擎），按 `raw` 原样成对复制；
每个存档在 NS2 侧是一个子目录（`SystemData/`、`LocalProfile/`、`QuickSave0/`），
用一条占位符规则 `sdimg_{save}` / `{save}/{file}` 就能覆盖全部六个文件。

艾略特是游戏自研的 `SaveDataVer` 容器（不是 GVAS）：PS5 侧文件名都是 UE 默认的
`ue4savegame.dpx.sav`，NS2 侧叫 `Game0` / `Game1` / `System`，两边容器结构一致，
一条占位符规则 `sdimg_{slot}` / `{slot}` 覆盖三个槽（取证见
[`docs/elliot-millennium-tales-check.md`](docs/elliot-millennium-tales-check.md)）。

> 版本升级后**内置档案会自动补进**已有的 `profiles.json`（缺哪个补哪个，按 PS5 Title ID 判断），
> 所以装了新 NRO 就能直接选到新加的游戏，不用手工改档案文件。

### 9.4 新增步骤

① 用 Garlic 网页版导出该游戏存档，看 `save_name` 与文件列表；
② 用 JKSV 或本程序备份 NS2 侧存档，看文件名；
③ 判断类型：两边只有平台头不同 → `gvas`（找 marker）；整份是 JSON → `json`；
   字节级同构 → `raw`；
④ 按上面格式写进 `profiles.json`，同步时日志里会打印每条规则命中了几个文件。

> 非 UE4/GVAS、非 JSON、又不是字节同构的存档（例如带校验和的定长二进制结构）不能靠声明
> 解决，需要单独写转换器；本版本不做。
> RE Engine（`DSSS` 加密）存档见第 12 节，任何 `converter` 都救不了，程序会拒绝写入。

完整参考（字段全表、分派顺序、占位符实现、以及计划中的规则自动建议工具）：
[`docs/profile-rules.md`](docs/profile-rules.md)。

## 10. 已知限制与风险

1. **PS5 侧写入是"就地替换"**：`/api/mount` → `POST /api/upload_file` → `/api/unmount`。
   若转换后文件明显变大、超出原 PFS 镜像可用空间，会失败并打印 Garlic 返回的错误；
   重建镜像需要 `create_pfs` + `import_finish` 一整套参数，属于下一步工作。
2. **NS2 侧写入后必须提交**：拉取方向会 `fsdevCommitDevice`；存档被游戏占用时 commit 失败。
3. **扫描是暴力 TCP 扫描**：4 线程双向取址、单地址 320 ms 超时，典型 2～4 秒扫完 /24；
   跨网段/多 VLAN 无效，请用 `X` 手动输入。
4. **传输期间仍是阻塞式 UI**：进度与日志实时刷新，但不能中途按键取消。
5. **GVAS 类存档要求两边游戏版本接近**；custom version 集合不一致时会警告但仍继续。
6. **首次读取封面较慢**：PS5 每个游戏的封面都要临时挂载一次存档（约 0.5～1 秒/个），
   之后走 `cache/icons` 缓存秒开；现在按页懒加载，只取当前屏幕上的磁贴。
7. **PS5 用户头像拿不到**：Garlic 没有头像接口，PS5 侧账户用昵称 + 首字母色块表示。

## 11. 下一步

- [ ] 后台线程 + 取消按钮；传输队列
- [ ] PS5 侧「重建 PFS + import_finish」路径，避免文件变大写不进去
- [ ] 双向时间戳比较（谁新同步谁），以及「一键互相同步」
- [ ] 档案规则**自动建议**工具：读两边文件表自动生成 `profiles.json` 条目
      （设计见 `docs/profile-rules.md` 第 4 节），把"加游戏"降到"传两个目录"
- [ ] profiles 在线库 / 从 JKSV 备份自动识别 NS2 文件清单
- [ ] 更多游戏档案（先用 mock + 真存档把转换测通再发布）

## 12. 已知不支持：RE Engine（`DSSS`）存档

PRAGMATA、生化危机 9 / RE Requiem 这类游戏在 Switch 2 上把存档放成 `DSSS` 容器且**负载加密**（`flags=0x10`、熵 8.0），
而 PS5 侧是同一容器的**明文**（`flags=0x0`、熵≈5）。这是 RE Engine 在 NS2 平台上的**通用加密层**（已在两份不同游戏的
真机存档上复现），不是某个游戏专属问题。没有游戏密钥无法互转，本工具会在写入前识别并拒绝，不会假装成功。
完整取证、容器结构、后续要解决的问题记录在
[`docs/pragmata-re-engine-saves.md`](docs/pragmata-re-engine-saves.md)、
[`docs/mandarin-encryption-findings.md`](docs/mandarin-encryption-findings.md) 与
[`docs/re9-save-check.md`](docs/re9-save-check.md)。第三方工具 MandarinJuice 与 ree-save-editor 均实测无法解析 NS2 存档（见 [`docs/mandarinjuice-test.md`](docs/mandarinjuice-test.md)）。

## 13. 已知不支持：反向的不透明层（以《零 ～红蝶～ REMAKE》为例）

也会遇到**反过来的情况**：NS2 侧是明文、PS5 侧才是加密的。

- 《零 ～红蝶～ REMAKE》（PS5 `PPSA32802` ⇄ NS2 `04005550254B8000`）：
  PS5 的 `APP.BIN` 是 `8 字节明文戳 + 整份不可压缩载荷`（全程熵 8.00、zlib 比 1.000、
  65536 个对齐 16 字节块全不重复、无 DEFLATE、无任何容器魔数），而 NS2 的 `SAVEDATA.BIN`
  只是多一层 208 字节头（`WLCHR`/`WLSYS` + 同一个 8 字节戳），**载荷长度与 PS5 完全相同**，
  内容是明文结构 + 约 8 MB 零填充；
- 也就是说 Garlic 已经解掉了主机层加密，**是游戏自己在 PS5 侧又套了一层**。
  NS2 的零填充在 PS5 侧变成均匀噪声、且尾段 13 万个 16 字节块全不重复 ⇒ 不是 ECB、
  也不是固定 IV 的流密码，推不出密钥流；
- 结论：两个方向都需要同一套算法+密钥（解密 / 加密），`raw` 会把密文写进 NS2 存档，
  换头也没用（要换的是整个载荷），所以本工具在写入前拒绝。

取证与后续选项见 [`docs/fatal-frame-2-remake-check.md`](docs/fatal-frame-2-remake-check.md)。
