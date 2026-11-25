# WTCNUP 架构决策：最终全面 C++ 化

日期：2026-11-23  
决策状态：**ACCEPTED_BY_PROJECT_OWNER**  
规划状态：**COMPLETE**  
实现状态：**NOT_IMPLEMENTED / PARTIALLY_IMPLEMENTED**（见下文，不代表已迁移）  
Python 功能开发：**FROZEN**  
Python 退役：**NOT_STARTED**

## 1. 决策

WTCNUP 正式采用：

```text
方案 B：最终全面 C++ 化
```

目标产品架构：

```text
Windows Desktop Client        C++ / Win32 / Direct2D / DirectWrite
Community CLI / Automation    C++，可在 Linux GitHub Actions 运行
Trusted Validator             C++ CLI
Trusted Packaging Pipeline    C++ CLI
Schema v2 Core                C++ Core Library
CommunityIndex / Download     C++ Core Library
```

Python 只作为迁移期间的临时参照实现和交叉验证 oracle，不再是最终正式产品架构的一部分。现有 Python v2 工具在 C++ 替代完成并通过退出验收前必须保留。

本文件是架构决策与路线图的总入口；Phase 1/Phase 2 中较早的 Python 实现文档降级为历史实现记录，不覆盖本决策。

### 1.1 立即生效的 Python 功能冻结

```text
PYTHON_FEATURE_DEVELOPMENT: FROZEN
CPP_IMPLEMENTATION: ONLY_FORMAL_DEVELOPMENT_DIRECTION
```

从本决策生效起：

- 所有新增功能只在 C++ 实现；
- 不再为 Python 增加新功能、协议规则或 CLI 能力；
- Python 只允许迁移所必需的缺陷修复、测试适配和交叉验证；
- Python 不得成为第二套持续发展的产品实现；
- 不允许 C++/Python 各自演进出不同规则；
- 现有 Python Validator/Builder/Pipeline 在 C++ 接管前保留；
- C++ 完成等价实现、测试和正式 CI 接管后，Python 退出生产链路；
- 不要求删除历史 Python 文件或改写 Git 历史。

Python 功能范围、映射与退出门槛见：

- [PYTHON_FUNCTIONAL_INVENTORY_AND_MAPPING.md](PYTHON_FUNCTIONAL_INVENTORY_AND_MAPPING.md)
- [PYTHON_RETIREMENT_ACCEPTANCE_CHECKLIST.md](PYTHON_RETIREMENT_ACCEPTANCE_CHECKLIST.md)
- [PYTHON_RETIREMENT_PLAN.md](PYTHON_RETIREMENT_PLAN.md)

## 2. 当前真实状态

| 组件 | 状态 | 证据/限制 |
|---|---|---|
| Windows GUI（C++） | PARTIALLY_IMPLEMENTED | `cpp/src/ui.cpp`、`main.cpp` 已有 Win32/D2D 客户端 |
| C++ 官方更新链 | IMPLEMENTED | `update.cpp`、`zip.cpp`、`net.cpp` 现有流程；本决策不改其行为 |
| C++ Community UI | PARTIALLY_IMPLEMENTED | 浏览/详情/我的投稿/设置存在；Community 数据仍 Mock |
| C++ 投稿 CLI | PARTIALLY_IMPLEMENTED | `community_cli.cpp` 存在，但输出 Phase 0 legacy v1 |
| C++ Schema v2 Core | IMPLEMENTED（B core） | `community_submission_v2.*`；独立核心测试；尚未接 CLI/UI |
| C++ 文件验证（v2 等价） | IMPLEMENTED（core） | NFC/NFKC/casefold、路径、CSV/BLK、limits、SHA；legacy 扫描器仍保留 |
| C++ ZIP Builder | IMPLEMENTED（stored ZIP） | `community_package_v2.*`；C++ 生成包经 Python validator 验证 |
| C++ Package Validator | IMPLEMENTED | C++ verifier；可读取 Python 生成的 deflated ZIP |
| C++ Trusted Validator | PARTIALLY_IMPLEMENTED | Windows Git-object CLI 已实现并通过 Python 交叉；Linux/CI 未验证 |
| C++ Trusted Pipeline | PARTIALLY_IMPLEMENTED | Windows C++ Git→package→verify 已实现；Actions 仍调用 Python |
| C++ CommunityIndex 服务 | IMPLEMENTED（读侧基础） | `community_index_service.*`；UI 尚未接入 |
| 签名/防回滚 | NOT_IMPLEMENTED | 无签名生成/验证、无 index_generation 单调检查 |
| C++ Community 下载服务 | NOT_IMPLEMENTED | 无独立 `CommunityDownloadService` |
| Python v2 validator/pipeline | IMPLEMENTED（临时） | `cpp/tools/community-phase2/submissions` |
| C++/Python v2 互操作 | PARTIALLY_IMPLEMENTED | C++/Python 路径向量、JSON、package 和 Git-object 正/负向已交叉验证；pipeline/Linux 未完成 |
| C++ v2 GitHub 投稿 | IMPLEMENTED（loopback） | UI/CLI 已接入 OAuth/Fork/PR；loopback mock PASS；真实 GitHub 未执行 |
| Linux C++ 构建 | NOT_VERIFIED | 当前 CMake 为 Windows/MSVC 目标 |
| C1 | VERIFIED/CLOSED | 既有项目状态 |
| C2 | PASS/CLOSED | `docs/C2_FINAL_ACCEPTANCE_AUDIT.md`，Required Check 已生效 |

### 2.1 Phase 3.3.2-A 已确认事实

- C++ `BuildSubmissionJson` 是 Phase 0 legacy 形状，不是 v2；
- C++ 无 `SubmissionMetadataV2` / `BuildSubmissionJsonV2`；
- Python 已有 v2 定义和验证实现；
- C++ 与 Python v2 尚不能互操作；
- C++ 文件扫描器已有较完整的路径/扩展名/CSV/BLK 安全检查；
- C++ 当前 UID/branch 不是 UUID v4；
- 新 UI 未接入 v2；
- 旧 UI/CLI 仍存在 legacy v1 投稿路径；
- CommunityIndex 与投稿 Schema v2 没有可直接复用的 Schema。

## 3. 目标 C++ 架构

### 3.1 三层边界

```text
┌─────────────────────────────────────────────────────┐
│ Desktop Client (Windows)                            │
│ Win32 / D2D / DWrite / GUI / user interaction       │
└──────────────────────┬──────────────────────────────┘
                       │ uses
┌──────────────────────▼──────────────────────────────┐
│ WTCNUP Core Library (portable C++20)                │
│ Schema v2 / validation / SHA / UUID / UTF / index   │
│ download planning / state / signatures              │
└──────────────────────┬──────────────────────────────┘
                       │ used by
┌──────────────────────▼──────────────────────────────┐
│ CLI + Trusted Automation (Windows/Linux)            │
│ validator / packager / index generator / publisher  │
└─────────────────────────────────────────────────────┘

GitHub Actions: schedules and executes trusted C++ CLI only
```

### 3.2 Core Library 职责

- Schema v2 数据模型与 JSON 序列化；
- `SubmissionMetadataV2`、文件列表、字段校验；
- 文件扫描、路径安全、NFC/NFKC/casefold；
- CSV/BLK 内容验证；
- SHA-256、size、file_count、total_size；
- UUID v4；
- CommunityIndex 读取/解析/签名验证；
- 下载计划与版本状态；
- 不依赖 Win32 GUI、D2D、DWrite。

### 3.3 Desktop Client 职责

- GUI、投稿向导、社区浏览、投稿状态；
- CommunityIndex 查询；
- 下载/安装；
- 设置和本地配置；
- 仅通过 Core Library 使用协议逻辑，不重复实现验证。

### 3.4 CLI / Trusted Automation 职责

- 投稿 JSON 生成；
- Schema v2 本地/对象验证；
- 包构建；
- SHA-256 与元数据复核；
- Trusted Validator；
- CommunityIndex 生成；
- 发布前验证；
- 可由 GitHub Actions 在 Linux runner 调用。

## 4. 依赖方向与复用边界

强制规则：

```text
Core Library 不依赖 GUI
CLI 不依赖 GUI
Desktop 可以依赖 Core
Trusted Validator 不读取/执行 PR 中脚本
官方更新路径与社区路径隔离
```

不得复制实现：

- 不新增第二套 SHA-256；
- 不新增第二套 CSV/BLK 验证；
- 不新增第二套路径规范化；
- 不新增第二套 v2 JSON 字段校验；
- 不把 Python 规则另抄一份而不共享测试向量。

## 5. Python 迁移策略

### 5.1 立即冻结

Python 功能开发**立即冻结**。迁移期只允许：

- Python v2 validator 作为交叉验证 oracle；
- Python pipeline 作为 legacy/Phase 2 行为参照；
- C++ 输出交给 Python 校验；
- C++ 与 Python 使用同一固定测试样本；
- 比较接受/拒绝结果、字段语义、错误码；
- 迁移必需的缺陷修复/测试适配，且必须说明是否改变协议行为。

### 5.2 不允许

- 最终客户端依赖 Python；
- 要求普通用户安装 Python；
- Python 长期作为唯一可信验证器；
- C++/Python 各自发展不同 Schema v2 规则；
- 因迁移修改已冻结协议；
- 新增 Python 功能、协议规则或 CLI 能力；
- 在 C++ 未通过退出验收前删除 Python 文件。

### 5.3 映射与完成定义

完整 Python 功能清单和 C++ 目标模块见
[PYTHON_FUNCTIONAL_INVENTORY_AND_MAPPING.md](PYTHON_FUNCTIONAL_INVENTORY_AND_MAPPING.md)。

退役门槛见：

- [PYTHON_RETIREMENT_PLAN.md](PYTHON_RETIREMENT_PLAN.md)
- [PYTHON_RETIREMENT_ACCEPTANCE_CHECKLIST.md](PYTHON_RETIREMENT_ACCEPTANCE_CHECKLIST.md)

## 6. 跨平台 C++ 要求与风险

目标构建矩阵：

| 环境 | 目标 |
|---|---|
| Windows x64 | Desktop Client + Core + CLI |
| Windows x64 Release | 静态 CRT；不要求用户安装 VC++ 运行库 |
| Ubuntu GitHub Actions | Core + CLI + Trusted Validator/Packager |
| Linux | 不构建 GUI |

### 6.1 当前不可移植依赖

| 当前依赖 | 位置 | 风险 |
|---|---|---|
| WinHTTP | `net.cpp` | Linux 不可用 |
| Win32 文件 API | `common.cpp`、`zip.cpp`、`community.cpp` | Linux 不可用 |
| `MultiByteToWideChar` / `CP_ACP` | `common.cpp`、`zip.cpp`、`community.cpp` | 平台编码差异 |
| Windows Credential Manager | `community.cpp` | 仅客户端凭据层使用 |
| `CoCreateGuid` / Windows UUID | 需新增 | 需跨平台 UUID v4 |
| Win32 reparse point 检查 | `community.cpp` | Linux symlink 语义不同 |
| D2D/DWrite/Win32 GUI | `ui.cpp` | 仅桌面层，不应进入 Core |
| MSVC 专用 flags/静态 CRT | `CMakeLists.txt` | Linux 需独立 target/toolchain |
| `/utf-8`、`/W4`、RC | `CMakeLists.txt` | 不能直接用于 GCC/Clang |
| `BCrypt`/`wincrypt` | `common.cpp` | 需 portable SHA/HMAC/签名适配 |

### 6.2 依赖评估建议（未引入）

不得未经评估直接引入库。建议按以下顺序评估：

1. **Unicode NFC/NFKC/casefold**
   - 当前 C++ 没有实现；Python 使用 Unicode 17.0.0；
   - 候选 `utf8proc`：体积小、C API、支持 NFC/NFKC/casefold；
   - 候选 ICU：功能完整但依赖和体积大；
   - 必须固定库版本和 Unicode 数据版本，并把版本写入共享向量；
   - 不得手写不完整的 Unicode 表。

2. **JSON**
   - 现有 `Json` 可移植性需单独验证；
   - 必须拒绝重复 key、非有限数、超限深度，保持与 v2 oracle 一致；
   - 不建议同时引入第二套 JSON 库导致语义分叉。

3. **SHA-256 / 签名**
   - 优先把现有 SHA-256 提取为 portable core；
   - 签名验证库的选型在 Phase 3.3.5 单独评审；
   - 客户端只持有公钥。

4. **HTTPS/TLS**
   - Windows 保持 WinHTTP；
   - Linux CLI 可评估 libcurl 或项目内受控 HTTP 适配层；
   - 不论实现，必须固定 host、禁用不必要重定向、限制大小/超时。

5. **ZIP**
   - 现有 `zip.cpp` 是读取/解压/校验，不是构建器；
   - 构建器需确定性时间戳、排序、权限、路径校验；
   - 评估 zlib/miniz 等小型 DEFLATE 依赖；
   - 不得把 Python `zipfile` 作为最终生产依赖。

6. **UUID v4**
   - 需要密码学安全随机源；
   - Windows 用系统 CSPRNG，Linux 用 `getrandom`/`/dev/urandom`；
   - 输出小写 UUID v4，固定版本/变体位。

7. **时间**
   - 使用可注入的 UTC clock；
   - 测试中固定时间，避免动态字段破坏 golden；
   - 格式固定 RFC3339 Z。

8. **文件系统**
   - 统一使用 `std::filesystem` + 平台适配；
   - 检查 symlink/reparse point、权限、TOCTOU；
   - 不依赖 Windows 大小写不敏感作为唯一安全边界。

### 6.2.1 能力矩阵

| 能力 | 当前实现 | 候选/方向 | 跨平台限制 | 测试要求 |
|---|---|---|---|---|
| JSON 解析/生成 | 现有自定义 `Json`（`common.*`） | 优先复用，必要时评估成熟库 | 需脱离 Win32；Unicode/重复 key/深度 | 重复 key、非有限数、UTF-8、深嵌套、C++/Python 对照 |
| UUID v4 | 无 v2 生成器；legacy 用 fingerprint | Windows CSPRNG / Linux getrandom | 随机源/版本位/变体位 | 格式、version/variant、唯一性、branch 对照 |
| SHA-256 | 现有 `Sha256` / `Sha256File` | 提取 portable Core | Windows 加密依赖需隔离 | NIST 向量、空/大文件、C++/Python 一致 |
| ZIP 读取 | `zip.cpp` | 保留读取/解压 | 当前含 Win32/CP_ACP | 恶意 ZIP、路径穿越、CRC/size、回归 |
| ZIP 构建 | Python `build_submission_zip.py` | zlib/miniz 评估 | 确定性时间戳/属性/排序 | 独立样本、manifest、SHA、跨平台字节稳定 |
| Unicode NFC/NFKC/casefold | Python `unicodedata`；C++ 无 | utf8proc/ICU 评估 | Unicode 版本差异 | 固定版本向量、非 NFC、全宽/大小写、路径碰撞 |
| 路径规范化 | C++ legacy + Python | 统一 Core + 平台 adapter | Windows/Unix 分隔符/大小写 | 穿越/绝对/保留名/长度/前缀冲突 |
| symlink/reparse | C++ legacy reparse 检查 | `std::filesystem` + 平台 lstat | Windows reparse / Unix symlink | symlink 文件/目录、TOCTOU、特殊文件 |
| RFC3339 UTC | `NowIsoUtc`（`community.cpp`） | portable clock/formatter | 时区/精度 | 固定 clock golden、闰/边界、时区无关 |
| 临时文件/权限 | Win32 文件 API | 安全临时目录抽象 | Windows ACL/Unix mode | 覆盖写、原子替换、权限失败、清理 |
| HTTPS/TLS | WinHTTP | Windows WinHTTP；Linux libcurl/适配层 | TLS/代理/重定向 | 超时、host、状态、重定向、大小限制 |
| 测试/构建 | Windows MSVC only | Core/CLI/GUI targets | GCC/Clang/MSVC | Windows+Linux 双构建、共享向量 |

### 6.3 CMake 目标建议（未来实施，不是本轮）

```text
wtcnup_core          STATIC / portable C++20
wtcnup_cli           console executable / Windows + Linux
wtcnup_validator     console executable / Linux CI
wtcnup_packager      console executable / Linux CI
WTCNUP               WIN32 GUI / Windows only
WTCNUP-*-Test        core/CLI tests
```

平台专用源文件只进入 GUI/Windows 层；Core 不得 include `windows.h`。

## 7. 安全与协议不变量

以下为正式约束，不得在迁移中改变：

- 仅允许 `.csv` / `.blk`；大小写和双重扩展名绕过一律拒绝；
- `changelog` 必须存在，允许空字符串；
- `project_id` 可省略或 null；
- `channel` 仅 stable/beta；
- 不可信投稿数据不执行；
- Trusted Workflow 只用可信代码；
- 不向客户端放置 GitHub App 私钥或长期高权限 Token；
- 保留旧官方更新路径；
- 社区功能使用独立 `source_kind`；
- CommunityIndex 精确绑定 release_tag / asset_name / SHA256 / size；
- 不允许 latest fallback；
- 不允许空 SHA；
- 不允许任意下载 URL 携带 GitHub Token；
- 保持 main/release 双分支；
- 不把 main 整体合并到 release。

## 8. 调整后的路线

完整排序、依赖和验收门槛见 [FULL_CPP_ROADMAP.md](FULL_CPP_ROADMAP.md)。

> 历史审计中出现的旧阶段编号（如把签名/下载放在 3.3.3/3.3.4）只作为历史证据；当前排序以本路线图和 `FULL_CPP_ROADMAP.md` 为准。

### Phase 3.3.2：C++ Schema v2 与迁移基础

```text
3.3.2-A 现状审计                     COMPLETE
3.3.2-B C++ Schema v2 Core           COMPLETE（core/test；未接入）
3.3.2-C C++ 文件验证                 COMPLETE（core/test）
3.3.2-D C++ ZIP Builder/Validator    COMPLETE（core/test）
3.3.2-E C++/Python 交叉验证          COMPLETE（Windows 路径/JSON/package/Git）
3.3.2-F C++ CLI/GUI v2 适配          PARTIAL（CLI 已实现；GUI 未接入）
```

详细计划见 [PHASE_3_3_2_CPP_MIGRATION_PLAN.md](PHASE_3_3_2_CPP_MIGRATION_PLAN.md)。

### Phase 3.3.3：C++ Trusted Validator

- 与 GUI/CLI 共用 Core 验证逻辑；
- Windows 本地构建/测试；
- Linux runner 构建/测试；
- 不执行 PR head 代码；
- 最小 Secrets；
- 稳定机器可读错误。

状态：`PARTIAL`（Windows Git-object 已实现；Linux/CI 未完成）。

### Phase 3.3.4：C++ Trusted Pipeline

- 可信来源读取投稿；
- 重新验证；
- C++ ZIP 构建；
- SHA256/size；
- 正式发布元数据；
- CommunityIndex 输入；
- Actions 只编排 C++ 工具。

状态：`PARTIAL`（Windows 本地 C++ pipeline 已实现；Actions 未切换）。

### Phase 3.3.5：CommunityIndex 签名与防回滚

- C++ 签名生成/验证；
- 客户端仅公钥；
- 私钥只在受保护发布环境；
- `index_generation` 单调；
- 拒绝无效签名/回滚；
- 密钥轮换方案。

### Phase 3.3.6：C++ CommunityDownloadService

- 精确索引解析；
- 精确 release_tag/asset_name；
- SHA256/size 校验；
- 下载失败处理；
- 原子安装/失败回滚；
- 无 latest fallback；
- 不向任意 URL 附加 Token。

### Phase 4：C++ 投稿链路正式验收

- 持久化、幂等、UUID、branch 命名；
- GitHub PR；
- 失败恢复、重试、网络中断恢复；
- 真实 GitHub 集成验收。

状态：`PARTIAL`（C++ v2 Fork/Blob/Tree/Commit/Ref/PR 路径与 loopback mock 已实现；真实 GitHub/持久化恢复未验收）。

### Phase 5：审核状态与作者跟踪

- 投稿/PR 状态；
- 审核结果；
- 作者投稿历史；
- 项目版本历史；
- 错误/拒绝原因。

### Phase 6：C++ Trusted Packaging / Release

- 可信复验；
- C++ ZIP Builder；
- SHA256；
- Release Asset；
- CommunityIndex；
- 签名；
- release 分支受控更新；
- 禁止 main 整体合并到 release。

### Phase 7：C++ 客户端 CommunityIndex 集成

- 在线目录；
- 项目列表/详情；
- 版本选择；
- stable/beta；
- 更新提示；
- 下载/安装/本地版本记录。

### Phase 8：安全审计与正式上线

- 端到端回归；
- Windows/Linux 构建；
- 权限审计；
- Release 流程审计；
- 签名/防回滚测试；
- 下载/安装安全测试；
- 文档与上线验收。

## 9. 当前不能声称完成的事项

- C++ Core Library **作为统一静态库**尚不存在；当前是独立 v2 核心文件；
- C++ v2 metadata builder/local validator 已存在（3.3.2-B）；
- C++ 文件验证、ZIP Builder/Package Validator 已存在（3.3.2-C/D）；
- C++ Git-object validator 和本地 C++ pipeline 已有 Windows 实现/交叉测试；
- Linux runner、Actions 切换、GUI v2 预览尚未完成；
- C++ Trusted Pipeline 已有 Windows 本地实现，但 GitHub Actions 尚未切换；
- C++/Python 全量交叉验证尚未运行；
- Linux 构建尚未验证；
- Python 尚未退出正式链路；
- Phase 3.3.2 已完成 A-E；3.3.2-F 尚未完成；
- 本文件是架构/规划入口，不是完整实现报告。

## 10. 证据

- [PHASE_3_3_2_SCHEMA_V2_ADAPTER_AUDIT.md](PHASE_3_3_2_SCHEMA_V2_ADAPTER_AUDIT.md)
- [PHASE_3_3_1_1_DUAL_BRANCH_ARCHITECTURE_AUDIT.md](PHASE_3_3_1_1_DUAL_BRANCH_ARCHITECTURE_AUDIT.md)
- [C2_FINAL_ACCEPTANCE_AUDIT.md](C2_FINAL_ACCEPTANCE_AUDIT.md)
- [PYTHON_FUNCTIONAL_INVENTORY_AND_MAPPING.md](PYTHON_FUNCTIONAL_INVENTORY_AND_MAPPING.md)
- [PYTHON_RETIREMENT_ACCEPTANCE_CHECKLIST.md](PYTHON_RETIREMENT_ACCEPTANCE_CHECKLIST.md)
- [FULL_CPP_ROADMAP.md](FULL_CPP_ROADMAP.md)
- `cpp/src/community.*`、`community_cli.cpp`、`common.*`、`zip.*`、`net.*`
- `cpp/tools/community-phase2/submissions/`
- `cpp/CMakeLists.txt`
- `cpp/tools/community-phase2/submissions/.github/workflows/validate-submission.yml`

本文件不修改任何源代码、测试、CMake、Schema、workflow 或 GitHub 设置。
