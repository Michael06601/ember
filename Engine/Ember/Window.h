#pragma once
#include "Input.h"
#include <string>

struct HWND__;

namespace ember {

class Window {
public:
    ~Window();
    void create(const std::wstring& title, int width, int height, bool takeFocus = true);
    bool pumpMessages(Input& input);

    void captureMouse(bool capture);
    bool mouseCaptured() const { return m_wantCapture; }
    void toggleFullscreen();

    int width() const { return m_width; }
    int height() const { return m_height; }
    bool focused() const { return m_focused; }
    HWND__* handle() const { return m_handle; }

private:
    static long long __stdcall windowProc(HWND__*, unsigned, unsigned long long, long long);
    long long onMessage(unsigned message, unsigned long long wparam, long long lparam);
    void applyCapture();

    HWND__* m_handle = nullptr;
    Input* m_input = nullptr;
    int m_width = 0, m_height = 0;
    bool m_open = true, m_focused = false, m_wantCapture = false, m_capturing = false, m_fullscreen = false;
    long m_restoreRect[4]{};
};

}
