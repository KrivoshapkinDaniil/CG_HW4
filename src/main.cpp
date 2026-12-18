#include "Window.h"
#include "InputDevice.h"
#include "Timer.h"
#include "DX12Renderer.h"

#include <shellapi.h>
#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <stdexcept>
#include <string>

static std::filesystem::path GetExecutableDirectory()
{
    wchar_t buffer[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    return std::filesystem::path(buffer).parent_path();
}

static bool HasObjExtension(const std::filesystem::path& path)
{
    std::wstring ext = path.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t ch)
    {
        return static_cast<wchar_t>(std::towlower(ch));
    });
    return ext == L".obj";
}

static std::filesystem::path FindFirstObjInDirectory(const std::filesystem::path& dir)
{
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec))
    {
        return {};
    }

    for (const auto& entry : std::filesystem::directory_iterator(dir, ec))
    {
        if (entry.is_regular_file(ec) && HasObjExtension(entry.path()))
        {
            return entry.path();
        }
    }
    return {};
}

static std::filesystem::path ResolveModelPath(const std::filesystem::path& exeDir)
{
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv)
    {
        std::filesystem::path argPath;
        if (argc > 1 && argv[1] && argv[1][0] != L'\0')
        {
            argPath = argv[1];
        }
        LocalFree(argv);

        if (!argPath.empty() && std::filesystem::exists(argPath))
        {
            return argPath;
        }
    }

    if (auto found = FindFirstObjInDirectory(exeDir / L"models"); !found.empty())
    {
        return found;
    }

    // Fallback to source-tree models/ when running from build/Debug without re-copying
    if (auto found = FindFirstObjInDirectory(exeDir / L".." / L".." / L"models"); !found.empty())
    {
        return found;
    }

    return {};
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow)
{
    try
    {
        const UINT width = 1280;
        const UINT height = 720;

        const std::filesystem::path exeDir = GetExecutableDirectory();
        const std::wstring shaderPath = (exeDir / L"shaders" / L"PhongShader.hlsl").wstring();
        const std::filesystem::path modelPath = ResolveModelPath(exeDir);

        gfw::Window window(hInstance, L"CG 2026 - HW4 (DirectX 12 Phong)", width, height);
        gfw::InputDevice input(window.GetHandle());
        window.AttachInputDevice(&input);

        gfw::DX12Renderer renderer(window.GetHandle(), width, height, shaderPath, modelPath);

        if (renderer.IsCustomModelLoaded())
        {
            window.SetTitle(L"CG 2026 - HW4 (DirectX 12 Phong) - " + renderer.GetLoadedModelName());
        }
        else
        {
            window.SetTitle(L"CG 2026 - HW4 (DirectX 12 Phong) - Cube");
        }

        window.SetResizeCallback([&renderer](UINT newWidth, UINT newHeight)
        {
            renderer.OnResize(newWidth, newHeight);
        });

        window.Show(nCmdShow);

        gfw::Timer timer;
        timer.Reset();

        while (window.ProcessMessages())
        {
            timer.Tick();

            if (!window.IsMinimized())
            {
                renderer.Update(timer, input);
                renderer.Render();
            }

            input.ResetFrameDeltas();
        }
    }
    catch (const std::exception& ex)
    {
        MessageBoxA(nullptr, ex.what(), "Fatal Error", MB_OK | MB_ICONERROR);
        return -1;
    }

    return 0;
}
