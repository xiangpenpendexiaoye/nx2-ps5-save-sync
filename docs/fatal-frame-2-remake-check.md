# 零 ～红蝶～ REMAKE：为什么同步失败（2026-12-14）

用户实测：PS5 `PPSA32802`（FATAL FRAME II: Crimson Butterfly REMAKE）⇄ NS2
`04005550254B8000`（零 ～红蝶～ REMAKE）同步失败。以下是从主机侧取到的原始数据与结论。

## 1. 日志（`sdmc:/config/ps5savesync/ps5savesync.log`）

```
PS5 reports 253 save(s)
Switch 2 save 04005550254B8000: 385.8 MiB
PS5 save files of PPSA32802:
  [sdimg_SYSTEMSAVEDATA00] sce_sys/param.sfo (2860 bytes)
  [sdimg_SYSTEMSAVEDATA00] sce_sys/keystone (96 bytes)
  [sdimg_SYSTEMSAVEDATA00] sce_sys/icon0.png (418141 bytes)
  [sdimg_SYSTEMSAVEDATA00] APP.BIN (61851784 bytes)
  [sdimg_SAVEDATA00] sce_sys/... 
  [sdimg_SAVEDATA00] APP.BIN (9318760 bytes)
Switch 2 save files (2) of 04005550254B8000:
  SAVEDATA00/SAVEDATA.BIN  head[24]: 57 4c 43 48 52 00 00 00 00 13 12 24 ... (WLCHR...)
  SYSTEMSAVEDATA00/SAVEDATA.BIN  head[24]: 57 4c 53 59 53 00 00 00 00 13 12 24 ... (WLSYS...)
```

失败点是最后那段清单 —— 它只在**映射建不起来**时打印，所以：

- 程序在「建映射」阶段就退出，**没有备份、没有写入**，两边存档都没被动过；
- PS5 侧 3 个正式存档（`sdimg_SYSTEMSAVEDATA00`、`sdimg_SAVEDATA00`，另有 2 个
  `sdimg_sce_bu_*` 系统备份副本被跳过），每个只有一个数据文件 `APP.BIN`；
- NS2 侧是 `SAVEDATA00/SAVEDATA.BIN` 和 `SYSTEMSAVEDATA00/SAVEDATA.BIN`。

## 2. 直接原因：两边文件名完全不同

自动识别只有在**同名文件**（`APP.BIN` ⇄ `SAVEDATA.BIN` 不成立）或 GVAS 类名相同时才配对，
这个游戏两样都不满足，所以映射为 0 → 明确拒绝。

这一层只需要一条档案就能过（PS5 存档目录名 `sdimg_XXX` 与 NS2 子目录名 `XXX` 一一对应）：

```json
{"ps5_save":"sdimg_SYSTEMSAVEDATA00","ps5_file":"APP.BIN",
 "ns2_file":"SYSTEMSAVEDATA00/SAVEDATA.BIN","converter":"raw"}
{"ps5_save":"sdimg_SAVEDATA00","ps5_file":"APP.BIN",
 "ns2_file":"SAVEDATA00/SAVEDATA.BIN","converter":"raw"}
```

## 3. 但 `raw` 也救不了它：PS5 侧是加密的

把两个 PS5 文件下载下来（`tools/ps5_probe.py pull`）后测了三项
（`tools/inspect_save_file.py`、`tools/payload_entropy_test.py`、`tools/find_inflate.py`）：

| 检查 | PS5 `APP.BIN` | 说明 |
|---|---|---|
| 前 8 字节 | `00 13 12 24 00 00 00 00` | 明文头（与 NS2 侧偏移 8 处的 8 字节**完全一致**） |
| 8 字节之后的熵 | **7.998 / 8** | 近似均匀随机 |
| zlib 压缩比（2 MiB 样本） | **1.000** | 完全不可压缩 |
| 对齐 16 字节块 | **65536 / 65536 全不重复** | 没有可重复的块结构 |
| `WLSYS` / `WLCHR` / `GVAS` / `DSSS` | 全部**不存在** | 载荷里没有可识别的容器魔数 |
| 无头 DEFLATE（每 96 个偏移试一次） | 无有效流 | 不是被剥掉 zlib 头的 deflate |

而 NS2 侧的开头是可读结构：

```
57 4c 53 59 53 00 00 00 | 00 13 12 24 00 00 00 00 | 01 00 00 00 00 01 00 00
"WLSYS"                   ← 与 PS5 前 8 字节完全相同 →  后面是明文结构
```

**对齐一下就很清楚**：

```
PS5:  [8 字节明文戳] + [加密/不透明载荷 ...]
NS2:  "WLCHR"/"WLSYS" + [同样的 8 字节明文戳] + [明文载荷 ...]
```

即：两边共享同一个 8 字节戳（说明 Garlic 把 PS5 存档本体的平台加密解开了），
**但游戏自己在 PS5 侧又套了一层**（加密或未公开的编码），NS2 侧没有这层。
所以：

- `raw`（字节复制）会把密文写进 NS2 存档 → 游戏一定读不出来；
- 换头也不行 —— 需要换掉的是**整个载荷**，不是头部；
- 唯一出路是拿到 PS5 侧这层的算法/密钥（或者找到 NS2 侧等价的、能产出该密文的路径）。

## 4. NS2 侧：明文（JKSV 导出确认）

用户用 JKSV 导出后（`/JKSV/04005550254B8000/1 - 2026-12-13_21-31-28.zip`）：

| 存档 | PS5 `APP.BIN` | NS2 `SAVEDATA.BIN` | 差值 |
|---|---|---|---|
| `SAVEDATA00` | 9,318,760 | 9,318,960 | **+200** |
| `SYSTEMSAVEDATA00` | 61,851,784 | 61,851,984 | **+200** |

两个文件都恰好大 200 字节，说明 **NS2 只是多了一层固定头部**（208 字节），载荷长度与 PS5 完全相等
（9,318,752 / 61,851,776）。头部内容可读：

```
57 4c 43 48 52 00 00 00 | 00 13 12 24 00 00 00 00 | 01 00 00 00 00 01 00 00
"WLCHR"                   ← 与 PS5 前 8 字节完全相同
30 31 8e 00             ← 0x008e3130 = 9,318,704（载荷内部的长度字段）
ea 03 00 00             ← 0x03ea = 1002
94 4e f7 24 …           ← 两个 8 字节值（校验/时间戳之类）
```

载荷性质（`tools/entropy_profile.py`、`tools/check_ecb_tail.py`、`tools/compare_save_pair.py`）：

| | PS5 载荷（9,318,752 B） | NS2 载荷（9,318,752 B） |
|---|---|---|
| 熵（整份取多点采样） | **全程 8.00** | 前 ~1.3 MB **4.2–4.7（明文结构）**，其余 **全 0** |
| 尾部 64 字节 | 随机 | **全 00** |
| 与对方相同的字节 | 0.39% | 同 |

也就是说：**NS2 存的是明文结构 + 约 8 MB 的零填充；PS5 存的是同样长度的密文**。
NS2 那 8 MB 的零在 PS5 侧变成了均匀噪声 ⇒ 连填充区都被加密了，整个载荷是一层真加密。

## 5. 为什么"自己解"也不行

想用零填充区反推密钥流（ECB / 固定 IV 流密码的经典机会）也堵死了：

```
PS5 尾段 2 MiB：131,072 个对齐 16 字节块，全部互不相同（0 次重复）
```

说明不是 ECB、也不是固定 IV 的流密码，而是带随机 IV 的分组链模式（CBC/CTR 之类）。
再叠加前面测到的"zlib 比 1.000、无 DEFLATE、无任何容器魔数"，结论只能是：
**PS5 侧是游戏自己的加密，没有算法/密钥无法处理**。

| 方向 | 需要什么 | 可行性 |
|---|---|---|
| PS5 → NS2 | 解密 PS5 载荷 | 需要算法+密钥 |
| NS2 → PS5 | 加密成 PS5 载荷 | 需要算法+密钥 |

两条路都要同一套东西，所以这个标题**暂时无法支持**。

## 6. 现状与下一步

现在的行为是**正确的**：识别不出映射就拒绝，不写入、不破坏存档。

如果以后要啃，按代价排序：

1. **PC（Steam）版存档研究**：Koei Tecmo（KTGL 体系）的存档在 PC 上社区研究较多。
   如果 PC 版与 PS5 版同算法，可能直接给出格式与密钥；也能拿 PC 存档和这两份对照验证。
   这是最省力的一步；
2. **PS5 版 eboot 逆向**：要从 PS5 游戏里取出加解密例程，需要能 dump/解密 PS5 游戏本体，
   成本和之前 NS2 那套 kaiHEN 流程不是一个量级；
3. 短期维持"不支持"：写入前拒绝，README 第 13 节已归档这一类问题。

> 一个有用的副产物：**NS2 侧是明文**，所以一旦拿到算法，目标格式我们是能读懂、能校验的
> （甚至可以直接看结构确认转换是否成功），不像 RE Engine 那边两头都闭。

## 7. 顺手补的诊断

- 失败时的清单会打印每个 NS2 文件的**体积与熵**，一份日志就能判断 NS2 侧是明文还是密文；
- `raw` 复制前会检查源数据：熵 ≥ 7.5 且不是 zlib/gzip/GVAS/DSSS 时，日志会警告
  "`the PS5 file looks encrypted`" —— 下次遇到这类游戏，程序自己会说出原因，不用再人工取证。

