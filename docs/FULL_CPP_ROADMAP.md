# WTCNUP 全面 C++ 化路线图

日期：2026-11-23  
决策：[ARCHITECTURE_DECISION_FULL_CPP.md](ARCHITECTURE_DECISION_FULL_CPP.md)  
实施计划：[PHASE_3_3_2_CPP_MIGRATION_PLAN.md](PHASE_3_3_2_CPP_MIGRATION_PLAN.md)

> 本路线图是阶段排序和门槛的唯一入口；具体模块/测试见迁移计划，Python 退出见验收清单。  
> `PYTHON_FEATURE_DEVELOPMENT: FROZEN` 立即生效。

## 1. 状态图例

```text
DONE             已完成/已验证
IN_PROGRESS      正在实施（当前无）
NOT_STARTED      尚未实施
PARTIAL          部分实现/部分验证
BLOCKED          被外部条件阻塞
```

## 2. 当前状态

```text
C1: DONE
C2: DONE（Required Check PASS；见 C2_FINAL_ACCEPTANCE_AUDIT.md）
Phase 3.3.1: PARTIAL（在线索引服务读侧基础已实现；UI 未接入）
Phase 3.3.2-A: DONE（审计）
Phase 3.3.2-B: DONE（C++ v2 core + 单元测试；未接 CLI/UI）
Phase 3.3.2-C: DONE（v2 core 文件验证）
Phase 3.3.2-D: DONE（ZIP Builder/Package Validator）
Phase 3.3.2-E: DONE（Windows 路径/JSON/package/Git 交叉）
Phase 3.3.2-F: PARTIAL（C++ CLI + GUI v2 登录/提交已接入；真实 GitHub 未验收）
Phase 3.3.3: PARTIAL（Windows Git-object validator；Linux/CI 未完成）
Phase 3.3.4: PARTIAL（Windows C++ pipeline；Actions 未切换）
Phase 3.3.5..Phase 8: NOT_STARTED
Python feature development: FROZEN
Python retirement: NOT_STARTED
```

## 3. Phase 3.3.2 — C++ Schema v2 基础迁移

| 子阶段 | 内容 | 状态 |
|---|---|---|
| 3.3.2-A | 现状审计 | DONE |
| 3.3.2-B | C++ Schema v2 Core | DONE（core/test；未集成） |
| 3.3.2-C | C++ 文件验证 | DONE（core/test） |
| 3.3.2-D | C++ ZIP Builder/Package Validator | DONE（core/test） |
| 3.3.2-E | C++/Python 交叉验证 | DONE（Windows 路径/JSON/package/Git） |
| 3.3.2-F | C++ CLI/GUI v2 适配 | PARTIAL（CLI + GUI 登录/提交；真实 GitHub 未验收） |

### 关键门槛

- B：字段/UUID/路径/元数据 — DONE；
- C：Unicode/路径/CSV/BLK/limits — DONE；
- D：ZIP Builder + 独立 Package Validator — DONE；
- E：共享向量一致性 — DONE（Windows；路径/JSON/package/Git 正负向）；
- F：CLI/GUI 不联网预览 — NOT_STARTED。

## 4. Phase 3.3.3 — C++ Trusted Validator

- C++ CLI validator；
- Windows + Linux 构建/测试；
- 共用 Core；
- 不执行 PR head 代码；
- 最小 Secrets；
- 稳定机器可读错误；
- 切换 Required Check 前双跑。

状态：`PARTIAL`（Windows Git-object CLI 已实现；Linux/CI 未验证）

## 5. Phase 3.3.4 — C++ Trusted Pipeline

- 可信来源读取；
- 重新验证；
- C++ ZIP 构建；
- SHA256/size；
- 发布元数据；
- CommunityIndex 输入；
- GitHub Actions 只编排 C++。

状态：`PARTIAL`（Windows 本地 C++ pipeline 已实现；Actions 未切换）

## 6. Phase 3.3.5 — CommunityIndex 签名与防回滚

- C++ 签名生成/验证；
- 客户端仅公钥；
- 私钥仅受保护发布环境；
- `index_generation` 单调；
- 拒绝无效签名/回滚；
- 密钥轮换；
- 拒绝旧索引静默回退。

状态：`NOT_STARTED`

## 7. Phase 3.3.6 — C++ CommunityDownloadService

- 精确索引解析；
- 精确 release_tag/asset_name；
- SHA256/size 强制校验；
- 下载失败/超时/重试；
- 原子安装/失败回滚；
- 禁止 latest fallback；
- 禁止向任意下载 URL 附加 GitHub Token；
- 与官方更新 source_kind 隔离。

状态：`NOT_STARTED`

## 8. Phase 4 — C++ 投稿链路正式验收

- 投稿持久化；
- 幂等性；
- UUID/branch；
- GitHub PR；
- 失败恢复/重试；
- 网络中断恢复；
- 真实 GitHub 集成；
- 不自动 v2→v1 降级。

状态：`PARTIAL`（C++ v2 `SubmitFolderV2` + loopback mock PASS；真实 GitHub/持久化恢复未验收）

## 9. Phase 5 — 审核状态与作者跟踪

- 投稿状态；
- PR 状态；
- 审核结果；
- 作者历史投稿；
- 项目版本历史；
- 错误/拒绝原因；
- Approved 与 Published 严格区分。

状态：`NOT_STARTED`

## 10. Phase 6 — C++ Trusted Packaging / Release

- 可信复验；
- C++ ZIP Builder；
- SHA256/size；
- Release Asset；
- CommunityIndex 生成；
- 签名；
- release 分支受控更新；
- 禁止 main 整体合并到 release。

状态：`NOT_STARTED`

## 11. Phase 7 — C++ 客户端 CommunityIndex 集成

- 在线目录；
- 项目列表/详情；
- 版本选择；
- stable/beta；
- 更新提示；
- 下载/安装；
- 本地版本记录；
- 缓存/离线状态清晰区分。

状态：`NOT_STARTED`

## 12. Phase 8 — 安全审计与正式上线

- Windows/Linux 构建；
- 端到端回归；
- 权限审计；
- Release 流程审计；
- 签名/防回滚测试；
- 下载/安装安全测试；
- 官方更新回归；
- 文档/上线验收。

状态：`NOT_STARTED`

## 13. 依赖关系

```text
3.3.2-B -> C -> D -> E -> F
3.3.2-F -> 3.3.3 -> 3.3.4
3.3.4 -> 3.3.5 -> 3.3.6
3.3.4 -> Phase 4 -> Phase 5
Phase 5 + 3.3.5 -> Phase 6
3.3.6 + Phase 6 -> Phase 7
Phase 7 -> Phase 8
```

## 14. 不可跳过的门槛

- Python 退出前必须完成 P1–P11（见退出清单）；
- 任何阶段不得用设计文档代替实现；
- 不得把单元测试/C++ 单测当作真实 GitHub 集成；
- 不得在 C++ 未接管前删除 Python；
- 不得修改冻结 Schema v2；
- 不得破坏官方更新；
- 不得在客户端放长期高权限 Token/私钥。

## 15. 当前阻塞/待确认

- Unicode 依赖选择：utf8proc/ICU/其他（需版本锁定）；
- Linux HTTP/TLS 方案；
- ZIP 构建依赖；
- C++ Core/CLI 的 target 结构；
- Python 退役时间表；
- Linux runner 实际构建验证。

这些是实施前置，不是已完成项。

## 16. 本轮状态

```text
ROADMAP_STATUS: COMPLETE
IMPLEMENTATION_STATUS: NOT_STARTED
```

只新增本路线图；未修改代码、测试、CMake、CI 或 GitHub。
