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

## 4. 现状与下一步选项

现在的行为是**正确的**：识别不出映射就拒绝，不写入、不破坏存档。

要继续推进，按代价排序：

1. **先确认 NS2 侧到底是不是明文**：用 JKSV 导出 零红蝶 的 NS2 存档
   （导出到 `/JKSV/<游戏名>/`），我可以直接读 zip 对比体积与结构。
   如果 NS2 也是不透明数据，那这游戏两头都闭源，直接放弃这条线；
2. **若 NS2 明文、PS5 密文**：需要 PS5 版游戏里的加解密例程。
   PS5 侧要拿到 eboot 并解密，成本高（不同于之前 NS2 那套 kaiHEN 流程）；
3. **旁证路线**：查 PC（Steam）版存档工具。Koei Tecmo 的 KTGL 存档格式在 PC 上已有社区研究，
   若 PC 版与 PS5 版同算法，可能直接给出格式与密钥线索；
4. 短期结论：这个标题先标为**不支持**（和 RE Engine 那批一样，写入前拒绝）。

## 5. 顺手补的诊断

失败时的清单现在还会打印每个 NS2 文件的**体积与熵**（`nx_encrypted_container` 同一套测量），
下次遇到同类问题，一份日志就能判断"NS2 侧是明文还是密文"，不用再猜。
