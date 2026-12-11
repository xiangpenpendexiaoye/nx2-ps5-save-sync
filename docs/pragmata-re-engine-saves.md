# PRAGMATA / RE Engine `DSSS` 存档调查记录

> 目标：判断 PS5 ↔ Switch 2 的 PRAGMATA 存档能否互转。结论：**当前不能**，下面是全部实测依据，
> 供以后继续时不必重做这段时间的取证。

## 1. 样本

| 来源 | 文件 | 大小 | 说明 |
| --- | --- | --- | --- |
| PS5 `PPSA01556` 槽 `sdimg_SAVESERVICE-LINE-0--1` | `data00-1.bin` | 87,608 | 设置（HDR 等） |
| PS5 `PPSA01556` 槽 `sdimg_SAVESERVICE-LINE-0-0` | `data000.bin` | 1,632,024 | 进度 |
| NS2 `0400C76024710000`（JKSV 备份） | `data00-1.bin` | 131,756 | 设置 |
| NS2 `0400C76024710000`（JKSV 备份） | `data000.bin` | 3,070,284 | 进度 |

PS5 侧其余槽位各只有一个文件：
`30Slot→data030Slot.bin(4892)`、`1Slot→data001Slot.bin(532864)`、`2Slot→data002Slot.bin(1630752)`、
`3Slot→data003Slot.bin(61968)`、`40Slot→data040Slot.bin(3180)`、`41Slot→data041Slot.bin(473736)`、
`42Slot→data042Slot.bin(467552)`。**多槽游戏每个槽一个文件**，按名字匹配时必须遍历全部槽位。

## 2. 容器结构（已完全解析）

```
偏移 0   u32  魔数 "DSSS"
偏移 4   u32  version = 2
偏移 8   u32  flags   0x00 = 明文；0x10 = 负载加密
偏移 12  u32  每次写入都不同（同一文件两次写入：0xaaae4a63 / 0x33179f5e）→ 随机 nonce/IV 种子
偏移 16  ...  负载（加密时长度对齐到 8 字节块）
末尾 4   u32  trailer（每次写入不同）
```

判据：
- 明文样本 `body%8 == 4`，加密样本 `body%8 == 0` → 负载按 **Blowfish 的 8 字节块**对齐。
- 加密样本负载熵 **7.999 / 8.000**（均匀分布），明文样本熵 4.8 / 5.0（大量 0x00）。
- 加密样本中 **0 个重复的 8 字节块**（3 MB ≈ 38 万个块）→ 不是 ECB；CBC/CTR 一类。
- 同一文件两次写入：前 12 字节相同、之后 99.6% 字节不同 → 每次写入带随机 nonce，全文件扩散。

## 3. 加密算法线索（exefs `updates/196608/exefs/main`，96 MB ARM64）

| 证据 | 位置 | 含义 |
| --- | --- | --- |
| 字符串 `SaveEncryptionKeyBlowFish` | 0x467ebfe | 存档加密**密钥是配置项**，算法是 Blowfish |
| 字符串 `bfEncrypt` | 0x46714ef | Blowfish 加密函数名 |
| Blowfish 标准 P-array（π 的十六进制） | 0x483fdd1 | 确有 Blowfish 实现 |
| AES S-box | 0x483fcd1 | 另有 AES 实现（网络/DLC 等，非存档） |
| `setSaveEncry` / `CompressionSave` / `SaveFileDetailTbl` | 0x4642a04 等 | 存档系统的 JS/绑定层命名 |

**密钥不在 exefs 里以明文/常量形式存在**：全文件搜 `0x53535344`（"DSSS"字面）、密钥表均无命中；
`SaveEncryptionKeyBlowFish` 是配置字段名 → 值来自游戏数据。

## 4. 为什么还没拿到密钥

- 游戏数据在 `romfs/re_chunk_000.pak`（13 GB，magic `KPKA`，version 0x0204）。文件表被**加密/打散**：
  最后 64 KB 内没有任何可读路径名（`tools/akpk_probe.py` 可复现），所以不能直接按名字取文件。
- 解 pak 需要这张文件表的密钥（社区工具按作品维护，本作暂无公开资料）。
- 换一条路：在 96 MB 无符号 ARM64 里定位消费该配置字段的代码 → 需要真反汇编 + 数据流追踪，工作量以天计。

## 5. 即使拿到密钥也还不够

明文长度：PS5 `data000.bin` = 1,632,004 字节；NS2 侧密文 3,070,264 字节（对应明文 ≤ 该值）。
两者相差约 1.9 倍 → **PS5 与 Switch 2 的明文序列化布局不同**（大概率 NS2 侧多一份备份副本/额外结构）。
所以完整方案 = 破密钥 + 搞清两种明文布局 + 重新加密写回，风险与工作量都远高于 UE4/GVAS 那条通路。

## 6. 现阶段结论与做法

- 本工具对这类游戏**拒绝写入**并说明原因（v0.6.0 起）：`sync_run` 挂载后读每个文件首 2–4 KB 算熵与 flags，
  加密容器直接中止；确认页事先提示；`从上次备份恢复` 可回滚误写。
- 现场踩过的两个坑（已修）：①多槽游戏只映射第一个匹配槽（把设置文件写坏、进度没动）；
  ②把 PS5 明文塞进 NS2 加密容器 → 游戏丢弃该文件并重置默认设置（HDR 被重置就是这个）。

## 7. 复现用工具

| 工具 | 用途 |
| --- | --- |
| `tools/analyze_dsss.py` | 头部/flags/熵/可打印率/隐藏压缩流检测 |
| `tools/probe_dsss.py` | 拆 header/body/trailer，比较两次写入的扩散程度 |
| `tools/scan_exefs.py` | exefs 里的 DSSS/AES/存档相关字符串与常量 |
| `tools/grep_strings.py` | 按关键字（save/key/blow/crypt…）导出字符串与偏移 |
| `tools/scan_pak.py` | 流式扫大 pak 找关键字（64 MB 分块 + 重叠） |
| `tools/akpk_probe.py` | pak 头部字段、尾部文件表是否可读 |
