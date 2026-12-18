#pragma once

#include "SimpleMath/SimpleMath.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace gfw
{
    struct Vertex
    {
        DirectX::SimpleMath::Vector3 Position;
        DirectX::SimpleMath::Vector3 Normal;
        DirectX::SimpleMath::Vector4 Color;
        DirectX::SimpleMath::Vector2 TexCoord;
    };

    struct MaterialData
    {
        std::string Name = "Default";
        DirectX::SimpleMath::Vector4 DiffuseColor = { 1.0f, 1.0f, 1.0f, 1.0f };
        float Shininess = 32.0f;
        std::filesystem::path DiffuseTexturePath;
    };

    struct Submesh
    {
        uint32_t IndexStart = 0;
        uint32_t IndexCount = 0;
        int MaterialIndex = 0;
    };

    struct MeshData
    {
        std::vector<Vertex> Vertices;
        std::vector<uint32_t> Indices;
        std::vector<MaterialData> Materials;
        std::vector<Submesh> Submeshes;
    };

    class ObjLoader
    {
    public:
        static bool LoadFromFile(
            const std::filesystem::path& filePath,
            MeshData& outMesh,
            const DirectX::SimpleMath::Vector4& baseColor = { 1.0f, 1.0f, 1.0f, 1.0f }
        );
    };
}

