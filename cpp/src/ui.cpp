#include "ui.h"

#include "community_ui.h"
#include "community.h"
#include "community_index.h"
#include "community_index_service.h"
#include "community_current_state.h"
#include "community_install_rollback.h"
#include "community_page.h"
#include "community_release_install.h"
#include "update.h"
#include "ui_typography.h"

#include <commctrl.h>
#include <d2d1.h>
#include <gdiplus.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdiplus.lib")

using Microsoft::WRL::ComPtr;

namespace wtu {
namespace {

std::wstring g_ui_shot_path;

// ===========================================================================
// 常量
// ===========================================================================
constexpr int kFontResourceId = 102;
constexpr int kIconResourceId = 101;
constexpr wchar_t kFontFamily[] = L"萝莉体-DDC.yolan";
constexpr wchar_t kFallbackFamily[] = L"Microsoft YaHei UI";

constexpr UINT WM_APP_STATUS = WM_APP + 1;
constexpr UINT WM_APP_DETAIL = WM_APP + 2;
constexpr UINT WM_APP_PROGRESS = WM_APP + 3;
constexpr UINT WM_APP_ERROR = WM_APP + 4;
constexpr UINT WM_APP_ASK_CLOSE = WM_APP + 5;
constexpr UINT WM_APP_ASK_DIR = WM_APP + 6;
constexpr UINT WM_APP_FINISHED = WM_APP + 7;
constexpr UINT WM_APP_COMMUNITY_LOGIN_PROMPT = WM_APP + 20;
constexpr UINT WM_APP_COMMUNITY_STATUS = WM_APP + 21;
constexpr UINT WM_APP_COMMUNITY_LOGIN_DONE = WM_APP + 22;
constexpr UINT WM_APP_COMMUNITY_SUBMIT_DONE = WM_APP + 23;
constexpr UINT WM_APP_COMMUNITY_ERROR = WM_APP + 24;
constexpr UINT WM_APP_COMMUNITY_INDEX = WM_APP + 30;
constexpr UINT WM_APP_COMMUNITY_INSTALL = WM_APP + 31;

inline D2D1_COLOR_F Color(unsigned rgb, float alpha = 1.0f) { return D2D1::ColorF((UINT32)rgb, alpha); }

const D2D1_COLOR_F kPage = Color(0xF7F8FB);
const D2D1_COLOR_F kCard = Color(0xFFFFFF);
const D2D1_COLOR_F kCardBorder = Color(0xE4E8F0);
const D2D1_COLOR_F kInner = Color(0xFAFBFD);
const D2D1_COLOR_F kText = Color(0x2E3440);
const D2D1_COLOR_F kTextMuted = Color(0x7A8394);
const D2D1_COLOR_F kTextFaint = Color(0x9AA3B2);
const D2D1_COLOR_F kAccent = Color(0x6C8FE0);
const D2D1_COLOR_F kAccentHover = Color(0x5B7FD6);
const D2D1_COLOR_F kAccentActive = Color(0x4F72C6);
const D2D1_COLOR_F kViolet = Color(0xA99BE0);
const D2D1_COLOR_F kJade = Color(0x6FBF9A);
const D2D1_COLOR_F kWarn = Color(0xE0B25C);
const D2D1_COLOR_F kError = Color(0xD98C8C);
const D2D1_COLOR_F kSubtle = Color(0xEFF2F8);
const D2D1_COLOR_F kSubtleHover = Color(0xE4E9F3);
const D2D1_COLOR_F kSubtleText = Color(0x4A5468);
const D2D1_COLOR_F kDisabledBg = Color(0xF1F3F7);
const D2D1_COLOR_F kDisabledFg = Color(0xB4BBC8);
const D2D1_COLOR_F kProgressTrack = Color(0xEBEFF6);
const D2D1_COLOR_F kWhite = Color(0xFFFFFF);

template <typename T>
void SafeRelease(T*& pointer) {
    if (pointer) {
        pointer->Release();
        pointer = nullptr;
    }
}

float Clamp(float value, float low, float high) { return value < low ? low : (value > high ? high : value); }

// ===========================================================================
// 内嵌字体（DirectWrite 私有字体集合）
// ===========================================================================
class FontMemory : public IDWriteFontFileStream {
public:
    explicit FontMemory(std::vector<uint8_t> data) : data_(std::move(data)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override {
        if (!object) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWriteFontFileStream)) {
            *object = this;
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)++ref_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG value = (ULONG)--ref_;
        if (value == 0) delete this;
        return value;
    }
    HRESULT STDMETHODCALLTYPE ReadFileFragment(const void** fragment_start, UINT64 file_offset,
                                               UINT64 fragment_size, void** fragment_context) override {
        if (!fragment_start || !fragment_context) return E_POINTER;
        if (file_offset + fragment_size > data_.size()) return E_FAIL;
        *fragment_start = data_.data() + file_offset;
        *fragment_context = nullptr;
        return S_OK;
    }
    void STDMETHODCALLTYPE ReleaseFileFragment(void*) override {}
    HRESULT STDMETHODCALLTYPE GetFileSize(UINT64* file_size) override {
        if (!file_size) return E_POINTER;
        *file_size = data_.size();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetLastWriteTime(UINT64* last_write_time) override {
        if (last_write_time) *last_write_time = 0;
        return S_OK;
    }

private:
    std::atomic<long> ref_{1};
    std::vector<uint8_t> data_;
};

class FontFileLoader : public IDWriteFontFileLoader {
public:
    explicit FontFileLoader(std::vector<uint8_t> data) : data_(std::move(data)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override {
        if (!object) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWriteFontFileLoader)) {
            *object = this;
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)++ref_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG value = (ULONG)--ref_;
        if (value == 0) delete this;
        return value;
    }
    HRESULT STDMETHODCALLTYPE CreateStreamFromKey(const void*, UINT32, IDWriteFontFileStream** stream) override {
        if (!stream) return E_POINTER;
        *stream = new FontMemory(data_);
        return S_OK;
    }

private:
    std::atomic<long> ref_{1};
    std::vector<uint8_t> data_;
};

class FontEnumerator : public IDWriteFontFileEnumerator {
public:
    FontEnumerator(IDWriteFactory* factory, IDWriteFontFileLoader* loader, const void* key, UINT32 key_size)
        : factory_(factory), loader_(loader), key_(key), key_size_(key_size) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override {
        if (!object) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWriteFontFileEnumerator)) {
            *object = this;
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)++ref_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG value = (ULONG)--ref_;
        if (value == 0) delete this;
        return value;
    }
    HRESULT STDMETHODCALLTYPE MoveNext(BOOL* has_current) override {
        if (!has_current) return E_POINTER;
        if (moved_) {
            *has_current = FALSE;
            return S_OK;
        }
        moved_ = true;
        *has_current = TRUE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCurrentFontFile(IDWriteFontFile** font_file) override {
        if (!font_file) return E_POINTER;
        if (file_) {
            *font_file = file_;
            file_->AddRef();
            return S_OK;
        }
        HRESULT hr = factory_->CreateCustomFontFileReference(key_, key_size_, loader_, &file_);
        if (FAILED(hr)) return hr;
        *font_file = file_;
        file_->AddRef();
        return S_OK;
    }

private:
    std::atomic<long> ref_{1};
    IDWriteFactory* factory_;
    IDWriteFontFileLoader* loader_;
    const void* key_;
    UINT32 key_size_;
    IDWriteFontFile* file_ = nullptr;
    bool moved_ = false;
};

class FontCollectionLoader : public IDWriteFontCollectionLoader {
public:
    FontCollectionLoader(IDWriteFactory* factory, IDWriteFontFileLoader* loader)
        : factory_(factory), loader_(loader) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override {
        if (!object) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWriteFontCollectionLoader)) {
            *object = this;
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)++ref_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG value = (ULONG)--ref_;
        if (value == 0) delete this;
        return value;
    }
    HRESULT STDMETHODCALLTYPE CreateEnumeratorFromKey(IDWriteFactory* factory, const void* key, UINT32 key_size,
                                                      IDWriteFontFileEnumerator** enumerator) override {
        if (!enumerator) return E_POINTER;
        *enumerator = new FontEnumerator(factory ? factory : factory_, loader_, key, key_size);
        return S_OK;
    }

private:
    std::atomic<long> ref_{1};
    IDWriteFactory* factory_;
    IDWriteFontFileLoader* loader_;
};

// ===========================================================================
// 状态与消息
// ===========================================================================
struct ProgressPayload {
    double fraction = -1.0;
    std::wstring text;
};

struct CommunityLoginPrompt {
    std::wstring code;
    std::wstring uri;
    bool browser_opened = false;
};

struct CommunitySubmitOutcome {
    bool ok = false;
    wtu::SubmissionV2SubmitResult result;
    std::wstring error;
};

struct CommunityIndexPayload {
    bool ok = false;
    wtu::CommunityIndex index;
    std::vector<std::wstring> approved_package_paths;
    std::wstring error;
};

struct CommunityInstallPayload {
    bool ok = false;
    std::wstring error;
    std::wstring summary;
};

void CopyTextToClipboard(const std::wstring& text) {
    if (text.empty() || !OpenClipboard(nullptr)) return;
    EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (memory) {
        void* target = GlobalLock(memory);
        if (target) {
            std::memcpy(target, text.c_str(), bytes);
            GlobalUnlock(memory);
            if (!SetClipboardData(CF_UNICODETEXT, memory)) GlobalFree(memory);
        } else {
            GlobalFree(memory);
        }
    }
    CloseClipboard();
}

struct AskPayload {
    bool before_update = false;
    std::wstring message;
    std::vector<std::wstring> candidates;
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    bool answer = false;
    std::wstring chosen;
};

struct UiState {
    std::wstring local_version = L"未知";
    std::wstring remote_version = L"尚未检查";
    std::wstring published;
    std::wstring game_path = L"（尚未设置）";
    std::wstring path_note;
    std::wstring blk_state;
    std::wstring status = L"就绪。点击「检查更新」开始。";
    std::wstring note;
    std::wstring progress_text;
    std::wstring release_notes;
    std::wstring author_name = L"官方汉化作者";
    std::wstring source_name = L"软件官方汉化仓库";
    double progress = -1.0;
    bool busy = false;
    bool error = false;
    bool autostart = true;
};

enum ButtonId {
    kButtonCheck = 1,
    kButtonUpdate,
    kButtonInstallOfficial,
    kButtonCancel,
    kButtonChangeDir,
    kButtonAutoDetect,
    kButtonBlk,
    kButtonAutostart,
    kButtonSettings,
    kButtonBack,
    kButtonCommunity,
    kButtonOfficialUse,
    kButtonOfficialTest,
    kButtonAddSource,
    kButtonAddAuthor,
    kButtonMinimize,
    kButtonMaximize,
    kButtonClose,
    kButtonNavOfficial,
    kButtonNavCommunity,
    kButtonNavSettings,
    kButtonCommunityRefresh,
    kButtonCommunityBrowseTab,
    kButtonCommunityMineTab,
    kButtonCommunityBack,
    kButtonCommunitySubmit,
    kButtonSubmitBack,
    kButtonSubmitPickFolder,
    kButtonSubmitRescan,
    kButtonSubmitLogin,
    kButtonSubmitFinal,
    kButtonCommunityInstall,
    kButtonCommunityRollback,
    // 社区状态筛选和项目卡片按索引编码
    kButtonCommunityFilterBase = 3500,
    kButtonCommunityProjectBase = 3000,
    // 设置页列表项：按索引编码，每个区段预留 100 个位置
    kButtonSourceUseBase = 1000,
    kButtonSourceTestBase = 1100,
    kButtonSourceEditBase = 1200,
    kButtonSourceDeleteBase = 1300,
    kButtonAuthorUseBase = 2000,
    kButtonAuthorEditBase = 2100,
    kButtonAuthorDeleteBase = 2200,
};

enum class View { Main, Settings, Community };

struct FormField {
    std::wstring label;
    std::wstring value;
};

struct Button {
    int id = 0;
    D2D1_RECT_F rect{};
    std::wstring label;
    int kind = 0;  // 0 = primary, 1 = secondary, 2 = ghost, 3 = tab
    bool enabled = true;
    bool active = false;
};

// ===========================================================================
// 窗口
// ===========================================================================
class AppWindow;

class WindowReporter : public Reporter {
public:
    explicit WindowReporter(AppWindow* owner) : owner_(owner) {}
    void Status(const std::wstring& message) override;
    void Detail(const std::wstring& message) override;
    void Progress(double fraction, const std::wstring& text) override;
    void ReportError(const Error& error) override;
    bool AskCloseGame(bool before_update, const std::wstring& message) override;
    std::wstring AskChooseGameDir(const std::vector<std::wstring>& candidates,
                                  const std::wstring& message) override;
    bool Cancelled() override;

private:
    AppWindow* owner_;
};

class AppWindow {
public:
    AppWindow(Config& config, ConfigStore& store, bool auto_mode)
        : config_(config), store_(store), auto_mode_(auto_mode), reporter_(this) {}
    ~AppWindow() {
        JoinWorker();
        JoinCommunityWorker();
        if (community_index_thread_.joinable()) {
            community_index_cancel_ = true;
            community_index_thread_.join();
        }
        if (community_install_thread_.joinable()) {
            community_install_cancel_ = true;
            community_install_thread_.join();
        }
    }

    int Run();
    void PostStatus(const std::wstring& text);
    void PostDetail(const std::wstring& text);
    void PostProgress(double fraction, const std::wstring& text);
    void PostError(const Error& error);
    bool AskClose(bool before, const std::wstring& message);
    std::wstring AskDirectory(const std::vector<std::wstring>& candidates, const std::wstring& message);
    bool IsCancelled() const { return cancel_.load(); }

    static LRESULT CALLBACK WndProcStatic(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

private:
    LRESULT WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

    void OnCreate();
    void OnPaint();
    void Render();
    void DrawMain();
    void DrawAuto();
    void LayoutMain(float width, float height);
    void LayoutAuto(float width, float height);
    void LayoutSettings(float width, float height);
    void LayoutCommunity(float width, float height);
    void LayoutCommunitySubmission(float width, float height);
    void AddNavButtons(float width);

    void DrawCard(D2D1_RECT_F rect);
    void DrawCardTitle(D2D1_RECT_F card, const std::wstring& title);
    void DrawCommunity();
    void DrawCommunitySubmission();
    void DrawPill(D2D1_RECT_F rect, const std::wstring& text, D2D1_COLOR_F bg, D2D1_COLOR_F fg);
    void DrawButton(const Button& button);
    void DrawCheckbox(D2D1_RECT_F rect, bool checked, const std::wstring& label);
    void DrawTextBlock(const std::wstring& text, D2D1_RECT_F rect, IDWriteTextFormat* format,
                       D2D1_COLOR_F color, DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING);
    float MeasureTextWidth(const std::wstring& text, IDWriteTextFormat* format);
    std::wstring EllipsizeOneLine(const std::wstring& text, float max_width,
                                  IDWriteTextFormat* format);
    void DrawProgress(D2D1_RECT_F rect, double fraction);
    void DrawWindowButtons();

    void RefreshFromConfig();
    void RefreshBlkState();
    void StartRun(bool check_only, bool force, bool install_official = false);
    void JoinWorker();
    void JoinCommunityWorker();
    void HandleResult(RunResult* result);
    void OnButton(int id);
    void FocusNextButton(bool reverse);
    bool PickSubmissionFolder(std::wstring& folder);
    void ScanSubmissionDraft();
    void RefreshCommunityAuth();
    void BeginCommunityLogin();
    void BeginCommunitySubmit();
    void RefreshCommunityIndex();
    void BeginCommunityInstall(size_t project_index);
    void RollbackLastCommunityInstall();
    void ConfirmInstallOfficial();
    void PickGameDir();
    void AutoDetectGameDir();
    void ApplyGameDir(const std::wstring& path);
    void ToggleAutostart();
    void ToggleBlk();
    void BeginClose();

    void OpenSettings();
    void CloseSettings();
    bool SaveSettings();
    void AddDownloadSource();
    void EditDownloadSource(size_t index);
    void DeleteDownloadSource(size_t index);
    void UseDownloadSource(const std::wstring& id);
    void TestSource(const std::wstring& id);
    void AddAuthor();
    void EditAuthor(size_t index);
    void DeleteAuthor(size_t index);
    void UseAuthor(size_t index);

    D2D1_POINT_2F Dip(float x, float y) const { return D2D1::Point2F(x, y); }
    D2D1_RECT_F Rect(float left, float top, float right, float bottom) const {
        return D2D1::RectF(left, top, right, bottom);
    }
    float Scale() const { return dpi_ / 96.0f; }

    void CreateDeviceResources();
    void DiscardDeviceResources();
    void CreateTextFormats();
    void LoadFont();
    IDWriteTextFormat* Format(float size, DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL,
                              DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING);
    IDWriteTextFormat* FormatRole(TextRole role, DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL,
                                  DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING);

    Config& config_;
    ConfigStore& store_;
    bool auto_mode_;
    WindowReporter reporter_;
    HWND hwnd_ = nullptr;
    HINSTANCE instance_ = nullptr;
    UINT dpi_ = 96;          // 实际渲染 DPI = 系统 DPI × ui_scale_
    float ui_scale_ = 1.0f;  // 根据屏幕物理分辨率放大（2K 约 1.33，4K 封顶 1.4）

    ComPtr<ID2D1Factory> d2d_factory_;
    ComPtr<IDWriteFactory> dwrite_factory_;
    ComPtr<ID2D1HwndRenderTarget> render_target_;
    ComPtr<IDWriteFontCollection> font_collection_;
    FontFileLoader* font_file_loader_ = nullptr;
    FontCollectionLoader* font_collection_loader_ = nullptr;
    std::wstring font_family_;
    std::vector<ComPtr<IDWriteTextFormat>> formats_;

    UiState state_;
    View view_ = View::Main;
    CommunityPageModel community_;
    D2D1_RECT_F community_content_rect_{};
    D2D1_RECT_F community_search_rect_{};
    D2D1_RECT_F submission_field_rects_[8]{};
    int submission_field_focus_ = -1;
    std::thread community_worker_;
    std::atomic<bool> community_cancel_{false};
    std::atomic<bool> community_busy_{false};
    bool community_logged_in_ = false;
    std::wstring community_status_;
    std::wstring community_device_code_;
    std::wstring community_verify_uri_;
    std::wstring community_pr_url_;
    bool community_browser_opened_ = false;
    std::thread community_index_thread_;
    std::atomic<bool> community_index_cancel_{false};
    std::thread community_install_thread_;
    std::atomic<bool> community_install_cancel_{false};
    bool community_search_focus_ = false;
    float settings_scroll_ = 0;
    float settings_content_height_ = 0;
    D2D1_RECT_F settings_content_rect_{};
    std::map<std::wstring, std::pair<bool, std::wstring>> settings_status_;
    std::vector<Button> buttons_;
    D2D1_RECT_F notes_rect_{};
    D2D1_RECT_F checkbox_rect_{};
    float scroll_ = 0;
    float max_scroll_ = 0;
    float notes_content_height_ = 0;
    float phase_ = 0;
    int hover_ = -1;
    int keyboard_focus_ = -1;

    bool config_writable_ = true;
    bool maximized_ = false;
    RECT restore_rect_{};
    bool tracking_mouse_ = false;

    std::thread worker_;
    std::mutex worker_mutex_;
    std::atomic<bool> cancel_{false};
    std::mutex ask_mutex_;
    AskPayload* pending_ask_ = nullptr;
    RunResult last_result_;

    bool auto_close_pending_ = false;
    int exit_code_ = 0;
    int auto_close_seconds_ = 0;
    std::chrono::steady_clock::time_point auto_close_deadline_;
    bool closing_ = false;
};

// ===========================================================================
// Reporter -> 窗口消息
// ===========================================================================
void WindowReporter::Status(const std::wstring& message) { owner_->PostStatus(message); }
void WindowReporter::Detail(const std::wstring& message) { owner_->PostDetail(message); }
void WindowReporter::Progress(double fraction, const std::wstring& text) {
    owner_->PostProgress(fraction, text);
}
void WindowReporter::ReportError(const Error& error) { owner_->PostError(error); }
bool WindowReporter::AskCloseGame(bool before_update, const std::wstring& message) {
    return owner_->AskClose(before_update, message);
}
std::wstring WindowReporter::AskChooseGameDir(const std::vector<std::wstring>& candidates,
                                              const std::wstring& message) {
    return owner_->AskDirectory(candidates, message);
}
bool WindowReporter::Cancelled() { return owner_->IsCancelled(); }

// ===========================================================================
// 消息投递
// ===========================================================================
void AppWindow::PostStatus(const std::wstring& text) {
    if (!hwnd_) return;
    PostMessageW(hwnd_, WM_APP_STATUS, 0, (LPARAM) new std::wstring(text));
}

void AppWindow::PostDetail(const std::wstring& text) {
    if (!hwnd_) return;
    PostMessageW(hwnd_, WM_APP_DETAIL, 0, (LPARAM) new std::wstring(text));
}

void AppWindow::PostProgress(double fraction, const std::wstring& text) {
    if (!hwnd_) return;
    auto* payload = new ProgressPayload{fraction, text};
    PostMessageW(hwnd_, WM_APP_PROGRESS, 0, (LPARAM)payload);
}

void AppWindow::PostError(const Error& error) {
    if (!hwnd_) return;
    PostMessageW(hwnd_, WM_APP_ERROR, 0, (LPARAM) new Error(error));
}

bool AppWindow::AskClose(bool before, const std::wstring& message) {
    AskPayload payload;
    payload.before_update = before;
    payload.message = message;
    {
        std::lock_guard<std::mutex> lock(ask_mutex_);
        pending_ask_ = &payload;
    }
    PostMessageW(hwnd_, WM_APP_ASK_CLOSE, 0, (LPARAM)&payload);
    std::unique_lock<std::mutex> lock(payload.mutex);
    payload.cv.wait_for(lock, std::chrono::milliseconds(100), [&] { return payload.done || cancel_.load(); });
    if (!payload.done) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock2(ask_mutex_);
        pending_ask_ = nullptr;
    }
    return payload.answer;
}

std::wstring AppWindow::AskDirectory(const std::vector<std::wstring>& candidates, const std::wstring& message) {
    AskPayload payload;
    payload.candidates = candidates;
    payload.message = message;
    {
        std::lock_guard<std::mutex> lock(ask_mutex_);
        pending_ask_ = &payload;
    }
    PostMessageW(hwnd_, WM_APP_ASK_DIR, 0, (LPARAM)&payload);
    std::unique_lock<std::mutex> lock(payload.mutex);
    payload.cv.wait_for(lock, std::chrono::milliseconds(100), [&] { return payload.done || cancel_.load(); });
    {
        std::lock_guard<std::mutex> lock2(ask_mutex_);
        pending_ask_ = nullptr;
    }
    if (!payload.done) return std::wstring();
    return payload.chosen;
}

bool AppWindow::PickSubmissionFolder(std::wstring& folder) {
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        MessageBoxW(hwnd_, L"无法打开文件夹选择框。", L"投稿至社区", MB_OK | MB_ICONERROR);
        return false;
    }
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dialog->SetTitle(L"选择要投稿的汉化文件夹");
    if (dialog->Show(hwnd_) != S_OK) return false;
    ComPtr<IShellItem> item;
    if (FAILED(dialog->GetResult(&item)) || !item) return false;
    PWSTR path = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) || !path) return false;
    folder = path;
    CoTaskMemFree(path);
    return true;
}

void AppWindow::ScanSubmissionDraft() {
    auto& draft = community_.draft();
    draft.file_names.clear();
    draft.scan_summary.clear();
    draft.scan_error.clear();
    draft.scan_ok = false;
    if (draft.folder.empty()) return;
    try {
        CommunityConfig config = LoadCommunityConfig(true);
        ScanResult scan = ScanSubmissionFolder(draft.folder, config);
        draft.scan_ok = true;
        draft.scan_summary = L"本地检查通过：" + std::to_wstring(scan.files.size()) + L" 个文件，" +
                             HumanSize(scan.total_size);
        for (const auto& file : scan.files) draft.file_names.push_back(file.relative_path);
    } catch (const Error& error) {
        draft.scan_error = error.message;
    } catch (const std::exception& error) {
        draft.scan_error = Utf8ToWide(error.what());
    }
}

void AppWindow::JoinCommunityWorker() {
    if (community_worker_.joinable()) {
        community_cancel_ = true;
        community_worker_.join();
    }
}

void AppWindow::RefreshCommunityAuth() {
    community_logged_in_ = HasStoredCommunityToken();
    try {
        const CommunityConfig config = LoadCommunityConfig(false);
        if (!config.IsConfigured()) {
            community_status_ = L"请先在 community.json 配置 GitHub OAuth Client ID 与投稿仓库。";
            return;
        }
    } catch (const Error&) {
        community_status_ = L"community.json 读取失败，请检查配置。";
        return;
    }
    if (!community_logged_in_) community_status_ = L"尚未登录 GitHub，请先登录。";
    else if (community_status_.empty() || community_status_ == L"尚未登录 GitHub，请先登录。") {
        community_status_ = L"GitHub 已登录，可以提交。";
    }
}

void AppWindow::BeginCommunityLogin() {
    if (community_busy_.load()) {
        if (!community_verify_uri_.empty()) {
            if (OpenBrowserUrl(community_verify_uri_)) {
                community_status_ = L"已重新打开 GitHub 授权页面；授权码 " + community_device_code_;
            } else {
                community_status_ = L"无法打开浏览器，请手动打开 " + community_verify_uri_ +
                                    L"；授权码 " + community_device_code_;
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    JoinCommunityWorker();
    community_cancel_ = false;
    community_busy_ = true;
    community_status_ = L"正在启动 GitHub 授权…";
    community_device_code_.clear();
    community_verify_uri_.clear();
    InvalidateRect(hwnd_, nullptr, FALSE);
    community_worker_ = std::thread([this] {
        try {
            CommunityConfig config = LoadCommunityConfig(true);
            if (!config.IsConfigured()) {
                throw MakeError(L"社区投稿尚未配置。", "COMMUNITY_SETUP",
                                L"请先在 community.json 填写 oauth_client_id 与 submissions_repo。");
            }
            DeviceFlow flow = StartDeviceFlow(config);
            const bool browser_opened = OpenBrowserUrl(flow.verification_uri);
            PostMessageW(hwnd_, WM_APP_COMMUNITY_LOGIN_PROMPT, 0,
                         (LPARAM) new CommunityLoginPrompt{Utf8ToWide(flow.user_code),
                                                           flow.verification_uri, browser_opened});
            DeviceLoginResult login = WaitForDeviceLogin(
                config, flow,
                [this, browser_opened](const std::wstring& text) {
                    if (browser_opened) {
                        PostMessageW(hwnd_, WM_APP_COMMUNITY_STATUS, 0,
                                     (LPARAM) new std::wstring(text));
                    }
                },
                [this] { return community_cancel_.load(); });
            StoreCommunityToken(login.token);
            PostMessageW(hwnd_, WM_APP_COMMUNITY_LOGIN_DONE, 1, 0);
        } catch (const Error& error) {
            PostMessageW(hwnd_, WM_APP_COMMUNITY_ERROR, 0, (LPARAM) new std::wstring(error.full_text()));
            PostMessageW(hwnd_, WM_APP_COMMUNITY_LOGIN_DONE, 0, 0);
        } catch (const std::exception& error) {
            PostMessageW(hwnd_, WM_APP_COMMUNITY_ERROR, 0,
                         (LPARAM) new std::wstring(L"GitHub 登录失败：" + Utf8ToWide(error.what())));
            PostMessageW(hwnd_, WM_APP_COMMUNITY_LOGIN_DONE, 0, 0);
        }
    });
}

void AppWindow::BeginCommunitySubmit() {
    if (community_busy_.load()) return;
    const auto& draft = community_.draft();
    if (!draft.scan_ok) {
        community_status_ = L"请先选择文件夹并完成本地检查。";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (Trim(draft.author).empty() || Trim(draft.project_name).empty() ||
        Trim(draft.project_version).empty() || Trim(draft.game_version).empty()) {
        community_status_ = L"作者、项目名称、汉化版本、游戏版本都必须填写。";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (!HasStoredCommunityToken()) {
        community_status_ = L"尚未登录 GitHub，请先点击“登录 GitHub”。";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    JoinCommunityWorker();
    community_cancel_ = false;
    community_busy_ = true;
    community_status_ = L"正在准备 Schema v2 投稿…";
    community_device_code_.clear();
    community_verify_uri_.clear();
    InvalidateRect(hwnd_, nullptr, FALSE);

    v2::SubmissionMetadataV2 metadata;
    metadata.author_name = WideToUtf8(draft.author);
    metadata.project_name = WideToUtf8(draft.project_name);
    metadata.game_version = WideToUtf8(draft.game_version);
    metadata.translation_version = WideToUtf8(draft.project_version);
    metadata.channel = WideToUtf8(draft.channel);
    metadata.changelog = WideToUtf8(draft.changelog);
    if (!Trim(draft.description).empty()) metadata.description = WideToUtf8(draft.description);
    if (!Trim(draft.project_id).empty()) metadata.project_id = WideToUtf8(draft.project_id);
    metadata.created_at = v2::UtcNowV2();
    metadata.submission_uid = v2::GenerateSubmissionUidV4();
    const std::wstring folder = draft.folder;

    community_worker_ = std::thread([this, metadata, folder]() mutable {
        try {
            CommunityConfig config = LoadCommunityConfig(true);
            const std::wstring token = LoadCommunityToken();
            if (token.empty()) {
                throw MakeError(L"尚未登录 GitHub。", "COMMUNITY_AUTH");
            }
            GitHubUser user = FetchCurrentUser(config, token);
            metadata.github_user = WideToUtf8(user.login);
            CommunityClient client(config, token);
            SubmissionV2SubmitResult result = client.SubmitFolderV2(
                folder, metadata,
                [this](const std::wstring& phase, int done, int total, const std::wstring& detail) {
                    std::wstring text = phase + L" " + std::to_wstring(done) + L"/" +
                                        std::to_wstring(total);
                    if (!detail.empty()) text += L"：" + detail;
                    PostMessageW(hwnd_, WM_APP_COMMUNITY_STATUS, 0, (LPARAM) new std::wstring(text));
                },
                [this](const std::wstring& text) {
                    PostMessageW(hwnd_, WM_APP_COMMUNITY_STATUS, 0, (LPARAM) new std::wstring(text));
                },
                [this] { return community_cancel_.load(); });
            auto* outcome = new CommunitySubmitOutcome;
            outcome->ok = true;
            outcome->result = result;
            PostMessageW(hwnd_, WM_APP_COMMUNITY_SUBMIT_DONE, 0, (LPARAM)outcome);
        } catch (const Error& error) {
            auto* outcome = new CommunitySubmitOutcome;
            outcome->ok = false;
            outcome->error = error.full_text();
            PostMessageW(hwnd_, WM_APP_COMMUNITY_SUBMIT_DONE, 0, (LPARAM)outcome);
        } catch (const std::exception& error) {
            auto* outcome = new CommunitySubmitOutcome;
            outcome->ok = false;
            outcome->error = L"投稿失败：" + Utf8ToWide(error.what());
            PostMessageW(hwnd_, WM_APP_COMMUNITY_SUBMIT_DONE, 0, (LPARAM)outcome);
        }
    });
}

void AppWindow::RefreshCommunityIndex() {
    if (community_index_thread_.joinable()) {
        community_index_cancel_ = true;
        community_index_thread_.join();
    }
    community_index_cancel_ = false;
    community_.BeginRefresh();
    InvalidateRect(hwnd_, nullptr, FALSE);
    community_index_thread_ = std::thread([this] {
        auto* payload = new CommunityIndexPayload;
        try {
            const std::wstring base =
                L"https://raw.githubusercontent.com/sennjukai/WTCNUP-Submissions-Test/approved-packages/";
            const std::string public_key =
                "1bf62ba098dad278b1bdd25a74cdc2656d94e2f1e5b1d85383bcb6630e92931a";
            CommunityIndexService service(
                base, JoinPath(AppDataDir(), L"community-index-cache"),
                {L"raw.githubusercontent.com"}, {}, 900, 2, public_key);
            CommunityIndexSnapshot snapshot;
            std::wstring error;
            if (!service.Refresh(snapshot, &error)) {
                throw MakeError(L"无法加载已签名 CommunityIndex。", "COMMUNITY_INDEX_HTTP",
                                error);
            }
            // Only expose versions whose ZIP is physically present in the
            // approved-packages branch. Use raw HEAD checks instead of the
            // REST tree endpoint so an unauthenticated API rate limit does not
            // hide the community list.
            HttpClient raw(ProxyMode::System, L"", 20, 10, false);
            for (const CommunityIndexAuthor& author : snapshot.index.authors()) {
                for (const CommunityIndexProject& project : author.projects) {
                    for (const CommunityIndexVersion& version : project.versions) {
                        if (version.status != L"published") continue;
                        if (version.release_tag.rfind(L"community-", 0) != 0) continue;
                        const std::wstring uid = version.release_tag.substr(10);
                        const std::wstring path = L"packages/" + uid + L"/" +
                                                  CommunityPackageVersionSegment(
                                                      version.translation_version) +
                                                  L"/submission.zip";
                        const HttpResponse check = raw.Head(
                            base + path, {{L"User-Agent", L"WTCNUP"}}, 20);
                        if (check.status == 200) {
                            payload->approved_package_paths.push_back(path);
                        }
                    }
                }
            }
            payload->index = std::move(snapshot.index);
            payload->ok = true;
        } catch (const Error& error) {
            payload->error = error.full_text();
        } catch (const std::exception& error) {
            payload->error = L"CommunityIndex 加载失败：" + Utf8ToWide(error.what());
        }
        PostMessageW(hwnd_, WM_APP_COMMUNITY_INDEX, 0, (LPARAM)payload);
    });
}

void AppWindow::ConfirmInstallOfficial() {
    if (state_.busy) return;
    if (config_.game_path.empty()) {
        MessageBoxW(hwnd_, L"请先设置 War Thunder 游戏目录，再安装软件官方汉化。", L"安装官方汉化",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    const int answer = MessageBoxW(
        hwnd_,
        L"是否安装软件官方汉化？\n\n此操作会清除此前安装的社区汉化/游戏原版汉化。",
        L"安装官方汉化", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
    if (answer != IDYES) return;
    view_ = View::Main;
    community_.CloseDetail();
    state_.status = L"正在准备安装软件官方汉化…";
    StartRun(false, true, true);
}

void AppWindow::RollbackLastCommunityInstall() {
    const std::wstring snapshot = LastCommunityInstallSnapshotPath();
    if (snapshot.empty()) {
        PostStatus(L"没有可回滚的社区安装。");
        return;
    }
    if (MessageBoxW(hwnd_, L"确定回滚最近一次社区安装吗？\n会恢复被覆盖的文件并删除本次新增文件。",
                    L"回滚社区安装", MB_YESNO | MB_ICONQUESTION) != IDYES) {
        return;
    }
    std::wstring error;
    try {
        if (!RollbackCommunityInstall(snapshot, &error)) {
            state_.error = true;
            state_.status = L"社区安装回滚失败";
            state_.note = error;
        } else {
            RemoveFile(CommunityCurrentStatePath());
            RefreshFromConfig();
            state_.error = false;
            state_.status = L"社区安装已回滚";
            state_.note = L"已恢复安装前的文件、标记和旧安装清单。";
        }
    } catch (const Error& error_value) {
        state_.error = true;
        state_.status = L"社区安装回滚失败";
        state_.note = error_value.full_text();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::BeginCommunityInstall(size_t project_index) {
    if (project_index >= community_.projects().size()) return;
    const CommunityProject project = community_.projects()[project_index];
    if (community_.IsMockData() || project.mock) {
        PostStatus(L"该项目不是已签名的社区项目，不能下载或安装。");
        return;
    }
    if (project.release_tag.empty() || project.asset_name.empty() ||
        project.asset_sha256.size() != 64 || project.asset_size == 0) {
        PostStatus(L"该项目缺少 Release/Asset 元数据，拒绝下载。");
        return;
    }
    if (config_.game_path.empty()) {
        MessageBoxW(hwnd_, L"请先设置 War Thunder 游戏目录，再安装社区项目。", L"社区安装",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    view_ = View::Main;
    community_search_focus_ = false;
    community_.CloseDetail();
    state_.progress = 0.0;
    state_.status = L"正在准备社区 Mod 下载…";
    state_.note = L"正在定位 Release 和 Asset，准备下载。";
    InvalidateRect(hwnd_, nullptr, FALSE);
    if (community_install_thread_.joinable()) {
        community_install_cancel_ = true;
        community_install_thread_.join();
    }
    community_install_cancel_ = false;
    const std::wstring game_path = config_.game_path;
    const std::vector<std::wstring> protected_paths = config_.protected_paths;
    const std::wstring proxy = config_.proxy;
    PostStatus(L"正在定位并下载社区 Release…");
    community_install_thread_ = std::thread([this, project, game_path, protected_paths, proxy] {
        auto* payload = new CommunityInstallPayload;
        CommunityIndexVersion version;
        version.translation_version = project.version;
        version.channel = project.channel;
        version.release_tag = project.release_tag;
        version.asset_name = project.asset_name;
        version.asset_sha256 = project.asset_sha256;
        version.asset_size = project.asset_size;
        version.status = L"published";
        CommunityDownloadOptions options;
        options.proxy = proxy;
        CommunityDownloadResult package;
        std::wstring error;
        const bool downloaded = CommunityReleaseDownloader().DownloadAndExtract(
            version, options,
            [this](int64_t done, int64_t total, double) {
                const double fraction = total > 0 ? (double)done / (double)total : -1.0;
                const std::wstring text = total > 0
                    ? L"正在下载社区包：" + std::to_wstring(done * 100 / total) + L"%"
                    : L"正在下载社区包…";
                PostProgress(fraction, text);
                PostStatus(L"正在下载社区 Mod…");
            },
            [this](const std::wstring& text) { PostStatus(text); },
            [this] { return community_install_cancel_.load(); }, package, &error);
        if (!downloaded) {
            payload->error = error;
        } else {
            InstallReport report;
            const ProtectedPathPolicy policy(protected_paths);
            if (!InstallCommunityPackage(package, game_path, project.author_id, project.author,
                                         policy, {}, &report, &error)) {
                payload->error = error;
            } else {
                CommunityCurrentState current;
                current.author_id = project.author_id;
                current.author_name = project.author;
                current.project_id = project.project_id;
                current.project_name = project.name;
                current.channel = project.channel;
                current.translation_version = version.translation_version;
                current.release_tag = version.release_tag;
                current.asset_name = version.asset_name;
                current.asset_sha256 = version.asset_sha256;
                current.asset_size = version.asset_size;
                SaveCommunityCurrentState(current);
                payload->ok = true;
                payload->summary = report.summary();
            }
            package.workspace.Cleanup();
        }
        if (!payload->error.empty() && !payload->ok) {
            PostStatus(L"社区安装失败：" + payload->error);
        } else {
            PostStatus(L"社区安装完成：" + payload->summary);
        }
        PostMessageW(hwnd_, WM_APP_COMMUNITY_INSTALL, 0, (LPARAM)payload);
    });
}

// ===========================================================================
// 资源
// ===========================================================================
void AppWindow::LoadFont() {
    if (GetEnv(L"WTU_NO_EMBEDDED_FONT") == L"1") return;  // 排障开关
    HRSRC resource = FindResourceW(instance_, MAKEINTRESOURCEW(kFontResourceId), RT_RCDATA);
    if (!resource) return;
    HGLOBAL loaded = LoadResource(instance_, resource);
    if (!loaded) return;
    DWORD size = SizeofResource(instance_, resource);
    void* data = LockResource(loaded);
    if (!data || size == 0) return;
    std::vector<uint8_t> bytes((uint8_t*)data, (uint8_t*)data + size);

    font_file_loader_ = new FontFileLoader(bytes);
    font_collection_loader_ = new FontCollectionLoader(dwrite_factory_.Get(), font_file_loader_);
    if (FAILED(dwrite_factory_->RegisterFontFileLoader(font_file_loader_))) return;
    if (FAILED(dwrite_factory_->RegisterFontCollectionLoader(font_collection_loader_))) return;

    static const wchar_t kKey[] = L"wtu-embedded-font";
    ComPtr<IDWriteFontCollection> collection;
    if (FAILED(dwrite_factory_->CreateCustomFontCollection(font_collection_loader_, kKey, sizeof(kKey),
                                                           &collection))) {
        return;
    }
    UINT32 index = 0;
    BOOL exists = FALSE;
    if (SUCCEEDED(collection->FindFamilyName(kFontFamily, &index, &exists)) && exists) {
        font_collection_ = collection;
        font_family_ = kFontFamily;
    }
}

void AppWindow::CreateTextFormats() {
    formats_.clear();
    for (int i = 0; i < 10; ++i) formats_.push_back(nullptr);
}

IDWriteTextFormat* AppWindow::FormatRole(TextRole role, DWRITE_FONT_WEIGHT weight,
                                        DWRITE_TEXT_ALIGNMENT alignment) {
    if (weight == DWRITE_FONT_WEIGHT_NORMAL) weight = TextRoleWeight(role);
    return Format(TextRoleSize(role), weight, alignment);
}

IDWriteTextFormat* AppWindow::Format(float size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT alignment) {
    // 按 (大小, 粗细, 对齐) 缓存
    struct Key {
        float size;
        int weight;
        int alignment;
        bool operator<(const Key& other) const {
            if (size != other.size) return size < other.size;
            if (weight != other.weight) return weight < other.weight;
            return alignment < other.alignment;
        }
    };
    static std::map<Key, ComPtr<IDWriteTextFormat>> cache;
    Key key{size, (int)weight, (int)alignment};
    auto it = cache.find(key);
    if (it != cache.end()) return it->second.Get();
    ComPtr<IDWriteTextFormat> format;
    std::wstring family = font_family_.empty() ? kFallbackFamily : font_family_;
    HRESULT hr = dwrite_factory_->CreateTextFormat(family.c_str(), font_collection_.Get(), weight,
                                                   DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size,
                                                   L"zh-CN", &format);
    if (FAILED(hr)) {
        dwrite_factory_->CreateTextFormat(kFallbackFamily, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                          DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN", &format);
    }
    if (!format) return nullptr;
    format->SetTextAlignment(alignment);
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    cache[key] = format;
    return format.Get();
}

void AppWindow::CreateDeviceResources() {
    if (!d2d_factory_) {
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr,
                          reinterpret_cast<void**>(d2d_factory_.GetAddressOf()));
    }
    if (!dwrite_factory_) {
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                            reinterpret_cast<IUnknown**>(dwrite_factory_.GetAddressOf()));
        LoadFont();
    }
    if (!render_target_ && d2d_factory_) {
        RECT client{};
        GetClientRect(hwnd_, &client);
        D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), (float)dpi_, (float)dpi_);
        D2D1_HWND_RENDER_TARGET_PROPERTIES hwnd_properties = D2D1::HwndRenderTargetProperties(
            hwnd_, D2D1::SizeU(std::max<LONG>(1, client.right), std::max<LONG>(1, client.bottom)));
        d2d_factory_->CreateHwndRenderTarget(properties, hwnd_properties, &render_target_);
    }
}

void AppWindow::DiscardDeviceResources() { render_target_.Reset(); }

// ===========================================================================
// 绘制辅助
// ===========================================================================
void AppWindow::DrawTextBlock(const std::wstring& text, D2D1_RECT_F rect, IDWriteTextFormat* format,
                              D2D1_COLOR_F color, DWRITE_TEXT_ALIGNMENT alignment) {
    if (!render_target_ || !format || text.empty()) return;
    format->SetTextAlignment(alignment);
    ComPtr<ID2D1SolidColorBrush> brush;
    render_target_->CreateSolidColorBrush(color, &brush);
    ComPtr<IDWriteTextLayout> layout;
    dwrite_factory_->CreateTextLayout(text.c_str(), (UINT32)text.size(), format,
                                      std::max(1.0f, rect.right - rect.left),
                                      std::max(1.0f, rect.bottom - rect.top), &layout);
    if (layout) {
        // 用 TextLayout 绘制：不按布局框裁剪，避免内置字体上伸部被切掉
        render_target_->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), layout.Get(), brush.Get(),
                                       D2D1_DRAW_TEXT_OPTIONS_NONE);
    }
    format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
}

std::wstring AppWindow::EllipsizeOneLine(const std::wstring& text, float max_width,
                                         IDWriteTextFormat* format) {
    if (text.empty() || MeasureTextWidth(text, format) <= max_width) return text;
    const std::wstring suffix = L"…";
    size_t end = text.size();
    while (end > 0) {
        --end;
        std::wstring candidate = text.substr(0, end) + suffix;
        if (MeasureTextWidth(candidate, format) <= max_width) return candidate;
    }
    return suffix;
}

float AppWindow::MeasureTextWidth(const std::wstring& text, IDWriteTextFormat* format) {
    if (!dwrite_factory_ || !format || text.empty()) return 0.0f;
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(dwrite_factory_->CreateTextLayout(text.c_str(), (UINT32)text.size(), format, 4096.0f, 100.0f,
                                                 &layout)) ||
        !layout) {
        return 0.0f;
    }
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(layout->GetMetrics(&metrics))) return 0.0f;
    return metrics.widthIncludingTrailingWhitespace;
}

void AppWindow::DrawCard(D2D1_RECT_F rect) {
    ComPtr<ID2D1SolidColorBrush> fill;
    ComPtr<ID2D1SolidColorBrush> border;
    render_target_->CreateSolidColorBrush(kCard, &fill);
    render_target_->CreateSolidColorBrush(kCardBorder, &border);
    D2D1_ROUNDED_RECT rounded = D2D1::RoundedRect(rect, 10.0f, 10.0f);
    render_target_->FillRoundedRectangle(rounded, fill.Get());
    render_target_->DrawRoundedRectangle(rounded, border.Get(), 1.0f);
}

void AppWindow::DrawCardTitle(D2D1_RECT_F card, const std::wstring& title) {
    ComPtr<ID2D1SolidColorBrush> violet;
    render_target_->CreateSolidColorBrush(kViolet, &violet);
    D2D1_RECT_F bar = Rect(card.left + 16, card.top + 12, card.left + 19, card.top + 20);
    render_target_->DrawLine(D2D1::Point2F(bar.left + 1.5f, bar.top), D2D1::Point2F(bar.left + 1.5f, bar.bottom), violet.Get(), 3.0f);
    DrawTextBlock(title, Rect(card.left + 26, card.top + 9, card.right - 16, card.top + 31),
                  FormatRole(TextRole::SectionTitle), kText);
}

void AppWindow::DrawButton(const Button& button) {
    ComPtr<ID2D1SolidColorBrush> fill;
    ComPtr<ID2D1SolidColorBrush> text;
    ComPtr<ID2D1SolidColorBrush> border;
    D2D1_ROUNDED_RECT rounded = D2D1::RoundedRect(button.rect, 8.0f, 8.0f);
    if (button.kind == 3) {
        D2D1_COLOR_F text_color = button.active ? kAccent : kTextMuted;
        if (button.active) {
            render_target_->CreateSolidColorBrush(kSubtle, &fill);
            render_target_->FillRoundedRectangle(rounded, fill.Get());
        } else if (button.id == hover_) {
            render_target_->CreateSolidColorBrush(kSubtleHover, &fill);
            render_target_->FillRoundedRectangle(rounded, fill.Get());
        }
        if (button.id == keyboard_focus_) {
            ComPtr<ID2D1SolidColorBrush> focus;
            render_target_->CreateSolidColorBrush(kAccent, &focus);
            render_target_->DrawRoundedRectangle(rounded, focus.Get(), 1.5f);
        }
        DrawTextBlock(button.label, Rect(button.rect.left, button.rect.top + 6, button.rect.right,
                                         button.rect.bottom),
                      FormatRole(TextRole::Navigation,
                                 button.active ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                 DWRITE_TEXT_ALIGNMENT_CENTER),
                      text_color, DWRITE_TEXT_ALIGNMENT_CENTER);
        return;
    }
    if (!button.enabled) {
        render_target_->CreateSolidColorBrush(kDisabledBg, &fill);
        render_target_->CreateSolidColorBrush(Color(0x8A94A6), &text);
        render_target_->FillRoundedRectangle(rounded, fill.Get());
    } else if (button.kind == 0) {
        render_target_->CreateSolidColorBrush(button.id == hover_ ? kAccentHover : kAccent, &fill);
        render_target_->CreateSolidColorBrush(kWhite, &text);
        render_target_->FillRoundedRectangle(rounded, fill.Get());
    } else if (button.kind == 1) {
        render_target_->CreateSolidColorBrush(button.id == hover_ ? kSubtleHover : kSubtle, &fill);
        render_target_->CreateSolidColorBrush(kSubtleText, &text);
        render_target_->FillRoundedRectangle(rounded, fill.Get());
    } else {
        render_target_->CreateSolidColorBrush(kCard, &fill);
        render_target_->CreateSolidColorBrush(kSubtleHover, &border);
        render_target_->FillRoundedRectangle(rounded, fill.Get());
        render_target_->DrawRoundedRectangle(rounded, border.Get(), 1.0f);
        render_target_->CreateSolidColorBrush(kTextMuted, &text);
    }
    if (button.id == keyboard_focus_) {
        ComPtr<ID2D1SolidColorBrush> focus;
        render_target_->CreateSolidColorBrush(kAccent, &focus);
        render_target_->DrawRoundedRectangle(rounded, focus.Get(), 1.5f);
    }
    D2D1_RECT_F text_rect = button.rect;
    text_rect.top += 8;
    DrawTextBlock(button.label, text_rect, FormatRole(TextRole::Button, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER),
                  !button.enabled ? Color(0x6F7A8C)
                                  : (button.kind == 0 ? kWhite : (button.kind == 1 ? kSubtleText : kTextMuted)),
                  DWRITE_TEXT_ALIGNMENT_CENTER);
}

void AppWindow::DrawCheckbox(D2D1_RECT_F rect, bool checked, const std::wstring& label) {
    ComPtr<ID2D1SolidColorBrush> border;
    ComPtr<ID2D1SolidColorBrush> fill;
    render_target_->CreateSolidColorBrush(checked ? kAccent : kTextFaint, &border);
    D2D1_ROUNDED_RECT box = D2D1::RoundedRect(rect, 4.0f, 4.0f);
    if (checked) {
        render_target_->CreateSolidColorBrush(kAccent, &fill);
        render_target_->FillRoundedRectangle(box, fill.Get());
        ComPtr<ID2D1SolidColorBrush> tick;
        render_target_->CreateSolidColorBrush(kWhite, &tick);
        render_target_->DrawLine(D2D1::Point2F(rect.left + 3.5f, rect.top + 8.0f),
                                 D2D1::Point2F(rect.left + 6.5f, rect.top + 11.0f), tick.Get(), 1.8f);
        render_target_->DrawLine(D2D1::Point2F(rect.left + 6.5f, rect.top + 11.0f),
                                 D2D1::Point2F(rect.left + 12.0f, rect.top + 4.5f), tick.Get(), 1.8f);
    } else {
        render_target_->DrawRoundedRectangle(box, border.Get(), 1.2f);
    }
    DrawTextBlock(label, Rect(rect.right + 8, rect.top - 2, rect.right + 8 + 180, rect.top + 20),
                  FormatRole(TextRole::Body), kTextMuted);
}

void AppWindow::DrawProgress(D2D1_RECT_F rect, double fraction) {
    ComPtr<ID2D1SolidColorBrush> track;
    ComPtr<ID2D1SolidColorBrush> fill;
    render_target_->CreateSolidColorBrush(kProgressTrack, &track);
    const float radius = std::max(1.0f, (rect.bottom - rect.top) / 2.0f);
    D2D1_ROUNDED_RECT rounded = D2D1::RoundedRect(rect, radius, radius);
    render_target_->FillRoundedRectangle(rounded, track.Get());
    float width = rect.right - rect.left;
    if (width <= 2) return;
    if (fraction < 0) {
        if (!state_.busy) return;
        float block = width * 0.28f;
        float offset = (float)((phase_ * 1.4) - std::floor(phase_ * 1.4)) * (width + block) - block;
        float left = std::max(rect.left, rect.left + offset);
        float right = std::min(rect.right, rect.left + offset + block);
        if (right <= left) return;
        render_target_->CreateSolidColorBrush(Color(0xA9BFEA), &fill);
        render_target_->FillRoundedRectangle(D2D1::RoundedRect(Rect(left, rect.top, right, rect.bottom),
                                                               radius, radius),
                                             fill.Get());
    } else {
        float clamped = (float)Clamp((float)fraction, 0.0f, 1.0f);
        render_target_->CreateSolidColorBrush(kAccent, &fill);
        render_target_->FillRoundedRectangle(
            D2D1::RoundedRect(Rect(rect.left, rect.top, rect.left + width * clamped, rect.bottom),
                              radius, radius),
            fill.Get());
    }
}

void AppWindow::DrawWindowButtons() {
    for (const Button& button : buttons_) {
        if (button.id != kButtonMinimize && button.id != kButtonMaximize && button.id != kButtonClose &&
            button.id != kButtonSettings) {
            continue;
        }
        bool hovered = button.id == hover_;
        if (hovered) {
            ComPtr<ID2D1SolidColorBrush> brush;
            render_target_->CreateSolidColorBrush(button.id == kButtonClose ? Color(0xE8A0B4)
                                                                            : Color(0xE8ECF4),
                                                  &brush);
            render_target_->FillRoundedRectangle(D2D1::RoundedRect(button.rect, 3.0f, 3.0f), brush.Get());
        }
        ComPtr<ID2D1SolidColorBrush> glyph;
        render_target_->CreateSolidColorBrush(hovered && button.id == kButtonClose ? kWhite : kTextMuted, &glyph);
        float cx = (button.rect.left + button.rect.right) / 2;
        float cy = (button.rect.top + button.rect.bottom) / 2;
        if (button.id == kButtonSettings) {
            // 齿轮：外圈 + 内圈 + 8 根短齿
            render_target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 6.2f, 6.2f), glyph.Get(), 1.3f);
            render_target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 2.4f, 2.4f), glyph.Get(), 1.2f);
            for (int i = 0; i < 8; ++i) {
                double angle = i * 3.14159265358979323846 / 4.0;
                float x1 = cx + (float)std::cos(angle) * 6.8f;
                float y1 = cy + (float)std::sin(angle) * 6.8f;
                float x2 = cx + (float)std::cos(angle) * 9.2f;
                float y2 = cy + (float)std::sin(angle) * 9.2f;
                render_target_->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), glyph.Get(), 1.6f);
            }
        } else if (button.id == kButtonMinimize) {
            render_target_->DrawLine(D2D1::Point2F(cx - 6, cy + 0.5f), D2D1::Point2F(cx + 6, cy + 0.5f),
                                     glyph.Get(), 1.2f);
        } else if (button.id == kButtonMaximize) {
            if (maximized_) {
                render_target_->DrawRectangle(Rect(cx - 5, cy - 5, cx + 2, cy + 2), glyph.Get(), 1.2f);
                render_target_->DrawRectangle(Rect(cx - 2, cy - 2, cx + 5, cy + 5), glyph.Get(), 1.2f);
            } else {
                render_target_->DrawRectangle(Rect(cx - 5, cy - 5, cx + 5, cy + 5), glyph.Get(), 1.2f);
            }
        } else {
            render_target_->DrawLine(D2D1::Point2F(cx - 5, cy - 5), D2D1::Point2F(cx + 5, cy + 5), glyph.Get(),
                                     1.2f);
            render_target_->DrawLine(D2D1::Point2F(cx + 5, cy - 5), D2D1::Point2F(cx - 5, cy + 5), glyph.Get(),
                                     1.2f);
        }
    }
}

// ===========================================================================
// 截图（自检用）
// ===========================================================================
static int GetEncoderClsid(const wchar_t* format, CLSID* clsid) {
    UINT count = 0;
    UINT size = 0;
    Gdiplus::GetImageEncodersSize(&count, &size);
    if (size == 0) return -1;
    std::vector<uint8_t> buffer(size);
    auto* encoders = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buffer.data());
    if (Gdiplus::GetImageEncoders(count, size, encoders) != Gdiplus::Ok) return -1;
    for (UINT i = 0; i < count; ++i) {
        if (wcscmp(encoders[i].MimeType, format) == 0) {
            *clsid = encoders[i].Clsid;
            return (int)i;
        }
    }
    return -1;
}

static bool CaptureClientToPng(HWND hwnd, const std::wstring& path) {
    RECT client{};
    GetClientRect(hwnd, &client);
    int width = client.right - client.left;
    int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) return false;

    HDC screen = GetDC(hwnd);
    HDC memory = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, width, height);
    HGDIOBJ old = SelectObject(memory, bitmap);
    BitBlt(memory, 0, 0, width, height, screen, 0, 0, SRCCOPY);
    SelectObject(memory, old);
    DeleteDC(memory);
    ReleaseDC(hwnd, screen);

    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) {
        DeleteObject(bitmap);
        return false;
    }
    bool saved = false;
    {
        Gdiplus::Bitmap image(bitmap, nullptr);
        CLSID png{};
        if (GetEncoderClsid(L"image/png", &png) >= 0) {
            saved = image.Save(path.c_str(), &png, nullptr) == Gdiplus::Ok;
        }
    }
    Gdiplus::GdiplusShutdown(token);
    DeleteObject(bitmap);
    return saved;
}

// ===========================================================================
// 简易表单对话框（设置页添加/编辑用）
// ===========================================================================
struct FormContext {
    std::vector<FormField>* fields = nullptr;
    std::vector<HWND> edits;
    bool ok = false;
};

static LRESULT CALLBACK FormDialogProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    auto* context = reinterpret_cast<FormContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_COMMAND:
            if (!context) break;
            if (LOWORD(wparam) == IDOK) {
                for (size_t i = 0; i < context->edits.size() && i < context->fields->size(); ++i) {
                    int length = GetWindowTextLengthW(context->edits[i]);
                    std::wstring value((size_t)std::max(0, length) + 1, L'\0');
                    if (length > 0) GetWindowTextW(context->edits[i], value.data(), length + 1);
                    value.resize((size_t)std::max(0, length));
                    (*context->fields)[i].value = Trim(value);
                }
                context->ok = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (LOWORD(wparam) == IDCANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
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

static bool ShowFormDialog(HWND owner, const std::wstring& title, std::vector<FormField>& fields) {
    static bool registered = false;
    HINSTANCE instance = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW cls{};
        cls.cbSize = sizeof(cls);
        cls.lpfnWndProc = FormDialogProc;
        cls.hInstance = instance;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.hbrBackground = CreateSolidBrush(RGB(255, 255, 255));
        cls.lpszClassName = L"WtuFormDialog";
        RegisterClassExW(&cls);
        registered = true;
    }

    int row_height = 58;
    int width = 520;
    int height = 104 + (int)fields.size() * row_height;
    RECT owner_rect{};
    GetWindowRect(owner, &owner_rect);
    int x = owner_rect.left + ((owner_rect.right - owner_rect.left) - width) / 2;
    int y = owner_rect.top + ((owner_rect.bottom - owner_rect.top) - height) / 2;

    HWND dialog = CreateWindowExW(WS_EX_DLGMODALFRAME, L"WtuFormDialog", title.c_str(),
                                  WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, width, height, owner, nullptr,
                                  instance, nullptr);
    if (!dialog) return false;

    FormContext context;
    context.fields = &fields;
    SetWindowLongPtrW(dialog, GWLP_USERDATA, (LONG_PTR)&context);

    UINT dpi = GetDpiForWindow(owner);
    if (dpi == 0) dpi = 96;
    HFONT font = CreateFontW(-MulDiv(10, (int)dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    SendMessageW(dialog, WM_SETICON, ICON_SMALL, 0);

    for (size_t i = 0; i < fields.size(); ++i) {
        int top = 18 + (int)i * row_height;
        HWND label = CreateWindowExW(0, L"STATIC", fields[i].label.c_str(), WS_CHILD | WS_VISIBLE,
                                    20, top, width - 40, 20, dialog, nullptr, instance, nullptr);
        HWND edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", fields[i].value.c_str(),
                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 20, top + 22,
                                    width - 40, 27, dialog, (HMENU)(INT_PTR)(100 + i), instance, nullptr);
        SendMessageW(label, WM_SETFONT, (WPARAM)font, TRUE);
        SendMessageW(edit, WM_SETFONT, (WPARAM)font, TRUE);
        context.edits.push_back(edit);
    }

    int button_top = height - 52;
    HWND ok = CreateWindowExW(0, L"BUTTON", L"确定", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                              width - 200, button_top, 80, 30, dialog, (HMENU)IDOK, instance, nullptr);
    HWND cancel = CreateWindowExW(0, L"BUTTON", L"取消", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                  width - 108, button_top, 80, 30, dialog, (HMENU)IDCANCEL, instance, nullptr);
    SendMessageW(ok, WM_SETFONT, (WPARAM)font, TRUE);
    SendMessageW(cancel, WM_SETFONT, (WPARAM)font, TRUE);

    EnableWindow(owner, FALSE);
    ShowWindow(dialog, SW_SHOW);
    SetForegroundWindow(dialog);
    if (!context.edits.empty()) SetFocus(context.edits.front());

    MSG message{};
    while (IsWindow(dialog) && GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(dialog, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    DeleteObject(font);
    return context.ok;
}

static bool IsValidHttpUrl(const std::wstring& url) {
    std::wstring lowered = ToLower(Trim(url));
    if (lowered.rfind(L"{browser_url}", 0) == 0 || lowered.rfind(L"{api_url}", 0) == 0) return true;
    if (lowered.rfind(L"http://", 0) != 0 && lowered.rfind(L"https://", 0) != 0) return false;
    size_t scheme = lowered.find(L"://");
    if (scheme == std::wstring::npos) return false;
    std::wstring rest = lowered.substr(scheme + 3);
    std::wstring host = rest.substr(0, rest.find_first_of(L"/?#"));
    return !host.empty();
}

// ===========================================================================
// 布局
// ===========================================================================
void AppWindow::AddNavButtons(float width) {
    const float tab_w = 84;
    const float gap = 4;
    const float y = 9;
    const float h = 28;
    const float right = width - 120;
    const float start = right - (tab_w * 3 + gap * 2);
    buttons_.push_back({kButtonNavOfficial, Rect(start, y, start + tab_w, y + h), L"汉化更新", 3, true,
                        view_ == View::Main});
    buttons_.push_back({kButtonNavCommunity, Rect(start + tab_w + gap, y, start + tab_w * 2 + gap, y + h),
                        L"社区汉化", 3, true, view_ == View::Community});
    buttons_.push_back({kButtonNavSettings, Rect(start + (tab_w + gap) * 2, y,
                                                 start + (tab_w + gap) * 2 + tab_w, y + h),
                        L"设置", 3, true, view_ == View::Settings});
}

void AppWindow::LayoutMain(float width, float height) {
    buttons_.clear();
    const float margin = 16;
    float title_h = 44;
    float card_w = width - margin * 2;
    float y = title_h + 6;

    // 窗口按钮
    float btn_top = 9;
    buttons_.push_back({kButtonClose, Rect(width - 40, btn_top, width - 8, btn_top + 28), L"", 2, true});
    if (!auto_mode_) {
        buttons_.push_back({kButtonMaximize, Rect(width - 76, btn_top, width - 44, btn_top + 28), L"", 2, true});
    }
    buttons_.push_back({kButtonMinimize, Rect(width - 112, btn_top, width - 80, btn_top + 28), L"", 2, true});
    if (!auto_mode_) {
        AddNavButtons(width);
    }

    float info_h = 142;
    float path_h = 138.0f + (state_.path_note.empty() ? 0.0f : 18.0f) +
                   (state_.blk_state.empty() ? 0.0f : 18.0f);
    float status_h = 128;
    float action_h = 152;

    D2D1_RECT_F info = Rect(margin, y, margin + card_w, y + info_h);
    y += info_h + 10;
    D2D1_RECT_F path = Rect(margin, y, margin + card_w, y + path_h);
    y += path_h + 10;
    D2D1_RECT_F status = Rect(margin, y, margin + card_w, y + status_h);
    y += status_h + 10;
    float action_top = height - margin - action_h;
    float notes_bottom = action_top - 10;
    float notes_top = y;
    if (notes_bottom - notes_top < 80) notes_bottom = notes_top + 80;
    D2D1_RECT_F notes = Rect(margin, notes_top, margin + card_w, notes_bottom);
    D2D1_RECT_F action = Rect(margin, action_top, margin + card_w, action_top + action_h);

    // 信息卡
    {
        DrawCard(info);
        float left = info.left + 16;
        float value_x = info.left + 108;
        DrawTextBlock(L"版本信息", Rect(left + 10, info.top + 10, info.right - 16, info.top + 34),
                      FormatRole(TextRole::SectionTitle), kText);
        ComPtr<ID2D1SolidColorBrush> violet;
        render_target_->CreateSolidColorBrush(kViolet, &violet);
        render_target_->FillRoundedRectangle(
            D2D1::RoundedRect(Rect(left, info.top + 10, left + 3, info.top + 24), 1.5f, 1.5f), violet.Get());
        DrawTextBlock(L"当前版本：", Rect(left + 10, info.top + 38, value_x, info.top + 58), FormatRole(TextRole::Body),
                      kTextMuted);
        DrawTextBlock(state_.local_version, Rect(value_x, info.top + 36, info.right - 16, info.top + 60),
                      FormatRole(TextRole::CardTitle), kAccent);
        DrawTextBlock(L"最新版本：", Rect(left + 10, info.top + 64, value_x, info.top + 84), FormatRole(TextRole::Body),
                      kTextMuted);
        DrawTextBlock(state_.remote_version, Rect(value_x, info.top + 62, info.right - 16, info.top + 86),
                      FormatRole(TextRole::CardTitle), kAccent);
        DrawTextBlock(state_.published, Rect(value_x, info.top + 88, info.right - 16, info.top + 102),
                      FormatRole(TextRole::Metadata), kTextFaint);
        DrawTextBlock(L"汉化作者：", Rect(left + 10, info.top + 106, value_x, info.top + 124), FormatRole(TextRole::Secondary),
                      kTextMuted);
        DrawTextBlock(state_.author_name, Rect(value_x, info.top + 106, info.right - 16, info.top + 124),
                      FormatRole(TextRole::Secondary), kText);
        DrawTextBlock(L"下载源：", Rect(left + 10, info.top + 122, value_x, info.top + 140), FormatRole(TextRole::Secondary),
                      kTextMuted);
        DrawTextBlock(state_.source_name, Rect(value_x, info.top + 122, info.right - 16, info.top + 140),
                      FormatRole(TextRole::Secondary), kText);
    }

    // 路径卡
    {
        DrawCard(path);
        float left = path.left + 16;
        DrawTextBlock(L"War Thunder 路径", Rect(left + 10, path.top + 10, path.right - 16, path.top + 34),
                      FormatRole(TextRole::SectionTitle), kText);
        ComPtr<ID2D1SolidColorBrush> violet;
        render_target_->CreateSolidColorBrush(kViolet, &violet);
        render_target_->FillRoundedRectangle(
            D2D1::RoundedRect(Rect(left, path.top + 10, left + 3, path.top + 24), 1.5f, 1.5f), violet.Get());
        DrawTextBlock(state_.game_path, Rect(left + 10, path.top + 38, path.right - 16, path.top + 70),
                      FormatRole(TextRole::Body), kText);
        float row = path.top + 74;
        buttons_.push_back({kButtonChangeDir, Rect(left + 10, row, left + 100, row + 32), L"更改目录…", 1, true});
        buttons_.push_back({kButtonAutoDetect, Rect(left + 108, row, left + 182, row + 32), L"自动检测", 1, true});
        buttons_.push_back({kButtonBlk, Rect(left + 190, row, left + 336, row + 32), L"开启自定义本地化…", 1,
                            true});
        float note_y = row + 38;
        if (!state_.path_note.empty()) {
            DrawTextBlock(state_.path_note, Rect(left + 10, note_y, path.right - 16, note_y + 18), FormatRole(TextRole::Metadata),
                          Color(0xB07C4A));
            note_y += 18;
        }
        if (!state_.blk_state.empty()) {
            DrawTextBlock(state_.blk_state, Rect(left + 10, note_y, path.right - 16, note_y + 18), FormatRole(TextRole::Metadata),
                          kTextMuted);
        }
    }

    // 状态卡
    {
        DrawCard(status);
        float left = status.left + 16;
        DrawTextBlock(L"状态", Rect(left + 10, status.top + 10, status.right - 16, status.top + 30),
                      FormatRole(TextRole::SectionTitle), kText);
        ComPtr<ID2D1SolidColorBrush> violet;
        render_target_->CreateSolidColorBrush(kViolet, &violet);
        render_target_->FillRoundedRectangle(
            D2D1::RoundedRect(Rect(left, status.top + 10, left + 3, status.top + 24), 1.5f, 1.5f), violet.Get());
        ComPtr<ID2D1SolidColorBrush> dot;
        D2D1_COLOR_F dot_color = state_.error ? kError : (state_.busy ? kAccent : kJade);
        render_target_->CreateSolidColorBrush(dot_color, &dot);
        render_target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(left + 14, status.top + 44), 5, 5), dot.Get());
        DrawTextBlock(state_.status, Rect(left + 28, status.top + 34, status.right - 16, status.top + 64),
                      FormatRole(TextRole::Body), kText);
        DrawProgress(Rect(left + 10, status.top + 72, status.right - 16, status.top + 86), state_.progress);
        DrawTextBlock(state_.note, Rect(left + 10, status.top + 94, status.right - 16, status.top + 118),
                      FormatRole(TextRole::Metadata), kTextMuted);
    }

    // 更新说明
    {
        DrawCard(notes);
        float left = notes.left + 16;
        DrawTextBlock(L"更新说明", Rect(left + 10, notes.top + 10, notes.right - 16, notes.top + 32),
                      FormatRole(TextRole::SectionTitle), kText);
        ComPtr<ID2D1SolidColorBrush> violet;
        render_target_->CreateSolidColorBrush(kViolet, &violet);
        render_target_->FillRoundedRectangle(
            D2D1::RoundedRect(Rect(left, notes.top + 10, left + 3, notes.top + 24), 1.5f, 1.5f), violet.Get());
        notes_rect_ = Rect(left + 10, notes.top + 38, notes.right - 22, notes.bottom - 12);
        ComPtr<ID2D1SolidColorBrush> inner;
        render_target_->CreateSolidColorBrush(kInner, &inner);
        render_target_->FillRoundedRectangle(D2D1::RoundedRect(notes_rect_, 6, 6), inner.Get());
        if (!state_.release_notes.empty()) {
            ComPtr<IDWriteTextLayout> layout;
            IDWriteTextFormat* format = FormatRole(TextRole::Secondary);
            dwrite_factory_->CreateTextLayout(state_.release_notes.c_str(), (UINT32)state_.release_notes.size(),
                                              format, notes_rect_.right - notes_rect_.left - 16,
                                              notes_rect_.bottom - notes_rect_.top - 8, &layout);
            if (layout) {
                DWRITE_TEXT_METRICS metrics{};
                layout->GetMetrics(&metrics);
                notes_content_height_ = metrics.height;
                max_scroll_ = std::max(0.0f, metrics.height - (notes_rect_.bottom - notes_rect_.top) + 8);
                scroll_ = Clamp(scroll_, 0.0f, max_scroll_);
                render_target_->PushAxisAlignedClip(notes_rect_, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                ComPtr<ID2D1SolidColorBrush> text_brush;
                render_target_->CreateSolidColorBrush(kText, &text_brush);
                render_target_->DrawTextLayout(D2D1::Point2F(notes_rect_.left + 8, notes_rect_.top + 4 - scroll_),
                                               layout.Get(), text_brush.Get());
                render_target_->PopAxisAlignedClip();
            }
        } else {
            DrawTextBlock(L"检查更新后，这里会显示最新版本的更新说明。",
                          Rect(notes_rect_.left + 8, notes_rect_.top + 6, notes_rect_.right - 8,
                               notes_rect_.bottom),
                          FormatRole(TextRole::Secondary), kTextFaint);
        }
    }

    // 操作卡
    {
        DrawCard(action);
        float left = action.left + 16;
        float row = action.top + 26;
        buttons_.push_back({kButtonCheck, Rect(left, row, left + 104, row + 36), L"检查更新", 0, !state_.busy});
        buttons_.push_back({kButtonUpdate, Rect(left + 112, row, left + 216, row + 36), L"立即更新", 1, !state_.busy});
        buttons_.push_back({kButtonCancel, Rect(left + 224, row, left + 296, row + 36), L"取消", 2, state_.busy});
        const float second_row = row + 48;
        buttons_.push_back({kButtonInstallOfficial,
                            Rect(left, second_row, left + 152, second_row + 32),
                            L"安装官方汉化", 1, !state_.busy});
        if (!LastCommunityInstallSnapshotPath().empty()) {
            buttons_.push_back({kButtonCommunityRollback,
                                Rect(left + 160, second_row, left + 304, second_row + 32),
                                L"回滚社区安装", 1, !state_.busy});
        }
        checkbox_rect_ = Rect(action.right - 200, row + 10, action.right - 184, row + 26);
        buttons_.push_back({kButtonAutostart, Rect(action.right - 200, row + 7, action.right - 16, row + 29), L"",
                            3, true});
        DrawCheckbox(checkbox_rect_, state_.autostart, L"开机自动检查更新");
        std::wstring log_text = L"日志目录：%APPDATA%\\WTCNUP\\logs";
        DrawTextBlock(log_text, Rect(left, action.bottom - 26, action.right - 16, action.bottom - 10), FormatRole(TextRole::Metadata),
                      kTextFaint);
    }

    for (const Button& button : buttons_) {
        if (button.id == kButtonAutostart || button.id == kButtonSettings || button.id == kButtonMinimize ||
            button.id == kButtonMaximize || button.id == kButtonClose) {
            continue;  // 标题栏按钮由 DrawWindowButtons 统一绘制图标
        }
        DrawButton(button);
    }
    DrawWindowButtons();
}

void AppWindow::DrawPill(D2D1_RECT_F rect, const std::wstring& text, D2D1_COLOR_F bg, D2D1_COLOR_F fg) {
    ComPtr<ID2D1SolidColorBrush> fill;
    render_target_->CreateSolidColorBrush(bg, &fill);
    render_target_->FillRoundedRectangle(D2D1::RoundedRect(rect, (rect.bottom - rect.top) / 2, (rect.bottom - rect.top) / 2),
                                          fill.Get());
    DrawTextBlock(text, Rect(rect.left + 8, rect.top + 2, rect.right - 8, rect.bottom),
                  FormatRole(TextRole::Status, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER), fg,
                  DWRITE_TEXT_ALIGNMENT_CENTER);
}

void AppWindow::LayoutCommunity(float width, float height) {
    buttons_.clear();
    const float margin = 20;
    const float btn_top = 9;
    buttons_.push_back({kButtonClose, Rect(width - 40, btn_top, width - 8, btn_top + 28), L"", 2, true});
    buttons_.push_back({kButtonMaximize, Rect(width - 76, btn_top, width - 44, btn_top + 28), L"", 2, true});
    buttons_.push_back({kButtonMinimize, Rect(width - 112, btn_top, width - 80, btn_top + 28), L"", 2, true});
    AddNavButtons(width);

    if (community_.section() == CommunitySection::Submit) {
        LayoutCommunitySubmission(width, height);
        return;
    }

    const bool detail = community_.detail_open();
    const float sub_y = 92;
    if (!detail) {
        buttons_.push_back({kButtonCommunityBrowseTab, Rect(margin, sub_y, margin + 110, sub_y + 32),
                            L"浏览项目", 3, true,
                            community_.section() == CommunitySection::Browse});
        buttons_.push_back({kButtonCommunityMineTab, Rect(margin + 116, sub_y, margin + 226, sub_y + 32),
                            L"我的投稿", 3, true,
                            community_.section() == CommunitySection::MySubmissions});
        buttons_.push_back({kButtonCommunityRefresh, Rect(width - margin - 108, sub_y, width - margin, sub_y + 32),
                            L"刷新", 1, true});
    } else {
        buttons_.push_back({kButtonCommunityBack, Rect(margin, sub_y, margin + 108, sub_y + 32),
                            L"← 返回列表", 1, true});
    }

    community_search_rect_ = {};
    float content_top = 184.0f;
    if (!detail && community_.section() == CommunitySection::Browse) {
        community_search_rect_ = Rect(margin, 146, width - margin - 124, 184);
        content_top = 204.0f;
    } else if (!detail && community_.section() == CommunitySection::MySubmissions) {
        buttons_.push_back({kButtonCommunitySubmit, Rect(width - margin - 154, 214, width - margin - 18, 248),
                            L"投稿至社区", 0, true});
        content_top = 302.0f;
    }
    float content_bottom = height - 16;
    if (community_.section() == CommunitySection::MySubmissions) content_bottom = height - 64;
    community_content_rect_ = Rect(margin, content_top, width - margin, content_bottom);

    if (detail) {
        if (community_.detail_index() < community_.projects().size()) {
            const CommunityProject& project = community_.projects()[community_.detail_index()];
            buttons_.push_back({kButtonCommunityInstall,
                                Rect(width - margin - 174, height - 54, width - margin, height - 18),
                                L"下载并安装", 0, !project.mock});
        }
        return;
    }

    float content_height = 0.0f;
    if (community_.section() == CommunitySection::Browse) {
        content_height = (float)community_.VisibleProjectIndices().size() * 102.0f;
    } else {
        content_height = (float)community_.submissions().size() * 78.0f;
    }
    const float view_height = std::max(1.0f, community_content_rect_.bottom - community_content_rect_.top);
    community_.SetScrollMax(std::max(0.0f, content_height - view_height));
    community_.SetScroll(std::clamp(community_.scroll(), 0.0f, community_.scroll_max()));

    if (community_.section() == CommunitySection::Browse) {
        const auto visible = community_.VisibleProjectIndices();
        for (size_t position = 0; position < visible.size(); ++position) {
            float top = community_content_rect_.top + (float)position * 102.0f - community_.scroll();
            if (top < community_content_rect_.top || top + 94 > community_content_rect_.bottom) continue;
            int project_index = (int)visible[position];
            float button_top = top + 52;
            buttons_.push_back({kButtonCommunityProjectBase + project_index,
                                Rect(width - margin - 104, button_top, width - margin - 12, button_top + 30),
                                L"查看详情", 1, true});
        }
    }
}

void AppWindow::LayoutCommunitySubmission(float width, float height) {
    const float margin = 20;
    buttons_.push_back({kButtonSubmitBack, Rect(margin, 92, margin + 128, 124), L"← 返回我的投稿", 1, true});
    buttons_.push_back({kButtonSubmitLogin, Rect(width - margin - 154, 146, width - margin - 18, 178),
                        community_busy_.load() && !community_verify_uri_.empty()
                            ? L"打开授权页面"
                            : (community_logged_in_ ? L"重新授权 GitHub" : L"登录 GitHub"), 1, true});
    buttons_.push_back({kButtonSubmitPickFolder, Rect(width - margin - 154, 182, width - margin - 18, 214),
                        L"选择文件夹", 0, true});
    buttons_.push_back({kButtonSubmitRescan, Rect(width - margin - 154, 220, width - margin - 18, 252),
                        L"重新检查", 1, true});
    buttons_.push_back({kButtonSubmitFinal, Rect(margin, height - 56, width - margin, height - 20),
                        L"提交到 GitHub", 0, true});
    community_content_rect_ = Rect(margin, 138, width - margin, height - 62);

    submission_field_rects_[0] = Rect(132, 364, width / 2 - 18, 396);
    submission_field_rects_[1] = Rect(width / 2 + 14, 364, width - margin - 16, 396);
    submission_field_rects_[2] = Rect(132, 420, width / 2 - 18, 452);
    submission_field_rects_[3] = Rect(width / 2 + 14, 420, width - margin - 16, 452);
    submission_field_rects_[4] = Rect(132, 476, width / 2 - 18, 508);
    submission_field_rects_[5] = Rect(width / 2 + 14, 476, width - margin - 16, 508);
    submission_field_rects_[6] = Rect(132, 532, width - margin - 16, 580);
    submission_field_rects_[7] = Rect(132, 596, width - margin - 16, 668);
}

void AppWindow::DrawCommunitySubmission() {
    const float margin = 20;
    RECT client{};
    GetClientRect(hwnd_, &client);
    float width = (float)client.right * 96.0f / (float)dpi_;
    const auto& draft = community_.draft();

    D2D1_RECT_F files = Rect(margin, 138, width - margin, 300);
    DrawCard(files);
    DrawTextBlock(L"投稿文件", Rect(margin + 18, 150, width - margin - 160, 172),
                  FormatRole(TextRole::CardTitle), kText);
    DrawTextBlock(L"文件夹", Rect(margin + 18, 188, margin + 80, 208), FormatRole(TextRole::Metadata), kTextMuted);
    DrawTextBlock(draft.folder.empty() ? L"尚未选择文件夹" : draft.folder,
                  Rect(margin + 82, 188, width - margin - 160, 208), FormatRole(TextRole::Metadata), kText);
    DrawTextBlock(draft.scan_ok ? draft.scan_summary
                                : (draft.scan_error.empty() ? L"选择文件夹后会进行本地 .csv/.blk 检查。"
                                                            : L"检查失败：" + draft.scan_error),
                  Rect(margin + 18, 218, width - margin - 160, 238), FormatRole(TextRole::Metadata),
                  draft.scan_error.empty() ? kTextMuted : kError);
    float file_y = 248;
    if (draft.file_names.empty()) {
        DrawTextBlock(L"尚未识别文件。", Rect(margin + 18, file_y, width - margin - 18, file_y + 18),
                      FormatRole(TextRole::Metadata), kTextFaint);
    } else {
        for (size_t i = 0; i < draft.file_names.size() && i < 2; ++i) {
            DrawTextBlock(draft.file_names[i], Rect(margin + 18, file_y, width - margin - 18, file_y + 16),
                          FormatRole(TextRole::Metadata), kTextMuted);
            file_y += 17;
        }
    }
    const std::wstring auth_status = !community_status_.empty()
        ? community_status_
        : (community_logged_in_ ? L"GitHub 已登录，可以提交。" : L"尚未登录 GitHub，请先登录。");
    DrawTextBlock(auth_status, Rect(margin + 18, 278, width - margin - 170, 296),
                  FormatRole(TextRole::Metadata),
                  community_status_.find(L"失败") != std::wstring::npos ? kError : kTextMuted);


    D2D1_RECT_F meta = Rect(margin, 312, width - margin, 690);
    DrawCard(meta);
    DrawTextBlock(L"项目资料", Rect(margin + 18, 322, width - margin - 18, 344),
                  FormatRole(TextRole::CardTitle), kText);
    auto field = [&](int index, const wchar_t* label, const std::wstring& value, const wchar_t* hint) {
        D2D1_RECT_F rect = submission_field_rects_[index];
        DrawTextBlock(label, Rect(rect.left, rect.top - 18, rect.right, rect.top - 2),
                      FormatRole(TextRole::Status), kTextMuted);
        ComPtr<ID2D1SolidColorBrush> fill;
        ComPtr<ID2D1SolidColorBrush> border;
        render_target_->CreateSolidColorBrush(kCard, &fill);
        render_target_->CreateSolidColorBrush(submission_field_focus_ == index ? kAccent : kCardBorder, &border);
        render_target_->FillRoundedRectangle(D2D1::RoundedRect(rect, 6, 6), fill.Get());
        render_target_->DrawRoundedRectangle(D2D1::RoundedRect(rect, 6, 6), border.Get(), 1.0f);
        DrawTextBlock(value.empty() ? hint : value, Rect(rect.left + 9, rect.top + 7, rect.right - 8, rect.bottom - 3),
                      FormatRole(TextRole::Metadata), value.empty() ? kTextFaint : kText);
    };
    field(0, L"作者名称", draft.author, L"必填");
    field(1, L"项目名称", draft.project_name, L"必填");
    field(2, L"汉化版本", draft.project_version, L"例如 1.0.0");
    field(3, L"游戏版本", draft.game_version, L"例如 2.61.0.12");
    field(4, L"project_id", draft.project_id, L"可空");
    field(5, L"channel", draft.channel, L"stable / beta");
    field(6, L"简介 / description", draft.description, L"填写 mod 简介");
    DrawTextBlock(L"更新说明 / changelog", Rect(132, 580, width - margin - 18, 596), FormatRole(TextRole::Status), kTextMuted);
    D2D1_RECT_F changelog = submission_field_rects_[7];
    ComPtr<ID2D1SolidColorBrush> fill;
    ComPtr<ID2D1SolidColorBrush> border;
    render_target_->CreateSolidColorBrush(kCard, &fill);
    render_target_->CreateSolidColorBrush(submission_field_focus_ == 7 ? kAccent : kCardBorder, &border);
    render_target_->FillRoundedRectangle(D2D1::RoundedRect(changelog, 6, 6), fill.Get());
    render_target_->DrawRoundedRectangle(D2D1::RoundedRect(changelog, 6, 6), border.Get(), 1.0f);
    DrawTextBlock(draft.changelog.empty() ? L"最好详细说明更新内容哦" : draft.changelog,
                  Rect(changelog.left + 9, changelog.top + 7, changelog.right - 8, changelog.bottom - 4),
                  FormatRole(TextRole::Status), draft.changelog.empty() ? kTextFaint : kText);
    DrawTextBlock(L"本地检查通过 ≠ 服务端验证通过 ≠ 人工审核通过 ≠ 已发布。",
                  Rect(margin + 18, 694, width - margin - 18, 712), FormatRole(TextRole::Metadata), kTextFaint);
}

void AppWindow::DrawCommunity() {
    RECT client{};
    GetClientRect(hwnd_, &client);
    float width = (float)client.right * 96.0f / (float)dpi_;
    float height = (float)client.bottom * 96.0f / (float)dpi_;
    const float margin = 20;

    DrawTextBlock(L"社区汉化", Rect(margin, 54, width - 260, 82),
                  FormatRole(TextRole::PageTitle), kText);
    if (community_.section() == CommunitySection::Submit) {
        DrawCommunitySubmission();
        for (const Button& button : buttons_) {
            if (button.id == kButtonSettings || button.id == kButtonMinimize ||
                button.id == kButtonMaximize || button.id == kButtonClose) {
                continue;
            }
            DrawButton(button);
        }
        DrawWindowButtons();
        return;
    }

    const bool detail = community_.detail_open();
    if (!detail) {
        if (community_.section() == CommunitySection::Browse) {
            D2D1_ROUNDED_RECT search = D2D1::RoundedRect(community_search_rect_, 7.0f, 7.0f);
            ComPtr<ID2D1SolidColorBrush> fill;
            ComPtr<ID2D1SolidColorBrush> border;
            render_target_->CreateSolidColorBrush(kCard, &fill);
            render_target_->CreateSolidColorBrush(community_search_focus_ ? kAccent : kCardBorder, &border);
            render_target_->FillRoundedRectangle(search, fill.Get());
            render_target_->DrawRoundedRectangle(search, border.Get(), 1.0f);
            const std::wstring query = community_.search();
            DrawTextBlock(query.empty() ? L"搜索项目名称或作者…" : query,
                          Rect(community_search_rect_.left + 12, community_search_rect_.top + 9,
                               community_search_rect_.right - 12, community_search_rect_.bottom - 4),
                          FormatRole(TextRole::Secondary, DWRITE_FONT_WEIGHT_NORMAL), query.empty() ? kTextFaint : kText);

        }
    }

    const auto& projects = community_.projects();
    if (detail) {
        const size_t index = community_.detail_index();
        if (index < projects.size()) {
            const CommunityProject& project = projects[index];
            D2D1_RECT_F card = Rect(margin, 138, width - margin, height - 66);
            DrawCard(card);
            float left = card.left + 18;
            float right = card.right - 18;
            DrawTextBlock(project.name, Rect(left, card.top + 14, right - 90, card.top + 40),
                          FormatRole(TextRole::CardTitle), kText);
            DrawPill(Rect(right - 78, card.top + 14, right, card.top + 34), project.status, kSubtle, kAccent);
            DrawTextBlock(L"作者：" + project.author, Rect(left, card.top + 44, right, card.top + 62),
                          FormatRole(TextRole::Secondary), kTextMuted);
            DrawTextBlock(L"版本：" + project.version + L"    频道：" +
                              (project.channel.empty() ? L"未提供" : project.channel) +
                              L"    最近更新：" + project.updated,
                          Rect(left, card.top + 62, right, card.top + 80),
                          FormatRole(TextRole::Secondary), kTextMuted);
            DrawTextBlock(L"项目简介", Rect(left, card.top + 92, right, card.top + 110),
                          FormatRole(TextRole::SectionTitle), kText);
            DrawTextBlock(project.summary.empty() ? L"暂无简介" : project.summary,
                          Rect(left, card.top + 110, right, card.top + 138),
                          FormatRole(TextRole::Metadata), kTextMuted);
            DrawTextBlock(L"更新说明", Rect(left, card.top + 148, right, card.top + 166),
                          FormatRole(TextRole::SectionTitle), kText);
            DrawTextBlock(project.changelog.empty() ? L"暂无更新说明" : project.changelog,
                          Rect(left, card.top + 168, right, card.bottom - 54),
                          FormatRole(TextRole::Body), kText);
            DrawTextBlock(project.mock
                              ? L"Mock 项目仅用于 UI 验证；不能真实下载或安装。"
                              : L"真实社区项目：将按索引中的 Release Tag 和 Asset 下载，校验大小与 SHA256 后安装。",
                          Rect(left, card.bottom - 44, right - 190, card.bottom - 14),
                          FormatRole(TextRole::Metadata), project.mock ? kTextFaint : kJade);
        }
    } else if (community_.section() == CommunitySection::Browse) {
        if (community_.status() == CommunityPageStatus::Loading) {
            const float top = community_content_rect_.top;
            DrawCard(Rect(margin, top, width - margin, top + 84));
            DrawTextBlock(community_.StatusMessage(), Rect(margin + 18, top + 22, width - margin - 18, top + 56),
                          FormatRole(TextRole::Body), kTextMuted);
        } else if (community_.status() == CommunityPageStatus::Error ||
                   community_.status() == CommunityPageStatus::Offline ||
                   community_.status() == CommunityPageStatus::Empty ||
                   community_.VisibleProjectIndices().empty()) {
            std::wstring message = community_.StatusMessage();
            if (community_.status() == CommunityPageStatus::Normal) {
                message = community_.search().empty()
                              ? L"没有找到社区项目。"
                              : L"没有匹配「" + community_.search() + L"」的社区项目。";
            }
            const float top = community_content_rect_.top;
            DrawCard(Rect(margin, top, width - margin, top + 104));
            DrawTextBlock(message, Rect(margin + 18, top + 22, width - margin - 18, top + 56),
                          FormatRole(TextRole::Body), kTextMuted);
            DrawTextBlock(L"使用「刷新」从 GitHub 重新载入已签名社区索引。",
                          Rect(margin + 18, top + 58, width - margin - 18, top + 80),
                          FormatRole(TextRole::Metadata), kTextFaint);
        } else {
            const auto visible = community_.VisibleProjectIndices();
            for (size_t position = 0; position < visible.size(); ++position) {
                float top = community_content_rect_.top + (float)position * 102.0f - community_.scroll();
                if (top < community_content_rect_.top || top + 94 > community_content_rect_.bottom) continue;
                const CommunityProject& project = projects[visible[position]];
                D2D1_RECT_F card = Rect(margin, top, width - margin, top + 94);
                DrawCard(card);
                float left = card.left + 16;
                DrawTextBlock(project.name, Rect(left, card.top + 12, card.right - 118, card.top + 34),
                              FormatRole(TextRole::CardTitle), kText);
                DrawTextBlock(L"作者：" + project.author + L"    版本：" + project.version,
                              Rect(left, card.top + 36, card.right - 118, card.top + 52), FormatRole(TextRole::Status), kTextMuted);
                const std::wstring summary_text = L"简介：" +
                    (project.summary.empty() ? L"暂无简介" : project.summary);
                DrawTextBlock(EllipsizeOneLine(summary_text, card.right - 118 - left,
                                               FormatRole(TextRole::Metadata)),
                              Rect(left, card.top + 52, card.right - 118, card.top + 70),
                              FormatRole(TextRole::Metadata), kTextFaint);
                DrawPill(Rect(left, card.top + 74, left + 70, card.top + 90), project.status, kSubtle, kAccent);

            }
        }
    } else {
        DrawCard(Rect(margin, 184, width - margin, 280));
        DrawTextBlock(L"投稿至社区", Rect(margin + 18, 198, width - margin - 160, 222),
                      FormatRole(TextRole::CardTitle), kText);
        DrawTextBlock(L"选择本地汉化文件夹，填写项目资料并完成本地检查。",
                      Rect(margin + 18, 224, width - margin - 160, 246), FormatRole(TextRole::Status), kTextMuted);
        const auto& submissions = community_.submissions();
        for (size_t i = 0; i < submissions.size(); ++i) {
            float top = community_content_rect_.top + (float)i * 78.0f - community_.scroll();
            if (top < community_content_rect_.top || top + 70 > community_content_rect_.bottom) continue;
            const CommunitySubmission& submission = submissions[i];
            D2D1_RECT_F card = Rect(margin, top, width - margin, top + 70);
            DrawCard(card);
            DrawTextBlock(submission.project_name, Rect(card.left + 16, card.top + 9, card.right - 180,
                                                        card.top + 28), FormatRole(TextRole::Body, DWRITE_FONT_WEIGHT_SEMI_BOLD),
                          kText);
            DrawTextBlock(L"提交版本：" + submission.version + L"    提交时间：" + submission.submitted_at,
                          Rect(card.left + 16, card.top + 28, card.right - 180, card.top + 44),
                          FormatRole(TextRole::Metadata), kTextMuted);
            DrawTextBlock(L"审核说明：" + submission.review_note,
                          Rect(card.left + 16, card.top + 44, card.right - 180, card.top + 62),
                          FormatRole(TextRole::Metadata), kTextFaint);
            D2D1_COLOR_F color = kSubtleText;
            switch (submission.status) {
                case CommunitySubmissionStatus::Approved: color = kJade; break;
                case CommunitySubmissionStatus::Published: color = kAccent; break;
                case CommunitySubmissionStatus::ChangesRequested: color = kWarn; break;
                case CommunitySubmissionStatus::Rejected: color = kError; break;
                case CommunitySubmissionStatus::Validating: color = kViolet; break;
                default: color = kTextMuted; break;
            }
            const std::wstring label = CommunityPageModel::SubmissionStatusLabel(submission.status);
            DrawPill(Rect(card.right - 156, card.top + 14, card.right - 16, card.top + 36), label,
                     Color(0xF3F5FA), color);
        }
        DrawTextBlock(L"Approved = 审核通过；Published = 已正式发布。两者不是同一状态。",
                      Rect(margin, height - 40, width - margin, height - 18), FormatRole(TextRole::Metadata), kTextFaint);
    }

    if (!detail && community_.scroll_max() > 0) {
        float track_top = community_content_rect_.top;
        float track_bottom = community_content_rect_.bottom;
        float track_height = std::max(1.0f, track_bottom - track_top);
        float view_height = std::max(1.0f, track_height);
        float content_height = view_height + community_.scroll_max();
        float thumb_height = std::max(24.0f, track_height * view_height / content_height);
        float thumb_top = track_top + (track_height - thumb_height) *
                                          (community_.scroll() / std::max(1.0f, community_.scroll_max()));
        ComPtr<ID2D1SolidColorBrush> track;
        render_target_->CreateSolidColorBrush(kProgressTrack, &track);
        render_target_->FillRoundedRectangle(
            D2D1::RoundedRect(Rect(width - margin + 7, track_top, width - margin + 10, track_bottom), 2, 2),
            track.Get());
        ComPtr<ID2D1SolidColorBrush> thumb;
        render_target_->CreateSolidColorBrush(Color(0xB7C4DE), &thumb);
        render_target_->FillRoundedRectangle(
            D2D1::RoundedRect(Rect(width - margin + 6, thumb_top, width - margin + 11, thumb_top + thumb_height),
                              2.5f, 2.5f),
            thumb.Get());
    }

    for (const Button& button : buttons_) {
        if (button.id == kButtonSettings || button.id == kButtonMinimize || button.id == kButtonMaximize ||
            button.id == kButtonClose) {
            continue;
        }
        DrawButton(button);
    }
    DrawWindowButtons();
}

void AppWindow::LayoutAuto(float width, float height) {
    buttons_.clear();
    const float margin = 16;
    float title_h = 44;
    buttons_.push_back({kButtonClose, Rect(width - 40, 9, width - 8, 37), L"", 2, true});
    buttons_.push_back({kButtonMinimize, Rect(width - 76, 9, width - 44, 37), L"", 2, true});

    float y = title_h + 6;
    D2D1_RECT_F info = Rect(margin, y, width - margin, y + 96);
    y += 106;
    D2D1_RECT_F status = Rect(margin, y, width - margin, std::max(y + 160, height - margin));

    {
        float left = info.left + 16;
        DrawCard(info);
        DrawCardTitle(info, L"版本信息");
        DrawTextBlock(L"当前版本：", Rect(left + 10, info.top + 40, left + 100, info.top + 60), FormatRole(TextRole::Body),
                      kTextMuted);
        DrawTextBlock(state_.local_version, Rect(left + 100, info.top + 38, info.right - 16, info.top + 60),
                      FormatRole(TextRole::AppTitle), kAccent);
        DrawTextBlock(L"最新版本：", Rect(left + 10, info.top + 64, left + 100, info.top + 84), FormatRole(TextRole::Body),
                      kTextMuted);
        DrawTextBlock(state_.remote_version, Rect(left + 100, info.top + 62, info.right - 16, info.top + 84),
                      FormatRole(TextRole::AppTitle), kAccent);
    }
    {
        float left = status.left + 16;
        DrawCard(status);
        ComPtr<ID2D1SolidColorBrush> dot;
        D2D1_COLOR_F dot_color = state_.error ? kError : (state_.busy ? kAccent : kJade);
        render_target_->CreateSolidColorBrush(dot_color, &dot);
        render_target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(left + 14, status.top + 36), 5, 5), dot.Get());
        DrawTextBlock(state_.status, Rect(left + 28, status.top + 26, status.right - 16, status.top + 58),
                      FormatRole(TextRole::Body), kText);
        DrawProgress(Rect(left + 10, status.top + 64, status.right - 16, status.top + 78), state_.progress);
        DrawTextBlock(state_.note, Rect(left + 10, status.top + 86, status.right - 16, status.bottom - 12),
                      FormatRole(TextRole::Metadata), kTextMuted);
    }
    DrawWindowButtons();
}

// ===========================================================================
// 设置页布局
// ===========================================================================
static std::wstring ShortenText(const std::wstring& text, size_t limit) {
    if (text.size() <= limit) return text;
    return text.substr(0, limit > 1 ? limit - 1 : 0) + L"…";
}

void AppWindow::LayoutSettings(float width, float height) {
    buttons_.clear();
    const float margin = 16;
    const float btn_top = 9;
    buttons_.push_back({kButtonClose, Rect(width - 40, btn_top, width - 8, btn_top + 28), L"", 2, true});
    buttons_.push_back({kButtonMaximize, Rect(width - 76, btn_top, width - 44, btn_top + 28), L"", 2, true});
    buttons_.push_back({kButtonMinimize, Rect(width - 112, btn_top, width - 80, btn_top + 28), L"", 2, true});

    AddNavButtons(width);
    DrawTextBlock(L"设置", Rect(margin, 56, width - margin, 80),
                  FormatRole(TextRole::PageTitle), kText);
    settings_content_rect_ = Rect(margin, 100, width - margin, height - margin);
    const float card_left = settings_content_rect_.left;
    const float card_right = settings_content_rect_.right;
    const float content_top = settings_content_rect_.top;
    const float developers_h = 224;
    const float total_h = developers_h + 10;

    const float max_scroll = std::max(0.0f, total_h - (settings_content_rect_.bottom - content_top));
    settings_scroll_ = Clamp(settings_scroll_, 0.0f, max_scroll);
    settings_content_height_ = total_h;

    render_target_->PushAxisAlignedClip(settings_content_rect_, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const float y = content_top - settings_scroll_;
    DrawCard(Rect(card_left, y, card_right, y + developers_h));
    DrawCardTitle(Rect(card_left, y, card_right, y + developers_h), L"开发者名单");
    auto row = [&](float top, const wchar_t* label, const std::wstring& value) {
        DrawTextBlock(label, Rect(card_left + 18, top, card_left + 116, top + 22),
                      FormatRole(TextRole::Status), kTextMuted);
        DrawTextBlock(value, Rect(card_left + 116, top, card_right - 18, top + 34),
                      FormatRole(TextRole::Status), kText);
    };
    row(y + 48, L"开发者：", L"千树绘");
    row(y + 78, L"协助开发：", L"DSH");
    row(y + 108, L"官方汉化：", L"Ponaproni");
    row(y + 138, L"MOD审核人员：", L"千树绘、Ponaproni");
    row(y + 168, L"BUG请联系：", L"mschlagel576@gmail.com（邮箱）、891031995（汉化MOD群）");

    render_target_->PopAxisAlignedClip();

    if (max_scroll > 0.5f) {
        D2D1_RECT_F track = Rect(settings_content_rect_.right - 4, settings_content_rect_.top,
                                 settings_content_rect_.right, settings_content_rect_.bottom);
        ComPtr<ID2D1SolidColorBrush> track_brush;
        render_target_->CreateSolidColorBrush(kProgressTrack, &track_brush);
        render_target_->FillRoundedRectangle(D2D1::RoundedRect(track, 2, 2), track_brush.Get());
        const float ratio = (settings_content_rect_.bottom - settings_content_rect_.top) / total_h;
        const float thumb_h = std::max(30.0f, (settings_content_rect_.bottom - settings_content_rect_.top) * ratio);
        const float thumb_y = settings_content_rect_.top +
                              (settings_content_rect_.bottom - settings_content_rect_.top - thumb_h) *
                                  (settings_scroll_ / max_scroll);
        ComPtr<ID2D1SolidColorBrush> thumb;
        render_target_->CreateSolidColorBrush(Color(0xB7C4DE), &thumb);
        render_target_->FillRoundedRectangle(
            D2D1::RoundedRect(Rect(track.left, thumb_y, track.right, thumb_y + thumb_h), 2, 2), thumb.Get());
    }

    for (const Button& button : buttons_) {
        if (button.id == kButtonBack || button.id == kButtonCommunity || button.id == kButtonNavOfficial ||
            button.id == kButtonNavCommunity || button.id == kButtonNavSettings) {
            DrawButton(button);
        }
    }
    DrawWindowButtons();
}
// ===========================================================================
// 绘制入口
// ===========================================================================
void AppWindow::Render() {
    CreateDeviceResources();
    if (!render_target_) return;
    render_target_->BeginDraw();
    render_target_->SetTransform(D2D1::Matrix3x2F::Identity());
    RECT client{};
    GetClientRect(hwnd_, &client);
    float width = (float)client.right * 96.0f / (float)dpi_;
    float height = (float)client.bottom * 96.0f / (float)dpi_;
    render_target_->Clear(kPage);

    // 标题栏
    {
        DrawTextBlock(std::wstring(kAppName), Rect(16, 10, width - 160, 32),
                      FormatRole(TextRole::AppTitle), kText);
        DrawTextBlock(L"v" + Utf8ToWide(kVersion), Rect(16, 28, width - 160, 40), FormatRole(TextRole::Metadata), kTextFaint);
    }

    if (auto_mode_) {
        LayoutAuto(width, height);
    } else if (view_ == View::Settings) {
        LayoutSettings(width, height);
    } else if (view_ == View::Community) {
        LayoutCommunity(width, height);
        DrawCommunity();
    } else {
        LayoutMain(width, height);
    }

    HRESULT hr = render_target_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        DiscardDeviceResources();
    }
}

void AppWindow::OnPaint() {
    PAINTSTRUCT paint{};
    BeginPaint(hwnd_, &paint);
    Render();
    EndPaint(hwnd_, &paint);
}

// ===========================================================================
// 业务动作
// ===========================================================================
void AppWindow::RefreshFromConfig() {
    auto [local, source, installed_time] = ResolveLocalVersion(config_, config_.game_path);
    state_.local_version = local.empty() ? L"未知" : local;
    state_.game_path = config_.game_path.empty() ? L"（尚未设置，请点「更改目录」或「自动检测」）"
                                                  : config_.game_path;
    state_.autostart = config_.autostart_enabled;
    state_.author_name = config_.ActiveAuthorName();
    state_.source_name = config_.ActiveSourceName();
    if (!config_.game_path.empty()) {
        Json marker;
        if (ReadMarkerInfo(config_.game_path, marker)) {
            const std::wstring marker_author = Trim(marker.at("author").as_wstring());
            const std::wstring marker_author_name = Trim(marker.at("author_name").as_wstring());
            const std::wstring marker_release = Trim(marker.at("release").as_wstring());
            if (!marker_author.empty() && !IEquals(marker_author, L"official") &&
                !marker_release.empty()) {
                state_.local_version = marker_release;
                state_.remote_version = marker_release;
                state_.author_name = marker_author_name.empty() ? marker_author : marker_author_name;
                state_.source_name = L"社区汉化仓库";
            }
        }
    }
    state_.path_note.clear();
    if (!config_writable_) {
        state_.path_note = L"⚠ 无法写入用户配置目录（%APPDATA%）。请把 EXE 复制到 C: 或 D: 后运行，"
                           L"否则目录设置与更新结果无法保存。";
    } else if (!config_.game_path.empty()) {
        GameDirValidation validation = ValidateGameDir(config_.game_path);
        if (!validation.ok) state_.path_note = L"目录校验未通过：" + validation.message;
    }
    RefreshBlkState();
    if (state_.local_version == L"未知") {
        state_.note = L"还没有本地版本记录；首次更新后会显示。";
    }
}

void AppWindow::RefreshBlkState() {
    state_.blk_state.clear();
    if (config_.game_path.empty() || !IsFile(ConfigBlkPath(config_.game_path))) return;
    std::optional<bool> state = ReadTestLocalization(config_.game_path);
    if (!state) {
        state_.blk_state = L"config.blk：未找到 testLocalization 开关";
    } else if (*state) {
        state_.blk_state = L"config.blk：testLocalization 已开启";
    } else {
        state_.blk_state = L"config.blk：testLocalization 未开启（汉化可能不显示）";
    }
}

void AppWindow::JoinWorker() {
    if (worker_.joinable()) worker_.join();
}

void AppWindow::StartRun(bool check_only, bool force, bool install_official) {
    if (state_.busy) return;
    JoinWorker();
    cancel_ = false;
    state_.busy = true;
    state_.error = false;
    state_.note.clear();
    state_.progress = check_only ? -1.0 : 0.0;
    state_.progress_text.clear();
    if (check_only) state_.status = L"正在检查更新…";
    InvalidateRect(hwnd_, nullptr, FALSE);
    SetTimer(hwnd_, 1, 30, nullptr);

    worker_ = std::thread([this, check_only, force, install_official] {
        RunOptions options;
        options.check_only = check_only;
        options.auto_mode = auto_mode_;
        options.silent = false;
        options.force_update = force;
        options.install_official = install_official;
        UpdaterApp app(config_, store_, options, reporter_);
        RunResult result = app.Run();
        if (hwnd_) {
            PostMessageW(hwnd_, WM_APP_FINISHED, 0, (LPARAM) new RunResult(result));
        }
    });
}

void AppWindow::HandleResult(RunResult* result) {
    RunResult value = *result;
    delete result;
    JoinWorker();
    state_.busy = false;
    state_.progress = -1.0;
    KillTimer(hwnd_, 1);
    last_result_ = value;
    exit_code_ = ExitCodeFor(value.outcome);

    if (!value.local_version.empty()) state_.local_version = value.local_version;
    if (!value.remote_version.empty()) state_.remote_version = value.remote_version;
    if (!value.release_published.empty()) state_.published = L"发布时间：" + value.release_published;
    if (!value.release_notes.empty()) {
        state_.release_notes = value.release_notes;
        scroll_ = 0;
    }
    if (!value.message.empty()) state_.status = value.message;
    state_.error = value.outcome == Outcome::Failed;
    if (!value.install_summary.empty()) state_.note = value.install_summary;
    else if (!value.error_advice.empty()) state_.note = value.error_advice;
    // Re-read the installed marker so a community update immediately refreshes
    // the author/source labels and current version in the main card.
    RefreshFromConfig();
    if (!value.local_version.empty()) state_.local_version = value.local_version;
    if (!value.remote_version.empty()) state_.remote_version = value.remote_version;
    RefreshBlkState();
    InvalidateRect(hwnd_, nullptr, FALSE);

    if (auto_mode_ && !auto_close_pending_ && g_ui_shot_path.empty()) {
        auto_close_pending_ = true;
        auto_close_seconds_ = std::max(0, config_.auto_exit_delay_seconds);
        if (auto_close_seconds_ > 0) {
            auto_close_deadline_ =
                std::chrono::steady_clock::now() + std::chrono::seconds(auto_close_seconds_);
            SetTimer(hwnd_, 2, 250, nullptr);
        } else {
            PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        }
    }
}

void AppWindow::ApplyGameDir(const std::wstring& path) {
    GameDirValidation validation = ValidateGameDir(path);
    if (!validation.ok) {
        MessageBoxW(hwnd_, validation.message.c_str(), L"目录无效", MB_OK | MB_ICONWARNING);
        return;
    }
    config_.game_path = AbsolutePath(path);
    try {
        store_.Save(config_);
    } catch (const Error& error) {
        MessageBoxW(hwnd_, (error.full_text() +
                            L"\n\n本次运行仍会使用该目录，但重启后需要重新选择。")
                               .c_str(),
                    L"保存配置失败（本次仍可使用）", MB_OK | MB_ICONWARNING);
    }
    RefreshFromConfig();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::PickGameDir() {
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        MessageBoxW(hwnd_, L"无法打开文件夹选择框。", L"提示", MB_OK | MB_ICONERROR);
        return;
    }
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dialog->SetTitle(L"选择 War Thunder 游戏根目录（包含 aces.exe 或 lang 文件夹）");
    if (dialog->Show(hwnd_) != S_OK) return;
    ComPtr<IShellItem> item;
    if (FAILED(dialog->GetResult(&item))) return;
    PWSTR path = nullptr;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        std::wstring selected = path;
        CoTaskMemFree(path);
        ApplyGameDir(selected);
    }
}

void AppWindow::AutoDetectGameDir() {
    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    DetectionResult detection = DetectInstallations(false, 8.0);
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    std::vector<GameDirCandidate> valid = detection.valid_candidates();
    if (valid.empty()) {
        MessageBoxW(hwnd_, ExplainNotFound(detection).c_str(), L"没有找到 War Thunder", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (valid.size() == 1) {
        ApplyGameDir(valid[0].path);
        return;
    }
    std::vector<std::wstring> candidates;
    for (const GameDirCandidate& candidate : valid) candidates.push_back(candidate.path);
    std::wstring picked = AskDirectory(candidates, L"检测到多个 War Thunder 安装目录：");
    if (!picked.empty()) ApplyGameDir(picked);
}

void AppWindow::ToggleAutostart() {
    bool enable = !config_.autostart_enabled;
    try {
        AutostartState state = SetAutostart(enable);
        config_.autostart_enabled = state.enabled;
        store_.Save(config_);
        state_.autostart = state.enabled;
        state_.note = state.enabled ? L"已开启开机自启。" : L"已关闭开机自启。";
    } catch (const Error& error) {
        state_.note = error.message;
        MessageBoxW(hwnd_, error.full_text().c_str(), L"开机自启", MB_OK | MB_ICONERROR);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::ToggleBlk() {
    if (config_.game_path.empty()) {
        MessageBoxW(hwnd_, L"请先设置 War Thunder 游戏目录。", L"提示", MB_OK | MB_ICONINFORMATION);
        return;
    }
    std::wstring path = ConfigBlkPath(config_.game_path);
    if (!IsFile(path)) {
        MessageBoxW(hwnd_, L"游戏目录中找不到 config.blk。", L"提示", MB_OK | MB_ICONWARNING);
        return;
    }
    std::optional<bool> state = ReadTestLocalization(config_.game_path);
    if (state && *state) {
        MessageBoxW(hwnd_, L"testLocalization 已经开启，无需修改。\n修改后需要重启游戏才会生效。", L"自定义本地化",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    std::wstring text = ExplainTestLocalizationEffect() + L"\n\n是否现在写入？";
    if (MessageBoxW(hwnd_, text.c_str(), L"开启自定义本地化", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    try {
        BlkEditResult result = EnsureTestLocalization(config_.game_path, true);
        config_.auto_enable_test_localization = true;
        store_.Save(config_);
        state_.note = result.detail + L"；需要重启游戏才会生效。";
    } catch (const Error& error) {
        MessageBoxW(hwnd_, error.full_text().c_str(), L"修改 config.blk 失败", MB_OK | MB_ICONERROR);
        state_.note = error.message;
    }
    RefreshBlkState();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::OpenSettings() {
    if (state_.busy) return;
    LogMessage(LogLevel::Debug, L"打开设置页");
    view_ = View::Settings;
    settings_scroll_ = 0;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::CloseSettings() {
    view_ = View::Main;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool AppWindow::SaveSettings() {
    try {
        store_.Save(config_);
    } catch (const Error& error) {
        MessageBoxW(hwnd_, error.full_text().c_str(), L"保存设置失败", MB_OK | MB_ICONWARNING);
        return false;
    }
    RefreshFromConfig();
    return true;
}

void AppWindow::AddDownloadSource() {
    LogMessage(LogLevel::Debug, L"打开添加下载源对话框");
    std::vector<FormField> fields = {
        {L"名称", L""},
        {L"下载源 URL 模板（支持 {owner} {repo} {tag} {name}）", L"https://"},
    };
    if (!ShowFormDialog(hwnd_, L"添加下载源", fields)) {
        LogMessage(LogLevel::Debug, L"添加下载源：用户取消");
        return;
    }
    LogFormat(LogLevel::Debug, L"添加下载源：name=%ls url=%ls", fields[0].value.c_str(),
              fields[1].value.c_str());
    std::wstring name = Trim(fields[0].value);
    std::wstring url = Trim(fields[1].value);
    if (name.empty() || !IsValidHttpUrl(url)) {
        MessageBoxW(hwnd_, L"请填写名称，并确保 URL 以 http:// 或 https:// 开头且包含主机名。",
                    L"下载源无效", MB_OK | MB_ICONWARNING);
        return;
    }
    DownloadSource source;
    source.id = L"src-" + Utf8ToWide(RandomHex8());
    source.name = name;
    source.url_template = url;
    config_.download_sources.push_back(std::move(source));
    SaveSettings();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::EditDownloadSource(size_t index) {
    if (index >= config_.download_sources.size()) return;
    DownloadSource& source = config_.download_sources[index];
    std::vector<FormField> fields = {
        {L"名称", source.name},
        {L"下载源 URL 模板（支持 {owner} {repo} {tag} {name}）", source.url_template},
    };
    if (!ShowFormDialog(hwnd_, L"编辑下载源", fields)) return;
    std::wstring name = Trim(fields[0].value);
    std::wstring url = Trim(fields[1].value);
    if (name.empty() || !IsValidHttpUrl(url)) {
        MessageBoxW(hwnd_, L"请填写名称，并确保 URL 以 http:// 或 https:// 开头且包含主机名。",
                    L"下载源无效", MB_OK | MB_ICONWARNING);
        return;
    }
    source.name = name;
    source.url_template = url;
    settings_status_.erase(source.id);
    SaveSettings();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::DeleteDownloadSource(size_t index) {
    if (index >= config_.download_sources.size()) return;
    const DownloadSource source = config_.download_sources[index];
    if (MessageBoxW(hwnd_, (L"确定删除下载源「" + source.name + L"」吗？").c_str(), L"删除下载源",
                    MB_YESNO | MB_ICONQUESTION) != IDYES) {
        return;
    }
    config_.download_sources.erase(config_.download_sources.begin() + (ptrdiff_t)index);
    if (IEquals(config_.selected_source, source.id)) config_.selected_source.clear();
    settings_status_.erase(source.id);
    SaveSettings();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::UseDownloadSource(const std::wstring& id) {
    config_.selected_source = IEquals(id, L"official") ? L"" : id;
    SaveSettings();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::TestSource(const std::wstring& id) {
    const DownloadSource* source = IEquals(id, L"official") ? nullptr : config_.FindDownloadSource(id);
    if (!IEquals(id, L"official") && !source) return;
    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    auto result = TestDownloadSource(config_, source);
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    settings_status_[id] = result;
    if (!result.first) {
        MessageBoxW(hwnd_, result.second.c_str(), L"下载源连接失败", MB_OK | MB_ICONWARNING);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::AddAuthor() {
    std::vector<FormField> fields = {
        {L"名称", L""},
        {L"简介", L""},
        {L"GitHub 所有者（owner）", L""},
        {L"GitHub 仓库名（repo）", L""},
    };
    if (!ShowFormDialog(hwnd_, L"添加汉化作者", fields)) return;
    std::wstring name = Trim(fields[0].value);
    std::wstring description = Trim(fields[1].value);
    std::wstring owner = Trim(fields[2].value);
    std::wstring repo = Trim(fields[3].value);
    if (name.empty() || owner.empty() || repo.empty() || owner.find(L'/') != std::wstring::npos ||
        repo.find(L'/') != std::wstring::npos) {
        MessageBoxW(hwnd_, L"请填写名称、GitHub 所有者和仓库名；owner/repo 不能包含斜杠。", L"作者信息无效",
                    MB_OK | MB_ICONWARNING);
        return;
    }
    TranslationAuthor author;
    author.id = L"author-" + Utf8ToWide(RandomHex8());
    author.name = name;
    author.description = description;
    author.repo_owner = owner;
    author.repo_name = repo;
    config_.translation_authors.push_back(std::move(author));
    SaveSettings();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::EditAuthor(size_t index) {
    if (index >= config_.translation_authors.size()) return;
    TranslationAuthor& author = config_.translation_authors[index];
    std::wstring old_owner = author.repo_owner;
    std::wstring old_repo = author.repo_name;
    std::vector<FormField> fields = {
        {L"名称", author.name},
        {L"简介", author.description},
        {L"GitHub 所有者（owner）", author.repo_owner},
        {L"GitHub 仓库名（repo）", author.repo_name},
    };
    if (!ShowFormDialog(hwnd_, L"编辑汉化作者", fields)) return;
    std::wstring name = Trim(fields[0].value);
    std::wstring description = Trim(fields[1].value);
    std::wstring owner = Trim(fields[2].value);
    std::wstring repo = Trim(fields[3].value);
    if (name.empty() || owner.empty() || repo.empty() || owner.find(L'/') != std::wstring::npos ||
        repo.find(L'/') != std::wstring::npos) {
        MessageBoxW(hwnd_, L"请填写名称、GitHub 所有者和仓库名；owner/repo 不能包含斜杠。", L"作者信息无效",
                    MB_OK | MB_ICONWARNING);
        return;
    }
    author.name = name;
    author.description = description;
    author.repo_owner = owner;
    author.repo_name = repo;
    if (!IEquals(old_owner, owner) || !IEquals(old_repo, repo)) {
        // 仓库变了，旧版本记录不再可信
        config_.installed_versions.erase(author.id);
    }
    if (IEquals(config_.selected_author, author.id)) {
        config_.repo_owner = owner;
        config_.repo_name = repo;
    }
    SaveSettings();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::DeleteAuthor(size_t index) {
    if (index >= config_.translation_authors.size()) return;
    if (config_.translation_authors.size() <= 1) {
        MessageBoxW(hwnd_, L"至少需要保留一位汉化作者。", L"无法删除", MB_OK | MB_ICONINFORMATION);
        return;
    }
    const TranslationAuthor author = config_.translation_authors[index];
    if (MessageBoxW(hwnd_, (L"确定删除汉化作者「" + author.name + L"」吗？\n只会删除配置记录，不会删除已安装文件。")
                               .c_str(),
                    L"删除汉化作者", MB_YESNO | MB_ICONQUESTION) != IDYES) {
        return;
    }
    config_.translation_authors.erase(config_.translation_authors.begin() + (ptrdiff_t)index);
    config_.installed_versions.erase(author.id);
    if (IEquals(config_.selected_author, author.id)) {
        config_.selected_author = config_.translation_authors.front().id;
        config_.repo_owner = config_.translation_authors.front().repo_owner;
        config_.repo_name = config_.translation_authors.front().repo_name;
    }
    SaveSettings();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::UseAuthor(size_t index) {
    if (index >= config_.translation_authors.size()) return;
    const TranslationAuthor& author = config_.translation_authors[index];
    config_.selected_author = author.id;
    config_.repo_owner = author.repo_owner;
    config_.repo_name = author.repo_name;
    SaveSettings();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::FocusNextButton(bool reverse) {
    if (buttons_.empty()) return;
    std::vector<int> ids;
    for (const Button& button : buttons_) {
        if (button.enabled) ids.push_back(button.id);
    }
    if (ids.empty()) return;
    auto it = std::find(ids.begin(), ids.end(), keyboard_focus_);
    size_t index = 0;
    if (it == ids.end()) {
        index = reverse ? ids.size() - 1 : 0;
    } else {
        size_t current = (size_t)(it - ids.begin());
        index = reverse ? (current + ids.size() - 1) % ids.size() : (current + 1) % ids.size();
    }
    keyboard_focus_ = ids[index];
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::OnButton(int id) {
    LogFormat(LogLevel::Debug, L"点击按钮：%d", id);
    keyboard_focus_ = id;
    switch (id) {
        case kButtonCheck: StartRun(true, false); break;
        case kButtonUpdate: StartRun(false, true); break;
        case kButtonInstallOfficial: ConfirmInstallOfficial(); break;
        case kButtonCancel: cancel_ = true; state_.status = L"正在取消…"; break;
        case kButtonCommunityRollback: RollbackLastCommunityInstall(); break;
        case kButtonChangeDir: PickGameDir(); break;
        case kButtonAutoDetect: AutoDetectGameDir(); break;
        case kButtonBlk: ToggleBlk(); break;
        case kButtonAutostart: ToggleAutostart(); break;
        case kButtonSettings: OpenSettings(); break;
        case kButtonBack: CloseSettings(); break;
        case kButtonCommunity: ShowCommunityDialog(hwnd_); InvalidateRect(hwnd_, nullptr, FALSE); break;
        case kButtonNavOfficial:
            view_ = View::Main;
            community_search_focus_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kButtonNavCommunity:
            view_ = View::Community;
            community_search_focus_ = false;
            if (community_.projects().empty()) {
                RefreshCommunityIndex();
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kButtonNavSettings: OpenSettings(); break;
        case kButtonCommunityBrowseTab:
            community_.SetSection(CommunitySection::Browse);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kButtonCommunityMineTab:
            community_.SetSection(CommunitySection::MySubmissions);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kButtonCommunitySubmit:
            community_.OpenSubmission();
            RefreshCommunityAuth();
            submission_field_focus_ = -1;
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kButtonSubmitBack:
            community_.CloseSubmission();
            submission_field_focus_ = -1;
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kButtonSubmitPickFolder: {
            std::wstring folder;
            if (PickSubmissionFolder(folder)) {
                community_.draft().folder = folder;
                ScanSubmissionDraft();
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        }
        case kButtonSubmitRescan:
            ScanSubmissionDraft();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kButtonSubmitLogin:
            BeginCommunityLogin();
            break;
        case kButtonSubmitFinal:
            BeginCommunitySubmit();
            break;

        case kButtonCommunityBack:
            community_.CloseDetail();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kButtonCommunityRefresh:
            RefreshCommunityIndex();
            break;
        case kButtonCommunityInstall:
            if (community_.detail_open()) BeginCommunityInstall(community_.detail_index());
            break;
        case kButtonOfficialUse: UseDownloadSource(L"official"); break;
        case kButtonOfficialTest: TestSource(L"official"); break;
        case kButtonAddSource: AddDownloadSource(); break;
        case kButtonAddAuthor: AddAuthor(); break;
        case kButtonMinimize: ShowWindow(hwnd_, SW_MINIMIZE); break;
        case kButtonMaximize: {
            if (!maximized_) {
                GetWindowRect(hwnd_, &restore_rect_);
                MONITORINFO info{};
                info.cbSize = sizeof(info);
                GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &info);
                SetWindowPos(hwnd_, nullptr, info.rcWork.left, info.rcWork.top,
                             info.rcWork.right - info.rcWork.left, info.rcWork.bottom - info.rcWork.top,
                             SWP_NOZORDER | SWP_FRAMECHANGED);
                maximized_ = true;
            } else {
                SetWindowPos(hwnd_, nullptr, restore_rect_.left, restore_rect_.top,
                             restore_rect_.right - restore_rect_.left, restore_rect_.bottom - restore_rect_.top,
                             SWP_NOZORDER | SWP_FRAMECHANGED);
                maximized_ = false;
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        }
        case kButtonClose: PostMessageW(hwnd_, WM_CLOSE, 0, 0); break;
        default: {
            if (id >= kButtonCommunityProjectBase && id < kButtonCommunityProjectBase + 100) {
                if (community_.OpenProject((size_t)(id - kButtonCommunityProjectBase))) {
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                break;
            }
            int index = 0;
            auto in_range = [&](int base) {
                if (id >= base && id < base + 100) {
                    index = id - base;
                    return true;
                }
                return false;
            };
            if (in_range(kButtonSourceUseBase)) {
                if (index < (int)config_.download_sources.size()) {
                    UseDownloadSource(config_.download_sources[(size_t)index].id);
                }
            } else if (in_range(kButtonSourceTestBase)) {
                if (index < (int)config_.download_sources.size()) {
                    TestSource(config_.download_sources[(size_t)index].id);
                }
            } else if (in_range(kButtonSourceEditBase)) {
                EditDownloadSource((size_t)index);
            } else if (in_range(kButtonSourceDeleteBase)) {
                DeleteDownloadSource((size_t)index);
            } else if (in_range(kButtonAuthorUseBase)) {
                UseAuthor((size_t)index);
            } else if (in_range(kButtonAuthorEditBase)) {
                EditAuthor((size_t)index);
            } else if (in_range(kButtonAuthorDeleteBase)) {
                DeleteAuthor((size_t)index);
            }
            break;
        }
    }
}

void AppWindow::BeginClose() {
    if (state_.busy) {
        if (MessageBoxW(hwnd_, L"正在更新，确定要退出吗？\n退出会中止本次更新。", L"确认退出",
                        MB_YESNO | MB_ICONQUESTION) != IDYES) {
            return;
        }
        cancel_ = true;
        std::lock_guard<std::mutex> lock(ask_mutex_);
        if (pending_ask_) {
            std::lock_guard<std::mutex> inner(pending_ask_->mutex);
            pending_ask_->done = true;
            pending_ask_->answer = false;
            pending_ask_->cv.notify_all();
        }
        JoinWorker();
    }
    DestroyWindow(hwnd_);
}

// ===========================================================================
// 消息处理
// ===========================================================================
void AppWindow::OnCreate() {
    UINT window_dpi = GetDpiForWindow(hwnd_);
    if (window_dpi == 0) window_dpi = 96;
    dpi_ = (UINT)std::lround(window_dpi * ui_scale_);
    config_writable_ = IsConfigDirWritable();
    if (!config_writable_) {
        LogMessage(LogLevel::Warning,
                   L"无法写入用户配置目录：请把 EXE 复制到 C: 或 D: 后运行（当前可能位于受限磁盘）");
    }
    CreateDeviceResources();
    RefreshFromConfig();
    community_.UseLiveIndexOnly();
    if (auto_mode_) {
        StartRun(false, false);
    }
}

LRESULT CALLBACK AppWindow::WndProcStatic(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    AppWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = reinterpret_cast<AppWindow*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<AppWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wparam, lparam);
    return self->WndProc(hwnd, msg, wparam, lparam);
}

LRESULT AppWindow::WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_CREATE:
            OnCreate();
            return 0;
        case WM_NCCALCSIZE:
            if (wparam) return 0;  // 客户区覆盖整个窗口（无边框）
            break;
        case WM_NCACTIVATE:
            return TRUE;  // 不重绘非客户区，避免激活时出现黑边
        case WM_NCPAINT:
            return 0;
        case WM_ACTIVATE:
        case WM_ACTIVATEAPP:
            // 激活/失活后立即重绘，避免 DWM 先显示黑色背景
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lparam);
            info->ptMinTrackSize.x = (LONG)(660 * Scale());
            info->ptMinTrackSize.y = (LONG)((auto_mode_ ? 380 : 700) * Scale());
            return 0;
        }
        case WM_NCHITTEST: {
            POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            ScreenToClient(hwnd, &point);
            float x = point.x * 96.0f / dpi_;
            float y = point.y * 96.0f / dpi_;
            RECT client{};
            GetClientRect(hwnd, &client);
            float width = client.right * 96.0f / dpi_;
            float height = client.bottom * 96.0f / dpi_;
            if (!maximized_) {
                const float border = 6;
                bool left = x < border, right = x > width - border;
                bool top = y < border, bottom = y > height - border;
                if (top && left) return HTTOPLEFT;
                if (top && right) return HTTOPRIGHT;
                if (bottom && left) return HTBOTTOMLEFT;
                if (bottom && right) return HTBOTTOMRIGHT;
                if (left) return HTLEFT;
                if (right) return HTRIGHT;
                if (top) return HTTOP;
                if (bottom) return HTBOTTOM;
            }
            bool over_button = false;
            for (const Button& button : buttons_) {
                if (x >= button.rect.left && x <= button.rect.right && y >= button.rect.top &&
                    y <= button.rect.bottom) {
                    over_button = true;
                    break;
                }
            }
            if (!over_button && y < 44) return HTCAPTION;
            return HTCLIENT;
        }
        case WM_PAINT: OnPaint(); return 0;
        case WM_ERASEBKGND: {
            // 用页面底色擦除，避免激活/调整大小时露出黑色未绘制区域
            HDC dc = reinterpret_cast<HDC>(wparam);
            RECT client{};
            GetClientRect(hwnd, &client);
            HBRUSH brush = CreateSolidBrush(RGB(0xF7, 0xF8, 0xFB));
            FillRect(dc, &client, brush);
            DeleteObject(brush);
            return 1;
        }
        case WM_SIZE: {
            if (render_target_) {
                render_target_->Resize(D2D1::SizeU(std::max<LONG>(1, LOWORD(lparam)),
                                                   std::max<LONG>(1, HIWORD(lparam))));
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_DPICHANGED: {
            UINT new_dpi = HIWORD(wparam);
            dpi_ = (UINT)std::lround(new_dpi * ui_scale_);
            if (render_target_) {
                render_target_->SetDpi((float)dpi_, (float)dpi_);
            }
            auto* suggested = reinterpret_cast<RECT*>(lparam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                         suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE: {
            float x = GET_X_LPARAM(lparam) * 96.0f / dpi_;
            float y = GET_Y_LPARAM(lparam) * 96.0f / dpi_;
            int hover = -1;
            for (const Button& button : buttons_) {
                if (view_ == View::Settings && button.id != kButtonBack && button.id != kButtonCommunity &&
                    button.id != kButtonNavOfficial && button.id != kButtonNavCommunity &&
                    button.id != kButtonNavSettings && button.id != kButtonMinimize &&
                    button.id != kButtonMaximize && button.id != kButtonClose &&
                    (y < settings_content_rect_.top || y > settings_content_rect_.bottom)) {
                    continue;
                }
                if (x >= button.rect.left && x <= button.rect.right && y >= button.rect.top &&
                    y <= button.rect.bottom) {
                    hover = button.id;
                    break;
                }
            }
            if (hover != hover_) {
                hover_ = hover;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            if (!tracking_mouse_) {
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&track);
                tracking_mouse_ = true;
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking_mouse_ = false;
            if (hover_ != -1) {
                hover_ = -1;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            float x = GET_X_LPARAM(lparam) * 96.0f / dpi_;
            float y = GET_Y_LPARAM(lparam) * 96.0f / dpi_;
            if (view_ == View::Community && community_.section() == CommunitySection::Browse &&
                !community_.detail_open() && x >= community_search_rect_.left &&
                x <= community_search_rect_.right && y >= community_search_rect_.top &&
                y <= community_search_rect_.bottom) {
                community_search_focus_ = true;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (view_ == View::Community && community_.section() == CommunitySection::Submit) {
                submission_field_focus_ = -1;
                for (int i = 0; i < 8; ++i) {
                    const auto& r = submission_field_rects_[i];
                    if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom) {
                        submission_field_focus_ = i;
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                }
            }
            if (view_ == View::Community) community_search_focus_ = false;
            for (const Button& button : buttons_) {
                if (view_ == View::Settings && button.id != kButtonBack && button.id != kButtonCommunity &&
                    button.id != kButtonNavOfficial && button.id != kButtonNavCommunity &&
                    button.id != kButtonNavSettings && button.id != kButtonMinimize &&
                    button.id != kButtonMaximize && button.id != kButtonClose &&
                    (y < settings_content_rect_.top || y > settings_content_rect_.bottom)) {
                    continue;
                }
                if (x >= button.rect.left && x <= button.rect.right && y >= button.rect.top &&
                    y <= button.rect.bottom) {
                    if (button.enabled) OnButton(button.id);
                    return 0;
                }
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            POINT cursor{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            ScreenToClient(hwnd, &cursor);
            float x = cursor.x * 96.0f / dpi_;
            float y = cursor.y * 96.0f / dpi_;
            if (view_ == View::Community) {
                if (!community_.detail_open() && x >= community_content_rect_.left &&
                    x <= community_content_rect_.right && y >= community_content_rect_.top &&
                    y <= community_content_rect_.bottom) {
                    community_.SetScroll(std::clamp(
                        community_.scroll() - GET_WHEEL_DELTA_WPARAM(wparam) / 120.0f * 52.0f, 0.0f,
                        community_.scroll_max()));
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            if (view_ == View::Settings) {
                if (x >= settings_content_rect_.left && x <= settings_content_rect_.right &&
                    y >= settings_content_rect_.top && y <= settings_content_rect_.bottom) {
                    float max_scroll =
                        std::max(0.0f, settings_content_height_ -
                                           (settings_content_rect_.bottom - settings_content_rect_.top));
                    settings_scroll_ = Clamp(
                        settings_scroll_ - GET_WHEEL_DELTA_WPARAM(wparam) / 120.0f * 60.0f, 0.0f,
                        max_scroll);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            if (x >= notes_rect_.left && x <= notes_rect_.right && y >= notes_rect_.top &&
                y <= notes_rect_.bottom) {
                int delta = GET_WHEEL_DELTA_WPARAM(wparam);
                scroll_ -= delta / 120.0f * 42.0f;
                scroll_ = Clamp(scroll_, 0.0f, max_scroll_);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_CHAR: {
            if (view_ == View::Community && community_.section() == CommunitySection::Submit &&
                submission_field_focus_ >= 0) {
                auto& draft = community_.draft();
                std::wstring* values[] = {&draft.author, &draft.project_name, &draft.project_version,
                                          &draft.game_version, &draft.project_id, &draft.channel,
                                          &draft.description, &draft.changelog};
                std::wstring& value = *values[submission_field_focus_];
                wchar_t ch = (wchar_t)wparam;
                if (ch == 8) {
                    if (!value.empty()) value.pop_back();
                } else if (ch >= 32 && ch != 127 && value.size() < 200) {
                    value.push_back(ch);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (view_ == View::Community && community_search_focus_) {
                wchar_t ch = (wchar_t)wparam;
                if (ch == 8) {
                    std::wstring value = community_.search();
                    if (!value.empty()) value.pop_back();
                    community_.SetSearch(std::move(value));
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (ch >= 32 && ch != 127) {
                    std::wstring value = community_.search();
                    if (value.size() < 80) value.push_back(ch);
                    community_.SetSearch(std::move(value));
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            break;
        }
        case WM_KEYDOWN:
            if (wparam == VK_TAB && view_ == View::Community &&
                community_.section() == CommunitySection::Submit) {
                community_search_focus_ = false;
                bool reverse = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                if (submission_field_focus_ < 0) {
                    submission_field_focus_ = reverse ? 7 : 0;
                } else {
                    submission_field_focus_ =
                        reverse ? (submission_field_focus_ + 7) % 8 : (submission_field_focus_ + 1) % 8;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wparam == VK_TAB) {
                if (community_search_focus_) community_search_focus_ = false;
                FocusNextButton((GetKeyState(VK_SHIFT) & 0x8000) != 0);
                return 0;
            }
            if (wparam == VK_RETURN && keyboard_focus_ != -1 && !community_search_focus_) {
                OnButton(keyboard_focus_);
                return 0;
            }
            if (view_ == View::Community && community_search_focus_ && wparam == VK_ESCAPE) {
                community_search_focus_ = false;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (view_ == View::Community && community_.section() == CommunitySection::Submit &&
                submission_field_focus_ >= 0 && wparam == VK_ESCAPE) {
                submission_field_focus_ = -1;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            break;
        case WM_TIMER:
            if (wparam == 3) {
                KillTimer(hwnd, 3);
                community_.FinishRefresh();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wparam == 1) {
                if (state_.busy && state_.progress < 0) {
                    phase_ += 0.035f;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            } else if (wparam == 2) {
                auto remaining = std::chrono::duration_cast<std::chrono::seconds>(
                                     auto_close_deadline_ - std::chrono::steady_clock::now())
                                     .count();
                if (remaining <= 0) {
                    KillTimer(hwnd, 2);
                    PostMessageW(hwnd, WM_CLOSE, 0, 0);
                } else {
                    state_.note = L"窗口将在 " + std::to_wstring(remaining) + L" 秒后自动关闭。";
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        case WM_APP_STATUS: {
            auto* text = reinterpret_cast<std::wstring*>(lparam);
            state_.status = *text;
            delete text;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_DETAIL: {
            auto* text = reinterpret_cast<std::wstring*>(lparam);
            state_.note = *text;
            delete text;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_PROGRESS: {
            auto* payload = reinterpret_cast<ProgressPayload*>(lparam);
            state_.progress = payload->fraction;
            if (!payload->text.empty()) {
                if (payload->fraction >= 0 || payload->text.find(L"下载") != std::wstring::npos) {
                    state_.note = payload->text;
                }
            }
            delete payload;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_ERROR: {
            auto* error = reinterpret_cast<Error*>(lparam);
            state_.error = true;
            state_.status = error->message;
            state_.note = error->advice;
            MessageBoxW(hwnd, error->full_text().c_str(), L"更新失败", MB_OK | MB_ICONERROR);
            delete error;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_ASK_CLOSE: {
            auto* payload = reinterpret_cast<AskPayload*>(lparam);
            int result = MessageBoxW(hwnd, payload->message.c_str(), L"War Thunder 汉化 Mod 更新器",
                                     MB_YESNO | MB_ICONQUESTION);
            {
                std::lock_guard<std::mutex> lock(payload->mutex);
                payload->answer = result == IDYES;
                payload->done = true;
            }
            payload->cv.notify_all();
            return 0;
        }
        case WM_APP_ASK_DIR: {
            auto* payload = reinterpret_cast<AskPayload*>(lparam);
            std::wstring chosen;
            if (payload->candidates.empty()) {
                ComPtr<IFileOpenDialog> dialog;
                if (SUCCEEDED(CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER,
                                               IID_PPV_ARGS(&dialog)))) {
                    DWORD options = 0;
                    dialog->GetOptions(&options);
                    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
                    dialog->SetTitle(payload->message.c_str());
                    if (dialog->Show(hwnd) == S_OK) {
                        ComPtr<IShellItem> item;
                        if (SUCCEEDED(dialog->GetResult(&item))) {
                            PWSTR path = nullptr;
                            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                                chosen = path;
                                CoTaskMemFree(path);
                            }
                        }
                    }
                }
            } else {
                std::vector<TASKDIALOG_BUTTON> buttons;
                for (size_t i = 0; i < payload->candidates.size() && i < 6; ++i) {
                    buttons.push_back({100 + (int)i, payload->candidates[i].c_str()});
                }
                TASKDIALOGCONFIG config{};
                config.cbSize = sizeof(config);
                config.hwndParent = hwnd;
                config.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION;
                config.pszWindowTitle = L"选择 War Thunder 安装目录";
                config.pszMainInstruction = payload->message.c_str();
                config.pButtons = buttons.data();
                config.cButtons = (UINT)buttons.size();
                config.dwCommonButtons = TDCBF_CANCEL_BUTTON;
                int pressed = 0;
                if (SUCCEEDED(TaskDialogIndirect(&config, &pressed, nullptr, nullptr))) {
                    if (pressed >= 100 && pressed < 100 + (int)payload->candidates.size()) {
                        chosen = payload->candidates[(size_t)(pressed - 100)];
                    }
                }
            }
            {
                std::lock_guard<std::mutex> lock(payload->mutex);
                payload->chosen = chosen;
                payload->done = true;
            }
            payload->cv.notify_all();
            return 0;
        }
        case WM_APP_COMMUNITY_LOGIN_PROMPT: {
            auto* prompt = reinterpret_cast<CommunityLoginPrompt*>(lparam);
            community_device_code_ = prompt->code;
            community_verify_uri_ = prompt->uri;
            community_browser_opened_ = prompt->browser_opened;
            CopyTextToClipboard(prompt->code);
            community_status_ = prompt->browser_opened
                ? L"已打开浏览器；授权码已复制，请在浏览器完成授权。"
                : L"浏览器未自动打开；请点“打开授权页面”，授权码已复制。";
            const std::wstring instructions =
                L"请在浏览器中完成 GitHub 授权。\n\n"
                L"地址：\n" + prompt->uri + L"\n\n"
                L"授权码：" + prompt->code + L"\n\n"
                L"授权码已复制到剪贴板。\n"
                L"如果浏览器没有自动打开，请关闭本窗口后点击“打开授权页面”，\n"
                L"或手动访问上面的地址并粘贴授权码。";
            delete prompt;
            InvalidateRect(hwnd_, nullptr, FALSE);
            MessageBoxW(hwnd_, instructions.c_str(), L"GitHub 授权",
                        MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
            return 0;
        }
        case WM_APP_COMMUNITY_STATUS: {
            auto* text = reinterpret_cast<std::wstring*>(lparam);
            community_status_ = *text;
            delete text;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_COMMUNITY_LOGIN_DONE:
            community_busy_ = false;
            community_device_code_.clear();
            community_verify_uri_.clear();
            community_browser_opened_ = false;
            RefreshCommunityAuth();
            if (wparam != 0) community_status_ = L"GitHub 登录成功，可以提交。";
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_APP_COMMUNITY_SUBMIT_DONE: {
            auto* outcome = reinterpret_cast<CommunitySubmitOutcome*>(lparam);
            community_busy_ = false;
            if (outcome->ok) {
                community_pr_url_ = outcome->result.pr_url;
                community_status_ = L"已创建 Pull Request #" +
                    std::to_wstring(outcome->result.pr_number) + L"：" + community_pr_url_;
            } else {
                community_status_ = outcome->error;
            }
            delete outcome;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_COMMUNITY_ERROR: {
            auto* text = reinterpret_cast<std::wstring*>(lparam);
            community_status_ = *text;
            delete text;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_COMMUNITY_INSTALL: {
            auto* payload = reinterpret_cast<CommunityInstallPayload*>(lparam);
            if (payload->ok) {
                RefreshFromConfig();
                state_.error = false;
                state_.progress = 1.0;
                state_.status = L"社区 Mod 安装完成";
                state_.note = payload->summary;
            } else {
                state_.status = L"社区 Mod 安装失败";
                state_.note = payload->error;
                state_.error = true;
            }
            delete payload;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_COMMUNITY_INDEX: {
            auto* payload = reinterpret_cast<CommunityIndexPayload*>(lparam);
            if (payload->ok) {
                community_.ApplyPublishedIndexFiltered(payload->index,
                                                       payload->approved_package_paths);
                community_.SetDataSource(CommunityDataSource::CommunityIndex);
                community_.FinishRefresh();
            } else {
                community_.SetStatusForTesting(CommunityPageStatus::Offline);
            }
            delete payload;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_FINISHED: {
            HandleResult(reinterpret_cast<RunResult*>(lparam));
            return 0;
        }
        case WM_CLOSE:
            BeginClose();
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, 1);
            KillTimer(hwnd, 2);
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

// ===========================================================================
// 窗口创建与消息循环
// ===========================================================================
static bool RegisterWindowClass(HINSTANCE instance, const wchar_t* name) {
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_DROPSHADOW;
    window_class.lpfnWndProc = AppWindow::WndProcStatic;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(kIconResourceId));
    // 让 BeginPaint 先擦成页面底色，避免激活/调整大小时露出黑色未绘制区域
    window_class.hbrBackground = CreateSolidBrush(RGB(0xF7, 0xF8, 0xFB));
    window_class.lpszClassName = name;
    if (!RegisterClassExW(&window_class)) return GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    return true;
}

int AppWindow::Run() {
    instance_ = GetModuleHandleW(nullptr);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    const wchar_t* class_name = auto_mode_ ? L"WtuAutoWindowClass" : L"WtuMainWindowClass";
    if (!RegisterWindowClass(instance_, class_name)) return 1;

    // 以 1080p（96 DPI 下 1080 个 DIP 高）为基准，2K 屏幕整体放大约 1.33 倍，
    // 4K 封顶 1.4 倍；系统已设置缩放时按 DIP 高度计算，避免重复放大。
    {
        UINT system_dpi = GetDpiForSystem();
        if (system_dpi == 0) system_dpi = 96;
        int dip_height = MulDiv(GetSystemMetrics(SM_CYSCREEN), 96, (int)system_dpi);
        ui_scale_ = std::clamp((float)dip_height / 1080.0f, 1.0f, 1.4f);
    }
    if (!g_ui_shot_path.empty()) {
        const std::wstring scale_env = GetEnv(L"WTU_UI_DPISCALE");
        if (!scale_env.empty()) {
            wchar_t* end = nullptr;
            double value = wcstod(scale_env.c_str(), &end);
            if (end && *end == L'\0' && value >= 1.0 && value <= 2.0) ui_scale_ = (float)value;
        }
    }
    int width = auto_mode_ ? 560 : 720;
    int height = auto_mode_ ? 400 : 800;
    if (!g_ui_shot_path.empty() && GetEnv(L"WTU_UI_MIN") == L"1") {
        width = 660;
        height = 700;
    }
    int effective_dpi = (int)std::lround((double)GetDpiForSystem() * ui_scale_);
    if (effective_dpi <= 0) effective_dpi = 96;
    width = MulDiv(width, effective_dpi, 96);
    height = MulDiv(height, effective_dpi, 96);
    int x = (GetSystemMetrics(SM_CXSCREEN) - width) / 2;
    int y = (GetSystemMetrics(SM_CYSCREEN) - height) / 2;

    std::wstring window_title = std::wstring(kAppName) + L" v" + Utf8ToWide(kVersion);
    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, class_name, window_title.c_str(),
                                WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX, x, y, width, height, nullptr, nullptr,
                                instance_, this);
    if (!hwnd) return 1;
    BOOL dark = FALSE;
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
    // Windows 11 圆角（旧系统会失败，忽略即可）
    int corner = 2;  // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));
    // 去掉 DWM 给无边框窗口画的 1px 边框（激活时可能显示为黑边）
    DWORD border_none = 0xFFFFFFFE;  // DWMWA_COLOR_NONE
    DwmSetWindowAttribute(hwnd, 34, &border_none, sizeof(border_none));

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    RefreshFromConfig();
    if (view_ == View::Community && community_.projects().empty()) {
        RefreshCommunityIndex();
    }
    InvalidateRect(hwnd, nullptr, FALSE);

    if (!config_writable_ && !auto_mode_ && g_ui_shot_path.empty()) {
        MessageBoxW(hwnd,
                    L"当前程序无法写入用户配置目录（%APPDATA%\\WarThunderChineseModUpdater）。\n\n"
                    L"这通常是因为 EXE 从受限磁盘（例如网络盘、工作区盘或某些虚拟盘）启动。\n"
                    L"请把 EXE 复制到 C: 或 D: 的固定文件夹后重新运行。\n\n"
                    L"本次仍可使用，但「自动检测」得到的目录和更新结果不会被保存。",
                    L"需要把程序移到本地磁盘", MB_OK | MB_ICONWARNING);
    }

    if (!g_ui_shot_path.empty()) {
        LogFormat(LogLevel::Info, L"UI 截图模式：%ls", g_ui_shot_path.c_str());
        if (!auto_mode_ && GetEnv(L"WTU_UI_SETTINGS") == L"1") {
            view_ = View::Settings;
        }
        if (!auto_mode_ && GetEnv(L"WTU_UI_PAGE") == L"community") {
            view_ = View::Community;
            if (GetEnv(L"WTU_UI_COMMUNITY_SECTION") == L"mine") {
                community_.SetSection(CommunitySection::MySubmissions);
            } else if (GetEnv(L"WTU_UI_COMMUNITY_SECTION") == L"submit") {
                community_.OpenSubmission();
                RefreshCommunityAuth();
            }
            const std::wstring state = GetEnv(L"WTU_UI_COMMUNITY_STATE");
            if (state == L"empty") community_.SetStatusForTesting(CommunityPageStatus::Empty);
            else if (state == L"error") community_.SetStatusForTesting(CommunityPageStatus::Error);
            else if (state == L"offline") community_.SetStatusForTesting(CommunityPageStatus::Offline);
            else if (state == L"loading") community_.BeginRefresh();
            if (GetEnv(L"WTU_UI_COMMUNITY_DETAIL") == L"1") community_.OpenProject(0);
            if (view_ == View::Community && community_.projects().empty()) {
                RefreshCommunityIndex();
            }
        }
        if (view_ == View::Community) {
            DWORD deadline = GetTickCount() + 8000;
            while (GetTickCount() < deadline && community_.refreshing()) {
                MSG message{};
                while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                }
                Sleep(20);
            }
        }
        if (!auto_mode_ && GetEnv(L"WTU_UI_AUTOCHECK") == L"1") {
            StartRun(true, false);
        }
        if (auto_mode_ || state_.busy) {
            // 等待自动流程结束（最多 12 秒），以便截到完成态
            DWORD deadline = GetTickCount() + 12000;
            while (GetTickCount() < deadline && state_.busy) {
                MSG message{};
                while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                }
                Sleep(20);
            }
        }
        Render();
        bool saved = CaptureClientToPng(hwnd, g_ui_shot_path);
        LogFormat(LogLevel::Info, L"UI 截图%ls：%ls", saved ? L"成功" : L"失败", g_ui_shot_path.c_str());
        DestroyWindow(hwnd);
        return 0;
    }

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (worker_.joinable()) {
        cancel_ = true;
        worker_.join();
    }
    JoinCommunityWorker();
    if (community_index_thread_.joinable()) {
        community_index_cancel_ = true;
        community_index_thread_.join();
    }
    DiscardDeviceResources();
    if (font_file_loader_) {
        dwrite_factory_->UnregisterFontFileLoader(font_file_loader_);
        font_file_loader_->Release();
        font_file_loader_ = nullptr;
    }
    if (font_collection_loader_) {
        dwrite_factory_->UnregisterFontCollectionLoader(font_collection_loader_);
        font_collection_loader_->Release();
        font_collection_loader_ = nullptr;
    }
    CoUninitialize();
    return exit_code_;
}

}  // namespace

void SetUiShotPath(const std::wstring& path) { g_ui_shot_path = path; }
std::wstring UiShotPath() { return g_ui_shot_path; }

int RunMainWindow(Config& config, ConfigStore& store, const std::vector<std::wstring>&) {
    AppWindow window(config, store, false);
    return window.Run();
}

int RunAutoWindow(Config& config, ConfigStore& store, const std::vector<std::wstring>&) {
    AppWindow window(config, store, true);
    return window.Run();
}

}  // namespace wtu



