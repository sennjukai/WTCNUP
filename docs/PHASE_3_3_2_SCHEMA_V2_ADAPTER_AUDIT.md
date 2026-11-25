# WTCNUP Phase 3.3.2 — Schema v2 投稿适配器审计与实施方案

日期：2026-11-23  
性质：只读审计 + 设计；本轮不修改源码、测试、CMake、Schema、workflow 或 GitHub。

状态：

```text
IMPLEMENTED
PARTIALLY_IMPLEMENTED
NOT_IMPLEMENTED
NOT_VERIFIED
```

## 1. 当前实现状态

| 项目 | 状态 | 结论 |
|---|---|---|
| C++ 投稿数据结构 | PARTIALLY_IMPLEMENTED | 只有 Phase 0 遗留字段 |
| C++ `BuildSubmissionJson` | IMPLEMENTED（legacy） | 输出 Phase 0 形状，不是 v2 |
| C++ v2 数据结构 | NOT_IMPLEMENTED | `community.h` 无 v2 类型 |
| C++ v2 JSON builder | NOT_IMPLEMENTED | 无 `BuildSubmissionJsonV2` |
| C++ 文件扫描/扩展名/CSV/BLK | PARTIALLY_IMPLEMENTED | 已有较完整 v1 扫描器，但缺 v2 NFC/Unicode 路径规则 |
| C++ SHA256/size/数量和总大小 | IMPLEMENTED | `ScanSubmissionFolder` + upload 复检 |
| Python v2 校验器/流水线 | IMPLEMENTED | `cpp/tools/community-phase2/submissions` |
| C++ 与 Python v2 互操作 | NOT_IMPLEMENTED | 字段、UID、branch 均不兼容 |
| 新版 UI 投稿入口 | PARTIALLY_IMPLEMENTED | 只扫描；提交按钮仍禁用 |
| 旧版 UI/CLI 投稿 | IMPLEMENTED（legacy v1） | 仍会走 Phase 0 `BuildSubmissionJson` |
| CommunityIndex 在线服务 | IMPLEMENTED（上一阶段） | 与投稿 v2 无直接可复用 Schema |
| 真实 GitHub v2 投稿验收 | NOT_VERIFIED | 本轮不联网、不创建 PR |

### 1.1 当前测试执行结果

```text
C++ WTCNUP-CommunityTest --self-test：PASS
  - 路径/扩展名/双重扩展名/大写扩展名
  - 分号 CSV、单列拒绝
  - BLK 内容、改名 ZIP 魔数拒绝

Python test_schema_v2：24 tests OK
Python test_validate_package：11 tests OK
```

以下测试在当前环境 **NOT_VERIFIED**：

```text
test_pipeline
test_validator_v2
test_validator
```

失败原因是测试调用 `git` 时 `FileNotFoundError`，不是协议断言失败；本轮不安装/修改环境。  
不得把上述未运行成功的测试描述为通过。

## 2. 相关源文件清单

### C++ 投稿/扫描

```text
cpp/src/community.h
cpp/src/community.cpp
cpp/src/community_cli.cpp
cpp/src/community_ui.cpp
cpp/src/ui.cpp
cpp/src/common.h
cpp/src/common.cpp
```

### Python v2 权威实现

```text
cpp/tools/community-phase2/submissions/schemas/submission.v2.schema.json
cpp/tools/community-phase2/submissions/schemas/manifest.v2.schema.json
cpp/tools/community-phase2/submissions/tools/validator/schema_v2.py
cpp/tools/community-phase2/submissions/tools/validator/validate_v2.py
cpp/tools/community-phase2/submissions/tools/validator/validate_package.py
cpp/tools/community-phase2/submissions/tools/pipeline.py
cpp/tools/community-phase2/submissions/tools/build_submission_zip.py
cpp/tools/community-phase2/submissions/tests/test_schema_v2.py
cpp/tools/community-phase2/submissions/tests/test_validate_package.py
```

### 相关但不可直接复用的模块

```text
cpp/src/community_index.h/.cpp
cpp/src/community_index_adapter.h/.cpp
cpp/src/community_install_plan.h/.cpp
cpp/src/community_config_bridge.h/.cpp
cpp/src/community_page.h/.cpp
```

## 3. v1 数据生成调用链

### 3.1 旧 UI / CLI 的实际链路

```text
community_ui.cpp
  MetadataFromUi()
  SubmitFolder()
        ↓
CommunityClient::SubmitFolder()
        ↓
ScanSubmissionFolder()
        ↓
BuildSubmissionJson()        // legacy v1
        ↓
CreateBlobText(submission.dump(true))
        ↓
Git Tree / Commit / Pull Request
```

CLI：

```text
community_cli.cpp
  --scan          -> ScanSubmissionFolder
  --dry-run       -> BuildSubmissionJson（只预览）
  --submit        -> CommunityClient::SubmitFolder（再次 Build）
  --self-test     -> Scan + BuildSubmissionJson 字段检查
```

Mock：

```text
community_mock_test.cpp
  CommunityClient::SubmitFolder()
        ↓
BuildSubmissionJson()
```

### 3.2 新版 UI

```text
ui.cpp AppWindow::ScanSubmissionDraft()
  -> ScanSubmissionFolder()
  -> 只填充 draft.file_names / scan_summary

kButtonSubmitFinal：
  "提交功能将在 Phase 3.3 接入"
  break;  // 不构建 JSON，不联网
```

因此新版 UI 目前没有调用 `BuildSubmissionJson`，也没有 v2 数据入口。旧 `community_ui.cpp` 仍被编译，存在 legacy 投稿路径。

### 3.3 `BuildSubmissionJson` 当前字段

实际输出：

```text
schema_version: 1
id: SUB-PENDING 或 SUB-...
github_user
author_name
work_name
game_version
translation_version
notes
file_count
total_size
submitted_at
status: pending
pr_number: null
files[path,size,sha256]
```

问题：

1. 这不是 v2；
2. 它也不是当前 `schemas/submission.schema.json` 的 v1 字段形状（schema 使用 `submission_uid/project_name/changelog/created_at`，且 `additionalProperties=false`）；
3. 因此它是 **Phase 0 legacy 形状**，既不能提交到 v2 流水线，也不能依赖当前 v1 JSON Schema 校验。

### 3.4 UID / branch 不兼容

`CommunityClient::SubmitFolder` 当前：

```text
uid = SHA256(fingerprint).substr(0,16)
branch = wtcnup/submission-<16 hex>
submission_dir = submissions/<16 hex>/
```

v2 要求：

```text
submission_uid = 标准 UUID v4（小写）
branch = wtcnup/submission-<UUID v4>
submission_dir = submissions/<UUID v4>/
```

因此即使只把 JSON 改成 v2，当前 branch/UID 生成仍然不满足 v2 校验。

## 4. 当前已有的可复用模块

### 4.1 可复用

- `ScanSubmissionFolder` 的文件遍历、数量/总大小限制、SHA-256 计算；
- `IsSafeSubmissionPath` 的绝对路径、`..`、盘符、保留名、深度、双重扩展名检查；
- `ValidateCsvContent` / `ValidateBlkContent` 的内容校验（CSV 逗号/分号、至少两列、列数一致、UTF-8、NUL/控制字符、BLK 非空）；
- `HasArchiveOrExecutableSignature` 的 ZIP/RAR/7z/GZIP/PE 魔数防御；
- `SubmissionFile` 的 `relative_path/full_path/size/sha256`；
- `Json` 序列化、`Sha256File`、`Sha256Hex`、`NowIsoUtc`；
- upload 阶段的“扫描后文件变化”复检；
- Python v2 `schema_v2.py`、`validate_v2.py`、`pipeline.py` 作为权威校验 oracle。

### 4.2 不应直接修改/替换

```text
BuildSubmissionJson
SubmissionMetadata
CommunityClient::SubmitFolder
community_ui.cpp
community_cli.cpp 的 v1 输出
ScanSubmissionFolder 的现有行为
```

这些是 legacy 兼容面；v2 应旁路新增，而不是原地替换。

### 4.3 不可复用

- `CommunityIndex` 系列是安装/索引模型，不是投稿 Schema；
- `CommunityPageModel` 是 Mock UI 模型；
- `CommunityConfigBridge` 是安装记录桥，不是投稿。

## 5. 缺失的 v2 功能

1. `SubmissionMetadataV2` 数据结构；
2. `BuildSubmissionJsonV2`；
3. 标准 UUID v4 生成与 branch 命名；
4. `project_id`（省略/null）表示；
5. `channel` stable/beta；
6. 必须有、可为空字符串的 `changelog`；
7. `created_at`（RFC3339 Z）；
8. v2 字段长度/类型/枚举校验；
9. v2 路径 NFC 检查；
10. v2 NFKC/casefold 重复路径与路径前缀冲突检查；
11. v2 错误码和字段级错误信息；
12. v2 单元测试与 C++/Python 交叉测试；
13. v2 上传/PR 接入（后续阶段，不在本次实施）。

## 6. v1/v2 兼容方案

### 6.1 保留 v1

- 不修改 `BuildSubmissionJson`；
- 不修改 `SubmissionMetadata`；
- 不修改 `CommunityClient::SubmitFolder` 的现有 v1 行为；
- 旧 CLI/旧 UI 的 `--dry-run`/`--submit` 继续按原路径运行；
- 增加 v1 golden 回归测试，确保 legacy 输出不变。

### 6.2 新增 v2

- 新增独立 `community_submission_v2.h/.cpp`；
- 新增独立 `SubmissionMetadataV2`；
- 新增 `BuildSubmissionJsonV2`；
- 新增 `ValidateSubmissionV2Local`；
- 新增 UUID v4 生成器；
- 新 UI/CLI 只在明确选择 v2 时调用新接口；
- v2 未通过本地校验前，不允许进入 upload/PR。

### 6.3 不做自动回退

- v1 数据不能自动“升级”为 v2；
- v2 缺字段时不得猜测 `channel`、`project_id`、`changelog`；
- `project_id` 只能显式省略或 null；
- `channel` 必须由用户/调用方明确选择。

## 7. 建议新增的文件和接口

### 7.1 `community_submission_v2.h`

建议：

```cpp
struct SubmissionMetadataV2 {
    std::wstring author_name;
    std::wstring github_user;
    std::optional<std::wstring> project_id;  // 缺省/null 都允许
    std::wstring project_name;
    std::wstring game_version;
    std::wstring translation_version;
    std::wstring channel;                    // stable/beta
    std::wstring changelog;                  // 必须存在，可为空
    std::wstring created_at;                 // RFC3339 Z
    std::wstring submission_uid;             // UUID v4
};

struct SubmissionV2Result {
    Json json;
    std::wstring submission_uid;
    std::vector<SubmissionFile> files;
};

SubmissionV2Result BuildSubmissionJsonV2(
    const SubmissionMetadataV2& metadata,
    const ScanResult& scan);
```

`ScanResult` 直接复用现有 `ScanSubmissionFolder` 的已验证文件。

### 7.2 建议函数

```cpp
std::wstring GenerateSubmissionUidV4();
bool ValidateSubmissionV2Metadata(
    const SubmissionMetadataV2& metadata,
    const ScanResult& scan,
    std::wstring* error_code,
    std::wstring* field_error);
Json BuildSubmissionJsonV2(
    const SubmissionMetadataV2& metadata,
    const ScanResult& scan,
    const std::wstring& submission_uid,
    const std::wstring& created_at);
```

实际命名可根据现有风格调整；关键是不要修改 `community.h` 中的 v1 函数。

### 7.3 错误码建议

```text
COMMUNITY_V2_UID
COMMUNITY_V2_AUTHOR
COMMUNITY_V2_GITHUB_USER
COMMUNITY_V2_PROJECT_ID
COMMUNITY_V2_PROJECT_NAME
COMMUNITY_V2_GAME_VERSION
COMMUNITY_V2_TRANSLATION_VERSION
COMMUNITY_V2_CHANNEL
COMMUNITY_V2_CHANGELOG
COMMUNITY_V2_CREATED_AT
COMMUNITY_V2_FILE_COUNT
COMMUNITY_V2_TOTAL_SIZE
COMMUNITY_V2_PATH
COMMUNITY_V2_EXTENSION
COMMUNITY_V2_CSV
COMMUNITY_V2_BLK
COMMUNITY_V2_HASH
COMMUNITY_V2_SIZE
```

错误信息必须包含字段名/文件路径/原因，但不包含 Token、凭据或原始文件内容。

## 8. 测试矩阵

| # | 测试 | 目标状态 | 当前覆盖 |
|---:|---|---|---|
| 1 | 正常 CSV 投稿 | 待新增 C++ v2 | Python schema 有基础 |
| 2 | 正常 BLK 投稿 | 待新增 C++ v2 | C++ scan 已有 BLK |
| 3 | CSV 逗号分隔 | 待新增 | C++ scan 已有 |
| 4 | CSV 分号分隔 | 待新增 | C++ scan 已有 |
| 5 | CSV 空字段 | 待新增 | Python/C++ 部分 |
| 6 | 空 changelog | 待新增 | Python 已覆盖 |
| 7 | project_id 缺失 | 待新增 | Python 已覆盖 |
| 8 | project_id = null | 待新增 | Python 已覆盖 |
| 9 | stable channel | 待新增 | Python 已覆盖 |
| 10 | beta channel | 待新增 | Python 已覆盖 |
| 11 | 非法 channel | 待新增 | Python 已覆盖 |
| 12 | 大写扩展名 | 待新增 C++ v2 | C++ v1 已有 |
| 13 | 双重扩展名 | 待新增 C++ v2 | C++ v1 已有 |
| 14 | 不支持扩展名 | 待新增 C++ v2 | C++ v1 已有 |
| 15 | 空 BLK | 待新增 | C++ v1 已有 |
| 16 | 非 UTF-8 | 待新增 | C++ v1/Python 已有 |
| 17 | NUL/控制字符 | 待新增 | C++ v1/Python 已有 |
| 18 | CSV 列数不一致 | 待新增 | C++ v1/Python 已有 |
| 19 | CSV 超过 4096 列 | 待新增 | 需补 C++ v2 |
| 20 | SHA256 不匹配 | 待新增 | C++ upload 已有 |
| 21 | size 不匹配 | 待新增 | C++ upload 已有 |
| 22 | file_count 不匹配 | 待新增 | Python 已有 |
| 23 | total_size 不匹配 | 待新增 | Python 已有 |
| 24 | 路径穿越 | 待新增 C++ v2 | C++ v1 已有 |
| 25 | 重复文件路径 | 待新增 C++ v2 | C++ v1 只查小写重复 |
| 26 | v1 回归测试 | 待新增 golden | C++ self-test 仅字段级 |
| 27 | NFC 路径 | 待新增 C++ v2 | Python 已有 |
| 28 | NFKC/casefold 冲突 | 待新增 C++ v2 | Python 已有 |
| 29 | UUID v4 / branch 格式 | 待新增 C++ v2 | Python 已有 |
| 30 | C++→Python 交叉验证 | 待新增 | NOT_IMPLEMENTED |

### 8.1 测试分层

```text
C++ unit:
  BuildSubmissionJsonV2
  metadata/field validation
  UUID v4
  path/list/size/hash consistency
  v1 golden

C++ integration:
  ScanSubmissionFolder -> BuildSubmissionJsonV2
  temp fixture -> JSON -> parse -> assert

Python integration:
  C++-generated submission.json
  schema_v2.validate_metadata
  pipeline / validate_v2 (Git-dependent)
```

### 8.2 v1 回归

- 固定 fixture：一个 CSV、一个 BLK、已知字段；
- 生成 v1 JSON；
- 对动态字段 `submitted_at` 做固定化/通配处理；
- 断言字段集合、`schema_version=1`、`id/work_name/notes/status/pr_number` 不变；
- 不得修改 `BuildSubmissionJson` 的现有输出。

## 9. 潜在安全风险

1. **把 legacy v1 JSON 提交到 v2 仓库**：会被 Python v2 拒绝，或造成不可审核的 PR；必须显式阻断。
2. **C++ 路径未做 NFC 校验**：Python v2 要求 NFC 而非规范化；C++ 当前允许非 NFC。
3. **Unicode casefold/NFKC 冲突**：C++ 只做 `ToLower` 重复检查，无法覆盖全宽/大小写变体；v2 需要 NFKC + casefold。
4. **v2 限制与 config 不一致**：`CommunityConfig.max_files` 可到 3000，而 v2 最大 300；`max_total_bytes` 可超过 50MiB；builder 必须使用 v2 常量，不得信任 config 放宽。
5. **重复计算/竞态**：扫描时计算 SHA；上传前必须复检文件未变化；不能只信任 UI 或客户端提交的 SHA/size。
6. **CSV 跨语言差异**：C++ 自写解析器与 Python `csv.reader` 可能对引号/CRLF/空行有差异；必须有共享向量。
7. **压缩包/可执行魔数**：C++ scan 已有魔数检查；v2 Python validator 侧重内容格式；v2 客户端仍应经过 C++ scan。
8. **路径穿越/符号链接**：C++ scan 拒绝 symlink/reparse point、绝对路径、`..`、盘符；v2 层必须继续使用这条扫描链。
9. **UID/branch 可预测性**：当前 fingerprint 派生 16 hex 不是 UUIDv4；v2 必须生成不可预测 UUIDv4，避免分支冲突/身份混淆。
10. **旧 UI 仍可投稿**：`community_ui.cpp` legacy 路径仍然编译并调用 v1；在 v2 adapter 完成前，不能让用户误以为已使用 v2。
11. **Token/Secret**：v2 builder 只生成 JSON，不应接触 Token；上传阶段继续复用现有凭据边界。
12. **错误信息泄露**：字段错误不得包含 Token、完整用户路径或原始文件内容。

## 10. 分阶段实施计划

### Phase 3.3.2-A（本轮）

只输出审计/设计；不改代码。

### Phase 3.3.2-B（建议下一步）

新增：

```text
cpp/src/community_submission_v2.h
cpp/src/community_submission_v2.cpp
cpp/src/community_submission_v2_test.cpp
CMake test target
```

实现数据结构、UUID、builder、本地校验；不接 UI、不联网。

### Phase 3.3.2-C

C++/Python 交叉测试：

- 生成 C++ v2 fixture；
- Python `schema_v2.validate_metadata` 校验；
- 处理 Unicode/golden 差异。

### Phase 3.3.2-D

在**独立入口**接入预览（不替换 v1）：

- CLI 新增 `--v2-dry-run` 或独立命令；
- UI 新投稿页在 v2 校验通过后才允许后续步骤；
- v1 路径保持默认，直到明确迁移。

### Phase 3.3.2-E

上传/PR 适配（后续，不在本轮）：

- 新 v2 service/flow；
- 不修改 v1 `SubmitFolder`；
- 不把 Token 放入提交数据。

## 11. 验收标准

必须全部满足：

1. v2 builder 输出字段与 `submission.v2.schema.json` 完全一致；
2. `submission_uid` 是标准小写 UUID v4；
3. `project_id` 省略与 null 都能正确表达；
4. `channel` 仅 stable/beta；
5. changelog 存在，允许空字符串；
6. `file_count`/`total_size` 由实际扫描得到，不接受客户端声明；
7. 每个文件 SHA/size 与真实字节一致；
8. 路径 NFC、NFKC/casefold 冲突、穿越、扩展名、双重扩展名全部拒绝；
9. CSV/BLK 与 Python v2 校验结果一致；
10. v1 golden 输出不变；
11. `test_schema_v2`、C++ v2 测试、交叉测试均 PASS；
12. 不修改官方更新路径；
13. 不创建真实 PR/Release（本阶段）。

## 12. 本轮没有修改的内容

本轮只新增本审计文件，未修改：

```text
源代码
测试
CMake
Schema
workflow
Git 分支
GitHub Rulesets / Branch Protection / Secrets / Actions
PR / Release
```

---

`PHASE_3_3_2_AUDIT_STATUS: COMPLETE`
