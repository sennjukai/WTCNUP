// 界面入口（Win32 + Direct2D）。
#pragma once

#include "app.h"
#include "common.h"
#include "system.h"

#include <string>
#include <vector>

namespace wtu {

// 手动模式主窗口；返回进程退出码
int RunMainWindow(Config& config, ConfigStore& store, const std::vector<std::wstring>& argv);

// 开机自动模式轻量窗口；返回进程退出码
int RunAutoWindow(Config& config, ConfigStore& store, const std::vector<std::wstring>& argv);

// 自检用：渲染一帧后保存 PNG 并退出（仅 --ui-shot 使用）
void SetUiShotPath(const std::wstring& path);
std::wstring UiShotPath();

}  // namespace wtu
