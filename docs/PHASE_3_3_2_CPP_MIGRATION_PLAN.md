# Phase 3.3.2 — C++ 迁移实施计划（冻结后修订）

日期：2026-11-23  
上级决策：[ARCHITECTURE_DECISION_FULL_CPP.md](ARCHITECTURE_DECISION_FULL_CPP.md)  
总路线：[FULL_CPP_ROADMAP.md](FULL_CPP_ROADMAP.md)  
Python 映射：[PYTHON_FUNCTIONAL_INVENTORY_AND_MAPPING.md](PYTHON_FUNCTIONAL_INVENTORY_AND_MAPPING.md)  
Python 退出门槛：[PYTHON_RETIREMENT_ACCEPTANCE_CHECKLIST.md](PYTHON_RETIREMENT_ACCEPTANCE_CHECKLIST.md)

> 本文件是实施计划，不代表代码、测试、CMake、workflow 或 GitHub 已修改。  
> `PYTHON_FEATURE_DEVELOPMENT: FROZEN` 从本决策起立即生效。

## 1. 目标

把当前 Python 的 Schema v2 生成、文件验证、ZIP 构建/验证、Trusted Validator、Trusted Pipeline 和 CommunityIndex 生成能力迁移到 C++，并让 Windows GUI、Windows CLI、Linux Trusted 工具共用同一套 C++ Core。

必须保持：

- 不替换 legacy Phase 0 `BuildSubmissionJson`；
- 不破坏 legacy v1；
- 不修改已冻结 Schema v2 协议；
- 不破坏官方更新链路；
- 不在客户端放入长期高权限 Token/App 私钥；
- Python 在 C++ 接管并通过退出验收前保留；
- Python 不做新功能，只做迁移必需修复/测试/交叉验证。

## 2. 当前状态

| 项目 | 状态 | 说明 |
|---|---|---|
| 3.3.2-A 审计 | COMPLETE | 已有审计报告 |
| C++ Schema v2 Core | IMPLEMENTED（3.3.2-B） | `community_submission_v2.*` + 独立测试；未接 CLI/UI |
| C++ 文件验证 v2 | IMPLEMENTED（core） | NFC/NFKC/casefold、路径、CSV/BLK、limits、SHA |
| C++ ZIP Builder | IMPLEMENTED（stored） | `community_package_v2.*`；Python validator 已验证 |
| C++ Package Validator | IMPLEMENTED | C++ verifier；可读取 Python deflated ZIP |
| C++/Python 交叉验证 | IMPLEMENTED（Windows） | 路径向量、JSON、package、Git 正/负向已交叉 |
| C++ CLI/GUI v2 | NOT_IMPLEMENTED | 新 UI 只扫描；旧 UI/CLI v1 |
| C++ Trusted Validator | PARTIAL（Windows Git-object） | Python validator 仍生产使用；Linux/CI 未验证 |
| C++ Trusted Pipeline | NOT_IMPLEMENTED | Actions 仍调用 Python `pipeline.py` |
| C++ CommunityIndex Generator | NOT_IMPLEMENTED | Python `index_builder.py` |
| Python 生产依赖 | ACTIVE | 未切换 |
| Linux C++ 构建 | NOT_VERIFIED | 当前 CMake 为 Windows/MSVC |

## 3. 阶段顺序（修订）

```text
3.3.2-A 现状审计                     COMPLETE
3.3.2-B C++ Schema v2 Core           COMPLETE（core/test；未接入）
3.3.2-C C++ 文件验证                 COMPLETE（core/test）
3.3.2-D C++ ZIP Builder/Validator    COMPLETE（core/test）
3.3.2-E C++/Python 交叉验证          COMPLETE（Windows 路径/JSON/package/Git）
3.3.2-F C++ CLI/GUI v2 适配          PARTIAL（CLI 已实现；GUI 未接入）
3.3.3 C++ Trusted Validator          PARTIAL（Windows Git-object；Linux/CI 未完成）
3.3.4 C++ Trusted Pipeline           PARTIAL（Windows C++ pipeline；Actions 未切换）
3.3.5 签名与防回滚                   NOT_IMPLEMENTED
3.3.6 C++ CommunityDownloadService   NOT_IMPLEMENTED
Phase 4 C++ 投稿链路正式验收         NOT_IMPLEMENTED
Phase 5 审核状态/作者跟踪            NOT_IMPLEMENTED
Phase 6 C++ Packaging/Release        NOT_IMPLEMENTED
Phase 7 客户端 CommunityIndex 集成   NOT_IMPLEMENTED
Phase 8 安全审计/上线                NOT_IMPLEMENTED
```

## 4. 3.3.2-B：C++ Schema v2 Core

### 4.1 已新增模块（3.3.2-B）

```text
cpp/src/community_submission_v2.h
cpp/src/community_submission_v2.cpp
cpp/src/community_submission_v2_test.cpp
CMake target: WTCNUP-CommunitySubmissionV2Test
```

UUID 与便携 SHA-256 暂时封装在 v2 core 内；后续可提取到 portable Core。
本阶段未新增 CLI/UI 接入。

不修改：

```text
community.h 的 legacy SubmissionMetadata
community.cpp 的 BuildSubmissionJson
CommunityClient::SubmitFolder 的 v1 行为
```

### 4.2 数据模型

```cpp
struct SubmissionMetadataV2 {
    std::wstring author_name;
    std::wstring github_user;
    std::optional<std::wstring> project_id;
    std::wstring project_name;
    std::wstring game_version;
    std::wstring translation_version;
    std::wstring channel;       // stable/beta
    std::wstring changelog;     // required, may be empty
    std::wstring created_at;    // RFC3339 UTC
    std::wstring submission_uid; // UUID v4 lowercase
};
```

文件列表复用 `ScanResult` / `SubmissionFile`，但 v2 层必须独立执行字段/路径/Unicode 规则。

### 4.3 接口

```cpp
std::wstring GenerateSubmissionUidV4();
Json BuildSubmissionJsonV2(
    const SubmissionMetadataV2& metadata,
    const ScanResult& verified_scan);
bool ValidateSubmissionV2Local(
    const SubmissionMetadataV2& metadata,
    const ScanResult& verified_scan,
    SubmissionV2Error* error);
```

输出字段严格为：

```text
schema_version=2
submission_uid
author_name
github_user
project_id（省略或 null）
project_name
game_version
translation_version
channel
changelog
created_at
file_count
total_size
files[path,size,sha256]
```

不得输出 legacy `id/work_name/notes/submitted_at/status/pr_number`。

### 4.4 字段规则

- `schema_version` 必须整数 2；
- UUID v4 小写；
- `author_name` ≤100；
- `github_user` GitHub login；
- `project_id` 省略或 null，或 `[a-z0-9][a-z0-9-]{0,63}`；
- `project_name` ≤200；
- `game_version`/`translation_version` ≤100；
- `channel` 仅 stable/beta；
- `changelog` 必须存在，≤10000，可空；
- `created_at` RFC3339 UTC Z；
- `file_count` 1..300，且等于 files 长度；
- `total_size` 0..50 MiB，且等于实际总和；
- 文件 path/size/sha256 来自实际扫描，不接受 UI 声明。

### 4.5 UUID/branch

```text
submission_uid = UUID v4 小写
branch = wtcnup/submission-<submission_uid>
directory = submissions/<submission_uid>/
```

旧 v1 的 16 hex fingerprint branch 保留，不改写、不自动迁移。

### 4.6 限制值

以协议为准，不以 `CommunityConfig` 放宽：

```text
MAX_FILES = 300
MAX_FILE  = 10 MiB
MAX_TOTAL = 50 MiB
CSV_MAX_COLUMNS = 4096
PATH_MAX_UTF16 = 240
SEGMENT_MAX_UTF16 = 120
DEPTH_MAX = 10
```

## 5. 3.3.2-C：C++ 文件验证

必须覆盖 Python 当前规则：

- 扩展名仅 `.csv`/`.blk`；
- NFC 路径；NFKC + casefold 碰撞；
- 重复路径、路径前缀冲突；
- 路径穿越/绝对路径/反斜线/盘符/空段/保留名/尾点尾空格；
- CSV：`,`/`;`、至少 2 列、列数一致、空字段行、≤4096 列、UTF-8、NUL/控制字符、引号闭合；
- BLK：非空、UTF-8、NUL/控制字符；
- 文件数 1..300、单文件 ≤10 MiB、总 ≤50 MiB；
- SHA256 与实际字节一致；
- 符号链接/reparse point/special file 拒绝；
- 归档/PE 魔数拒绝；
- 文件集合与声明一一对应。

现有 C++ 扫描器已有大部分防护，但 **NFC/NFKC/casefold 未实现**；v2 Core 必须在进入上传前补齐。不得删除现有扫描器防护。

## 6. 3.3.2-D：C++ ZIP Builder 与 Package Validator

### 6.1 目标

迁移 Python：

```text
build_submission_zip.py
validate_package.py
```

### 6.2 Builder 要求

- 固定 ZIP 布局：

```text
submission.json
manifest.json
files/...
```

- manifest 包含 UID、文件清单、size、sha256、file_count、total_size；
- 文件排序、确定性时间戳/属性；
- 不允许路径穿越、额外包装目录、symlink/special mode；
- 不允许通过扩展名/魔数绕过白名单；
- ZIP 输出 SHA256/size 可复算。

### 6.3 Validator 要求

- 独立于 Builder 实现/测试样本；
- 校验 ZIP 条目路径、数量、大小、内容与 manifest；
- 校验 SHA256；
- 拒绝重复路径、路径穿越、symlink、特殊条目；
- 拒绝 ZIP 内未声明文件/缺失文件；
- 拒绝不一致的 file_count/total_size；
- 不执行任何文件。

### 6.4 重要约束

不能仅用 Builder 生成的包证明 Validator 正确；必须使用独立 fixture、手工构造的恶意 ZIP、跨实现样本。

## 7. 3.3.2-E：C++/Python 交叉验证

Python 仅作为临时 oracle：

```text
C++ builder/validator -> result_cpp
Python validator      -> result_py
compare:
  accept/reject
  error code / field
  path normalization
  CSV/BLK boundary
  file count/size limits
  ZIP content/manifest
  SHA256
```

规则：

- 协议和已确认规则优先于旧实现；
- 不简单复制 Python 潜在缺陷；
- 差异逐项记录、分类、修复；
- Python 不得新增功能来“迁就” C++；
- C++ 修复不得改变冻结协议。

## 8. 3.3.2-F：C++ CLI 与 GUI v2 适配

### CLI

新增独立：

```text
--v2-dry-run
```

- 只扫描/生成/打印 v2；
- 不联网、不创建 PR；
- 保留 v1 `--dry-run/--submit` 行为。

### GUI

- 新投稿页调用 C++ Core v2 builder；
- 校验失败不得进入上传；
- 不自动猜测 channel/project_id/changelog；
- 不自动把 v2 降级为 v1；
- 真实 GitHub 投稿仍留到 Phase 4。

## 9. 3.3.3：C++ Trusted Validator

要求：

- 独立 C++ CLI；
- Windows 本地 + Linux runner 构建/运行；
- 与 GUI/CLI 共享 Core；
- 只读取不可信数据，不执行 PR 文件/脚本；
- 不访问不必要 Secrets；
- 独立重算 SHA256/size；
- 稳定机器可读错误；
- 错误不泄漏 Token/完整用户路径/原始内容；
- 与 Python oracle 对齐后切换 Required Check。

## 10. 3.3.4：C++ Trusted Pipeline

要求：

- 可信来源读取投稿；
- 重新验证；
- C++ ZIP Builder；
- SHA256/size；
- 正式发布元数据；
- CommunityIndex 输入；
- GitHub Actions 只调度 C++；
- 不再调用 Python 业务脚本。

## 11. 后续阶段

按 [FULL_CPP_ROADMAP.md](FULL_CPP_ROADMAP.md)：

```text
3.3.5 签名/防回滚
3.3.6 CommunityDownloadService
Phase 4 投稿链正式验收
Phase 5 审核状态/作者跟踪
Phase 6 Packaging/Release
Phase 7 客户端 CommunityIndex
Phase 8 安全审计/上线
```

## 12. 测试矩阵

| # | 测试 | B | C | D | E | F |
|---:|---|---|---|---|---|---|
| 1 | 正常 CSV | ✓ | ✓ | ✓ | ✓ | ✓ |
| 2 | 正常 BLK | ✓ | ✓ | ✓ | ✓ | ✓ |
| 3 | 逗号 CSV | ✓ | ✓ | ✓ | ✓ | ✓ |
| 4 | 分号 CSV | ✓ | ✓ | ✓ | ✓ | ✓ |
| 5 | 空字段 | ✓ | ✓ | ✓ | ✓ | ✓ |
| 6 | 空 changelog | ✓ | — | — | ✓ | ✓ |
| 7 | project_id 缺失 | ✓ | — | — | ✓ | ✓ |
| 8 | project_id null | ✓ | — | — | ✓ | ✓ |
| 9 | stable | ✓ | — | — | ✓ | ✓ |
| 10 | beta | ✓ | — | — | ✓ | ✓ |
| 11 | 非法 channel | ✓ | — | — | ✓ | ✓ |
| 12 | 大写扩展名 | — | ✓ | ✓ | ✓ | ✓ |
| 13 | 双重扩展名 | — | ✓ | ✓ | ✓ | ✓ |
| 14 | 不支持扩展名 | — | ✓ | ✓ | ✓ | ✓ |
| 15 | 空 BLK | — | ✓ | ✓ | ✓ | ✓ |
| 16 | 非 UTF-8 | — | ✓ | ✓ | ✓ | ✓ |
| 17 | NUL/控制字符 | — | ✓ | ✓ | ✓ | ✓ |
| 18 | CSV 列数不一致 | — | ✓ | ✓ | ✓ | ✓ |
| 19 | >4096 列 | — | ✓ | ✓ | ✓ | ✓ |
| 20 | SHA 不匹配 | ✓ | ✓ | ✓ | ✓ | ✓ |
| 21 | size 不匹配 | ✓ | ✓ | ✓ | ✓ | ✓ |
| 22 | file_count 不匹配 | ✓ | ✓ | ✓ | ✓ | ✓ |
| 23 | total_size 不匹配 | ✓ | ✓ | ✓ | ✓ | ✓ |
| 24 | 路径穿越 | — | ✓ | ✓ | ✓ | ✓ |
| 25 | 重复路径 | — | ✓ | ✓ | ✓ | ✓ |
| 26 | v1 回归 | ✓ | ✓ | ✓ | ✓ | ✓ |
| 27 | NFC | — | ✓ | ✓ | ✓ | ✓ |
| 28 | NFKC/casefold | — | ✓ | ✓ | ✓ | ✓ |
| 29 | UUID/branch | ✓ | — | — | ✓ | ✓ |
| 30 | C++→Python | — | — | ✓ | ✓ | — |

## 13. 验收标准

### 3.3.2-B

- v2 字段/类型/枚举/长度/可选字段正确；
- UUID v4 正确；
- 文件元数据来自实际扫描；
- legacy v1 golden 不变；
- C++ unit PASS。

**实际结果（2026-11-23）：**

```text
Windows Release build: PASS
WTCNUP-CommunitySubmissionV2Test: PASS (70 checks)
WTCNUP-CommunityPackageV2Test: PASS (18 checks)
WTCNUP-CommunityV2VectorsTest: PASS (25 shared checks)
C++ JSON -> Python schema_v2: PASS
C++ package -> Python validate_package: PASS
Python package -> C++ package verifier: PASS
C++ Git-object validator -> Python validate_v2 (positive): PASS
C++ and Python both reject invalid Git fixture: PASS
C++ Trusted Pipeline -> Python validate_package: PASS
WTCNUP-CommunityV2Cli commands: path/package/git/pipeline PASS
WTCNUP-CommunityTest --self-test: PASS
Full CMake build: PASS
Linux build: NOT_VERIFIED（无 Linux 编译器；CMake 仍为 Windows/MSVC）
```

### 3.3.2-C

- 路径/Unicode/CSV/BLK/限制全部覆盖；
- 现有 C++ 扫描器防护未削弱；
- 与共享规则一致。

### 3.3.2-D

- ZIP Builder 合法/确定性；
- Package Validator 独立样本 PASS；
- 恶意 ZIP 被拒绝。

### 3.3.2-E

- 共享向量一致；
- 差异有记录和结论；
- 不改变冻结协议。

### 3.3.2-F

- CLI v2 dry-run 不联网；
- GUI v2 预览不进入上传；
- v1 路径保留。

### 3.3.3/3.3.4

- Windows/Linux 构建/运行；
- 不执行不可信代码；
- 不依赖 Python 业务；
- 端到端可信流水线 PASS。

## 14. 本轮状态

```text
3.3.2-A: COMPLETE
3.3.2-B: COMPLETE（C++ core + unit tests）
3.3.2-C: COMPLETE（v2 file/path/Unicode/CSV/BLK）
3.3.2-D: COMPLETE（stored ZIP builder + package verifier）
3.3.2-E: COMPLETE（Windows path/JSON/package/Git cross）
3.3.2-F: PARTIAL（CLI + GUI v2 登录/提交已接入；真实 GitHub 未验收）
3.3.3: PARTIAL（Windows Git-object validator; Linux/CI pending）
3.3.4: PARTIAL（Windows C++ pipeline; Actions pending）
Windows build: PASS
Legacy v1 self-test: PASS
Linux build: NOT_VERIFIED
Python feature development: FROZEN
```

本轮新增/修改：

```text
cpp/src/community_submission_v2.h
cpp/src/community_submission_v2.cpp
cpp/src/community_submission_v2_test.cpp
cpp/src/community_package_v2.h
cpp/src/community_package_v2.cpp
cpp/src/community_package_v2_test.cpp
cpp/src/community_git_v2.h
cpp/src/community_git_v2.cpp
cpp/src/community_git_v2_test.cpp
cpp/src/community_pipeline_v2.h
cpp/src/community_pipeline_v2.cpp
cpp/src/community_pipeline_v2_test.cpp
cpp/src/community_v2_cli.cpp
cpp/src/community_v2_vectors_test.cpp
cpp/src/zip.h (add raw_name for ZIP security audit)
cpp/src/zip.cpp (populate raw_name)
cpp/CMakeLists.txt (new test/CLI targets)
```

未修改 legacy `BuildSubmissionJson`、`CommunityClient::SubmitFolder`、旧 UI/CLI、Python 文件、Schema 或 GitHub workflow。
