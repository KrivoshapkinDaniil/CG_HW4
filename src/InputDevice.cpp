#include "InputDevice.h"
#include <iostream>
#include <vector>

using namespace DirectX::SimpleMath;

namespace gfw
{
    InputDevice::InputDevice(HWND hWnd)
        : m_hWnd(hWnd)
    {
        RAWINPUTDEVICE rid[2]{};

        // Mouse
        rid[0].usUsagePage = 0x01;
        rid[0].usUsage = 0x02;
        rid[0].dwFlags = 0;
        rid[0].hwndTarget = m_hWnd;

        // Keyboard
        rid[1].usUsagePage = 0x01;
        rid[1].usUsage = 0x06;
        rid[1].dwFlags = 0;
        rid[1].hwndTarget = m_hWnd;

        if (RegisterRawInputDevices(rid, 2, sizeof(rid[0])) == FALSE)
        {
            const DWORD errorCode = GetLastError();
            std::cerr << "RegisterRawInputDevices failed with error: " << errorCode << std::endl;
        }
    }

    void InputDevice::ProcessRawInput(LPARAM lParam)
    {
        UINT dwSize = 0;
        GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, nullptr, &dwSize, sizeof(RAWINPUTHEADER));
        if (dwSize == 0)
        {
            return;
        }

        std::vector<BYTE> buffer(dwSize);
        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, buffer.data(), &dwSize, sizeof(RAWINPUTHEADER)) != dwSize)
        {
            OutputDebugStringW(L"GetRawInputData does not return correct size!\n");
            return;
        }

        const RAWINPUT* raw = reinterpret_cast<const RAWINPUT*>(buffer.data());
        if (raw->header.dwType == RIM_TYPEKEYBOARD)
        {
            OnKeyDown({
                raw->data.keyboard.MakeCode,
                raw->data.keyboard.Flags,
                raw->data.keyboard.VKey,
                raw->data.keyboard.Message
            });
        }
        else if (raw->header.dwType == RIM_TYPEMOUSE)
        {
            OnMouseMove({
                raw->data.mouse.usFlags,
                raw->data.mouse.usButtonFlags,
                static_cast<int>(raw->data.mouse.ulExtraInformation),
                static_cast<int>(raw->data.mouse.ulRawButtons),
                static_cast<short>(raw->data.mouse.usButtonData),
                raw->data.mouse.lLastX,
                raw->data.mouse.lLastY
            });
        }
    }

    void InputDevice::ResetFrameDeltas()
    {
        MouseOffset = Vector2::Zero;
        MouseWheelDelta = 0;
    }

    void InputDevice::ClearKeys()
    {
        m_keys.clear();
        ResetFrameDeltas();
    }

    void InputDevice::OnKeyDown(KeyboardInputEventArgs args)
    {
        const bool isBreak = (args.Flags & RI_KEY_BREAK) != 0;
        auto key = static_cast<Keys>(args.VKey);

        if (args.MakeCode == 42) key = Keys::LeftShift;
        if (args.MakeCode == 54) key = Keys::RightShift;

        if (isBreak)
        {
            RemovePressedKey(key);
        }
        else
        {
            AddPressedKey(key);
        }
    }

    void InputDevice::OnMouseMove(RawMouseEventArgs args)
    {
        if (args.ButtonFlags & static_cast<int>(MouseButtonFlags::LeftButtonDown))
            AddPressedKey(Keys::LeftButton);
        if (args.ButtonFlags & static_cast<int>(MouseButtonFlags::LeftButtonUp))
            RemovePressedKey(Keys::LeftButton);
        if (args.ButtonFlags & static_cast<int>(MouseButtonFlags::RightButtonDown))
            AddPressedKey(Keys::RightButton);
        if (args.ButtonFlags & static_cast<int>(MouseButtonFlags::RightButtonUp))
            RemovePressedKey(Keys::RightButton);
        if (args.ButtonFlags & static_cast<int>(MouseButtonFlags::MiddleButtonDown))
            AddPressedKey(Keys::MiddleButton);
        if (args.ButtonFlags & static_cast<int>(MouseButtonFlags::MiddleButtonUp))
            RemovePressedKey(Keys::MiddleButton);

        POINT p{};
        GetCursorPos(&p);
        if (m_hWnd)
        {
            ScreenToClient(m_hWnd, &p);
        }

        MousePosition = Vector2(static_cast<float>(p.x), static_cast<float>(p.y));
        MouseOffset += Vector2(static_cast<float>(args.X), static_cast<float>(args.Y));
        MouseWheelDelta += args.WheelDelta;

        const MouseMoveEventArgs moveArgs{ MousePosition, MouseOffset, MouseWheelDelta };
        MouseMove.Broadcast(moveArgs);
    }

    void InputDevice::AddPressedKey(Keys key)
    {
        m_keys.insert(key);
    }

    void InputDevice::RemovePressedKey(Keys key)
    {
        m_keys.erase(key);
    }

    bool InputDevice::IsKeyDown(Keys key) const
    {
        return m_keys.count(key) > 0;
    }
}
