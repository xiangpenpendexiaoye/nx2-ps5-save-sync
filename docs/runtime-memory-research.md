# 两种可能突破 RE Engine NS2 加密的方向（调研结论）

用户提出两个方向：①运行时读游戏内存拿 key/id；②GitHub 上找现成项目。以下是调研结果。

## 方向一：运行时从游戏进程内存获取参数（部分可行，但有关键限制）

### kaiHEN 确实提供"读游戏内存"的 API

`kaiHEN` 官方文档（`libkaihen/PLUGINS.md`、`ro/README.md`）明确说明：

- `kaihenOpenProcessMemoryService()` → 打开 `ro:dmnt` 服务（类似 Atmosphère 的 `dmnt:cht`）；
- `kaihenGetApplicationProcess(ro, pid, &handle)` → 拿到运行中游戏的进程 handle（需要配置
  `[modules] attach = 1`，默认关闭）；
- `kaihenQueryApplicationMemory()` / `kaihenReadApplicationMemory()` / `kaihenWriteApplicationMemory()`
  → 查询/读写游戏进程内存，最多 `KAIHEN_APPLICATION_READ_MAX` 字节。

`kaihen.h` 里的 API 声明在 `ro:dmnt`，符合 "cheat engine" 的用法。Switch 2 的 SVC 里也有
`svcReadDebugProcessMemory`(0x6A)、`svcMapProcessMemory`(0x74) 等，但普通 homebrew 受 NPDM
权限限制，kaiHEN 的 `ro:dmnt` 正是绕过这一限制的官方途径。

### 致命限制：读不到 heap

文档反复强调：

> "They reach the game's code and data, **not its heap**, which the kernel does not let RO map"
> "Heap memory is not available: `svcMapProcessMemory` needs the state flag `CanMapProcess`,
> which heap (Normal) memory does not have"

而 PRAGMATA / RE9 的 Mandarin-like 密钥、seed、用户 ID 这类运行时参数，几乎一定在
**heap**（动态分配）上。可执行文件的 `.rodata`（静态常量）可读，但前面反汇编 NS2 `main`
已证实：**Mandarin 的 ElGamal/RSA/SplitMix64 常量根本不在 NS2 版二进制里**
（见 `mandarin-encryption-findings.md` 第 9 节），所以静态段也没东西可扫。

### 唯一可能读到 heap 的办法：把模块注入游戏内部运行

文档说："a module that runs **inside the game** uses the heap directly"。也就是写一个
运行在游戏进程内的 kaiHEN 模块（mod/cheat module），在它自己的进程里直接读 heap。
但这需要：
1. 让 kaiHEN 把模块加载进游戏进程（有 `kaihenAttachProcess` / JIT / NRO 加载机制）；
2. 知道要读什么（密钥在 heap 里的位置/结构未知，得先逆向游戏逻辑）；
3. 把读到的参数传出来给 NRO（进程间通信）。

**结论**：技术上不是完全不可能，但这是"逆向游戏运行时"级别的工程，远超出本项目的范围。
而且即便拿到 key，还要在本项目的 NRO 里复刻整套 NS2 加密算法（前面证明它不是 Mandarin），
工作量再翻一倍。**不建议在本项目内实现**。

## 方向二：GitHub 上现成项目调研

### 已调研

| 项目 | 用途 | 能否解决 NS2 加密 |
| --- | --- | --- |
| [MandarinJuice](https://github.com/mi5hmash/MandarinJuice) | 解密/重签 PC 平台 Mandarin 存档（支持 PRAGMATA / RE9） | ❌ 实测无法解析 NS2 样本（`docs/mandarinjuice-test.md`） |
| [ree-save-editor](https://github.com/kvasszn/ree-save-editor) | RE 引擎存档编辑器 | ❌ 它的 Mandarin 常量在 NS2 版里不存在 |
| [AnyPS5](https://github.com/boykopovar/AnyPS5) | PS5 存档管理/PS4 传输挂载 | ❌ 只做 PS5 侧，不涉及 NS2 加密 |
| [kaiHEN](https://github.com/ouncebrew/kaihen) | NS2 homebrew 环境 + `ro:dmnt` 进程内存 API | ⚠️ 能读代码/数据段，读不到 heap，见方向一 |

### 跨平台游戏 ID / 存档匹配

- GitHub 跨平台存档转换器多是**单游戏专用**（例如 FF X HD、各类 Pokémon converter），
  没有"PS5/PC/NS2/NS 通用 title-id ↔ 存档映射数据库"这种项目。
- 本项目的 `profiles.json`（PS5 title id ⇄ NS2 application id ⇄ 文件映射）已经是这类映射的
  实际实现；可扩展为在线 profile 库（已在 README「下一步」里）。

### 搜索覆盖范围

用 GitHub API 搜过 `RE Engine save decrypt switch`、`switch save converter cross platform`、
`switch 2 process memory read homebrew` 等关键词：直接相关的 RE Engine + Switch 2 加密解密项目
**不存在**（`total_count: 0` 或只有单游戏转换器）。这与前面"两大工具都不支持、NS2 二进制里没有
公开算法常量"的证据一致：**NS2 平台的 RE Engine 加密目前没有被公开工具破解**。

## 综合建议

1. **本项目维持现状**：对 `DSSS + flags!=0` 的存档写入前拒绝，PRAGMATA/RE9 明确标注不支持；
   这是正确且安全的（避免毁档）。
2. **不要再投入破解 NS2 加密**：需要"注入游戏模块读 heap + 逆向未知算法 + NRO 里复刻"三重工作，
   成本极高且成功率低。
3. **把精力放在可扩展的已支持路径**：UE4/GVAS（剑星已双向验证）、JSON 字段合并（双人成行）、
   以及 profile 在线库 —— 这些能真正帮助用户同步更多游戏。
4. 如果将来社区破解了 NS2 加密，只需在 `sync.c` 加一个解密/加密层，本项目架构已支持
   （`mapping` + 逐文件处理 + 备份机制都在）。

## 附：kaiHEN 相关文档链接

- [kaiHEN native plugins（ro:dmnt 读游戏内存）](https://github.com/ouncebrew/kaihen/blob/main/libkaihen/PLUGINS.md)
- [kaiHEN RO service（内存读写的精确限制）](https://github.com/ouncebrew/kaihen/blob/main/ro/README.md)
- [Switchbrew SVC 列表（svcReadDebugProcessMemory 等）](https://switchbrew.org/wiki/SVC)
