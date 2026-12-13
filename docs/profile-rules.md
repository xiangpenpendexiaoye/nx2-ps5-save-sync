# 游戏档案规则（profiles.json）参考

本文是 `sdmc:/config/ps5savesync/profiles.json` 的完整说明：每个字段的含义、
`converter` 的分派逻辑、命名占位符的匹配规则，以及（第 4 节）计划中的
**规则自动建议工具**设计。

目标只有一个：**扩大支持范围 = 贡献一段 JSON，不需要改 C 代码、不需要重新编译 NRO。**

---

## 1. 结构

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

| 字段 | 位置 | 说明 |
|---|---|---|
| `schema` | 根 | 档案结构版本，目前 `2`。不认识的字段会被忽略而不是报错，旧版程序也能读新档案 |
| `id` | 游戏 | 内部标识，缺省时用 `ps5_title` |
| `name_en` / `name_zh` | 游戏 | 界面显示名；中文系统优先 `name_zh` |
| `ps5_title` | 游戏 | PS5 Title ID，Garlic `/api/saves` 里的 `title_id`，如 `PPSA13198` |
| `ns2_title` | 游戏 | NS2 Application ID，16 位十六进制，如 `0400341027e14000` |
| `files[]` | 游戏 | 文件规则数组，上限 6 条（占位符规则会展开成多条映射） |
| `ps5_save` | 规则 | Garlic 存档目录名的**子串**，用来在几十个存档里挑对那一个 |
| `ps5_file` | 规则 | 该存档内部的相对路径 |
| `ns2_file` | 规则 | NS2 存档内部的相对路径 |
| `converter` | 规则 | 转换方式：`gvas` / `json` / `raw` / `auto`，见第 2 节 |
| `marker` | 规则 | GVAS 存档类名字符串，`converter: gvas` 必填 |
| `optional` | 规则 | 设置/选项类存档；`true` 时缺失即跳过，且受"同步选项存档"开关控制 |

档案文件缺失或解析失败时，程序回落到内置档案（剑星），不会变成"没有档案"。

---

## 2. `converter`：每个文件怎么转

### `gvas`

```
输出 = 目标平台头[0 .. marker) + 源存档数据[marker .. 末尾)
```

- `marker` 是存档里的类名字符串（如 `/Script/SB.SBSaveGame`），两端都要能搜到；
- 目标文件还不存在时，会从同目录的**兄弟 GVAS 文件**里借一份平台头；
- 连兄弟文件都没有时，退回"原样写入 PS5 文件"并写日志警告（首次同步不能直接堵死）；
- custom version 集合不一致时只警告，不中断。

### `json`

源文档的字段覆盖目标文档，目标独有的字段保留，账号字段（`UID`、`AccountId`、
`UserId`、`Puid`）永远取目标自己的。适用于整份存档就是一个 JSON 文档的游戏。

必须两边都是 JSON 文档；目标文件不存在时直接报错（提示先让游戏在 NS2 上存一次档）。

### `raw`

字节级原样复制，不做任何转换。适用于两边文件本来就同构、只是换了容器的游戏。

### `auto`（不写 `converter` 时的默认值）

按数据判断，等价于旧版本的行为，保证老档案继续可用：

1. 有 `marker` → `gvas`
2. 两边都是 JSON 文档 → `json`
3. 其余 → `raw`

### 为什么显式 `converter` 不降级

写了 `gvas` / `json` / `raw` 就只用那一种方式，数据不符时报错并给出中文原因，
**不会**悄悄换成别的方式。理由：把一个游戏读不出来的文件写进存档，比明确失败危险得多
（剑星之前就踩过"PS5 设置 JSON 覆盖了 NS2 进度"的坑，所以才有了字段合并和备份恢复）。

---

## 3. 命名占位符

文件名里可以写 `{name}` 或 `${name}`（`$` 只是可选前缀，方便从别的项目照抄写法）。

```json
{"ps5_save": "PRAGMATASave{slot}", "ps5_file": "data{slot}.bin",
 "ns2_file": "data{slot}.bin", "converter": "raw"}
```

### 语义

- 占位符是**通配符**，不是正则：匹配 1 个以上字符（不匹配空串），遇到旁边的字面量就停；
- **同名绑定同一段文字**：`ps5_file` 绑到的 `{slot}` 值会传给 `ns2_file`，
  所以两边文件名的槽位自然对齐；
- `ps5_save` 参与匹配时按**子串**匹配（Garlic 目录名带 `sdimg_sce_bu_` 前缀）；
- 匹配按"两边真实存在的文件"枚举：NS2 有 `data000.bin` / `data00-1.bin`，
  PS5 也有同名文件 → 自动生成两条映射；
- `optional` 会应用到展开出来的每一条映射。

### 子目录：一条规则覆盖"每个存档一个文件夹"

`ns2_file` 允许带目录。NS2 存档里的子目录会被递归枚举（深度 4），返回的是**相对路径**，
例如 `SystemData/data.save`。HITMAN 就是这种结构：

```
PS5                                  NS2
sdimg_SystemData/{index,data}.save   SystemData/{index,data}.save
sdimg_LocalProfile/{index,data}.save LocalProfile/{index,data}.save
sdimg_QuickSave0/{index,data}.save   QuickSave0/{index,data}.save
```

一条规则就能覆盖全部六个文件：

```json
{"ps5_save": "sdimg_{save}", "ps5_file": "{file}",
 "ns2_file": "{save}/{file}", "converter": "raw"}
```

`sdimg_SystemData` 让 `{save}` 绑到 `SystemData`，随后要求 NS2 侧存在
`SystemData/data.save`；文件夹名对不上就不会误配。

### 实现（`app/source/pattern.c`）

模式先切成「字面量段 + 占位符」记号，然后回溯匹配：每个占位符先尝试最长的捕获，
放不下再缩短；同名标记已绑定时必须逐字相等。步数上限 20000 步，避免病态模式卡住机器。
匹配失败时绑定表原样回滚，调用方可以继续试下一个候选文件。

### 限制

- 占位符规则靠**两边已有的文件**推导配对。首次同步（NS2 还没有文件）匹配不到，
  日志会写 `rule ... matched nothing in these saves`；先让游戏在 NS2 上存一次档即可；
- 一个 PS5 文件只配一个 NS2 文件（同名多匹配时取第一条）；
- 展开后的映射总数上限 16（`SYNC_MAX_FILES`）。

---

## 4. 规则自动建议工具（设计稿，尚未实现）

目标：把"加一个游戏"的门槛从**会写 C / 会读十六进制**降到**把两个导出目录丢给脚本**。

### 4.1 为什么放在 PC 端

| 选项 | 评价 |
|---|---|
| PC 端 Python 脚本（采用） | 不依赖 devkitPro；能读任意目录；不增加 NRO 体积；贡献者不需要编译环境 |
| NRO 内置 | 只有两边都挂载时才有数据；C 里写评分逻辑成本高；只能覆盖"用户自己机器上的游戏" |

先做 PC 端；等评分逻辑被验证过，再考虑在 NRO 里做"当前配对 → 存为档案"（见 4.6）。

### 4.2 输入

```
python tools/suggest_profile.py \
    --ps5  <PS5 存档目录>        # Garlic 网页端导出的 sdimg_sce_bu_* 或整个 PPSAxxxxx 目录
    --ns2  <NS2 存档目录>        # JKSV / 本程序 backup/ 里那份导出
    --ps5-title PPSA01556 \
    --ns2-title 0400C76024710000 \
    [--name-en "PRAGMATA"] [--name-zh "虚实万象"] \
    [--write  <profiles.json>]   # 不给就只打印，不写文件
```

### 4.3 算法

1. **清点**：递归列两边文件（相对路径、大小、前 4 KiB 头）。
2. **分类**每个文件：
   - `GVAS` 魔数 → `gvas` 候选；
   - `DSSS` 且 `flags != 0` → `encrypted`，**直接标红**（RE Engine 类存档，写不出来，只能报告）；
   - 首个非空白字节是 `{` 或 `[` → `json` 候选；
   - 其余 → `binary` 候选。
3. **打分配对**（同尺寸分桶加速，不做全量 O(n²)）：

   | 证据 | 分值 |
   |---|---|
   | 文件名完全相同 | +50 |
   | 去掉扩展名/大小写后相同 | +30 |
   | GVAS 类名字符串相同（如 `/Script/XX.YY`） | +60 |
   | JSON 顶层键集合 Jaccard 相似度 | 最多 +40 |
   | 体积差 ≤ 1% | +10 |
   | 一个是设置/选项类名字样（`setting`/`option`/`config`） | 强制 `optional: true` |

4. **GVAS 深检**：两边都找到类名后，计算 `marker` 偏移；把源侧 `[marker..]` 的
   哈希与目标侧同段比较：
   - 完全相同 → 规则标记为 **verified**（说明两边确实只差平台头）；
   - 不同但长度接近 → 标记 **needs-trial**（可能要更深的结构转换）。
5. **贪心指派**：按分数从高到低取边，每个文件只用一次，低于阈值的边丢弃。
6. **占位符归并**：如果 ≥2 条规则的文件名存在"共同前缀 + 数字段 + 共同后缀"
   （例如 `data000.bin` / `data001.bin`），自动改写成一条 `{slot}` 规则。
7. **输出**：
   - 标准输出的 `profiles.json` 片段（`schema: 2`，每条规则带 `converter`）；
   - 一份 `report.txt`：配上了什么、哪些文件没配上、哪些是 `DSSS` 加密、
     哪些是 `needs-trial`、以及"请在真机上用备份验证"的提醒。

### 4.4 安全与默认值

- **默认只打印，不落盘**：写文件必须显式 `--write`，并且会先打印新旧差异；
- 从不连接主机、从不写入存档，只读目录；
- 未配上的文件永远列出来，不静默丢弃；
- 检测到 `DSSS` 加密时仍然生成档案骨架，但把该文件标成 `unsupported`，让程序运行时照旧拒绝而不是误写。

### 4.5 验收方式

- `tests/fixtures/profiles_suggest/` 放合成样本（一对 GVAS、一对 JSON、一对 raw、
  一对 DSSS），断言生成的 JSON 与期望文件逐字一致；
- `--check --profile profiles.json` 模式：拿现有档案重新跑一遍，报告与真实文件表的漂移（新增/改名/消失），
  用于仓库定期自检。

### 4.6 后续（NRO 内）

`sync_run` 里两边本来就都挂载着，等 PC 端评分规则稳定后，可以在配对页加一个
「存为档案」：把本次成功同步的映射（`FileMap` 已是具体文件名）写进 `profiles.json`，
`converter` 用本次实际使用的那个。这一步能让"用户自己发现的新游戏"直接进档案库，
是众包闭环的最后一环。

---

## 5. 新增游戏检查清单

1. Garlic 网页端挂载并导出 PS5 存档 → 记 `title_id`（`ps5_title`）与 `save_name`（`ps5_save` 子串）；
2. JKSV / 本程序备份导出 NS2 存档 → 记 Application ID（`ns2_title`）与文件名；
3. 判断类型：只有平台头不同 → `gvas`；整份 JSON → `json`；字节同构 → `raw`；
4. `gvas` 需要 `marker`：在两边文件里搜 `/Script/` 后面的类名，确认两端一致；
5. 先写进 `profiles.json`，**用备份 + 确认页验证一次**，确认游戏能读档、进度正常；
6. 通过后到仓库提 PR / issue，附上档案条目与验证结果（存档本体不用上传）。
