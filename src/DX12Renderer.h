#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "directx/d3d12.h"
#include "directx/d3dx12.h"
#include <dxgi1_6.h>
#include <wrl/client.h>

#include "SimpleMath/SimpleMath.h"
#include "ObjLoader.h"
#include "UploadBuffer.h"

#include <array>
#include <filesystem>
#include <memory>
#include <string>

namespace gfw
{
    class InputDevice;
    class Timer;

    struct alignas(16) SceneConstants
    {
        DirectX::SimpleMath::Matrix World;
        DirectX::SimpleMath::Matrix View;
        DirectX::SimpleMath::Matrix Projection;
        DirectX::SimpleMath::Matrix WorldInvTranspose;

        DirectX::SimpleMath::Vector4 LightDirection; // xyz = dir, w = unused
        DirectX::SimpleMath::Vector4 LightColor;     // rgb = color, a = intensity
        DirectX::SimpleMath::Vector4 AmbientColor;   // rgb = ambient, a = unused
        DirectX::SimpleMath::Vector4 CameraPosition; // xyz = pos, w = shininess
    };

    struct MaterialConstants
    {
        DirectX::SimpleMath::Vector4 Diffuse; // rgb = Kd, a = alpha
        DirectX::SimpleMath::Vector4 Params;  // x = shininess
    };

    class DX12Renderer
    {
    public:
        static constexpr UINT FrameCount = 2;

        DX12Renderer(
            HWND hWnd,
            UINT width,
            UINT height,
            const std::wstring& shaderPath,
            const std::filesystem::path& modelPath = {}
        );
        ~DX12Renderer();

        DX12Renderer(const DX12Renderer&) = delete;
        DX12Renderer& operator=(const DX12Renderer&) = delete;

        void OnResize(UINT width, UINT height);
        void Update(const Timer& timer, const InputDevice& input);
        void Render();

        bool IsCustomModelLoaded() const { return m_customModelLoaded; }
        const std::wstring& GetLoadedModelName() const { return m_loadedModelName; }

    private:
        void InitializeDeviceAndSwapChain();
        void CreateRtvAndDsvDescriptorHeaps();
        void CreateRenderTargetViews();
        void CreateDepthStencilView();
        void CreateFence();

        void CreateRootSignature();
        void CreatePipelineState();
        static MeshData CreateCubeGeometry();
        void UploadMeshGeometry(const MeshData& mesh);
        void CreateMaterialTextures(const MeshData& mesh);
        void CreateConstantBuffers();

        void WaitForGPU();
        void MoveToNextFrame();

        static void ThrowIfFailed(HRESULT hr, const char* message);

    private:
        HWND m_hWnd = nullptr;
        UINT m_width = 1280;
        UINT m_height = 720;
        std::wstring m_shaderPath;

        D3D12_VIEWPORT m_viewport{};
        D3D12_RECT m_scissorRect{};

        // Core DX12 objects
        Microsoft::WRL::ComPtr<IDXGIFactory4> m_factory;
        Microsoft::WRL::ComPtr<ID3D12Device> m_device;
        Microsoft::WRL::ComPtr<ID3D12CommandQueue> m_commandQueue;
        std::array<Microsoft::WRL::ComPtr<ID3D12CommandAllocator>, FrameCount> m_commandAllocators;
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> m_commandList;

        Microsoft::WRL::ComPtr<IDXGISwapChain3> m_swapChain;
        std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, FrameCount> m_renderTargets;
        Microsoft::WRL::ComPtr<ID3D12Resource> m_depthStencil;

        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_rtvHeap;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_dsvHeap;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_srvHeap;
        UINT m_rtvDescriptorSize = 0;
        UINT m_srvDescriptorSize = 0;

        // Synchronization
        UINT m_frameIndex = 0;
        Microsoft::WRL::ComPtr<ID3D12Fence> m_fence;
        std::array<UINT64, FrameCount> m_fenceValues{};
        HANDLE m_fenceEvent = nullptr;

        // Pipeline & Geometry
        Microsoft::WRL::ComPtr<ID3D12RootSignature> m_rootSignature;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pipelineState;

        Microsoft::WRL::ComPtr<ID3D12Resource> m_vertexBuffer;
        Microsoft::WRL::ComPtr<ID3D12Resource> m_vertexBufferUpload;
        D3D12_VERTEX_BUFFER_VIEW m_vertexBufferView{};

        Microsoft::WRL::ComPtr<ID3D12Resource> m_indexBuffer;
        Microsoft::WRL::ComPtr<ID3D12Resource> m_indexBufferUpload;
        D3D12_INDEX_BUFFER_VIEW m_indexBufferView{};
        UINT m_indexCount = 0;

        std::vector<MaterialData> m_materials;
        std::vector<Submesh> m_submeshes;
        std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> m_materialTextures;

        std::unique_ptr<UploadBuffer<SceneConstants>> m_sceneCB;

        // Scene state
        float m_cubeYaw = 0.0f;
        float m_cubePitch = 0.0f;
        float m_cameraDistance = 4.0f;
        float m_cameraYaw = 0.6f;
        float m_cameraPitch = 0.35f;
        bool m_autoRotate = false;
        bool m_prevSpaceDown = false;
        bool m_customModelLoaded = false;
        std::wstring m_loadedModelName = L"Cube";
    };
}
