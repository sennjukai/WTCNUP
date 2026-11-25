#include <windows.h>
#include <shellapi.h>

#include <string>
#include <vector>

#include "app.h"
#include "common.h"

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    // 高 DPI：必须在创建任何窗口之前设置
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args;
    if (argv) {
        for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
        LocalFree(argv);
    }

    // 带参数运行时（--check / --diagnose / --version 等）尝试附着到父控制台，
    // 这样在 cmd / PowerShell 里执行能看到输出；双击启动则不弹控制台。
    if (!args.empty()) wtu::AttachParentConsole();

    int code = wtu::AppMain(args);
    wtu::Logger::Instance().Close();
    return code;
}
