# HITMAN World of Assassination: why the sync refused (2026-12-13)

用户实测：PS5 侧 HITMAN 3 / World of Assassination ⇄ NS2 侧同名游戏，同步失败。
本文件记录从主机侧能查到的全部证据和结论。

## 1. 现场数据（只读采集）

工具：`tools/fetch_ns2.py`（FTP，sdmc）、`tools/ps5_probe.py`（Garlic HTTP 8082）、
`tools/inspect_glacier_save.py`（存档结构）。

### PS5 侧：`PPSA16388`（title_name = HITMAN 3）

`/api/saves` 里这台机器有 5 条该 title 的记录，其中 2 条是备份副本（`backup=true`）：

| idx | save_name | 类型 |
|---|---|---|
| 152 | `sdimg_SystemData` | 正式 |
| 153 | `sdimg_LocalProfile` | 正式 |
| 156 | `sdimg_QuickSave0` | 正式 |
| 154 | `sdimg_sce_bu_LocalProfile` | 备份，程序会跳过 |
| 155 | `sdimg_sce_bu_SystemData` | 备份，程序会跳过 |

每个正式存档里都只有两个数据文件（另有 `sce_sys/*` 元数据，程序会跳过）：

| 存档 | index.save | data.save |
|---|---|---|
| SystemData | 436 B | 1 892 B |
| LocalProfile | 442 B | 648 B |
| QuickSave0 | 1 068 299 B | 334 078 B |

格式（`tools/inspect_glacier_save.py` 输出）：

- `index.save` 未压缩，开头 `03 00 00 00 01 0f 00 00 80` 紧跟 `SSaveGameHeader`、
  `SSaveGameMetaData`、`ESaveType_SystemData` / `ESaveType_LocalProfile` 等类型名；
- `data.save` 是 **zlib** 流（`78 5e`），解压后是 Glacier 的对象流
  （`SUIOptionsSaveData`、`ZDynamicObject`、`ZVariant`、`GamePersistentData` …）。

结论：HITMAN 不是 UE4/GVAS，**`gvas` 转换器无从下手**；能用的只有 `raw`（或以后的专用转换器）。

### NS2 侧

- `sdmc:/ps5savesync/backup/` 下只有三个 title：`0400341027E14000`（剑星）、
  `0400C76024710000`（PRAGMATA）、`0400D5302788C000`（双人成行）。
  **没有 HITMAN 的备份目录**；
- `sdmc:/ps5savesync/work/PPSA16388/` 下有三个空目录
  （`sdimg_LocalProfile`、`sdimg_QuickSave0`、`sdimg_SystemData`），是
  `ps5_collect_gvas()` 探类名时建的（它下载到 `probe.tmp` 读完就删）。

## 2. 卡在哪一步

`sync_run()` 的顺序是：列 PS5 存档 → 找/建 NS2 存档容器 → DSSS 加密检查 →
**建映射** → 全量备份 → 逐文件同步。

- `work/PPSA16388/*` 三个目录存在 ⇒ `ps5_collect_gvas()` 跑过 ⇒ 已经走到「建映射」；
- 没有备份目录 ⇒ **没有走到备份**，也就是映射阶段就失败退出了，**一个字节都没写进存档**。

映射阶段的口径（`mapping_detect()`）：

1. 先比 GVAS 类名 —— HITMAN 两边都不是 GVAS，`ps5_count = 0`，跳过；
2. 再退化为「PS5 与 NS2 **同名文件**配对」—— 需要 NS2 存档根目录里存在
   与 PS5 侧同名（`index.save` / `data.save`）的普通文件；
3. 都不成立时报「两个存档没有可匹配的文件（需要为这个游戏添加档案）」。

所以失败只有三种可能，而且都落在 NS2 侧：

| # | 情况 | 说明 |
|---|---|---|
| A | NS2 上没有这个游戏的存档（没装 / 没玩过 / 云版本） | pull 会新建空容器，容器里 0 个文件 → 无法配对 |
| B | NS2 存档的文件名与 PS5 不同 | 同名配对失效 |
| C | NS2 存档把文件放在**子目录**里 | 见下，本程序现在看不见 |

### 已知代码缺口：NS2 存档只认根目录

`nx_collect_files()`（`sync.c`）只 `opendir(NX_DEVICE ":/")` 并只取 `S_ISREG`，
`nx_read_file()`/`nx_write_file()` 也只拼根路径。也就是说 **NS2 存档里的子目录
对程序完全不可见**：列不出、读不到、也写不进。剑星、PRAGMATA、双人成行的文件都在根目录，
所以这个缺口一直没暴露。

## 3. 取证时发现的问题（已修）

`ps5savesync.log` 每次启动用 `fopen(..., "wb")` 覆盖，**上一次失败的那份日志会被下次
启动直接冲掉**，导致这次无法回看 HITMAN 那一次的完整记录（程序在失败时会打印两边所有
文件名和文件头，本来正好是排查所需）。现在改成：启动时把旧日志改名成
`ps5savesync.prev.log` 再新建，失败证据不会丢。

同时补了两条日志：`Switch 2 save <title id>: <size>`、`Switch 2 save files (<n>) of <title id>:`
—— 一看就知道 NS2 侧到底是「0 个文件」还是「文件名对不上」。

## 4. 结论（2026-12-13 补充：已定案）

用户用 JKSV 导出 NS2 侧存档后真相清楚了 —— **就是上文的情况 C**：

```
LocalProfile/index.save    455      QuickSave0/index.save  467475     SystemData/index.save   449
LocalProfile/data.save     978      QuickSave0/data.save   358217     SystemData/data.save   2077
```

NS2 侧把每个存档放在**子目录**里（`LocalProfile/`、`QuickSave0/`、`SystemData/`），
而程序当时只列存档根目录，于是看到 **0 个文件** → 映射建不起来 → 报「两个存档没有可匹配的文件」。

顺带确定了 NS2 标题 ID：JKSV 导出的 `.nx_save_meta.bin` 里偏移 5 处的 u64（小端）是
`0x04006CC0223D2000` —— 与程序封面缓存里的 `ns2_04006CC0223D2000.raw` 一致。

### 两边是同一种容器

`tools/compare_glacier_pair.py` 对比结果（三个存档都一样）：

| 检查 | 结果 |
|---|---|
| `index.save` 前 8 字节 | 完全一致（`03 00 00 00 01 0f 00 00` + `SSaveGameHeader`） |
| `data.save` | 两边都是 zlib（`78 5e`），解压后都是 Glacier 对象流 |
| 类型名表 | 结构一致，差异只来自内容不同（选项/进度/关卡不同） |

所以 HITMAN 的规则用 `raw` 成对复制，档案是：

```json
{"id":"hitman-woa","ps5_title":"PPSA16388","ns2_title":"04006CC0223D2000",
 "files":[{"ps5_save":"sdimg_{save}","ps5_file":"{file}",
           "ns2_file":"{save}/{file}","converter":"raw"}]}
```

一条规则覆盖 3 个存档 × 2 个文件；PS5 的 `sdimg_SystemData` 绑出 `save=SystemData`，
再要求 NS2 侧存在 `SystemData/data.save`，两边自然对齐。

## 5. 本次随之修掉的东西

1. **NS2 存档支持子目录**（根因修复）：`nx_collect_files()` 改为递归（深度 4），
   返回相对路径；`nx_write_file()` 写嵌套文件时自动创建父目录；
   NS2 备份/恢复保持目录结构（`util_list_files()` 递归枚举）；
   同名配对改为按**文件名**匹配，并用 NS2 子目录名作为「属于哪个 PS5 存档」的提示。
2. **PS5 侧也备份了**：上传前把即将被覆盖的 PS5 原文件存到
   `sdmc:/ps5savesync/backup/ps5/<PS5标题ID>/<时间戳>/<存档名>/`（每个游戏留 10 份）。
3. 日志保留上一份（`ps5savesync.prev.log`），并在日志里打印 NS2 标题 ID 与文件数。

## 6. 验证结果

`raw` 成对复制已在真机上验证通过（用户实测，"功能没有问题"），因此 HITMAN 的档案从
「实验性」升级为「已验证」，随 v0.10.1 一起发布。

如果以后遇到某个游戏的 `index.save` 带平台/账号字段导致游戏不认，方向就是从这个头做换头
（类似 GVAS 的做法），而不是整份字节复制。

