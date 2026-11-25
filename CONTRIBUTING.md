# 贡献指南

感谢你为 WTCNUP 做贡献。

## 构建

要求 Windows 10/11 x64、Visual Studio 2022+（C++ 桌面开发负载）和 CMake 3.25+。

```powershell
cmake -S cpp -B cpp/build
cmake --build cpp/build --config Release --target WTCNUP
```

产物为 `cpp/build/WTCNUP.exe`。

## 代码结构

- `cpp/src/`：C++ 客户端、核心库、发布工具和测试；
- `assets/`：程序图标和内嵌字体；
- `docs/`：架构、发布和安全文档；
- `.github/workflows/`：投稿验证、审核打包和正式发布流水线。

安全相关逻辑（ZIP 校验、覆盖安装、受保护路径、社区索引验签、发布绑定）修改时，请同时关注对应测试和文档。

## 提交与 PR

- 一个 PR 聚焦一件事，说明改了什么、为什么、如何验证；
- 新增功能请补相应 C++ 测试；
- 不要提交 `cpp/build/` 和 `artifacts/` 下的本地产物。

## 发布

正式社区包只能通过审核后的 PR 合并和受保护发布流程进入 `approved-packages`。不要绕过审核、签名和 Release 校验。
