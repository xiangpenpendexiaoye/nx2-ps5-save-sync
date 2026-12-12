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

## 9. 下一步（真正可执行的路线）

1. 用 `objdump` 反汇编 `main`，搜索 `0x3F90D767F13ABE2E` / `0x7DA24A9E1479F3D7`
   对应的 **movz/movk 立即数序列**，或搜索 `Mandarin`/`SplitMix` 相关字符串定位初始化函数，
   找出 NS2 版种子；
2. 或直接运行 `ree-save-editor` 的 GUI/CLI 对 NS2 样本做 **Brute Force SteamID**
   （它支持自定义 base/count；换成 NS2 的种子后即可命中）；
3. 拿到参数后用 `mandarin.decrypt` 的流程解出明文，与 PS5 明文样本比较布局，
   再实现 `encrypt` 写回 —— 这一步完成后 PRAGMATA 才可能真正同步。

**给本项目 README 的结论修正**：PRAGMATA 不能同步的直接原因是
"NS2 侧是 Mandarin 加密容器，且 NS2 版的加密参数尚未确定"，而不是"加密永远无法解开"。
