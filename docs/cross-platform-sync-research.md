# 调研：跨平台存档同步项目的架构，以及如何扩大本项目支持范围

用户问题：有没有不同平台之间存档同步的项目？能否学习他们的架构扩大我们的支持范围
（目前只有 UE4/GVAS + JSON 字段合并）？

## 调研到的项目与架构模式

| 项目 | ★ | 架构亮点 | 对本项目的启发 |
| --- | --- | --- | --- |
| [GPSaveConverter](https://github.com/Fr33dan/GPSaveConverter) | 640 | **数据驱动的"文件翻译表"**：每款游戏一个 `RequestedTranslations/<Game>.json`，用正则/命名组描述两边文件名/槽位的映射（`FileTranslation`/`PlainTranslation`/`NamedRegexGroups`）；支持 40+ 游戏；带 `TranslationSuggester` 自动推测规则、`TranslationEditorForm` 可视化编辑、GitHub issue 模板众包新规则 | ★★★ 最值得学：把"游戏特异性"从代码搬到数据文件，社区可贡献 |
| [TombExtract](https://github.com/JulianOzelRose/TombExtract) + [TRR-SaveMaster](https://github.com/JulianOzelRose/TRR-SaveMaster) | 26 / 46 | 同一游戏支持 **PC/PS4/PS5/NS/Android/iOS 六平台**：`Platform` 枚举 + `IsConsole()`/`IsMobile()` 抽象；把"平台差异"放到 `Convert` 步骤，明确要求外部工具（Apollo/Garlic 解密 PS、EdiZon/Goldleaf 导出 NS）先做"提取/解密"，主程序只处理**明文逻辑格式**；TR IV-VI 直接跳过平台转换 | ★★★ 分层：传输/解密层 ↔ 逻辑格式层分离；备份优先（Backup before writing） |
| [save-file-converter](https://github.com/euan-forrester/save-file-converter) | 243 | 面向复古机：.srm/.sav 多格式互转、PSP 存档解密；明确的"格式注册表"按平台分派 | ★★ 格式注册表思想上同我们的 profile |
| [Checkpoint (Cryptorial0 fork)](https://github.com/Cryptorial0/Checkpoint) | 8 | Go 写的通用存档管理器：`scanner.go` 自动发现游戏、`restorer.go` 恢复、`archiver.go` 打包，按平台 adapter（`disk_windows.go`/`restorer_test.go`）；跨平台 migration suite | ★★ 模块化扫描/备份/恢复分离，测试齐全 |
| [gvas-converter](https://github.com/13xforever/gvas-converter) | 76 | 与我们同类的 UE4 转换器，完整的 GVAS 类型系统（UETypes/*Property），可做**结构级编辑**而不只是换头 | ★★ 可作为 GVAS 深度支持的参考 |
| [MandarinJuice](https://github.com/mi5hmash/MandarinJuice) / [ree-save-editor](https://github.com/kvasszn/ree-save-editor) | — | RE Engine Mandarin 加密的 PC 实现（已实测不支持 NS2，见 `mandarinjuice-test.md`） | ★ 已排除 |

## 共同模式（三条）

1. **数据驱动 > 硬编码**：GPSaveConverter 40+ 游戏靠 JSON 规则文件，而不是 40 个 if。
2. **分层**：`外部提取/解密（平台相关）` → `逻辑格式（平台无关）` → `转换/编辑` → `外部写回（平台相关）`。
   各工具通常要求先用别的工具把存档变成明文（Apollo/Garlic/EdiZon），自己只处理明文。
3. **众包 + 反馈闭环**：GPSaveConverter 有 `TranslationSuggester`（根据两边文件表自动建议规则）+
   GitHub issue 模板；TombExtract 明说"不支持的平台请带样本开 issue"。

## 本项目现状对照

我们已经有类似骨架，但不够数据驱动：
- `profiles.json`（内置 `profile.c`）：只有剑星一个游戏，且 `ps5_save`/`ps5_file`/`ns2_file`/`marker` 是
  精确字符串，没有 GPSaveConverter 那种**命名正则/占位符**（`HL-${Save}.sav`、`(?<Save>[0-9]+-[0-9]+)`）；
- 有 GVAS 自动识别（`gvas.c`）、JSON 字段合并（`jsonsave.c`）、同名文件回退、加密容器拒绝；
- 备份/恢复/确认页机制齐全（比多数开源项目更重视安全）。

## 可落地的改进（按收益排序）

### 1. 把 profile 升级为"转换器类型 + 文件规则"（收益最大）✅ 已实现（v0.10.0）

给 `profiles.json` 的每个文件加一个 `converter` 字段（默认 `auto`），让格式分派数据化：

```json
{
  "schema": 2,
  "id": "some-game",
  "ps5_title": "...", "ns2_title": "...",
  "files": [
    {"ps5_save":"...", "ps5_file":"data{slot}.bin", "ns2_file":"data{slot}.bin",
     "converter":"gvas",                    // gvas | json | raw | auto（默认）
     "marker":"/Script/..."}                 // 只有 gvas 需要
  ]
}
```

（最初设想的 `"placeholders": {"${slot}": "[0-9]+"}` 正则约束没有实现：占位符靠两边
真实文件枚举，本来就不需要用户写正则，多写一层只是多一个出错的地方。）

`schema: 2` 的实际字段、`converter` 语义与占位符规则见 **[profile-rules.md](profile-rules.md)**。
`sync.c` 里按 `converter` 分派到 `gvas_convert` / `jsonsave_merge` / 字节复制，显式值不降级。
这样新增游戏只加 JSON，不动 C 代码。

### 2. 增加"文件翻译规则"的命名占位符支持 ✅ 已实现（v0.10.0）

借鉴 `FileTranslation.NamedRegexGroups`：`ps5_file` / `ns2_file` 支持 `{slot}` / `${slot}`，
两边共享同名捕获值（例如 PS5 `data000.bin` ⇄ NS2 `data000.bin`），一个规则覆盖所有槽位。
实现是**通配符匹配**（`app/source/pattern.c`，带回溯与步数上限），不是 POSIX 正则 ——
devkitPro 里没有正则库，而实际需求也不需要。
对我们的价值：多存档槽游戏（PRAGMATA 有 9 槽、双人成行有 3 文件）不用为每个槽写一条规则。

### 3. 加"规则自动建议"工具（众包入口）📋 设计已定，待实现

借鉴 `TranslationSuggester`：PC 端工具读两边文件表（用户从 Garlic 网页 / JKSV 导出），
自动建议 `profiles.json` 条目，用户确认后贡献。详细设计（输入、打分算法、输出、
安全默认值、验收方式、NRO 内后续）见 **[profile-rules.md 第 4 节](profile-rules.md#4-规则自动建议工具设计稿尚未实现)**。
这能把"加游戏"的门槛从"会写 C"降到"会传两个目录"。

### 4. GVAS 深度支持（同 gvas-converter）

当前我们只做"换头"，不做字段级编辑。若某游戏两边 GVAS 的 custom version 集合差异大，
可引入更完整的属性解析（`UEProperty` 类型系统），但成本高，仅当遇到实际需求再做。

### 5. 明确"平台分层"文档与失败提示

像 TombExtract 一样在 README 写清：本工具只处理**明文**游戏存档文件，平台加密/提取由
Garlic（PS5）和 kaiHEN/JKSV（NS2）完成；RE Engine NS2 加密层尚未公开（见 `runtime-memory-research.md`），
遇到时明确拒绝。我们已经这样做了，继续维护即可。

## 结论

- 有成熟项目可学，但**没有通用的"任意游戏任意平台"转换器**——都是"数据驱动规则 + 平台分层"。
- 我们最该做的不是破解新加密，而是**把现有三条转换路径（GVAS/JSON/raw）数据化到 profile 里，
  并引入命名正则与规则建议**，这样扩大支持范围只需贡献 JSON，无需改 NRO。
- RE Engine NS2 加密依旧无解（社区也没有公开工具），继续维持拒绝策略。

## 参考链接

- [GPSaveConverter](https://github.com/Fr33dan/GPSaveConverter)（FileTranslation / PlainTranslation / TranslationSuggester）
- [TombExtract](https://github.com/JulianOzelRose/TombExtract)（六平台转换）
- [TRR-SaveMaster](https://github.com/JulianOzelRose/TRR-SaveMaster)（Platform 枚举抽象）
- [Checkpoint](https://github.com/Cryptorial0/Checkpoint)（scanner/restorer/archiver 模块化）
- [save-file-converter](https://github.com/euan-forrester/save-file-converter)（多格式注册表）
- [gvas-converter](https://github.com/13xforever/gvas-converter)（GVAS 类型系统）
