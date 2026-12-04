#include "ctrl_click.h"

#include <objbase.h>
#include <oleauto.h>
#include <UIAutomationClient.h>
#include <wrl/client.h>

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include "app.h"
#include "source_app.h"
#include "url.h"

using Microsoft::WRL::ComPtr;

namespace {

constexpr ULONG_PTR kReplayMarker = 0x43425243;  // "CBRC"
constexpr UINT kDecisionTimeoutMs = 200;
constexpr int kMaxWalkLevels = 12;
constexpr ULONGLONG kMaxWalkMs = 150;
constexpr UINT WM_CC_REQUEST = WM_APP + 1;  // hook thread -> worker: lParam is a Request*
constexpr UINT WM_CC_RESULT = WM_APP + 2;   // worker -> hook thread: lParam is a Result*

struct Request {
    unsigned seq;
    POINT pt;
};

struct Result {
    unsigned seq = 0;
    std::optional<std::wstring> url;
    SourceContext source;
};

enum class State { Idle, Pending, Intercepted };

struct Shared {
    std::thread hookThread;
    std::thread workerThread;
    std::atomic<DWORD> hookTid{0};
    std::atomic<DWORD> workerTid{0};
    HANDLE workerReady = nullptr;
    HANDLE hookReady = nullptr;
    DWORD workerError = 0;
    DWORD hookError = 0;
    bool enabled = false;
};
Shared g;

// Touched only on the hook thread: the hook procedure, the timer callback and the result handler all run there.
struct HookState {
    HHOOK hook = nullptr;
    UINT_PTR timer = 0;
    State state = State::Idle;
    unsigned seq = 0;
    POINT pt{};
    bool shift = false;
    bool upSeen = false;
    std::wstring url;
    SourceContext source;
};
HookState h;

bool KeyDown(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

void StopTimer()
{
    if (h.timer) KillTimer(nullptr, h.timer);
    h.timer = 0;
}

void SendMouse(DWORD flags)
{
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = flags;
    in.mi.dwExtraInfo = kReplayMarker;
    SendInput(1, &in, sizeof(in));
}

void Replay()
{
    SendMouse(MOUSEEVENTF_LEFTDOWN);
    if (h.upSeen) SendMouse(MOUSEEVENTF_LEFTUP);
    h.state = State::Idle;
}

void Deliver()
{
    IpcMessage m;
    m.command = IpcCommand::Open;
    m.flags = h.shift ? kIpcFlagShift : 0;
    m.url = std::move(h.url);
    m.sourceExe = std::move(h.source.exe);
    m.sourceTitle = std::move(h.source.title);
    AppEnqueueLink(std::move(m), h.pt);
    h.state = State::Idle;
}

void CALLBACK OnDecisionTimer(HWND, UINT, UINT_PTR, DWORD)
{
    StopTimer();
    if (h.state == State::Pending) Replay();
}

LRESULT CALLBACK MouseProc(int code, WPARAM wParam, LPARAM lParam)
{
    if (code < 0) return CallNextHookEx(h.hook, code, wParam, lParam);
    const auto* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
    if (ms->dwExtraInfo == kReplayMarker) return CallNextHookEx(h.hook, code, wParam, lParam);

    if (wParam == WM_LBUTTONDOWN) {
        if (h.state == State::Idle && KeyDown(VK_CONTROL) && !KeyDown(VK_MENU) && !KeyDown(VK_LWIN) &&
            !KeyDown(VK_RWIN)) {
            const DWORD worker = g.workerTid.load();
            auto* req = new Request{h.seq + 1, ms->pt};
            if (worker && PostThreadMessageW(worker, WM_CC_REQUEST, 0, reinterpret_cast<LPARAM>(req))) {
                h.seq = req->seq;
                h.pt = ms->pt;
                h.shift = KeyDown(VK_SHIFT);
                h.upSeen = false;
                h.state = State::Pending;
                h.timer = SetTimer(nullptr, 0, kDecisionTimeoutMs, OnDecisionTimer);
                return 1;
            }
            delete req;
        }
    } else if (wParam == WM_LBUTTONUP) {
        if (h.state == State::Pending) {
            h.upSeen = true;
            return 1;
        }
        if (h.state == State::Intercepted) {
            Deliver();
            return 1;
        }
    }
    return CallNextHookEx(h.hook, code, wParam, lParam);
}

void OnResult(std::unique_ptr<Result> r)
{
    if (h.state != State::Pending || r->seq != h.seq) return;
    StopTimer();
    if (!r->url) {
        Replay();
        return;
    }
    h.url = std::move(*r->url);
    h.source = std::move(r->source);
    h.state = State::Intercepted;
    if (h.upSeen) Deliver();
}

void HookThread()
{
    MSG msg;
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);  // creates the thread's queue
    h = HookState{};
    h.hook = SetWindowsHookExW(WH_MOUSE_LL, MouseProc, GetModuleHandleW(nullptr), 0);
    g.hookError = h.hook ? 0 : GetLastError();
    if (h.hook) g.hookTid = GetCurrentThreadId();
    SetEvent(g.hookReady);
    if (!h.hook) return;

    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_CC_RESULT) {
            OnResult(std::unique_ptr<Result>(reinterpret_cast<Result*>(msg.lParam)));
        } else {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    StopTimer();
    UnhookWindowsHookEx(h.hook);
    h.hook = nullptr;
    while (PeekMessageW(&msg, nullptr, WM_CC_RESULT, WM_CC_RESULT, PM_REMOVE))
        delete reinterpret_cast<Result*>(msg.lParam);
}

std::optional<WebUrl> UrlFromProperty(IUIAutomationElement* element, PROPERTYID id)
{
    VARIANT v;
    VariantInit(&v);
    std::optional<WebUrl> parsed;
    if (SUCCEEDED(element->GetCurrentPropertyValue(id, &v)) && v.vt == VT_BSTR && v.bstrVal)
        parsed = ParseWebUrl(std::wstring_view(v.bstrVal, SysStringLen(v.bstrVal)));
    VariantClear(&v);
    return parsed;
}

std::optional<std::wstring> LinkFromElement(IUIAutomationElement* element)
{
    auto parsed = UrlFromProperty(element, UIA_ValueValuePropertyId);
    if (!parsed) parsed = UrlFromProperty(element, UIA_NamePropertyId);
    if (!parsed) return std::nullopt;
    return std::move(parsed->full);
}

std::optional<std::wstring> FindLink(IUIAutomation* uia, IUIAutomationTreeWalker* walker, POINT pt)
{
    ComPtr<IUIAutomationElement> element;
    if (FAILED(uia->ElementFromPoint(pt, &element)) || !element) return std::nullopt;
    const ULONGLONG deadline = GetTickCount64() + kMaxWalkMs;
    for (int level = 0; level < kMaxWalkLevels && element; ++level) {
        CONTROLTYPEID type = 0;
        if (FAILED(element->get_CurrentControlType(&type))) return std::nullopt;
        if (type == UIA_HyperlinkControlTypeId) return LinkFromElement(element.Get());
        if (type == UIA_DocumentControlTypeId || type == UIA_WindowControlTypeId) return std::nullopt;
        if (GetTickCount64() >= deadline) return std::nullopt;
        ComPtr<IUIAutomationElement> parent;
        if (FAILED(walker->GetParentElement(element.Get(), &parent))) return std::nullopt;
        element = std::move(parent);
    }
    return std::nullopt;
}

void WorkerThread()
{
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IUIAutomation> uia;
    ComPtr<IUIAutomationTreeWalker> walker;
    HRESULT hr = co;
    if (SUCCEEDED(co)) {
        hr = CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia));
        if (SUCCEEDED(hr)) hr = uia->get_ControlViewWalker(&walker);
        if (SUCCEEDED(hr)) {
            ComPtr<IUIAutomation2> uia2;
            if (SUCCEEDED(uia.As(&uia2))) {
                uia2->put_ConnectionTimeout(100);
                uia2->put_TransactionTimeout(100);
            }
        }
    }
    MSG msg;
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    g.workerError = SUCCEEDED(hr) ? 0 : static_cast<DWORD>(hr);
    if (SUCCEEDED(hr)) g.workerTid = GetCurrentThreadId();
    SetEvent(g.workerReady);

    if (SUCCEEDED(hr)) {
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message != WM_CC_REQUEST) continue;
            std::unique_ptr<Request> req(reinterpret_cast<Request*>(msg.lParam));
            auto result = std::make_unique<Result>();
            result->seq = req->seq;
            result->url = FindLink(uia.Get(), walker.Get(), req->pt);
            if (result->url) result->source = SourceFromWindow(WindowFromPoint(req->pt));
            const DWORD hook = g.hookTid.load();
            if (hook && PostThreadMessageW(hook, WM_CC_RESULT, 0, reinterpret_cast<LPARAM>(result.get())))
                result.release();
        }
        while (PeekMessageW(&msg, nullptr, WM_CC_REQUEST, WM_CC_REQUEST, PM_REMOVE))
            delete reinterpret_cast<Request*>(msg.lParam);
    }
    walker.Reset();
    uia.Reset();
    if (SUCCEEDED(co)) CoUninitialize();
}

void JoinThreads()
{
    if (g.hookThread.joinable()) {
        if (DWORD t = g.hookTid.load()) PostThreadMessageW(t, WM_QUIT, 0, 0);
        g.hookThread.join();
    }
    if (g.workerThread.joinable()) {
        if (DWORD t = g.workerTid.load()) PostThreadMessageW(t, WM_QUIT, 0, 0);
        g.workerThread.join();
    }
    g.hookTid = 0;
    g.workerTid = 0;
    if (g.hookReady) CloseHandle(g.hookReady);
    if (g.workerReady) CloseHandle(g.workerReady);
    g.hookReady = g.workerReady = nullptr;
}

}  // namespace

bool CtrlClickEnabled() { return g.enabled; }

bool CtrlClickEnable(DWORD* error)
{
    if (g.enabled) return true;
    g.workerError = g.hookError = 0;
    g.workerReady = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g.hookReady = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!g.workerReady || !g.hookReady) {
        if (error) *error = GetLastError();
        JoinThreads();
        return false;
    }
    g.workerThread = std::thread(WorkerThread);
    WaitForSingleObject(g.workerReady, INFINITE);
    if (g.workerError) {
        if (error) *error = g.workerError;
        JoinThreads();
        return false;
    }
    g.hookThread = std::thread(HookThread);
    WaitForSingleObject(g.hookReady, INFINITE);
    if (g.hookError) {
        if (error) *error = g.hookError;
        JoinThreads();
        return false;
    }
    g.enabled = true;
    return true;
}

void CtrlClickDisable()
{
    if (!g.enabled) return;
    g.enabled = false;
    JoinThreads();
}
