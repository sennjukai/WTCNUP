#include "community_ui.h"

#include "community.h"

#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <atomic>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace wtu {

namespace {

constexpr int kIdLogin = 100;
constexpr int kIdLogout = 101;
constexpr int kIdSelectFolder = 102;
constexpr int kIdSubmit = 103;
constexpr int kIdCancel = 104;
constexpr int kIdOpenPr = 105;
constexpr int kIdClose = 106;
constexpr int kIdRepair = 107;
constexpr int kIdAuthor = 200;
constexpr int kIdWork = 201;
constexpr int kIdGame = 202;
constexpr int kIdTranslation = 203;
constexpr int kIdNotes = 204;
constexpr int kIdPath = 205;
constexpr int kIdLog = 206;

constexpr UINT kMsgStatus = WM_APP + 10;
constexpr UINT kMsgProgress = WM_APP + 11;
constexpr UINT kMsgDevice = WM_APP + 12;
constexpr UINT kMsgLogin = WM_APP + 13;
constexpr UINT kMsgResult = WM_APP + 14;
constexpr UINT kMsgError = WM_APP + 15;
constexpr UINT kMsgDone = WM_APP + 16;
constexpr UINT kMsgRepair = WM_APP + 17;

struct DevicePrompt {
    std::wstring user_code;
    std::wstring uri;
};

struct DialogState {
    HWND hwnd = nullptr;
    HWND owner = nullptr;
    CommunityConfig config;
    std::atomic<bool> busy{false};
    std::atomic<bool> cancel{false};
    std::thread worker;
    bool closing = false;
    std::wstring folder;
    std::wstring token;
    std::wstring pr_url;
    std::wstring log_text;
    HWND author = nullptr;
    HWND work = nullptr;
    HWND game = nullptr;
    HWND translation = nullptr;
    HWND notes = nullptr;
    HWND path = nullptr;
    HWND log = nullptr;
    HWND status = nullptr;
    HWND summary = nullptr;
    HWND progress = nullptr;
    HWND login = nullptr;
    HWND logout = nullptr;
    HWND select = nullptr;
    HWND submit = nullptr;
    HWND cancel_button = nullptr;
    HWND open_pr = nullptr;
    HWND repair = nullptr;
    HWND close = nullptr;
    HFONT font = nullptr;
};

std::wstring GetText(HWND control) {
    int length = GetWindowTextLengthW(control);
    std::wstring value((size_t)std::max(0, length) + 1, L'\0');
    if (length > 0) GetWindowTextW(control, value.data(), length + 1);
    value.resize((size_t)std::max(0, length));
    return value;
}

void SetText(HWND control, const std::wstring& text) { SetWindowTextW(control, text.c_str()); }

void AppendLog(DialogState* state, const std::wstring& line) {
    state->log_text += line + L"\r\n";
    if (state->log_text.size() > 60000) state->log_text = state->log_text.substr(state->log_text.size() - 50000);
    SetText(state->log, state->log_text);
    SendMessageW(state->log, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
    SendMessageW(state->log, EM_SCROLLCARET, 0, 0);
}

void SetStatus(DialogState* state, const std::wstring& text) { SetText(state->status, text); }

void RefreshButtons(DialogState* state) {
    bool busy = state->busy.load();
    EnableWindow(state->login, !busy);
    EnableWindow(state->logout, !busy);
    EnableWindow(state->select, !busy);
    EnableWindow(state->submit, !busy && state->config.IsConfigured());
    EnableWindow(state->cancel_button, busy);
    EnableWindow(state->open_pr, !state->pr_url.empty());
    EnableWindow(state->repair, !busy);
}

void PostStatus(DialogState* state, const std::wstring& text) {
    PostMessageW(state->hwnd, kMsgStatus, 0, (LPARAM)new std::wstring(text));
}

void BeginWorker(DialogState* state, std::function<void()> task) {
    if (state->busy.exchange(true)) return;
    state->cancel.store(false);
    if (state->worker.joinable()) state->worker.join();
    state->worker = std::thread([state, task = std::move(task)]() {
        try {
            task();
        } catch (const Error& error) {
            PostMessageW(state->hwnd, kMsgError, 0, (LPARAM)new std::wstring(error.full_text()));
        } catch (const std::exception& error) {
            PostMessageW(state->hwnd, kMsgError, 0,
                         (LPARAM)new std::wstring(L"未预期错误：" + Utf8ToWide(error.what())));
        }
        state->busy.store(false);
        PostMessageW(state->hwnd, kMsgDone, 0, 0);
    });
}

SubmissionMetadata MetadataFromUi(DialogState* state) {
    SubmissionMetadata metadata;
    metadata.author_name = Trim(GetText(state->author));
    metadata.work_name = Trim(GetText(state->work));
    metadata.game_version = Trim(GetText(state->game));
    metadata.translation_version = Trim(GetText(state->translation));
    metadata.notes = Trim(GetText(state->notes));
    return metadata;
}

void ScanAndShow(DialogState* state) {
    if (state->folder.empty()) return;
    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    try {
        ScanResult scan = ScanSubmissionFolder(state->folder, state->config);
        SetText(state->summary, L"已选择 " + std::to_wstring(scan.files.size()) + L" 个文件，" +
                                     HumanSize(scan.total_size));
        SetStatus(state, L"文件检查通过，可以上传。");
        for (const std::wstring& warning : scan.warnings) AppendLog(state, L"警告：" + warning);
    } catch (const Error& error) {
        SetText(state->summary, L"文件检查失败");
        SetStatus(state, error.message);
        AppendLog(state, error.full_text());
    }
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
}

void SelectFolder(DialogState* state) {
    if (state->busy.load()) return;
    HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IFileOpenDialog* dialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
    if (FAILED(hr) || !dialog) {
        if (SUCCEEDED(initialized)) CoUninitialize();
        MessageBoxW(state->hwnd, L"无法打开文件夹选择框。", L"社区投稿", MB_OK | MB_ICONERROR);
        return;
    }
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dialog->SetTitle(L"选择要投稿的汉化文件夹（保留内部目录结构）");
    if (dialog->Show(state->hwnd) == S_OK) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item)) && item) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                state->folder = path;
                CoTaskMemFree(path);
                SetText(state->path, state->folder);
                state->config.last_folder = state->folder;
                AppendLog(state, L"选择文件夹：" + state->folder);
                ScanAndShow(state);
            }
            item->Release();
        }
    }
    dialog->Release();
    if (SUCCEEDED(initialized)) CoUninitialize();
    RefreshButtons(state);
}

void StartLogin(DialogState* state) {
    if (!state->config.IsConfigured()) {
        MessageBoxW(state->hwnd,
                    (L"请先配置 GitHub OAuth Client ID 和测试仓库：\n\n" + CommunityConfigPath() +
                     L"\n\n需要手动填写 oauth_client_id 与 submissions_repo，客户端不会内置或猜测这些值。")
                        .c_str(),
                    L"社区投稿尚未配置", MB_OK | MB_ICONINFORMATION);
        return;
    }
    BeginWorker(state, [state]() {
        DeviceFlow flow = StartDeviceFlow(state->config);
        PostMessageW(state->hwnd, kMsgDevice, 0, (LPARAM)new DevicePrompt{Utf8ToWide(flow.user_code),
                                                                         flow.verification_uri});
        if (!OpenBrowserUrl(flow.verification_uri)) {
            PostStatus(state, L"无法自动打开浏览器，请手动打开 " + flow.verification_uri);
        }
        DeviceLoginResult result = WaitForDeviceLogin(
            state->config, flow, [state](const std::wstring& text) { PostStatus(state, text); },
            [state]() { return state->cancel.load(); });
        StoreCommunityToken(result.token);
        state->token = result.token;
        PostMessageW(state->hwnd, kMsgLogin, 0, (LPARAM)new std::wstring(result.user.login));
    });
    SetStatus(state, L"正在启动 GitHub Device Flow…");
    RefreshButtons(state);
}

void Logout(DialogState* state) {
    if (state->busy.load()) return;
    DeleteCommunityToken();
    state->token.clear();
    SetStatus(state, L"已删除本地 GitHub 凭据。");
    AppendLog(state, L"已退出 GitHub 登录（本地凭据已删除）。");
    RefreshButtons(state);
}

void StartSubmit(DialogState* state) {
    if (state->busy.load()) return;
    if (state->folder.empty() || !IsDirectory(state->folder)) {
        MessageBoxW(state->hwnd, L"请先选择投稿文件夹。", L"社区投稿", MB_OK | MB_ICONWARNING);
        return;
    }
    SubmissionMetadata metadata = MetadataFromUi(state);
    if (metadata.author_name.empty() || metadata.work_name.empty() || metadata.game_version.empty() ||
        metadata.translation_version.empty()) {
        MessageBoxW(state->hwnd, L"作者、作品、游戏版本、汉化版本都必须填写。", L"社区投稿",
                    MB_OK | MB_ICONWARNING);
        return;
    }
    state->config.author_name = metadata.author_name;
    state->config.work_name = metadata.work_name;
    state->config.game_version = metadata.game_version;
    state->config.translation_version = metadata.translation_version;
    state->config.notes = metadata.notes;
    state->config.last_folder = state->folder;
    try {
        SaveCommunityConfig(state->config);
    } catch (const Error& error) {
        AppendLog(state, L"保存投稿配置失败：" + error.message);
    }

    std::wstring folder = state->folder;
    std::wstring token = LoadCommunityToken();
    if (token.empty()) {
        MessageBoxW(state->hwnd, L"尚未登录 GitHub，请先点击「登录 GitHub」。", L"社区投稿",
                    MB_OK | MB_ICONWARNING);
        return;
    }
    BeginWorker(state, [state, folder, token, metadata]() {
        CommunityClient client(state->config, token);
        SubmissionResult result = client.SubmitFolder(
            folder, metadata,
            [state](const std::wstring& phase, int done, int total, const std::wstring& detail) {
                PostMessageW(state->hwnd, kMsgProgress, (WPARAM)done, (LPARAM)total);
                PostStatus(state, phase + (detail.empty() ? L"" : L"：" + detail));
            },
            [state](const std::wstring& text) { PostStatus(state, text); },
            [state]() { return state->cancel.load(); });
        PostMessageW(state->hwnd, kMsgResult, 0, (LPARAM)new SubmissionResult(result));
    });
    SetStatus(state, L"准备上传…");
    RefreshButtons(state);
}

void StartRepair(DialogState* state) {
    if (state->busy.load()) return;
    std::wstring token = LoadCommunityToken();
    if (token.empty()) {
        MessageBoxW(state->hwnd, L"尚未登录 GitHub，请先点击「登录 GitHub」。", L"社区投稿",
                    MB_OK | MB_ICONWARNING);
        return;
    }
    BeginWorker(state, [state, token]() {
        CommunityClient client(state->config, token);
        auto outcomes = client.RepairPendingSubmissions(
            0,
            [state](const std::wstring& phase, int done, int total, const std::wstring& detail) {
                PostMessageW(state->hwnd, kMsgProgress, (WPARAM)done, (LPARAM)total);
                PostStatus(state, phase + (detail.empty() ? L"" : L"：" + detail));
            },
            [state](const std::wstring& text) { PostStatus(state, text); },
            [state]() { return state->cancel.load(); });
        PostMessageW(state->hwnd, kMsgRepair, 0, (LPARAM)new std::vector<RepairOutcome>(std::move(outcomes)));
    });
    SetStatus(state, L"正在检查并修复未完成的投稿编号…");
    AppendLog(state, L"开始检查待修复的投稿编号。");
    RefreshButtons(state);
}

void OpenPr(DialogState* state) {
    if (!state->pr_url.empty()) OpenBrowserUrl(state->pr_url);
}

void CloseDialog(DialogState* state) {
    if (state->busy.load()) {
        if (MessageBoxW(state->hwnd, L"投稿仍在上传，确定要取消并关闭吗？", L"社区投稿",
                        MB_YESNO | MB_ICONQUESTION) != IDYES) {
            return;
        }
        state->cancel.store(true);
        SetStatus(state, L"正在取消，等待当前网络请求结束…");
    }
    state->closing = true;
    if (state->worker.joinable()) state->worker.join();
    DestroyWindow(state->hwnd);
}

LRESULT CALLBACK CommunityDialogProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    auto* state = reinterpret_cast<DialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_COMMAND:
            if (!state) break;
            switch (LOWORD(wparam)) {
                case kIdLogin: StartLogin(state); return 0;
                case kIdLogout: Logout(state); return 0;
                case kIdSelectFolder: SelectFolder(state); return 0;
                case kIdSubmit: StartSubmit(state); return 0;
                case kIdCancel:
                    state->cancel.store(true);
                    SetStatus(state, L"正在取消…");
                    return 0;
                case kIdRepair: StartRepair(state); return 0;
                case kIdOpenPr: OpenPr(state); return 0;
                case kIdClose: CloseDialog(state); return 0;
                default: break;
            }
            break;
        case kMsgStatus: {
            if (!state) break;
            auto* text = reinterpret_cast<std::wstring*>(lparam);
            if (text) {
                SetStatus(state, *text);
                delete text;
            }
            return 0;
        }
        case kMsgProgress: {
            if (!state) break;
            int done = (int)wparam;
            int total = (int)lparam;
            if (total > 0) {
                SendMessageW(state->progress, PBM_SETPOS, (WPARAM)(done * 100 / total), 0);
            }
            return 0;
        }
        case kMsgDevice: {
            if (!state) break;
            auto* prompt = reinterpret_cast<DevicePrompt*>(lparam);
            if (prompt) {
                std::wstring text = L"请在浏览器输入用户码：" + prompt->user_code + L"（" + prompt->uri + L"）";
                SetStatus(state, text);
                AppendLog(state, text);
                delete prompt;
            }
            return 0;
        }
        case kMsgLogin: {
            if (!state) break;
            auto* login = reinterpret_cast<std::wstring*>(lparam);
            if (login) {
                SetStatus(state, L"登录成功：" + *login);
                AppendLog(state, L"GitHub 登录成功：" + *login);
                delete login;
            }
            return 0;
        }
        case kMsgResult: {
            if (!state) break;
            auto* result = reinterpret_cast<SubmissionResult*>(lparam);
            if (result) {
                state->pr_url = result->pr_url;
                SendMessageW(state->progress, PBM_SETPOS, 100, 0);
                SetStatus(state, L"PR：" + result->submission_id + L"  #" +
                                     std::to_wstring(result->pr_number));
                AppendLog(state, L"PR 地址：" + result->pr_url);
                if (result->id_update_skipped) AppendLog(state, L"警告：编号回填尚未完成或结果无法确认，请检查 PR。");
                for (const std::wstring& warning : result->warnings) AppendLog(state, L"警告：" + warning);
                delete result;
            }
            return 0;
        }
        case kMsgRepair: {
            if (!state) break;
            auto* outcomes = reinterpret_cast<std::vector<RepairOutcome>*>(lparam);
            if (outcomes) {
                if (outcomes->empty()) {
                    SetStatus(state, L"没有待修复的投稿记录。");
                    AppendLog(state, L"没有待修复的投稿记录。");
                } else {
                    for (const RepairOutcome& outcome : *outcomes) {
                        AppendLog(state, (outcome.repaired ? L"[已修复] " : L"[未修复] ") +
                                             (outcome.pr_number > 0
                                                  ? L"PR #" + std::to_wstring(outcome.pr_number)
                                                  : L"无 PR 编号") +
                                             L"：" + outcome.message);
                        if (outcome.repaired && !outcome.pr_url.empty()) state->pr_url = outcome.pr_url;
                    }
                    SetStatus(state, L"编号修复检查完成，详见日志。");
                }
                delete outcomes;
            }
            return 0;
        }
        case kMsgError: {
            if (!state) break;
            auto* text = reinterpret_cast<std::wstring*>(lparam);
            if (text) {
                SetStatus(state, L"操作失败。");
                AppendLog(state, *text);
                MessageBoxW(hwnd, text->c_str(), L"社区投稿失败", MB_OK | MB_ICONERROR);
                delete text;
            }
            return 0;
        }
        case kMsgDone:
            if (state) {
                // 保留登录/PR 结果状态；这里只恢复按钮。
                RefreshButtons(state);
            }
            return 0;
        case WM_CLOSE:
            if (state) {
                CloseDialog(state);
                return 0;
            }
            break;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(wparam);
            SetBkColor(dc, RGB(255, 255, 255));
            static HBRUSH brush = CreateSolidBrush(RGB(255, 255, 255));
            return reinterpret_cast<LRESULT>(brush);
        }
        case WM_ERASEBKGND: {
            HDC dc = reinterpret_cast<HDC>(wparam);
            RECT rect{};
            GetClientRect(hwnd, &rect);
            static HBRUSH brush = CreateSolidBrush(RGB(255, 255, 255));
            FillRect(dc, &rect, brush);
            return 1;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

HWND AddStatic(HWND parent, const std::wstring& text, int x, int y, int w, int h, HFONT font) {
    HWND control = CreateWindowExW(0, L"STATIC", text.c_str(), WS_CHILD | WS_VISIBLE, x, y, w, h, parent, nullptr,
                                   GetModuleHandleW(nullptr), nullptr);
    SendMessageW(control, WM_SETFONT, (WPARAM)font, TRUE);
    return control;
}

HWND AddEdit(HWND parent, int id, const std::wstring& text, int x, int y, int w, int h, HFONT font,
             bool multiline = false) {
    DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP;
    if (multiline) {
        style |= ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL;
    } else {
        style |= ES_AUTOHSCROLL;
    }
    HWND control = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text.c_str(), style, x, y, w, h, parent,
                                   (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(control, WM_SETFONT, (WPARAM)font, TRUE);
    return control;
}

HWND AddButton(HWND parent, int id, const std::wstring& text, int x, int y, int w, int h, HFONT font) {
    HWND control = CreateWindowExW(0, L"BUTTON", text.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP, x, y, w, h,
                                   parent, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(control, WM_SETFONT, (WPARAM)font, TRUE);
    return control;
}

void CreateControls(DialogState* state) {
    HFONT font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                             L"Microsoft YaHei UI");
    SetWindowLongPtrW(state->hwnd, GWLP_USERDATA, (LONG_PTR)state);

    AddStatic(state->hwnd, L"GitHub 账号：", 18, 12, 170, 20, font);
    state->login = AddButton(state->hwnd, kIdLogin, L"登录 GitHub", 610, 8, 140, 28, font);
    state->logout = AddButton(state->hwnd, kIdLogout, L"退出登录", 480, 8, 120, 28, font);

    AddStatic(state->hwnd, L"投稿文件夹：", 18, 78, 90, 20, font);
    state->path = AddEdit(state->hwnd, kIdPath, state->config.last_folder, 110, 74, 490, 27, font);
    EnableWindow(state->path, FALSE);
    state->select = AddButton(state->hwnd, kIdSelectFolder, L"选择文件夹", 610, 74, 140, 27, font);
    state->summary = AddStatic(state->hwnd, L"尚未选择文件夹", 110, 104, 640, 20, font);

    AddStatic(state->hwnd, L"作者名称：", 18, 136, 90, 20, font);
    state->author = AddEdit(state->hwnd, kIdAuthor, state->config.author_name, 110, 132, 260, 27, font);
    AddStatic(state->hwnd, L"汉化作品：", 390, 136, 80, 20, font);
    state->work = AddEdit(state->hwnd, kIdWork, state->config.work_name, 480, 132, 270, 27, font);

    AddStatic(state->hwnd, L"游戏版本：", 18, 174, 90, 20, font);
    state->game = AddEdit(state->hwnd, kIdGame, state->config.game_version, 110, 170, 260, 27, font);
    AddStatic(state->hwnd, L"汉化版本：", 390, 174, 80, 20, font);
    state->translation =
        AddEdit(state->hwnd, kIdTranslation, state->config.translation_version, 480, 170, 270, 27, font);

    AddStatic(state->hwnd, L"更新说明：", 18, 212, 90, 20, font);
    state->notes = AddEdit(state->hwnd, kIdNotes, state->config.notes, 110, 208, 640, 58, font, true);

    state->progress = CreateWindowExW(0, PROGRESS_CLASSW, nullptr, WS_CHILD | WS_VISIBLE, 18, 280, 732, 16,
                                      state->hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(state->progress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
    state->status = AddStatic(state->hwnd, L"请先登录 GitHub 并选择文件夹。", 18, 302, 732, 20, font);

    AddStatic(state->hwnd, L"日志：", 18, 330, 50, 20, font);
    state->log = AddEdit(state->hwnd, kIdLog, L"", 18, 350, 732, 150, font, true);
    EnableWindow(state->log, FALSE);

    state->submit = AddButton(state->hwnd, kIdSubmit, L"上传并创建 PR", 18, 520, 180, 36, font);
    state->cancel_button = AddButton(state->hwnd, kIdCancel, L"取消上传", 210, 520, 110, 36, font);
    state->open_pr = AddButton(state->hwnd, kIdOpenPr, L"打开 PR", 330, 520, 100, 36, font);
    state->repair = AddButton(state->hwnd, kIdRepair, L"修复编号", 450, 520, 180, 36, font);
    state->close = AddButton(state->hwnd, kIdClose, L"关闭", 650, 520, 100, 36, font);
    state->font = font;

    SetWindowLongPtrW(state->hwnd, GWLP_USERDATA, (LONG_PTR)state);
    SendMessageW(state->hwnd, WM_SETFONT, (WPARAM)font, TRUE);
}

}  // namespace

int ShowCommunityDialog(HWND owner) {
    static bool registered = false;
    HINSTANCE instance = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW cls{};
        cls.cbSize = sizeof(cls);
        cls.lpfnWndProc = CommunityDialogProc;
        cls.hInstance = instance;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.hbrBackground = CreateSolidBrush(RGB(255, 255, 255));
        cls.lpszClassName = L"WtuCommunityDialog";
        RegisterClassExW(&cls);
        registered = true;
    }

    DialogState state;
    try {
        state.config = LoadCommunityConfig(true);
        std::vector<std::wstring> notes = state.config.Validate();
        for (const std::wstring& note : notes) state.log_text += L"配置修正：" + note + L"\r\n";
        state.token = LoadCommunityToken();
    } catch (const Error& error) {
        MessageBoxW(owner, error.full_text().c_str(), L"社区投稿配置错误", MB_OK | MB_ICONERROR);
        return 1;
    }

    const int width = 780;
    const int height = 640;
    RECT owner_rect{};
    GetWindowRect(owner, &owner_rect);
    int x = owner_rect.left + ((owner_rect.right - owner_rect.left) - width) / 2;
    int y = owner_rect.top + ((owner_rect.bottom - owner_rect.top) - height) / 2;
    state.owner = owner;
    state.hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"WtuCommunityDialog", L"投稿至社区",
                                 WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, width, height, owner, nullptr, instance,
                                 nullptr);
    if (!state.hwnd) return 1;

    state.log_text += L"配置文件：" + CommunityConfigPath() + L"\r\n";
    if (!state.config.IsConfigured()) {
        state.log_text += L"尚未配置 OAuth Client ID / 测试仓库，请编辑 community.json 后重新打开。\r\n";
    } else if (!state.token.empty()) {
        state.log_text += L"本地已有 GitHub 登录凭据。\r\n";
    }

    INITCOMMONCONTROLSEX controls{};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_PROGRESS_CLASS;
    InitCommonControlsEx(&controls);

    CreateControls(&state);
    SetText(state.log, state.log_text);
    SetStatus(&state, state.config.IsConfigured() ? L"请选择投稿文件夹，或先登录 GitHub。"
                                                  : L"尚未配置，请编辑 community.json。");
    if (!state.config.last_folder.empty() && IsDirectory(state.config.last_folder)) {
        state.folder = state.config.last_folder;
        SetText(state.path, state.folder);
        AppendLog(&state, L"恢复上次投稿文件夹：" + state.folder);
        ScanAndShow(&state);
    }
    RefreshButtons(&state);

    EnableWindow(owner, FALSE);
    ShowWindow(state.hwnd, SW_SHOW);
    SetForegroundWindow(state.hwnd);

    MSG message{};
    while (IsWindow(state.hwnd) && GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    state.cancel.store(true);
    if (state.worker.joinable()) state.worker.join();
    if (state.font) DeleteObject(state.font);
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    return 0;
}

}  // namespace wtu
