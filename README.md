# WTCNUP

War Thunder 汉化 Mod 更新器，当前正式实现为原生 C++ Windows 客户端。

当前正式版本：

```text
v1.2.C+
```

正式构建：

```text
artifacts/WTCNUP-v1.2.C+.exe
```

## 当前功能

- 官方汉化更新：从官方 GitHub Release 检查、下载、校验并安装；
- 社区汉化浏览：读取带 Ed25519 签名的 `CommunityIndex.json`；
- 精确 Release 下载：按 tag、asset、大小和 SHA-256 定位并下载；
- 社区安装：支持快照、失败自动回滚和手动回滚；
- 官方汉化安装：清除旧社区汉化记录后安装官方汉化；
- 索引防回滚：拒绝低版本索引和同版本不同内容；
- 原生 Windows 界面，支持游戏目录检测、config.blk 处理、开机自启和日志。

## 构建

要求：

- Windows 10 / 11 x64
- Visual Studio 2022 或更高版本，安装“使用 C++ 的桌面开发”
- CMake 3.25+

```powershell
cmake -S cpp -B cpp/build
cmake --build cpp/build --config Release --target WTCNUP
```

产物：

```text
cpp/build/WTCNUP.exe
```

这是 WIN32 程序，不依赖 Python，也不需要用户安装 VC++ 运行库。

## 目录

```text
cpp/         C++ 客户端、核心库、发布/验证工具和测试
assets/      程序图标与内嵌字体
docs/        C++ 架构、发布与安全文档
.github/     投稿验证、审核打包和正式发布 workflow
artifacts/   当前交付构建
```

## 发布安全

社区发布链路使用：

```text
main               投稿、PR、审核记录
approved-packages  正式 CommunityIndex、签名和已审核 ZIP
GitHub Releases    正式 ZIP 资产
```

正式索引使用 Ed25519 签名；发布前检查审核 commit、Review ZIP 与合并树内容是否一致。

## License

GPL-3.0，见 [LICENSE](LICENSE)。
