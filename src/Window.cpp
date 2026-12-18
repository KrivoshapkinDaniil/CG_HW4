#include "Window.h"
#include "InputDevice.h"
#include <stdexcept>

namespace gfw
{
    Window::Window(HINSTANCE hInstance, const std::wstring& title, UINT width, UINT height)
        : m_hInstance(hInstance)
        , m_width(width)
        , m_height(height)
    {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(WNDCLASSEXW);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &Window::StaticWndProc;
        wc.hInstance = m_hInstance;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = m_className.c_str();

        if (!RegisterClassExW(&wc))
        {
            throw std::runtime_error("Failed to register window class.");
        }

        RECT windowRect = { 0, 0, static_cast<LONG>(m_width), static_cast<LONG>(m_height) };
        AdjustWindowRect(&windowRect, WS_OVERLAPPEDWINDOW, FALSE);

        m_hWnd = CreateWindowExW(
            0,
            m_className.c_str(),
            title.c_str(),
            WS_OVERLAPPEDWINDOW,
            CW_USEDEFAULT,
            CW_USEDEFAULT,
            windowRect.right - windowRect.left,
            windowRect.bottom - windowRect.top,
            nullptr,
            nullptr,
            m_hInstance,
            this
        );

        if (!m_hWnd)
        {
            throw std::runtime_error("Failed to create Win32 window.");
        }
    }

    Window::~Window()
    {
        if (m_hWnd)
        {
            DestroyWindow(m_hWnd);
            m_hWnd = nullptr;
        }
        UnregisterClassW(m_className.c_str(), m_hInstance);
    }

    void Window::Show(int nCmdShow)
    {
        ShowWindow(m_hWnd, nCmdShow);
        UpdateWindow(m_hWnd);
    }

    bool Window::ProcessMessages()
    {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT)
            {
                return false;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return true;
    }

    void Window::SetTitle(const std::wstring& title)
    {
        if (m_hWnd)
        {
            SetWindowTextW(m_hWnd, title.c_str());
        }
    }

    LRESULT CALLBACK Window::StaticWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        if (msg == WM_NCCREATE)
        {
            auto* createStruct = reinterpret_cast<CREATESTRUCTW*>(lParam);
            auto* window = static_cast<Window*>(createStruct->lpCreateParams);
            SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
            window->m_hWnd = hWnd;
        }

        auto* window = reinterpret_cast<Window*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
        if (window)
        {
            return window->HandleMessage(hWnd, msg, wParam, lParam);
        }
        return DefWindowProcW(hWnd, msg, wParam, lParam);
    }

    LRESULT Window::HandleMessage(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        switch (msg)
        {
        case WM_INPUT:
            if (m_inputDevice)
            {
                m_inputDevice->ProcessRawInput(lParam);
            }
            return DefWindowProcW(hWnd, msg, wParam, lParam);

        case WM_SIZE:
            m_width = LOWORD(lParam);
            m_height = HIWORD(lParam);
            m_minimized = (wParam == SIZE_MINIMIZED) || (m_width == 0 || m_height == 0);
            if (!m_minimized && m_onResize)
            {
                m_onResize(m_width, m_height);
            }
            return 0;

        case WM_KILLFOCUS:
            if (m_inputDevice)
            {
                m_inputDevice->ClearKeys();
            }
            return 0;

        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE)
            {
                PostQuitMessage(0);
                return 0;
            }
            break;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;

        default:
            break;
        }

        return DefWindowProcW(hWnd, msg, wParam, lParam);
    }
}

