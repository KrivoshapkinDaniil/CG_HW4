#include "ObjLoader.h"

#include <algorithm>
#include <cfloat>
#include <charconv>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>

using namespace DirectX::SimpleMath;

namespace gfw
{
    namespace
    {
        struct ObjVertexKey
        {
            int posIdx = 0;
            int texIdx = -1;
            int normIdx = -1;

            bool operator==(const ObjVertexKey& other) const
            {
                return posIdx == other.posIdx && texIdx == other.texIdx && normIdx == other.normIdx;
            }
        };

        struct ObjVertexKeyHash
        {
            size_t operator()(const ObjVertexKey& k) const noexcept
            {
                size_t h = std::hash<int>{}(k.posIdx);
                h ^= std::hash<int>{}(k.texIdx) + 0x9e3779b9u + (h << 6) + (h >> 2);
                h ^= std::hash<int>{}(k.normIdx) + 0x9e3779b9u + (h << 6) + (h >> 2);
                return h;
            }
        };

        std::string Trim(std::string_view sv)
        {
            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n'))
                sv.remove_prefix(1);
            while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
                sv.remove_suffix(1);
            return std::string(sv);
        }

        int ResolveObjIndex(int rawIndex, size_t count)
        {
            if (rawIndex > 0)
            {
                return rawIndex - 1;
            }
            if (rawIndex < 0)
            {
                return static_cast<int>(count) + rawIndex;
            }
            return -1;
        }

        bool ParseIntPart(std::string_view part, int& outVal)
        {
            if (part.empty())
            {
                return false;
            }
            auto [ptr, ec] = std::from_chars(part.data(), part.data() + part.size(), outVal);
            return ec == std::errc{} && ptr == part.data() + part.size();
        }

        bool ParseFaceToken(std::string_view token, int& outPosIdx, int& outTexIdx, int& outNormIdx)
        {
            outPosIdx = 0;
            outTexIdx = 0;
            outNormIdx = 0;

            const size_t firstSlash = token.find('/');
            std::string_view posPart = (firstSlash == std::string_view::npos) ? token : token.substr(0, firstSlash);
            if (!ParseIntPart(posPart, outPosIdx))
            {
                return false;
            }

            if (firstSlash != std::string_view::npos)
            {
                const size_t secondSlash = token.find('/', firstSlash + 1);
                if (secondSlash == std::string_view::npos)
                {
                    std::string_view texPart = token.substr(firstSlash + 1);
                    if (!ParseIntPart(texPart, outTexIdx)) outTexIdx = 0;
                }
                else
                {
                    std::string_view texPart = token.substr(firstSlash + 1, secondSlash - firstSlash - 1);
                    if (!ParseIntPart(texPart, outTexIdx)) outTexIdx = 0;

                    std::string_view normPart = token.substr(secondSlash + 1);
                    if (!ParseIntPart(normPart, outNormIdx)) outNormIdx = 0;
                }
            }

            return true;
        }

        void LoadMtlFile(
            const std::filesystem::path& mtlPath,
            std::vector<MaterialData>& materials,
            std::unordered_map<std::string, int>& materialMap)
        {
            std::ifstream file(mtlPath);
            if (!file.is_open())
            {
                return;
            }

            const std::filesystem::path mtlDir = mtlPath.parent_path();
            int activeMatIndex = -1;

            std::string line;
            while (std::getline(file, line))
            {
                std::string trimmed = Trim(line);
                if (trimmed.empty() || trimmed[0] == '#')
                {
                    continue;
                }

                std::istringstream iss(trimmed);
                std::string prefix;
                iss >> prefix;

                if (prefix == "newmtl")
                {
                    std::string rest;
                    std::getline(iss, rest);
                    std::string matName = Trim(rest);
                    if (!matName.empty())
                    {
                        auto it = materialMap.find(matName);
                        if (it == materialMap.end())
                        {
                            activeMatIndex = static_cast<int>(materials.size());
                            MaterialData mat;
                            mat.Name = matName;
                            materials.push_back(std::move(mat));
                            materialMap.emplace(matName, activeMatIndex);
                        }
                        else
                        {
                            activeMatIndex = it->second;
                        }
                    }
                }
                else if (activeMatIndex >= 0)
                {
                    MaterialData& mat = materials[static_cast<size_t>(activeMatIndex)];
                    if (prefix == "Kd")
                    {
                        float r = 1.0f, g = 1.0f, b = 1.0f;
                        if (iss >> r >> g >> b)
                        {
                            mat.DiffuseColor = Vector4(r, g, b, 1.0f);
                        }
                    }
                    else if (prefix == "Ns")
                    {
                        float ns = 32.0f;
                        if (iss >> ns)
                        {
                            mat.Shininess = std::max(ns, 1.0f);
                        }
                    }
                    else if (prefix == "map_Kd")
                    {
                        std::string rest;
                        std::getline(iss, rest);
                        std::string texStr = Trim(rest);
                        if (!texStr.empty())
                        {
                            // Skip optional flags like "-s 2 2 1" if present
                            if (texStr[0] == '-')
                            {
                                std::istringstream optStream(texStr);
                                std::string tok;
                                std::string lastTok;
                                while (optStream >> tok)
                                {
                                    lastTok = tok;
                                }
                                texStr = lastTok;
                            }

                            std::filesystem::path texPath(texStr);
                            if (texPath.is_relative())
                            {
                                texPath = mtlDir / texPath;
                            }
                            mat.DiffuseTexturePath = texPath.lexically_normal();
                        }
                    }
                }
            }
        }
    }

    bool ObjLoader::LoadFromFile(
        const std::filesystem::path& filePath,
        MeshData& outMesh,
        const Vector4& baseColor)
    {
        outMesh = {};

        std::ifstream file(filePath);
        if (!file.is_open())
        {
            return false;
        }

        const std::filesystem::path objDir = filePath.parent_path();

        // Index 0 is always the default fallback material
        outMesh.Materials.push_back(MaterialData{ "Default", baseColor, 32.0f, {} });
        std::unordered_map<std::string, int> materialMap;
        materialMap.emplace("Default", 0);

        std::vector<Vector3> positions;
        std::vector<Vector2> texCoords;
        std::vector<Vector3> normals;
        std::unordered_map<ObjVertexKey, uint32_t, ObjVertexKeyHash> uniqueVertices;
        std::vector<std::vector<uint32_t>> perMaterialIndices(1);

        int currentMaterialIndex = 0;
        bool hasAnyMissingNormal = false;

        std::string line;
        while (std::getline(file, line))
        {
            if (line.empty() || line[0] == '#')
            {
                continue;
            }

            std::istringstream iss(line);
            std::string prefix;
            iss >> prefix;

            if (prefix == "v")
            {
                float x = 0.0f, y = 0.0f, z = 0.0f;
                if (iss >> x >> y >> z)
                {
                    positions.emplace_back(x, y, z);
                }
            }
            else if (prefix == "vt")
            {
                float u = 0.0f, v = 0.0f;
                if (iss >> u >> v)
                {
                    texCoords.emplace_back(u, 1.0f - v);
                }
            }
            else if (prefix == "vn")
            {
                float nx = 0.0f, ny = 0.0f, nz = 0.0f;
                if (iss >> nx >> ny >> nz)
                {
                    Vector3 n(nx, ny, nz);
                    if (n.LengthSquared() > 1e-12f)
                    {
                        n.Normalize();
                    }
                    normals.push_back(n);
                }
            }
            else if (prefix == "mtllib")
            {
                std::string rest;
                std::getline(iss, rest);
                std::string mtlName = Trim(rest);
                if (!mtlName.empty())
                {
                    std::filesystem::path mtlPath(mtlName);
                    if (mtlPath.is_relative())
                    {
                        mtlPath = objDir / mtlPath;
                    }
                    LoadMtlFile(mtlPath, outMesh.Materials, materialMap);
                    if (perMaterialIndices.size() < outMesh.Materials.size())
                    {
                        perMaterialIndices.resize(outMesh.Materials.size());
                    }
                }
            }
            else if (prefix == "usemtl")
            {
                std::string rest;
                std::getline(iss, rest);
                std::string matName = Trim(rest);
                auto it = materialMap.find(matName);
                currentMaterialIndex = (it != materialMap.end()) ? it->second : 0;
            }
            else if (prefix == "f")
            {
                std::vector<uint32_t> faceIndices;
                std::string token;
                while (iss >> token)
                {
                    int rawPos = 0;
                    int rawTex = 0;
                    int rawNorm = 0;
                    if (!ParseFaceToken(token, rawPos, rawTex, rawNorm))
                    {
                        continue;
                    }

                    const int posIdx = ResolveObjIndex(rawPos, positions.size());
                    if (posIdx < 0 || static_cast<size_t>(posIdx) >= positions.size())
                    {
                        continue;
                    }

                    int texIdx = (rawTex != 0) ? ResolveObjIndex(rawTex, texCoords.size()) : -1;
                    if (texIdx < 0 || static_cast<size_t>(texIdx) >= texCoords.size())
                    {
                        texIdx = -1;
                    }

                    int normIdx = (rawNorm != 0) ? ResolveObjIndex(rawNorm, normals.size()) : -1;
                    if (normIdx < 0 || static_cast<size_t>(normIdx) >= normals.size())
                    {
                        normIdx = -1;
                        hasAnyMissingNormal = true;
                    }

                    const ObjVertexKey key{ posIdx, texIdx, normIdx };
                    auto [it, inserted] = uniqueVertices.emplace(key, static_cast<uint32_t>(outMesh.Vertices.size()));
                    if (inserted)
                    {
                        Vertex v{};
                        v.Position = positions[static_cast<size_t>(posIdx)];
                        v.Normal = (normIdx >= 0) ? normals[static_cast<size_t>(normIdx)] : Vector3::Zero;
                        v.Color = baseColor;
                        v.TexCoord = (texIdx >= 0) ? texCoords[static_cast<size_t>(texIdx)] : Vector2::Zero;
                        outMesh.Vertices.push_back(v);
                    }

                    faceIndices.push_back(it->second);
                }

                if (faceIndices.size() >= 3)
                {
                    auto& targetIndices = perMaterialIndices[static_cast<size_t>(currentMaterialIndex)];
                    for (size_t i = 2; i < faceIndices.size(); ++i)
                    {
                        targetIndices.push_back(faceIndices[0]);
                        targetIndices.push_back(faceIndices[i - 1]);
                        targetIndices.push_back(faceIndices[i]);
                    }
                }
            }
        }

        // Flatten per-material index lists into contiguous Indices + Submeshes
        for (size_t matIdx = 0; matIdx < perMaterialIndices.size(); ++matIdx)
        {
            const auto& matIndices = perMaterialIndices[matIdx];
            if (matIndices.empty())
            {
                continue;
            }

            Submesh sub{};
            sub.IndexStart = static_cast<uint32_t>(outMesh.Indices.size());
            sub.IndexCount = static_cast<uint32_t>(matIndices.size());
            sub.MaterialIndex = static_cast<int>(matIdx);
            outMesh.Submeshes.push_back(sub);

            outMesh.Indices.insert(outMesh.Indices.end(), matIndices.begin(), matIndices.end());
        }

        if (outMesh.Vertices.empty() || outMesh.Indices.empty())
        {
            outMesh = {};
            return false;
        }

        // Compute area-weighted smooth normals if any vertex is missing a normal
        if (hasAnyMissingNormal)
        {
            std::vector<Vector3> accumulatedNormals(outMesh.Vertices.size(), Vector3::Zero);
            for (size_t i = 0; i + 2 < outMesh.Indices.size(); i += 3)
            {
                const uint32_t i0 = outMesh.Indices[i];
                const uint32_t i1 = outMesh.Indices[i + 1];
                const uint32_t i2 = outMesh.Indices[i + 2];

                const Vector3 e1 = outMesh.Vertices[i1].Position - outMesh.Vertices[i0].Position;
                const Vector3 e2 = outMesh.Vertices[i2].Position - outMesh.Vertices[i0].Position;
                const Vector3 faceNormal = e1.Cross(e2);

                accumulatedNormals[i0] += faceNormal;
                accumulatedNormals[i1] += faceNormal;
                accumulatedNormals[i2] += faceNormal;
            }

            for (size_t i = 0; i < outMesh.Vertices.size(); ++i)
            {
                if (outMesh.Vertices[i].Normal.LengthSquared() < 1e-8f)
                {
                    Vector3 n = accumulatedNormals[i];
                    if (n.LengthSquared() > 1e-12f)
                    {
                        n.Normalize();
                    }
                    else
                    {
                        n = Vector3::Up;
                    }
                    outMesh.Vertices[i].Normal = n;
                }
            }
        }

        // Center at origin and normalize scale so max extent equals 1.8
        Vector3 minPt(FLT_MAX, FLT_MAX, FLT_MAX);
        Vector3 maxPt(-FLT_MAX, -FLT_MAX, -FLT_MAX);
        for (const Vertex& v : outMesh.Vertices)
        {
            minPt.x = std::min(minPt.x, v.Position.x);
            minPt.y = std::min(minPt.y, v.Position.y);
            minPt.z = std::min(minPt.z, v.Position.z);

            maxPt.x = std::max(maxPt.x, v.Position.x);
            maxPt.y = std::max(maxPt.y, v.Position.y);
            maxPt.z = std::max(maxPt.z, v.Position.z);
        }

        const Vector3 center = (minPt + maxPt) * 0.5f;
        const Vector3 extent = maxPt - minPt;
        const float maxDim = std::max({ extent.x, extent.y, extent.z, 1e-5f });
        const float scale = 1.8f / maxDim;

        for (Vertex& v : outMesh.Vertices)
        {
            v.Position = (v.Position - center) * scale;
        }

        return true;
    }
}
