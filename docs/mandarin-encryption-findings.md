# 追加调查：Mandarin 加密已确认，参数未定（后续验证记录）

> 本节是对前面几节的**更正与补充**。第三节里"负载按 Blowfish 的 8 字节块对齐"、
> "算法是 Blowfish"、"没有游戏密钥不可能转换"等推断，经 [`ree-save-editor`](https://github.com/kvasszn/ree-save-editor)
> 的源码和真机样本重新验证后，已被更精确的事实取代。

## 6. 更正：这是 Mandarin，不是 Blowfish

`ree-save-editor` 的 `src/save/mod.rs` 定义：

```rust
const MANDARIN = 0x10;   // SaveFlags::MANDARIN
const BLOWFISH = 0x1;
```

`src/save/game.rs`：

```
PRAGMATA("Pragmata", 3357650, seeds: (0x3F90D767F13ABE2E, 0x7DA24A9E1479F3D7), calc: |id| id)
Game::PRAGMATA => SaveFlags::MANDARIN
```

所以：
- **`flags=0x10` 就是 MANDARIN 加密**，不是笼统的"加密"，也不是 Blowfish
  （Blowfish 是 RE2/RE3/RE7/RE8 用的，`src/save/crypto/blowfish.rs`）；
- exefs 里的 `SaveEncryptionKeyBlowFish` / `bfEncrypt` / Blowfish P-array 是**引擎里其他用途的通用代码**，
  与 PRAGMATA 存档这层无关；
- 负载熵 8.0 是 **AES-128-OFB** 流加密的结果，8 字节对齐只是分块/填充的巧合。

### Mandarin 算法（`src/save/crypto/mandarin.rs`，全部公开常量）

| 部件 | 实现 |
| --- | --- |
| PRNG | SplitMix64（`ADD=0x9E3779B97F4A7C15`，`MUL1/MUL2` 标准值） |
| 种子 | `seed_for_rsa_rand`、`seed_for_enc_rand`，按游戏区分（`game.rs`） |
| key | `key = game.get_key_from_steamid(id)`，PRAGMATA 的 `calc: \|id\| id`；`README.md` 给出 PS5 上的 `id=526253637` |
| 分块 | 0x4000 为单位，块大小 `(SplitMix64(seed_enc) & 7)+1`；每块前 0x210 字节元数据 |
| 元数据 | 4 对 ElGamal `Pair`（各 2×64 字节）+ 8 字节 cityhash 校验 + 8 字节未知；整体被 SplitMix64 流异或 |
| 数据 | **AES-128-OFB**，key/iv 各 16 字节也由 SplitMix64 生成 |
| 尾部 | 0x80 字节 RSA 整数（模数 n 硬编码，e=65537）+ 8 字节 `decrypted_len` + 4 字节 **murmur3** 全文件哈希 |
| 头部 | `DSSS` + version(2) + flags + 4 字节，数据从对齐到 16 的位置开始 |

README 的 PS5↔PC 迁移表还给出最后一步：PS5 存档需要把 `_RegionHash` 改成 `3208943443`
（字段定义在 `assets/pragmata/rszpragmata.json`）。

**因此"没有游戏密钥不可能转换"不成立**：这些是开源项目里的常量和标准算法，
不需要主机密钥、不需要 PS5/NS2 参与。

## 7. 对真机样本的验证结果

用 `tools/verify_murmur.py` / `verify_mandarin.py` 直接跑之前抓下来的两个 NS2 加密样本：

| 样本 | flags | 尾部 `decrypted_len` | murmur3 校验 | 头部 16 字节 XOR `x0` |
| --- | --- | --- | --- | --- |
| `data00-1.bin`（131,756 B） | 0x10 | 10512 (0x2910) | ✅ 存储 `0x8739edce` = 计算值 | `27e80531c3570b8a…` |
| `data000.bin`（3,070,284 B） | 0x10 | 3000616 (0x2DC928) | ✅ 存储 `0xe316a146` = 计算值 | `2a1bee71cbbc2083…` |

其中 `x0 = R^0x14 mod P`（P/R 是 `util.rs` 里的 ElGamal 常量），第一对元数据的前 8 字节
正好是 `x0[0:8] ^ SplitMix64 掩码` —— **Mandarin 的容器/元数据结构与真机样本逐字段吻合**。

## 8. 仍然未知：NS2 版的参数

用 `tools/find_mandarin_key.c` / `find_mandarin_key64.c` / `joint_mandarin2.c` 做了穷举：

| 搜索 | 结果 |
| --- | --- |
| key ∈ 0..2^32（固定 PC 种子、固定 x0 判据） | 无匹配 |
| key ∈ SteamID64 区间 `0x0110000100000000 + 0..2^32`（GUI 默认暴力范围） | 无匹配 |
| 固定 key=526253637，seed 偏移 ±2^28，双样本联合约束 | 无匹配 |
| st 在已知种子对应中心 ±2^32，双样本联合约束（`st2-st1 = 183*ADD`） | 无匹配 |

另外按 Mandarin 块规则预测的文件长度与实测都对不上（一个多 16380、一个少 14804 字节）。

**结论：NS2 版使用的 `seed_for_enc_rand`（以及 key/id）与 PC/PS5 版不同**，
不是 `0x7DA24A9E1479F3D7` / `526253637`。这两个值应当是编译期常量，
但在已解压的 exefs 里以小端 64 位字面量**未搜到**（可能是 movz/movk 指令立即数，
或来自 pak 内配置）。`appid 3357650`、`regionhash 3208943443` 倒是能在 `main` 里找到。

## 9. 反汇编调查：NS2 版并不是 Mandarin（决定性结论）

按第 9 节路线用 `aarch64-none-elf-objdump` 反汇编了 `main` 的前 8 MB text 段
（`tools/_dis.sh`、`find_splitmix_code2.py`、`check_mandarin_constants.py`、
`characterise_ns2_cipher.py`），结果：

| 检查 | 结果 |
| --- | --- |
| ElGamal P / Q / R（各 32 字节，大小端） | **全部不存在** |
| RSA 模数 n（0x80 字节） | **不存在** |
| SplitMix64 `ADD` / `MUL1` / `MUL2` 作为 64 位字面量 | **不存在** |
| 三个常量的 movz/movk 立即数（忽略 Rd） | 只有 `ADD` 高 16 位 `0x9e37` 有 5 处，但反汇编证实那些是 **murmur3 混合常量**（`0xc2b2ae3d27d4eb4f` 等），不是 SplitMix64 |
| `Mandarin` / `SplitMix` 字符串 | 无 |
| Blowfish P-array | 无（exefs 里的 `bfEncrypt` / `SaveEncryptionKeyBlowFish` 只是 IL2CPP 元数据字符串） |
| ARM64 AES 指令 | `aese`×3、`aesd`×2、`aesmc`×2，另有 1 份 AES S-box（通用加密库，非 Mandarin 规模） |

**结论修正**：`DSSS` + version 2 + `flags=0x10` + 尾部 `decrypted_len` + murmur3 全文件哈希，
是 **RE Engine DSSS v2 容器的通用格式**；`ree-save-editor` 里的 Mandarin 只是
PC/PS5 版对 `flags=0x10` 的一种实现。NS2 版 `main` 里没有 Mandarin 的任何常量，
说明它用的是**另一套加密**（很可能是 Nintendo 平台定制的方案，代码/常量在 pak 或
其它模块里），因此对 NS2 样本套用 `mandarin.decrypt` 从根上就不成立 ——
这解释了第 8 节所有穷举都失败、以及预测长度与实测不符。

所以本项目 README 的表述应回到：**"NS2 端是加密的 DSSS 容器，无法与 PS5 明文互转"**，
但理由要写得更准确：**不是"Mandarin 参数未知"，而是 NS2 版使用与 PC/PS5 不同的加密实现，
且该实现的算法/密钥尚未定位**。`docs/pragmata-re-engine-saves.md` 里
"flags=0x10 = 加密、熵 8.0" 的观测结论仍然正确。

## 10. 若要继续（成本很高，不建议在本项目内做）

1. 用完整反汇编（不只前 8 MB）+ 交叉引用定位 `DSSS` 容器写入函数，追踪
   `flags=0x10` 分支调用的加密例程，识别算法与密钥来源；
2. 检查 pak 内是否有加密配置/常量表（`re_chunk_000.pak` 的 AKPK 文件表本身也需要密钥）；
3. 定位后再评估能否在 NRO 里复刻。

在此之前，PRAGMATA 及同类 RE Engine 游戏仍维持**写入前识别并拒绝**的行为，
避免像早期版本那样覆盖掉存档里的设置/进度。

## 11. Title ID 派生假设的验证

NS2 端 PRAGMATA 的 Title ID 是 **`0400C76024710000`**（PS5 侧为 `PPSA01556`）。
仓库里这个 ID 只出现在文档与调查工具里，代码的内置档案只有剑星
（`PPSA13198` ⇄ `0400341027e14000`），没有为 PRAGMATA 添加 profile。

`tools/check_titleid_key.py` 测试了"加密 key / seed 由 Title ID 派生"的假设：
取 `tid_full`、`tid_low32/high32/low16`、`tid_xor`、`tid_byteswap`、各种移位、
FNV 哈希、PC 版 `appid`/`regionhash`/`ps5_id` 共 15 个 key 候选，
与 6 个 seed 候选（含 PC 种子）组合，共 **90 组**，全部用两个真机样本的
8 字节 PRNG mask 做联合判据 → **0 命中**。

另外在 `main` 的 `0x60b196e` 找到 `0400C76024710000` 的小端 64 位字面量，
但周围 ±4 KB 全是高熵随机数据（压缩/加密内容），不是常量表，不构成线索。

**结论**：NS2 版加密参数不是 Title ID 的简单派生，仍需按第 10 节的路线
（完整反汇编 + 定位 DSSS 写入函数）才能确定。

