#pragma once

#include <windows.h>

namespace wtu {

// Phase 0 独立实验窗口：登录、选择文件夹、扫描、上传、创建 PR。
// 不进入现有更新器的版本检查/下载/安装流程。
int ShowCommunityDialog(HWND owner);

}  // namespace wtu
