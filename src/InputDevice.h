#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "Delegates.h"
#include "Keys.h"
#include "SimpleMath/SimpleMath.h"

#include <unordered_set>

namespace gfw
{
    class InputDevice
    {
    public:
        struct MouseMoveEventArgs
        {
            DirectX::SimpleMath::Vector2 Position;
            DirectX::SimpleMath::Vector2 Offset;
            int WheelDelta;
        };

        DirectX::SimpleMath::Vector2 MousePosition{};
        DirectX::SimpleMath::Vector2 MouseOffset{};
        int MouseWheelDelta = 0;

        MulticastDelegate<const MouseMoveEventArgs&> MouseMove;

        explicit InputDevice(HWND hWnd);
        ~InputDevice() = default;

        InputDevice(const InputDevice&) = delete;
        InputDevice& operator=(const InputDevice&) = delete;

        void ProcessRawInput(LPARAM lParam);
        void ResetFrameDeltas();
        void ClearKeys();

        void AddPressedKey(Keys key);
        void RemovePressedKey(Keys key);
        bool IsKeyDown(Keys key) const;

    protected:
        struct KeyboardInputEventArgs
        {
            USHORT MakeCode;
            USHORT Flags;
            USHORT VKey;
            UINT   Message;
        };

        enum class MouseButtonFlags : int
        {
            None             = 0,
            LeftButtonDown   = 1,
            LeftButtonUp     = 2,
            RightButtonDown  = 4,
            RightButtonUp    = 8,
            MiddleButtonDown = 16,
            MiddleButtonUp   = 32,
            Button4Down      = 64,
            Button4Up        = 128,
            Button5Down      = 256,
            Button5Up        = 512,
            MouseWheel       = 1024,
            Hwheel           = 2048
        };

        struct RawMouseEventArgs
        {
            int Mode;
            int ButtonFlags;
            int ExtraInformation;
            int Buttons;
            int WheelDelta;
            int X;
            int Y;
        };

        void OnKeyDown(KeyboardInputEventArgs args);
        void OnMouseMove(RawMouseEventArgs args);

    private:
        HWND m_hWnd = nullptr;
        std::unordered_set<Keys> m_keys;
    };
}

