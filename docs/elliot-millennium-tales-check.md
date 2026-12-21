# The Adventures of Elliot: why the sync refused (2026-12-21)

用户把 PS5 与 NS2 的存档各导出一份（`C:\Users\xiaoye\Downloads\PS5.zip` / `NS2.zip`），
反馈同步失败。下面是从这两份导出里能确认的全部事实。

## 1. 双方的文件清单

| 平台 | 存档目录 | 数据文件 | 大小 |
|---|---|---|---|
| PS5 | `sdimg_Game0` | `ue4savegame.dpx.sav` | 403,928 |
| PS5 | `sdimg_Game1` | `ue4savegame.dpx.sav` | 403,928 |
| PS5 | `sdimg_System` | `ue4savegame.dpx.sav` | 4,560 |
| NS2 | – | `Game0` | 402,983 |
| NS2 | – | `Game1` | 402,983 |
| NS2 | – | `System` | 4,976 |

- PS5 侧每个存档目录里还有 `chives.json`（Garlic 自己写的元数据）与 `sce_sys/*`（元数据），
  程序本来就会跳过它们；
- 另有三个 `sdimg_sce_bu_*` 是主机自带的"备份副本"，程序按 `backup` 标记跳过；
- 游戏 ID：PS5 `PPSA32310`，NS2 `0400B6302227E000`（`.nx_save_meta.bin` 解出来的，
  与 switchbrew 的 Switch 2 标题表一致）；标题名 **The Adventures of Elliot: The Millennium Tales**。

## 2. 直接原因：自动配不上（和 HITMAN 加档案之前一模一样）

程序建映射的两条路都走不通：

1. **GVAS 类名**：这个游戏的存档**不是 GVAS** —— 开头是 `SaveDataVer`（11 字节）+ `01`，
   没有 `GVAS` 魔数，也没有 `/Script/...` 类名；`gvas_is_save()` 直接否掉；
2. **同名文件**：PS5 侧的文件名全都是 UE 默认的 `ue4savegame.dpx.sav`，
   NS2 侧叫 `Game0` / `Game1` / `System` —— 一个也对不上；
3. 「两边各只有一个文件」的兜底也不成立（两边各 3 个文件）。

于是映射条数 = 0，程序按设计**在写入前拒绝**（没有备份、没有写入）。
屏幕上就是「两个存档没有可匹配的文件（需要为这个游戏添加档案）」这一类提示。

## 3. 两边其实是同一个容器

| 检查 | PS5 `sdimg_Game0` | NS2 `Game0` |
|---|---|---|
| 开头 54 字节 | 完全相同（`SaveDataVer` + 常量头） | 同 |
| 可打印字符串的偏移 | 400 条里 **340 条落在同一偏移**（如 `AREA_DNG_` @0x1397、`_CAVE0` @0x1a99） | 同 |
| 熵 | 7.95 | 7.96 |
| zlib 压缩比（2 MiB 样本） | 0.958 | 0.957 |
| zlib / gzip / zstd / lz4 帧 | 都没有 | 都没有 |
| 0～192 KiB 与对侧相同字节 | **95%+** | – |
| 232 KiB 以后 | 1% 以下（内容不同） | – |

结论：**同一个格式、同一份结构**，只是两个平台上的存档内容不同（进度不一样），
而且载荷是压缩过的（高熵、字符串只剩片段 `BoolProperty`/`LivingMode::F` 之类），
**没有发现平台专属字段**（没有 PS5/NX/Steam 之类的串）。

所以它属于"两边字节同构"这一类，和 HITMAN 一样可以先试 `raw`（成对原样复制）。

## 4. 已加的内置档案

```json
{
  "id": "elliot-millennium-tales",
  "name_en": "The Adventures of Elliot: The Millennium Tales",
  "name_zh": "冒险家艾略特的千年奇谭",
  "ps5_title": "PPSA32310",
  "ns2_title": "0400B6302227E000",
  "files": [
    {"ps5_save": "sdimg_{slot}", "ps5_file": "ue4savegame.dpx.sav",
     "ns2_file": "{slot}", "converter": "raw"}
  ]
}
```

一条占位符规则覆盖三个槽：`sdimg_Game0 ↔ Game0`、`sdimg_Game1 ↔ Game1`、
`sdimg_System ↔ System`。占位符规则只会展开"两边都真实存在"的文件，所以
玩家只用了 Game0 时不会因为缺 Game1 而失败。

## 5. 顺带修的：内置档案会自动补进用户的 `profiles.json`

以前内置档案只在 `profiles.json` **不存在**时才写出来；用户机器上早就有一份旧的，
新版本加了游戏也不会生效（HITMAN 那次是靠手动上传 `profiles.json` 解决的）。
现在 `profiles_load()` 在读入用户文件后，会把**用户文件里没有的内置游戏补上**
（按 `ps5_title` 判断）。所以装上新 NRO 直接就能选到艾略特。

## 6. 还差最后一步

`raw` 成对复制是否被游戏接受需要真机验证（和 HITMAN 第一次一样）。
测试前程序会先备份整份 NS2 存档，失败可以用「从备份恢复」退回。
