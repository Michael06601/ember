#include "Window.h"
#include "Log.h"
#include <windows.h>
#include <windowsx.h>

namespace ember {

void Window::create(const std::wstring& title, int width, int height, bool takeFocus) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = L"EmberWindow";
    RegisterClassExW(&wc);

    const UINT dpi = GetDpiForSystem();
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    RECT r{0, 0, MulDiv(width, dpi, 96), MulDiv(height, dpi, 96)};
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    const int w = std::min<int>(r.right - r.left, area.right - area.left);
    const int h = std::min<int>(r.bottom - r.top, area.bottom - area.top);

    m_handle = CreateWindowExW(0, wc.lpszClassName, title.c_str(), WS_OVERLAPPEDWINDOW,
                               area.left + (area.right - area.left - w) / 2,
                               area.top + (area.bottom - area.top - h) / 2, w, h, nullptr, nullptr, wc.hInstance, this);
    if (!m_handle) fatal("Could not create the window (error {})", GetLastError());

    RAWINPUTDEVICE mouse{0x01, 0x02, 0, m_handle};
    RegisterRawInputDevices(&mouse, 1, sizeof(mouse));

    ShowWindow(m_handle, takeFocus ? SW_SHOW : SW_SHOWNOACTIVATE);
    if (takeFocus) SetForegroundWindow(m_handle);
}

Window::~Window() {
    if (!m_handle) return;
    m_wantCapture = false;
    applyCapture();
    DestroyWindow(m_handle);
}

bool Window::pumpMessages(Input& input) {
    m_input = &input;
    input.beginFrame();
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    m_input = nullptr;
    return m_open;
}

void Window::captureMouse(bool capture) {
    m_wantCapture = capture;
    applyCapture();
}

void Window::applyCapture() {
    const bool capture = m_wantCapture && m_focused;
    if (capture) {
        RECT r;
        GetClientRect(m_handle, &r);
        MapWindowPoints(m_handle, nullptr, reinterpret_cast<POINT*>(&r), 2);
        ClipCursor(&r);
    }
    if (capture == m_capturing) return;
    m_capturing = capture;
    ShowCursor(!capture);
    if (!capture) ClipCursor(nullptr);
}

void Window::toggleFullscreen() {
    m_fullscreen = !m_fullscreen;
    if (m_fullscreen) {
        RECT r;
        GetWindowRect(m_handle, &r);
        m_restoreRect[0] = r.left, m_restoreRect[1] = r.top, m_restoreRect[2] = r.right, m_restoreRect[3] = r.bottom;
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromWindow(m_handle, MONITOR_DEFAULTTONEAREST), &monitor);
        const RECT& m = monitor.rcMonitor;
        SetWindowLongPtrW(m_handle, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(m_handle, HWND_TOP, m.left, m.top, m.right - m.left, m.bottom - m.top, SWP_FRAMECHANGED);
    } else {
        SetWindowLongPtrW(m_handle, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetWindowPos(m_handle, nullptr, m_restoreRect[0], m_restoreRect[1], m_restoreRect[2] - m_restoreRect[0],
                     m_restoreRect[3] - m_restoreRect[1], SWP_FRAMECHANGED | SWP_NOZORDER);
    }
    applyCapture();
}

long long __stdcall Window::windowProc(HWND h, unsigned msg, unsigned long long wp, long long lp) {
    if (msg == WM_NCCREATE) {
        auto* self = static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        self->m_handle = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<Window*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    return self ? self->onMessage(msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
}

long long Window::onMessage(unsigned msg, unsigned long long wp, long long lp) {
    const auto key = [&](unsigned code, bool down) {
        if (m_input) m_input->setKey(code, down);
    };
    const auto mouseButton = [&](Key button, bool down) {
        key(static_cast<unsigned>(button), down);
        if (down)
            SetCapture(m_handle);
        else if (!(wp & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
            ReleaseCapture();
    };

    switch (msg) {
    case WM_CLOSE: m_open = false; return 0;
    case WM_SIZE:
        m_width = LOWORD(lp);
        m_height = HIWORD(lp);
        applyCapture();
        return 0;
    case WM_MOVE: applyCapture(); return 0;
    case WM_DPICHANGED: {
        const RECT& r = *reinterpret_cast<const RECT*>(lp);
        SetWindowPos(m_handle, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_SETFOCUS:
        m_focused = true;
        applyCapture();
        return 0;
    case WM_KILLFOCUS:
        m_focused = false;
        if (m_input) m_input->releaseAll();
        applyCapture();
        return 0;
    case WM_KEYDOWN:
    case WM_KEYUP: key(static_cast<unsigned>(wp), msg == WM_KEYDOWN); return 0;
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP: key(static_cast<unsigned>(wp), msg == WM_SYSKEYDOWN); break;  // keep Alt+F4 working
    case WM_SYSCOMMAND:
        if ((wp & 0xFFF0) == SC_KEYMENU) return 0;  // a lone Alt press must not freeze the game
        break;
    case WM_LBUTTONDOWN: mouseButton(Key::MouseLeft, true); return 0;
    case WM_LBUTTONUP: mouseButton(Key::MouseLeft, false); return 0;
    case WM_RBUTTONDOWN: mouseButton(Key::MouseRight, true); return 0;
    case WM_RBUTTONUP: mouseButton(Key::MouseRight, false); return 0;
    case WM_MBUTTONDOWN: mouseButton(Key::MouseMiddle, true); return 0;
    case WM_MBUTTONUP: mouseButton(Key::MouseMiddle, false); return 0;
    case WM_MOUSEWHEEL:
        if (m_input) m_input->wheelDelta += GET_WHEEL_DELTA_WPARAM(wp) / float(WHEEL_DELTA);
        return 0;
    case WM_INPUT: {
        RAWINPUT raw{};
        UINT size = sizeof(raw);
        if (m_capturing && m_input &&
            GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) !=
                UINT(-1) &&
            raw.header.dwType == RIM_TYPEMOUSE && !(raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) {
            m_input->mouseDelta.x += raw.data.mouse.lLastX;
            m_input->mouseDelta.y += raw.data.mouse.lLastY;
        }
        break;
    }
    }
    return DefWindowProcW(m_handle, msg, wp, lp);
}

}
