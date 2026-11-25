# 第三方资源声明（Third-Party Notices）

本项目主体代码以 GNU GPL v3 发布（见根目录 `LICENSE`）。本文件列出仓库内包含或引用的第三方资源。

## 1. 内置字体

- 文件：`assets/loliti.ttf`
- 名称：萝莉体-DDC.yolan
- 用途：程序 GUI 的内置显示字体（进程私有加载，不安装到系统）。

> 注意：该字体为第三方字体，公开再分发前必须确认授权。若无法确认，请删除该文件；程序会回退到 Microsoft YaHei UI 等系统字体。

## 2. 程序图标

- 文件：`assets/icon_source.jpg`、`assets/app.ico`
- 用途：程序图标。

## 3. 汉化 Mod 内容

本项目不打包、不包含汉化 Mod 的翻译内容。程序在运行时从官方汉化仓库下载并安装，翻译内容版权归其作者所有。

## 4. 构建环境

客户端使用 Windows SDK、Direct2D、DirectWrite 和 CMake 构建；这些属于系统或构建工具依赖，不随程序分发。
