#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <functional>
#include <string>

namespace gfw
{
    class InputDevice;

    class Window
    {
    public:
        using ResizeCallback = std::function<void(UINT width, UINT height)>;

        Window(HINSTANCE hInstance, const std::wstring& title, UINT width, UINT height);
        ~Window();

        Window(const Window&) = delete;
        Window& operator=(const Window&) = delete;

        void Show(int nCmdShow = SW_SHOW);
        bool ProcessMessages();

        HWND GetHandle() const { return m_hWnd; }
        UINT GetWidth() const { return m_width; }
        UINT GetHeight() const { return m_height; }
        bool IsMinimized() const { return m_minimized; }

        void SetTitle(const std::wstring& title);
        void AttachInputDevice(InputDevice* inputDevice) { m_inputDevice = inputDevice; }
        void SetResizeCallback(ResizeCallback callback) { m_onResize = std::move(callback); }

    private:
        static LRESULT CALLBACK StaticWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
        LRESULT HandleMessage(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

        HINSTANCE m_hInstance = nullptr;
        HWND m_hWnd = nullptr;
        std::wstring m_className = L"CG2026_DX12_WindowClass";
        UINT m_width = 1280;
        UINT m_height = 720;
        bool m_minimized = false;

        InputDevice* m_inputDevice = nullptr;
        ResizeCallback m_onResize;
    };
}

