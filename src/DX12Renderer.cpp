#include "DX12Renderer.h"
#include "InputDevice.h"
#include "TextureLoader.h"
#include "Timer.h"

#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

using namespace DirectX::SimpleMath;
using Microsoft::WRL::ComPtr;

namespace gfw
{
    void DX12Renderer::ThrowIfFailed(HRESULT hr, const char* message)
    {
        if (FAILED(hr))
        {
            throw std::runtime_error(message);
        }
    }

    DX12Renderer::DX12Renderer(
        HWND hWnd,
        UINT width,
        UINT height,
        const std::wstring& shaderPath,
        const std::filesystem::path& modelPath)
        : m_hWnd(hWnd)
        , m_width(std::max(width, 1u))
        , m_height(std::max(height, 1u))
        , m_shaderPath(shaderPath)
    {
        InitializeDeviceAndSwapChain();
        CreateRtvAndDsvDescriptorHeaps();
        CreateRenderTargetViews();
        CreateDepthStencilView();
        CreateFence();

        CreateRootSignature();
        CreatePipelineState();

        MeshData mesh;
        if (!modelPath.empty() && ObjLoader::LoadFromFile(modelPath, mesh))
        {
            m_customModelLoaded = true;
            m_loadedModelName = modelPath.filename().wstring();
        }
        else
        {
            mesh = CreateCubeGeometry();
            m_customModelLoaded = false;
            m_loadedModelName = L"Cube";
        }
        UploadMeshGeometry(mesh);
        CreateMaterialTextures(mesh);

        CreateConstantBuffers();

        m_viewport = { 0.0f, 0.0f, static_cast<float>(m_width), static_cast<float>(m_height), 0.0f, 1.0f };
        m_scissorRect = { 0, 0, static_cast<LONG>(m_width), static_cast<LONG>(m_height) };
    }

    DX12Renderer::~DX12Renderer()
    {
        WaitForGPU();
        if (m_fenceEvent)
        {
            CloseHandle(m_fenceEvent);
            m_fenceEvent = nullptr;
        }
    }

    void DX12Renderer::InitializeDeviceAndSwapChain()
    {
        UINT dxgiFactoryFlags = 0;
#if defined(_DEBUG)
        {
            ComPtr<ID3D12Debug> debugController;
            if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController))))
            {
                debugController->EnableDebugLayer();
                dxgiFactoryFlags |= DXGI_CREATE_FACTORY_DEBUG;
            }
        }
#endif

        ThrowIfFailed(CreateDXGIFactory2(dxgiFactoryFlags, IID_PPV_ARGS(&m_factory)), "CreateDXGIFactory2 failed");

        ComPtr<IDXGIAdapter1> hardwareAdapter;
        for (UINT adapterIndex = 0;
             m_factory->EnumAdapters1(adapterIndex, &hardwareAdapter) != DXGI_ERROR_NOT_FOUND;
             ++adapterIndex)
        {
            DXGI_ADAPTER_DESC1 desc{};
            hardwareAdapter->GetDesc1(&desc);
            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
            {
                continue;
            }
            if (SUCCEEDED(D3D12CreateDevice(hardwareAdapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&m_device))))
            {
                break;
            }
        }

        if (!m_device)
        {
            ComPtr<IDXGIAdapter> warpAdapter;
            ThrowIfFailed(m_factory->EnumWarpAdapter(IID_PPV_ARGS(&warpAdapter)), "EnumWarpAdapter failed");
            ThrowIfFailed(
                D3D12CreateDevice(warpAdapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&m_device)),
                "D3D12CreateDevice (WARP) failed"
            );
        }

        D3D12_COMMAND_QUEUE_DESC queueDesc{};
        queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
        ThrowIfFailed(m_device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_commandQueue)), "CreateCommandQueue failed");

        DXGI_SWAP_CHAIN_DESC1 swapChainDesc{};
        swapChainDesc.BufferCount = FrameCount;
        swapChainDesc.Width = m_width;
        swapChainDesc.Height = m_height;
        swapChainDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        swapChainDesc.SampleDesc.Count = 1;

        ComPtr<IDXGISwapChain1> swapChain1;
        ThrowIfFailed(
            m_factory->CreateSwapChainForHwnd(
                m_commandQueue.Get(),
                m_hWnd,
                &swapChainDesc,
                nullptr,
                nullptr,
                &swapChain1
            ),
            "CreateSwapChainForHwnd failed"
        );

        ThrowIfFailed(m_factory->MakeWindowAssociation(m_hWnd, DXGI_MWA_NO_ALT_ENTER), "MakeWindowAssociation failed");
        ThrowIfFailed(swapChain1.As(&m_swapChain), "Query IDXGISwapChain3 failed");
        m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();

        for (UINT i = 0; i < FrameCount; ++i)
        {
            ThrowIfFailed(
                m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_commandAllocators[i])),
                "CreateCommandAllocator failed"
            );
        }

        ThrowIfFailed(
            m_device->CreateCommandList(
                0,
                D3D12_COMMAND_LIST_TYPE_DIRECT,
                m_commandAllocators[m_frameIndex].Get(),
                nullptr,
                IID_PPV_ARGS(&m_commandList)
            ),
            "CreateCommandList failed"
        );
        ThrowIfFailed(m_commandList->Close(), "Initial CommandList Close failed");
    }

    void DX12Renderer::CreateRtvAndDsvDescriptorHeaps()
    {
        D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
        rtvHeapDesc.NumDescriptors = FrameCount;
        rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rtvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        ThrowIfFailed(m_device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&m_rtvHeap)), "Create RTV heap failed");
        m_rtvDescriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

        D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc{};
        dsvHeapDesc.NumDescriptors = 1;
        dsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        dsvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        ThrowIfFailed(m_device->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&m_dsvHeap)), "Create DSV heap failed");
    }

    void DX12Renderer::CreateRenderTargetViews()
    {
        CD3DX12_CPU_DESCRIPTOR_HANDLE rtvHandle(m_rtvHeap->GetCPUDescriptorHandleForHeapStart());
        for (UINT i = 0; i < FrameCount; ++i)
        {
            ThrowIfFailed(m_swapChain->GetBuffer(i, IID_PPV_ARGS(&m_renderTargets[i])), "SwapChain GetBuffer failed");
            m_device->CreateRenderTargetView(m_renderTargets[i].Get(), nullptr, rtvHandle);
            rtvHandle.Offset(1, m_rtvDescriptorSize);
        }
    }

    void DX12Renderer::CreateDepthStencilView()
    {
        D3D12_RESOURCE_DESC depthDesc{};
        depthDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        depthDesc.Alignment = 0;
        depthDesc.Width = m_width;
        depthDesc.Height = m_height;
        depthDesc.DepthOrArraySize = 1;
        depthDesc.MipLevels = 1;
        depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        depthDesc.SampleDesc.Count = 1;
        depthDesc.SampleDesc.Quality = 0;
        depthDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        depthDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

        D3D12_CLEAR_VALUE optClear{};
        optClear.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        optClear.DepthStencil.Depth = 1.0f;
        optClear.DepthStencil.Stencil = 0;

        CD3DX12_HEAP_PROPERTIES heapProps(D3D12_HEAP_TYPE_DEFAULT);
        ThrowIfFailed(
            m_device->CreateCommittedResource(
                &heapProps,
                D3D12_HEAP_FLAG_NONE,
                &depthDesc,
                D3D12_RESOURCE_STATE_DEPTH_WRITE,
                &optClear,
                IID_PPV_ARGS(&m_depthStencil)
            ),
            "CreateCommittedResource (DepthStencil) failed"
        );

        D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
        dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        dsvDesc.Flags = D3D12_DSV_FLAG_NONE;

        m_device->CreateDepthStencilView(
            m_depthStencil.Get(),
            &dsvDesc,
            m_dsvHeap->GetCPUDescriptorHandleForHeapStart()
        );
    }

    void DX12Renderer::CreateFence()
    {
        ThrowIfFailed(m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence)), "CreateFence failed");
        m_fenceValues.fill(0);
        m_fenceValues[m_frameIndex] = 1;

        m_fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!m_fenceEvent)
        {
            ThrowIfFailed(HRESULT_FROM_WIN32(GetLastError()), "CreateEventW failed");
        }
    }

    void DX12Renderer::CreateRootSignature()
    {
        CD3DX12_DESCRIPTOR_RANGE srvRange{};
        srvRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0); // t0

        CD3DX12_ROOT_PARAMETER rootParams[3]{};
        rootParams[0].InitAsConstantBufferView(0); // b0: SceneConstants
        rootParams[1].InitAsConstants(8, 1, 0, D3D12_SHADER_VISIBILITY_PIXEL); // b1: MaterialConstants
        rootParams[2].InitAsDescriptorTable(1, &srvRange, D3D12_SHADER_VISIBILITY_PIXEL); // t0: DiffuseMap

        CD3DX12_STATIC_SAMPLER_DESC staticSampler(
            0, // s0
            D3D12_FILTER_ANISOTROPIC,
            D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            0.0f,
            8,
            D3D12_COMPARISON_FUNC_ALWAYS,
            D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE,
            0.0f,
            D3D12_FLOAT32_MAX,
            D3D12_SHADER_VISIBILITY_PIXEL
        );

        CD3DX12_ROOT_SIGNATURE_DESC rootSigDesc;
        rootSigDesc.Init(
            _countof(rootParams),
            rootParams,
            1,
            &staticSampler,
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT
        );

        ComPtr<ID3DBlob> signature;
        ComPtr<ID3DBlob> error;
        HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
        if (FAILED(hr))
        {
            if (error)
            {
                OutputDebugStringA(static_cast<const char*>(error->GetBufferPointer()));
            }
            ThrowIfFailed(hr, "D3D12SerializeRootSignature failed");
        }

        ThrowIfFailed(
            m_device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&m_rootSignature)),
            "CreateRootSignature failed"
        );
    }

    void DX12Renderer::CreatePipelineState()
    {
        UINT compileFlags = 0;
#if defined(_DEBUG)
        compileFlags = D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#endif

        ComPtr<ID3DBlob> vsBlob;
        ComPtr<ID3DBlob> psBlob;
        ComPtr<ID3DBlob> errorBlob;

        HRESULT hr = D3DCompileFromFile(
            m_shaderPath.c_str(),
            nullptr,
            D3D_COMPILE_STANDARD_FILE_INCLUDE,
            "VSMain",
            "vs_5_0",
            compileFlags,
            0,
            &vsBlob,
            &errorBlob
        );
        if (FAILED(hr))
        {
            if (errorBlob)
            {
                OutputDebugStringA(static_cast<const char*>(errorBlob->GetBufferPointer()));
            }
            ThrowIfFailed(hr, "Failed to compile Vertex Shader (PhongShader.hlsl)");
        }

        errorBlob.Reset();
        hr = D3DCompileFromFile(
            m_shaderPath.c_str(),
            nullptr,
            D3D_COMPILE_STANDARD_FILE_INCLUDE,
            "PSMain",
            "ps_5_0",
            compileFlags,
            0,
            &psBlob,
            &errorBlob
        );
        if (FAILED(hr))
        {
            if (errorBlob)
            {
                OutputDebugStringA(static_cast<const char*>(errorBlob->GetBufferPointer()));
            }
            ThrowIfFailed(hr, "Failed to compile Pixel Shader (PhongShader.hlsl)");
        }

        D3D12_INPUT_ELEMENT_DESC inputLayout[] =
        {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 0,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 40, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };

        D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
        psoDesc.InputLayout = { inputLayout, _countof(inputLayout) };
        psoDesc.pRootSignature = m_rootSignature.Get();
        psoDesc.VS = CD3DX12_SHADER_BYTECODE(vsBlob.Get());
        psoDesc.PS = CD3DX12_SHADER_BYTECODE(psBlob.Get());
        psoDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
        psoDesc.RasterizerState.FrontCounterClockwise = TRUE;
        psoDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
        psoDesc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
        psoDesc.SampleMask = UINT_MAX;
        psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        psoDesc.NumRenderTargets = 1;
        psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        psoDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
        psoDesc.SampleDesc.Count = 1;

        ThrowIfFailed(m_device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&m_pipelineState)), "CreateGraphicsPipelineState failed");
    }

    MeshData DX12Renderer::CreateCubeGeometry()
    {
        const Vector4 frontCol(0.85f, 0.35f, 0.30f, 1.0f);
        const Vector4 backCol(0.30f, 0.75f, 0.45f, 1.0f);
        const Vector4 topCol(0.35f, 0.55f, 0.90f, 1.0f);
        const Vector4 bottomCol(0.90f, 0.78f, 0.30f, 1.0f);
        const Vector4 rightCol(0.80f, 0.45f, 0.85f, 1.0f);
        const Vector4 leftCol(0.30f, 0.80f, 0.85f, 1.0f);

        MeshData mesh;
        mesh.Vertices =
        {
            // Front (+Z)
            { { -0.5f, -0.5f,  0.5f }, {  0.0f,  0.0f,  1.0f }, frontCol, { 0.0f, 1.0f } },
            { { -0.5f,  0.5f,  0.5f }, {  0.0f,  0.0f,  1.0f }, frontCol, { 0.0f, 0.0f } },
            { {  0.5f,  0.5f,  0.5f }, {  0.0f,  0.0f,  1.0f }, frontCol, { 1.0f, 0.0f } },
            { {  0.5f, -0.5f,  0.5f }, {  0.0f,  0.0f,  1.0f }, frontCol, { 1.0f, 1.0f } },

            // Back (-Z)
            { {  0.5f, -0.5f, -0.5f }, {  0.0f,  0.0f, -1.0f }, backCol, { 0.0f, 1.0f } },
            { {  0.5f,  0.5f, -0.5f }, {  0.0f,  0.0f, -1.0f }, backCol, { 0.0f, 0.0f } },
            { { -0.5f,  0.5f, -0.5f }, {  0.0f,  0.0f, -1.0f }, backCol, { 1.0f, 0.0f } },
            { { -0.5f, -0.5f, -0.5f }, {  0.0f,  0.0f, -1.0f }, backCol, { 1.0f, 1.0f } },

            // Top (+Y)
            { { -0.5f,  0.5f,  0.5f }, {  0.0f,  1.0f,  0.0f }, topCol, { 0.0f, 1.0f } },
            { { -0.5f,  0.5f, -0.5f }, {  0.0f,  1.0f,  0.0f }, topCol, { 0.0f, 0.0f } },
            { {  0.5f,  0.5f, -0.5f }, {  0.0f,  1.0f,  0.0f }, topCol, { 1.0f, 0.0f } },
            { {  0.5f,  0.5f,  0.5f }, {  0.0f,  1.0f,  0.0f }, topCol, { 1.0f, 1.0f } },

            // Bottom (-Y)
            { { -0.5f, -0.5f, -0.5f }, {  0.0f, -1.0f,  0.0f }, bottomCol, { 0.0f, 1.0f } },
            { { -0.5f, -0.5f,  0.5f }, {  0.0f, -1.0f,  0.0f }, bottomCol, { 0.0f, 0.0f } },
            { {  0.5f, -0.5f,  0.5f }, {  0.0f, -1.0f,  0.0f }, bottomCol, { 1.0f, 0.0f } },
            { {  0.5f, -0.5f, -0.5f }, {  0.0f, -1.0f,  0.0f }, bottomCol, { 1.0f, 1.0f } },

            // Right (+X)
            { {  0.5f, -0.5f,  0.5f }, {  1.0f,  0.0f,  0.0f }, rightCol, { 0.0f, 1.0f } },
            { {  0.5f,  0.5f,  0.5f }, {  1.0f,  0.0f,  0.0f }, rightCol, { 0.0f, 0.0f } },
            { {  0.5f,  0.5f, -0.5f }, {  1.0f,  0.0f,  0.0f }, rightCol, { 1.0f, 0.0f } },
            { {  0.5f, -0.5f, -0.5f }, {  1.0f,  0.0f,  0.0f }, rightCol, { 1.0f, 1.0f } },

            // Left (-X)
            { { -0.5f, -0.5f, -0.5f }, { -1.0f,  0.0f,  0.0f }, leftCol, { 0.0f, 1.0f } },
            { { -0.5f,  0.5f, -0.5f }, { -1.0f,  0.0f,  0.0f }, leftCol, { 0.0f, 0.0f } },
            { { -0.5f,  0.5f,  0.5f }, { -1.0f,  0.0f,  0.0f }, leftCol, { 1.0f, 0.0f } },
            { { -0.5f, -0.5f,  0.5f }, { -1.0f,  0.0f,  0.0f }, leftCol, { 1.0f, 1.0f } },
        };

        mesh.Indices =
        {
             0,  3,  2,   0,  2,  1, // Front
             4,  7,  6,   4,  6,  5, // Back
             8, 11, 10,   8, 10,  9, // Top
            12, 15, 14,  12, 14, 13, // Bottom
            16, 19, 18,  16, 18, 17, // Right
            20, 23, 22,  20, 22, 21  // Left
        };

        mesh.Materials = { MaterialData{ "CubeMat", Vector4(1.0f, 1.0f, 1.0f, 1.0f), 32.0f, {} } };
        mesh.Submeshes = { Submesh{ 0, static_cast<uint32_t>(mesh.Indices.size()), 0 } };

        return mesh;
    }

    void DX12Renderer::UploadMeshGeometry(const MeshData& mesh)
    {
        m_indexCount = static_cast<UINT>(mesh.Indices.size());
        const UINT vbSize = static_cast<UINT>(mesh.Vertices.size() * sizeof(Vertex));
        const UINT ibSize = static_cast<UINT>(mesh.Indices.size() * sizeof(uint32_t));

        ThrowIfFailed(m_commandAllocators[m_frameIndex]->Reset(), "CommandAllocator Reset failed");
        ThrowIfFailed(m_commandList->Reset(m_commandAllocators[m_frameIndex].Get(), nullptr), "CommandList Reset failed");

        CD3DX12_HEAP_PROPERTIES defaultHeap(D3D12_HEAP_TYPE_DEFAULT);
        CD3DX12_HEAP_PROPERTIES uploadHeap(D3D12_HEAP_TYPE_UPLOAD);

        CD3DX12_RESOURCE_DESC vbDesc = CD3DX12_RESOURCE_DESC::Buffer(vbSize);
        ThrowIfFailed(
            m_device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE, &vbDesc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&m_vertexBuffer)),
            "Create VertexBuffer failed"
        );
        ThrowIfFailed(
            m_device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &vbDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_vertexBufferUpload)),
            "Create VertexBufferUpload failed"
        );

        D3D12_SUBRESOURCE_DATA vertexData{};
        vertexData.pData = mesh.Vertices.data();
        vertexData.RowPitch = vbSize;
        vertexData.SlicePitch = vbSize;

        auto toCopyVB = CD3DX12_RESOURCE_BARRIER::Transition(m_vertexBuffer.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
        m_commandList->ResourceBarrier(1, &toCopyVB);
        UpdateSubresources<1>(m_commandList.Get(), m_vertexBuffer.Get(), m_vertexBufferUpload.Get(), 0, 0, 1, &vertexData);
        auto toReadVB = CD3DX12_RESOURCE_BARRIER::Transition(m_vertexBuffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
        m_commandList->ResourceBarrier(1, &toReadVB);

        CD3DX12_RESOURCE_DESC ibDesc = CD3DX12_RESOURCE_DESC::Buffer(ibSize);
        ThrowIfFailed(
            m_device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE, &ibDesc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&m_indexBuffer)),
            "Create IndexBuffer failed"
        );
        ThrowIfFailed(
            m_device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &ibDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_indexBufferUpload)),
            "Create IndexBufferUpload failed"
        );

        D3D12_SUBRESOURCE_DATA indexData{};
        indexData.pData = mesh.Indices.data();
        indexData.RowPitch = ibSize;
        indexData.SlicePitch = ibSize;

        auto toCopyIB = CD3DX12_RESOURCE_BARRIER::Transition(m_indexBuffer.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
        m_commandList->ResourceBarrier(1, &toCopyIB);
        UpdateSubresources<1>(m_commandList.Get(), m_indexBuffer.Get(), m_indexBufferUpload.Get(), 0, 0, 1, &indexData);
        auto toReadIB = CD3DX12_RESOURCE_BARRIER::Transition(m_indexBuffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_INDEX_BUFFER);
        m_commandList->ResourceBarrier(1, &toReadIB);

        ThrowIfFailed(m_commandList->Close(), "Geometry upload CommandList Close failed");
        ID3D12CommandList* cmdLists[] = { m_commandList.Get() };
        m_commandQueue->ExecuteCommandLists(1, cmdLists);
        WaitForGPU();

        m_vertexBufferUpload.Reset();
        m_indexBufferUpload.Reset();

        m_vertexBufferView.BufferLocation = m_vertexBuffer->GetGPUVirtualAddress();
        m_vertexBufferView.StrideInBytes = sizeof(Vertex);
        m_vertexBufferView.SizeInBytes = vbSize;

        m_indexBufferView.BufferLocation = m_indexBuffer->GetGPUVirtualAddress();
        m_indexBufferView.Format = DXGI_FORMAT_R32_UINT;
        m_indexBufferView.SizeInBytes = ibSize;
    }

    void DX12Renderer::CreateMaterialTextures(const MeshData& mesh)
    {
        m_materials = mesh.Materials;
        if (m_materials.empty())
        {
            m_materials.push_back(MaterialData{ "Default", Vector4(1.0f, 1.0f, 1.0f, 1.0f), 32.0f, {} });
        }

        m_submeshes = mesh.Submeshes;
        if (m_submeshes.empty())
        {
            m_submeshes.push_back(Submesh{ 0, m_indexCount, 0 });
        }

        D3D12_DESCRIPTOR_HEAP_DESC srvHeapDesc{};
        srvHeapDesc.NumDescriptors = static_cast<UINT>(m_materials.size());
        srvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        srvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        ThrowIfFailed(m_device->CreateDescriptorHeap(&srvHeapDesc, IID_PPV_ARGS(&m_srvHeap)), "Create SRV heap failed");
        m_srvDescriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

        ThrowIfFailed(m_commandAllocators[m_frameIndex]->Reset(), "Texture CommandAllocator Reset failed");
        ThrowIfFailed(m_commandList->Reset(m_commandAllocators[m_frameIndex].Get(), nullptr), "Texture CommandList Reset failed");

        m_materialTextures.resize(m_materials.size());
        std::vector<ComPtr<ID3D12Resource>> uploadBuffers;
        uploadBuffers.reserve(m_materials.size());

        CD3DX12_HEAP_PROPERTIES defaultHeap(D3D12_HEAP_TYPE_DEFAULT);
        CD3DX12_HEAP_PROPERTIES uploadHeap(D3D12_HEAP_TYPE_UPLOAD);
        CD3DX12_CPU_DESCRIPTOR_HANDLE srvCpuHandle(m_srvHeap->GetCPUDescriptorHandleForHeapStart());

        for (size_t i = 0; i < m_materials.size(); ++i)
        {
            ImageData img;
            if (m_materials[i].DiffuseTexturePath.empty() || !TextureLoader::LoadRGBA(m_materials[i].DiffuseTexturePath, img))
            {
                img = TextureLoader::CreateSolidColor(255, 255, 255, 255);
            }

            D3D12_RESOURCE_DESC texDesc = CD3DX12_RESOURCE_DESC::Tex2D(
                DXGI_FORMAT_R8G8B8A8_UNORM,
                img.Width,
                img.Height,
                1,
                1
            );

            ThrowIfFailed(
                m_device->CreateCommittedResource(
                    &defaultHeap,
                    D3D12_HEAP_FLAG_NONE,
                    &texDesc,
                    D3D12_RESOURCE_STATE_COPY_DEST,
                    nullptr,
                    IID_PPV_ARGS(&m_materialTextures[i])
                ),
                "Create Texture2D resource failed"
            );

            const UINT64 uploadBufferSize = GetRequiredIntermediateSize(m_materialTextures[i].Get(), 0, 1);
            CD3DX12_RESOURCE_DESC uploadDesc = CD3DX12_RESOURCE_DESC::Buffer(uploadBufferSize);
            ComPtr<ID3D12Resource> uploadResource;
            ThrowIfFailed(
                m_device->CreateCommittedResource(
                    &uploadHeap,
                    D3D12_HEAP_FLAG_NONE,
                    &uploadDesc,
                    D3D12_RESOURCE_STATE_GENERIC_READ,
                    nullptr,
                    IID_PPV_ARGS(&uploadResource)
                ),
                "Create Texture2D upload buffer failed"
            );

            D3D12_SUBRESOURCE_DATA subresourceData{};
            subresourceData.pData = img.Pixels.data();
            subresourceData.RowPitch = static_cast<LONG_PTR>(img.Width) * 4;
            subresourceData.SlicePitch = subresourceData.RowPitch * img.Height;

            UpdateSubresources<1>(m_commandList.Get(), m_materialTextures[i].Get(), uploadResource.Get(), 0, 0, 1, &subresourceData);

            auto toShaderResource = CD3DX12_RESOURCE_BARRIER::Transition(
                m_materialTextures[i].Get(),
                D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
            );
            m_commandList->ResourceBarrier(1, &toShaderResource);

            D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
            srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srvDesc.Texture2D.MipLevels = 1;
            m_device->CreateShaderResourceView(m_materialTextures[i].Get(), &srvDesc, srvCpuHandle);

            srvCpuHandle.Offset(1, m_srvDescriptorSize);
            uploadBuffers.push_back(std::move(uploadResource));
        }

        ThrowIfFailed(m_commandList->Close(), "Texture upload CommandList Close failed");
        ID3D12CommandList* cmdLists[] = { m_commandList.Get() };
        m_commandQueue->ExecuteCommandLists(1, cmdLists);
        WaitForGPU();
    }

    void DX12Renderer::CreateConstantBuffers()
    {
        m_sceneCB = std::make_unique<UploadBuffer<SceneConstants>>(m_device.Get(), FrameCount, true);
    }

    void DX12Renderer::OnResize(UINT width, UINT height)
    {
        if (!m_device || !m_swapChain)
        {
            return;
        }

        m_width = std::max(width, 1u);
        m_height = std::max(height, 1u);

        WaitForGPU();

        for (UINT i = 0; i < FrameCount; ++i)
        {
            m_renderTargets[i].Reset();
            m_fenceValues[i] = m_fenceValues[m_frameIndex];
        }
        m_depthStencil.Reset();

        ThrowIfFailed(
            m_swapChain->ResizeBuffers(FrameCount, m_width, m_height, DXGI_FORMAT_R8G8B8A8_UNORM, 0),
            "SwapChain ResizeBuffers failed"
        );
        m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();

        CreateRenderTargetViews();
        CreateDepthStencilView();

        m_viewport = { 0.0f, 0.0f, static_cast<float>(m_width), static_cast<float>(m_height), 0.0f, 1.0f };
        m_scissorRect = { 0, 0, static_cast<LONG>(m_width), static_cast<LONG>(m_height) };
    }

    void DX12Renderer::Update(const Timer& timer, const InputDevice& input)
    {
        const float dt = timer.DeltaTime();

        const bool spaceDown = input.IsKeyDown(Keys::Space);
        if (spaceDown && !m_prevSpaceDown)
        {
            m_autoRotate = !m_autoRotate;
        }
        m_prevSpaceDown = spaceDown;

        if (input.IsKeyDown(Keys::R))
        {
            m_autoRotate = false;
            m_cubeYaw = 0.0f;
            m_cubePitch = 0.0f;
            m_cameraDistance = 4.0f;
            m_cameraYaw = 0.6f;
            m_cameraPitch = 0.35f;
        }

        if (m_autoRotate)
        {
            m_cubeYaw += 0.8f * dt;
            m_cubePitch += 0.4f * dt;
        }

        // Keyboard cube / camera controls
        const float rotSpeed = 1.8f;
        if (input.IsKeyDown(Keys::Left) || input.IsKeyDown(Keys::A))  m_cameraYaw -= rotSpeed * dt;
        if (input.IsKeyDown(Keys::Right) || input.IsKeyDown(Keys::D)) m_cameraYaw += rotSpeed * dt;
        if (input.IsKeyDown(Keys::Up) || input.IsKeyDown(Keys::W))    m_cameraPitch += rotSpeed * dt;
        if (input.IsKeyDown(Keys::Down) || input.IsKeyDown(Keys::S))  m_cameraPitch -= rotSpeed * dt;

        // Mouse drag orbit (Left button)
        if (input.IsKeyDown(Keys::LeftButton))
        {
            m_cameraYaw -= input.MouseOffset.x * 0.005f;
            m_cameraPitch += input.MouseOffset.y * 0.005f;
        }

        if (input.MouseWheelDelta != 0)
        {
            m_cameraDistance -= static_cast<float>(input.MouseWheelDelta) * 0.002f;
        }

        m_cameraPitch = std::clamp(m_cameraPitch, -1.4f, 1.4f);
        m_cameraDistance = std::clamp(m_cameraDistance, 1.8f, 12.0f);

        const float camX = m_cameraDistance * std::cos(m_cameraPitch) * std::sin(m_cameraYaw);
        const float camY = m_cameraDistance * std::sin(m_cameraPitch);
        const float camZ = m_cameraDistance * std::cos(m_cameraPitch) * std::cos(m_cameraYaw);
        const Vector3 cameraPos(camX, camY, camZ);

        const Matrix world = Matrix::CreateFromYawPitchRoll(m_cubeYaw, m_cubePitch, 0.0f);
        const Matrix view = Matrix::CreateLookAt(cameraPos, Vector3::Zero, Vector3::Up);
        const float aspect = static_cast<float>(m_width) / static_cast<float>(m_height);
        const Matrix projection = Matrix::CreatePerspectiveFieldOfView(DirectX::XM_PIDIV4, aspect, 0.1f, 100.0f);

        SceneConstants cb{};
        cb.World = world;
        cb.View = view;
        cb.Projection = projection;
        cb.WorldInvTranspose = world.Invert().Transpose();

        Vector3 lightDir(-0.5f, -0.7f, -0.5f);
        lightDir.Normalize();
        cb.LightDirection = Vector4(lightDir.x, lightDir.y, lightDir.z, 0.0f);
        cb.LightColor = Vector4(1.0f, 0.98f, 0.92f, 1.0f);
        cb.AmbientColor = Vector4(0.18f, 0.20f, 0.24f, 1.0f);
        cb.CameraPosition = Vector4(cameraPos.x, cameraPos.y, cameraPos.z, 32.0f);

        m_sceneCB->CopyData(m_frameIndex, cb);
    }

    void DX12Renderer::Render()
    {
        ThrowIfFailed(m_commandAllocators[m_frameIndex]->Reset(), "CommandAllocator Reset failed");
        ThrowIfFailed(
            m_commandList->Reset(m_commandAllocators[m_frameIndex].Get(), m_pipelineState.Get()),
            "CommandList Reset failed"
        );

        m_commandList->SetGraphicsRootSignature(m_rootSignature.Get());
        m_commandList->RSSetViewports(1, &m_viewport);
        m_commandList->RSSetScissorRects(1, &m_scissorRect);

        auto toRenderTarget = CD3DX12_RESOURCE_BARRIER::Transition(
            m_renderTargets[m_frameIndex].Get(),
            D3D12_RESOURCE_STATE_PRESENT,
            D3D12_RESOURCE_STATE_RENDER_TARGET
        );
        m_commandList->ResourceBarrier(1, &toRenderTarget);

        CD3DX12_CPU_DESCRIPTOR_HANDLE rtvHandle(
            m_rtvHeap->GetCPUDescriptorHandleForHeapStart(),
            static_cast<INT>(m_frameIndex),
            m_rtvDescriptorSize
        );
        D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = m_dsvHeap->GetCPUDescriptorHandleForHeapStart();

        const float clearColor[4] = { 0.09f, 0.11f, 0.15f, 1.0f };
        m_commandList->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
        m_commandList->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0f, 0, 0, nullptr);

        m_commandList->OMSetRenderTargets(1, &rtvHandle, TRUE, &dsvHandle);

        ID3D12DescriptorHeap* descriptorHeaps[] = { m_srvHeap.Get() };
        m_commandList->SetDescriptorHeaps(_countof(descriptorHeaps), descriptorHeaps);

        m_commandList->SetGraphicsRootConstantBufferView(0, m_sceneCB->GetElementGPUAddress(m_frameIndex));
        m_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_commandList->IASetVertexBuffers(0, 1, &m_vertexBufferView);
        m_commandList->IASetIndexBuffer(&m_indexBufferView);

        for (const Submesh& submesh : m_submeshes)
        {
            const int matIdx = (submesh.MaterialIndex >= 0 && static_cast<size_t>(submesh.MaterialIndex) < m_materials.size())
                ? submesh.MaterialIndex
                : 0;
            const MaterialData& mat = m_materials[static_cast<size_t>(matIdx)];

            MaterialConstants matConstants{};
            matConstants.Diffuse = mat.DiffuseColor;
            matConstants.Params = Vector4(mat.Shininess, 0.0f, 0.0f, 0.0f);
            m_commandList->SetGraphicsRoot32BitConstants(1, 8, &matConstants, 0);

            CD3DX12_GPU_DESCRIPTOR_HANDLE srvHandle(
                m_srvHeap->GetGPUDescriptorHandleForHeapStart(),
                matIdx,
                m_srvDescriptorSize
            );
            m_commandList->SetGraphicsRootDescriptorTable(2, srvHandle);

            m_commandList->DrawIndexedInstanced(submesh.IndexCount, 1, submesh.IndexStart, 0, 0);
        }

        auto toPresent = CD3DX12_RESOURCE_BARRIER::Transition(
            m_renderTargets[m_frameIndex].Get(),
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PRESENT
        );
        m_commandList->ResourceBarrier(1, &toPresent);

        ThrowIfFailed(m_commandList->Close(), "CommandList Close failed");

        ID3D12CommandList* cmdLists[] = { m_commandList.Get() };
        m_commandQueue->ExecuteCommandLists(1, cmdLists);

        ThrowIfFailed(m_swapChain->Present(1, 0), "SwapChain Present failed");

        MoveToNextFrame();
    }

    void DX12Renderer::WaitForGPU()
    {
        if (!m_commandQueue || !m_fence || !m_fenceEvent)
        {
            return;
        }

        const UINT64 fenceValue = m_fenceValues[m_frameIndex];
        ThrowIfFailed(m_commandQueue->Signal(m_fence.Get(), fenceValue), "CommandQueue Signal failed");

        ThrowIfFailed(m_fence->SetEventOnCompletion(fenceValue, m_fenceEvent), "Fence SetEventOnCompletion failed");
        WaitForSingleObjectEx(m_fenceEvent, INFINITE, FALSE);

        m_fenceValues[m_frameIndex]++;
    }

    void DX12Renderer::MoveToNextFrame()
    {
        const UINT64 currentFenceValue = m_fenceValues[m_frameIndex];
        ThrowIfFailed(m_commandQueue->Signal(m_fence.Get(), currentFenceValue), "CommandQueue Signal failed");

        m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();

        if (m_fence->GetCompletedValue() < m_fenceValues[m_frameIndex])
        {
            ThrowIfFailed(m_fence->SetEventOnCompletion(m_fenceValues[m_frameIndex], m_fenceEvent), "Fence SetEventOnCompletion failed");
            WaitForSingleObjectEx(m_fenceEvent, INFINITE, FALSE);
        }

        m_fenceValues[m_frameIndex] = currentFenceValue + 1;
    }
}
