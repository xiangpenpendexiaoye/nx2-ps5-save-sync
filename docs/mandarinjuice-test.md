# MandarinJuice 实测：无法解析 NS2 版 PRAGMATA / RE9 存档

第三方项目 [`MandarinJuice`](https://github.com/mi5hmash/MandarinJuice)（v1.4.1）声称支持
PRAGMATA 与 RE9 的存档解密，我们用它官方发布的 CLI + Game Profile 对真机样本做了实测，
结论是：**它对 NS2 版存档同样无能为力**。

## 测试环境

- MandarinJuice `v1.4.1` 官方 release：`win-x64_v1.4.1.zip` + `_profiles.zip`
- 本机只有 .NET Core 2.1，故用 `dotnet-install.ps1` 在临时目录装了 .NET 10 runtime（10.0.16）
- Game profiles：`PRAGMATA v1.bin`、`Resident Evil 9 Requiem v1.bin`
- 样本：
  - PRAGMATA NS2 `data00-1.bin`（131,756 B，flags=0x10）
  - RE9 NS2 `data00-1.bin`（49,836 B，flags=0x10）

## 测试结果

### 1. PRAGMATA bruteforce（完整 ID 空间）

```
$ mandarin-juice-cli -m b -g "PRAGMATA v1.bin" -p <输入目录> -q
[0/1] Brute-forcing: data00-1.bin
... 进度跑到 100% ...
[Info] UserID not found.
```

`Core.cs` 确认 bruteforce 是 `Parallel.For(0, uint.MaxValue, ...)`，即**完整 32 位账户 ID 空间**
（约 42.9 亿），并对每个 ID 应用 `ParseVariant` 的 4 种变换：
- 0 → SteamID64
- 1 → `~uintId | 0xFFFFFFFF00000000`
- 2 → `~ulongId`
- 3 → 混淆后的 SteamID（`ObfuscateSteamId`）

所以这覆盖了 PC/Steam/Epic 可能使用的所有 key 形式 —— **没有找到任何可用 key**。

### 2. PRAGMATA decrypt（用文档给出的 id）

```
$ mandarin-juice-cli -m d -g "PRAGMATA v1.bin" -p <输入目录> -u 526253637 -q
[Error] Failed to decrypt the file: Mandarin Data Segment checksum validation failed.
```

用 ree-save-editor README 里 PS5↔PC 迁移给出的 `id=526253637`，以及一个典型 SteamID64，
都报 **"Mandarin Data Segment checksum validation failed"**（段校验失败）—— 说明文件
确实走了解密流程但数据段不匹配，即它不是 MandarinJuice 认识的 Mandarin 格式。

### 3. RE9 bruteforce（完整 ID 空间）

```
$ mandarin-juice-cli -m b -g "Resident Evil 9 Requiem v1.bin" -p <输入目录> -q
... 进度跑到 100% ...
[Info] UserID not found.
```

同样是完整 32 位空间 + 4 种变体，**没有找到 key**。

## 结论

这与 `docs/mandarin-encryption-findings.md` 第 9 节的反汇编结论一致且互相印证：

1. MandarinJuice 实现的是 **Steam/Epic 平台**的 Mandarin DSSS 加密（`PRAGMATA` 与 `RE9`
   在它的支持列表里，但平台列写的是 Steam / Epic）；
2. **Switch 2 / kaiHEN 上的存档用的是另一套加密**，与 PC/PS5 平台的 Mandarin 不兼容：
   - 本地 NS2 样本带有 `flags=0x10`（看起来像 Mandarin flavor），但 key 不在任何标准的
     Steam/Epic ID 空间内，且段校验失败；
   - 反汇编 NS2 `main` 也找不到 Mandarin 的 ElGamal/RSA/SplitMix64 常量；
3. 因此这两款主流第三方工具（ree-save-editor、MandarinJuice）都无法解析 NS2 存档。
   **NS2 存档的加密实现尚未被任何公开工具支持**，本项目的 `DSSS + flags!=0` 写入前拒绝
   机制依然是正确的保护手段。

## 复现命令（工具链）

```powershell
# 1) 临时装 .NET 10 runtime（本机只有 2.1）
Invoke-WebRequest https://dot.net/v1/dotnet-install.ps1 -OutFile dotnet-install.ps1
.\dotnet-install.ps1 -Runtime dotnet -Channel 10.0 -InstallDir .\dotnet -NoPath
$env:DOTNET_ROOT="$PWD\dotnet"; $env:PATH="$PWD\dotnet;$env:PATH"

# 2) 从 GitHub release 下载 CLI + profiles（直连慢，可用 gh-proxy.com 前缀）
# win-x64_v1.4.1.zip + _profiles.zip 解压到同一目录

# 3) bruteforce（完整 32-bit ID 空间，约 2 分钟）
.\mandarin-juice-cli.exe -m b -g "_profiles\PRAGMATA v1.bin" -p <含单个加密文件的目录> -q
.\mandarin-juice-cli.exe -m b -g "_profiles\Resident Evil 9 Requiem v1.bin" -p <目录> -q

# 4) 直接解密（段校验失败）
.\mandarin-juice-cli.exe -m d -g "_profiles\PRAGMATA v1.bin" -p <目录> -u 526253637 -q
```
