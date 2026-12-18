#pragma once

#include "directx/d3d12.h"
#include "directx/d3dx12.h"
#include <wrl/client.h>
#include <cassert>
#include <cstring>
#include <stdexcept>

namespace gfw
{
    inline UINT CalcConstantBufferByteSize(UINT byteSize)
    {
        return (byteSize + 255u) & ~255u;
    }

    template <typename T>
    class UploadBuffer
    {
    public:
        UploadBuffer(ID3D12Device* device, UINT elementCount, bool isConstantBuffer)
            : m_elementCount(elementCount)
            , m_isConstantBuffer(isConstantBuffer)
        {
            m_elementByteSize = isConstantBuffer
                ? CalcConstantBufferByteSize(sizeof(T))
                : static_cast<UINT>(sizeof(T));

            CD3DX12_HEAP_PROPERTIES heapProps(D3D12_HEAP_TYPE_UPLOAD);
            CD3DX12_RESOURCE_DESC bufferDesc = CD3DX12_RESOURCE_DESC::Buffer(
                static_cast<UINT64>(m_elementByteSize) * m_elementCount
            );

            HRESULT hr = device->CreateCommittedResource(
                &heapProps,
                D3D12_HEAP_FLAG_NONE,
                &bufferDesc,
                D3D12_RESOURCE_STATE_GENERIC_READ,
                nullptr,
                IID_PPV_ARGS(&m_uploadBuffer)
            );
            if (FAILED(hr))
            {
                throw std::runtime_error("Failed to create UploadBuffer resource.");
            }

            hr = m_uploadBuffer->Map(0, nullptr, reinterpret_cast<void**>(&m_mappedData));
            if (FAILED(hr))
            {
                throw std::runtime_error("Failed to map UploadBuffer.");
            }
        }

        ~UploadBuffer()
        {
            if (m_uploadBuffer)
            {
                m_uploadBuffer->Unmap(0, nullptr);
            }
            m_mappedData = nullptr;
        }

        UploadBuffer(const UploadBuffer&) = delete;
        UploadBuffer& operator=(const UploadBuffer&) = delete;

        void CopyData(UINT elementIndex, const T& data)
        {
            assert(elementIndex < m_elementCount);
            std::memcpy(&m_mappedData[static_cast<size_t>(elementIndex) * m_elementByteSize], &data, sizeof(T));
        }

        D3D12_GPU_VIRTUAL_ADDRESS GetElementGPUAddress(UINT elementIndex) const
        {
            assert(elementIndex < m_elementCount);
            return m_uploadBuffer->GetGPUVirtualAddress() + static_cast<UINT64>(elementIndex) * m_elementByteSize;
        }

        ID3D12Resource* Resource() const { return m_uploadBuffer.Get(); }

    private:
        Microsoft::WRL::ComPtr<ID3D12Resource> m_uploadBuffer;
        BYTE* m_mappedData = nullptr;
        UINT m_elementByteSize = 0;
        UINT m_elementCount = 0;
        bool m_isConstantBuffer = false;
    };
}

