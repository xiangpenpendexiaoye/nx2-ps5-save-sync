# RE9（生化危机 9 / RE Requiem）NS2 存档：与 PRAGMATA 同一问题

用户又导出了一份 NS2 存档备份 `1 - 2026-12-12_15-32-50.zip`，内容：

| 文件 | 大小 |
| --- | --- |
| `.nx_save_meta.bin` | 86 |
| `data00-1.bin` | 49,836 |
| `data000.bin` | 132,812 |
| `data001Slot.bin` | 132,812 |

## 结论：是的，完全相同的问题

三个 `data*.bin` 全部是：

```
DSSS + version=2 + flags=0x10 + 高熵负载(7.996~7.999)
+ 尾部 8 字节 decrypted_len + 4 字节 murmur3 全文件哈希（全部校验通过）
```

| 文件 | flags | 熵 | decrypted_len | murmur3 |
| --- | --- | --- | --- | --- |
| `data00-1.bin` | 0x10 | 7.996 | 33632 (0x8360) | ✅ `0xc2a1ab1f` |
| `data000.bin` | 0x10 | 7.998 | 121024 (0x1d8c0) | ✅ `0x4125ba3f` |
| `data001Slot.bin` | 0x10 | 7.999 | 112968 (0x1b948) | ✅ `0x3d54ba38` |

这与 PRAGMATA 的 NS2 存档（`flags=0x10`、熵 8.0、同样的尾部结构）**是同一套 RE Engine
DSSS v2 加密容器**，而 PS5 侧对应存档是 `flags=0x0` 的明文。
所以本工具对 RE9 同样**无法在 NS2 侧写入可用存档**，写入前会识别并拒绝
（`sync_run` 里的加密容器检查），不会假装成功。

## 附带的验证：不是 Mandarin、也不是简单分块

`tools/compare_dsss_samples.py` 把 RE9 与 PRAGMATA 五个样本放在一起比较
「实测加密区长度」与「按 `mandarin.rs` 块规则的预测长度」：

| 样本 | 实测加密区 | Mandarin 预测 | 差值 |
| --- | --- | --- | --- |
| PRAGMATA `data00-1.bin` | 131736 | 115344 | +16392 |
| PRAGMATA `data000.bin` | 3070264 | 3085056 | −14792 |
| RE9 `data00-1.bin` | 49816 | 115344 | −65528 |
| RE9 `data000.bin` | 132792 | 148640 | −15848 |
| RE9 `data001Slot.bin` | 132792 | 115344 | +17448 |

差值没有规律，且 `enc - decrypted_len` 的开销也不是固定值
（RE9 三个文件分别为 +16184 / +11768 / +19824），同样无法用
"每块 0x210 元数据 + 0x80 尾部" 的简单模型解释。

结合 `docs/mandarin-encryption-findings.md` 第 9 节的结论
（NS2 版 `main` 里没有 Mandarin 的任何常量），可以确认：
**这是 RE Engine 在 Switch 2 平台上的一套通用加密**（跨游戏复现），
不是某个游戏专属问题，也不是 PC/PS5 版的 Mandarin。

## 对本项目的意义

- `README.md` 第 12 节「已知不支持：RE Engine（DSSS）存档」应理解为**整类游戏**
  （PRAGMATA、RE9/RE Requiem 等），而不只是 PRAGMATA；
- 现有"写入前检测 `DSSS` + `flags != 0` 并拒绝"的机制对这类游戏都有效，
  能避免早期版本那样覆盖设置/进度；
- 真要支持，需要按 `mandarin-encryption-findings.md` 第 10 节的路线
  定位 NS2 版加密实现（成本很高，不建议在本项目内做）。
