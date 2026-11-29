// BloodLib - CacheGate window console.
//
// The original CacheGate uses bsConsole_sv64.dll's window. That DLL's EnqueueLogRecord ABI
// is not compatible with this framework's LogBuffer (it crashes on the first record), and
// the sibling's rebuilt bsConsole DLL has a visibly different control strip. To match the
// captured original window, draw the same layout natively: a white log pane with black
// monospace lines and the original counter/checkbox/button/status rows.
#include "BloodLib.h"
#include "Daemon.h"
#include "Log.h"

#include <deque>
#include <string>
#include <windows.h>

namespace blood {

namespace {

const wchar_t* StateText(int s) {
    static const wchar_t* const kNames[10] = {
        L"UNKNOWN", L"STOPPED", L"STOPPING", L"STARTING", L"RUNNING",
        L"INVALID", L"FLUSHING", L"COOLDOWNING", L"COOLDOWNEND", L"RELOADING"
    };
    return (s >= 0 && s < 10) ? kNames[s] : kNames[0];
}

struct Layout {
    HWND hwnd;
    HWND userEdit, cpuEdit, memEdit, diskEdit, netEdit, filterEdit;
    HWND scrollCheck, errorCheck, debugCheck, traceCheck, reverseCheck;
    HWND settingBtn, saveBtn, reloadBtn, shutdownBtn, clearBtn;
    HFONT logFont, uiFont;
};

DWORD WINAPI WindowThread(void* arg);

// Drawing helpers for the controls (controls are painted by the parent so the layout
// matches the original window exactly; the EDIT children supply real text input).
static void Label(HDC dc, int x, int y, const wchar_t* text) {
    TextOutW(dc, x, y, text, (int)wcslen(text));
}
static void Edit(HDC dc, HWND, int x, int y, int w) {
    RECT r = { x, y, x + w, y + 18 };
    DrawEdge(dc, &r, EDGE_SUNKEN, BF_RECT);
}
static void Button(HDC dc, HWND, int x, int y, int w, int h, const wchar_t* text, bool checked) {
    RECT r = { x, y, x + w, y + h };
    FillRect(dc, &r, (HBRUSH)GetStockObject(WHITE_BRUSH));
    DrawEdge(dc, &r, EDGE_RAISED, BF_RECT);
    if (checked) {
        RECT c = { x + 3, y + 4, x + 11, y + 12 };
        MoveToEx(dc, c.left, (c.top + c.bottom) / 2, NULL);
        LineTo(dc, c.left + 3, c.bottom - 1);
        LineTo(dc, c.right + 2, c.top + 1);
    }
    if (text && *text) TextOutW(dc, x + 3, y + 3, text, (int)wcslen(text));
}

class WindowConsole : public Console, public LogMedia {
public:
    WindowConsole() : hwnd_(NULL), thread_(NULL), readyEvent_(NULL), state_(L"STOPPED"), lastLine_(L""),
                      closing_(false), ready_(false) {
        memset(&ui_, 0, sizeof(ui_));
        InitializeCriticalSection(&lock_);
    }
    ~WindowConsole() override { Close(); DeleteCriticalSection(&lock_); }

    bool Open() override {
        // The original window's captured outer size is 1024x480; standard borders are
        // 16x38 px, so the client area is 1008x442.
        readyEvent_ = CreateEventW(NULL, FALSE, FALSE, NULL);
        DWORD tid = 0;
        thread_ = CreateThread(NULL, 0, WindowThread, this, 0, &tid);
        if (!thread_) return false;
        WaitForSingleObject(readyEvent_, 5000);
        CloseHandle(readyEvent_);
        readyEvent_ = NULL;
        return hwnd_ != NULL;
    }

    void Close() override {
        closing_ = true;
        if (hwnd_) PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        if (thread_) {
            WaitForSingleObject(thread_, 3000);
            CloseHandle(thread_);
            thread_ = NULL;
        }
        hwnd_ = NULL;
    }

    void SetState(int state) override {
        EnterCriticalSection(&lock_);
        state_ = StateText(state);
        LeaveCriticalSection(&lock_);
        if (hwnd_) InvalidateRect(hwnd_, NULL, TRUE);
    }
    void SetTitle(const wchar_t* title) override {
        if (hwnd_ && title) SetWindowTextW(hwnd_, title);
    }
    void Print(int, const wchar_t* fmt, ...) override {
        wchar_t buf[0x900];
        va_list ap; va_start(ap, fmt);
        if (vswprintf_s(buf, 0x900, fmt, ap) < 0) buf[0x8FF] = L'\0';
        va_end(ap);
        Append(buf);
    }

    bool WriteLog(int level, const wchar_t* timestamp, const wchar_t* file, int line,
                  const wchar_t* text) override {
        wchar_t buf[0x1000];
        swprintf_s(buf, 0x1000, L"%s%s,%d,(%s),%s", timestamp ? timestamp : L"",
                   file ? file : L"", line, LogLevelName(level), text ? text : L"");
        Append(buf);
        return true;
    }
    bool WriteRecord(LogBuffer* record) override {
        if (!record) return true;
        SYSTEMTIME t;
        GetLocalTime(&t);
        wchar_t stamp[64];
        swprintf_s(stamp, 64, L"%04d/%02d/%02d-%02d:%02d:%02d.%03d,",
                   t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
        // The original window shows only "<timestamp>,<message>" (file/line/level stay
        // in the log file), e.g. "2026/11/29-00:55:34.486,[cachegate config], ...".
        wchar_t buf[0x1000];
        swprintf_s(buf, 0x1000, L"%s%s", stamp, record->text ? record->text : L"");
        Append(buf);
        return true;
    }
    bool IsWindowConsole() const override { return true; }
    HWND Hwnd() const override { return hwnd_; }

    void Append(const wchar_t* line) {
        EnterCriticalSection(&lock_);
        lines_.push_back(line ? line : L"");
        while (lines_.size() > 2000) lines_.pop_front();
        lastLine_ = line ? line : L"";
        LeaveCriticalSection(&lock_);
        if (hwnd_) InvalidateRect(hwnd_, NULL, TRUE);
    }

    void Paint(HWND h) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);

        // Log pane: white, black monospace text, scrolled to the last lines.
        RECT log = { 5, 33, rc.right - 16, 290 };
        FillRect(dc, &log, (HBRUSH)GetStockObject(WHITE_BRUSH));
        DrawEdge(dc, &log, EDGE_SUNKEN, BF_RECT);
        SaveDC(dc);
        IntersectClipRect(dc, log.left + 2, log.top + 2, log.right - 2, log.bottom - 2);
        SelectObject(dc, ui_.logFont);
        SetTextColor(dc, RGB(0, 0, 0));
        SetBkMode(dc, TRANSPARENT);
        EnterCriticalSection(&lock_);
        const int lineH = 13;
        int visible = (log.bottom - log.top - 4) / lineH;
        size_t first = lines_.size() > (size_t)visible ? lines_.size() - visible : 0;
        int y = log.top + 2;
        for (size_t i = first; i < lines_.size(); ++i) {
            TextOutW(dc, log.left + 3, y, lines_[i].c_str(), (int)lines_[i].size());
            y += lineH;
        }
        LeaveCriticalSection(&lock_);
        RestoreDC(dc, -1);

        // Counter row.
        const int cy = 316;
        Label(dc, 10, cy, L"user");       Edit(dc, ui_.userEdit, 44, cy - 2, 70);
        Label(dc, 150, cy, L"cpu(%)");    Edit(dc, ui_.cpuEdit, 200, cy - 2, 70);
        Label(dc, 257, cy, L"memory(KB)"); Edit(dc, ui_.memEdit, 335, cy - 2, 70);
        Label(dc, 365, cy, L"disk(%)");   Edit(dc, ui_.diskEdit, 425, cy - 2, 70);
        Label(dc, 472, cy, L"network(I/O)"); Edit(dc, ui_.netEdit, 560, cy - 2, 260);

        // Checkbox / filter row.
        const int fy = 355;
        Button(dc, ui_.scrollCheck, 16, fy, 16, 16, L"", true);
        Label(dc, 31, fy, L"scroll(a)");
        Button(dc, ui_.clearBtn, 145, fy - 2, 52, 20, L"Clear", false);
        Button(dc, ui_.errorCheck, 245, fy, 14, 16, L"", true);
        Label(dc, 259, fy, L"ERROR");
        Button(dc, ui_.debugCheck, 345, fy, 14, 16, L"", true);
        Label(dc, 359, fy, L"DEBUG");
        Button(dc, ui_.traceCheck, 435, fy, 14, 16, L"", true);
        Label(dc, 449, fy, L"TRACE");
        Button(dc, ui_.reverseCheck, 525, fy, 14, 16, L"", false);
        Label(dc, 539, fy, L"reverse");
        Edit(dc, ui_.filterEdit, 605, fy - 2, 180);

        // Command buttons.
        const int by = 395;
        Button(dc, ui_.settingBtn, 8, by, 75, 22, L"Setting", false);
        Button(dc, ui_.saveBtn, 90, by, 60, 22, L"Save", false);
        Button(dc, ui_.reloadBtn, 180, by, 75, 22, L"Reload", false);
        Button(dc, ui_.shutdownBtn, 265, by, 75, 22, L"Shutdown", false);

        // Status bar: two sunken panes on the bottom edge.
        RECT st = { 5, 445, rc.right - 5, 470 };
        FillRect(dc, &st, (HBRUSH)GetStockObject(WHITE_BRUSH));
        DrawEdge(dc, &st, EDGE_SUNKEN, BF_RECT);
        RECT p1 = { 5, 445, 110, 470 };
        RECT p2 = { 110, 445, rc.right - 5, 470 };
        DrawEdge(dc, &p1, EDGE_SUNKEN, BF_RECT);
        DrawEdge(dc, &p2, EDGE_SUNKEN, BF_RECT);
        SelectObject(dc, ui_.uiFont);
        SetTextColor(dc, RGB(0, 0, 0));
        EnterCriticalSection(&lock_);
        std::wstring state = state_, last = lastLine_;
        LeaveCriticalSection(&lock_);
        TextOutW(dc, 10, 449, state.c_str(), (int)state.size());
        TextOutW(dc, 115, 449, last.c_str(), (int)last.size());
        EndPaint(h, &ps);
    }

    void CreateControls() {
        ui_.logFont = CreateFontW(13, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                                  FIXED_PITCH | FF_MODERN, L"Courier New");
        ui_.uiFont = CreateFontW(11, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                                 DEFAULT_PITCH | FF_DONTCARE, L"MS Shell Dlg");
        HINSTANCE h = GetModuleHandleW(NULL);
        auto mkEdit = [&](int x, int y, int w) {
            return CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"0", WS_CHILD | WS_VISIBLE,
                                   x, y, w, 18, hwnd_, NULL, h, NULL);
        };
        ui_.userEdit = mkEdit(44, 314, 70);
        ui_.cpuEdit = mkEdit(200, 314, 70);
        ui_.memEdit = mkEdit(335, 314, 70);
        ui_.diskEdit = mkEdit(425, 314, 70);
        ui_.netEdit = mkEdit(560, 314, 260);
        ui_.filterEdit = mkEdit(605, 353, 180);
    }

    static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        WindowConsole* self = NULL;
        if (msg == WM_CREATE) {
            self = (WindowConsole*)((CREATESTRUCTW*)lp)->lpCreateParams;
            SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
        } else {
            self = (WindowConsole*)GetWindowLongPtrW(h, GWLP_USERDATA);
        }
        if (!self) return DefWindowProcW(h, msg, wp, lp);
        switch (msg) {
        case WM_PAINT: self->Paint(h); return 0;
        case WM_CLOSE:
            if (!self->closing_) { PostQuitMessage(0); self->closing_ = true; }
            DestroyWindow(h);
            return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        default: return DefWindowProcW(h, msg, wp, lp);
        }
    }

    friend DWORD WINAPI WindowThread(void*);
    HWND hwnd_;
    HANDLE thread_;
    HANDLE readyEvent_;
    CRITICAL_SECTION lock_;
    std::deque<std::wstring> lines_;
    std::wstring state_, lastLine_;
    bool closing_, ready_;
    Layout ui_;
};

DWORD WINAPI WindowThread(void* arg) {
    WindowConsole* self = (WindowConsole*)arg;
    WNDCLASSW wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = WindowConsole::WndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"BnSConsoleWindow";
    RegisterClassW(&wc);
    self->hwnd_ = CreateWindowExW(0, L"BnSConsoleWindow", L"BnS Console",
                                  WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                  CW_USEDEFAULT, CW_USEDEFAULT, 1024, 480,
                                  NULL, NULL, wc.hInstance, self);
    if (self->hwnd_) self->CreateControls();
    if (self->readyEvent_) SetEvent(self->readyEvent_);
    if (!self->hwnd_) return 0;
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

} // anonymous namespace

Console* CreateWindowConsole() { return new WindowConsole; }

} // namespace blood
