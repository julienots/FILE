// AGR Engine — imported skinned models (.lkm) produced by tools/import_character.py.
// File layout (little endian):
//   "LKM1" or "LKM2" | u32 vertexCount | u32 indexCount | u32 jointCount | f32 height
//   jointCount x vec3 (joint rest positions, model space)
//   vertexCount x vec3 position | vertexCount x 3 x int8 normal | vertexCount x 2 x u16 uv
//   vertexCount x (u8 bone0, u8 bone1, u8 weight0 [, u8 flags in LKM2: 255 = cloth]) | indexCount x u32
// The texture is a separate PNG/JPEG. CPU data is kept so GPU objects can be rebuilt after a context loss.
#pragma once
#include "GL.h"
#include <vector>
#include <string>

namespace agr {

struct SkinnedModelData {
    std::vector<Vertex> verts;
    std::vector<uint32_t> idx;
    std::vector<vec3> joints;
    float height = 0;
    std::vector<uint8_t> rgba;
    int texW = 0, texH = 0;
    bool loadLKM(const std::vector<uint8_t>& bytes);
    bool loadTexture(const std::vector<uint8_t>& encoded);
    bool valid() const { return !verts.empty() && !idx.empty(); }
    // 3.13.0 memory: models loaded from asset files keep their paths, so the CPU copies (4 MB of RGBA per
    // 1024 texture, the vertices) are dropped once on the GPU and read again only after a context loss.
    std::string lkmPath, texPath;
    size_t triangles = 0;                 // stays known after the geometry is released
    // geometry + texture from the assets; decodeTexture = false only checks the image (decoded by uploadTexture)
    bool loadFiles(const std::string& lkm, const std::string& tex, const std::vector<uint8_t>* lkmBytes = nullptr, bool decodeTexture = true);
    bool ensureGeometry();                // re-reads verts / idx if they were released (false if impossible)
    void releaseGeometry();               // frees verts / idx (only when they can be re-read)
    // Uploads the texture: the ETC2 version from the disk cache when there is one (8x smaller on the GPU, no JPEG
    // decoding), else the RGBA8 one (decoded if needed, mips) while the cache is filled in the background.
    // The RGBA copy is freed once uploaded.
    bool uploadTexture(Texture& t);
    // Swaps an RGBA texture for its ETC2 version once the background encoder has cached it (same GL name).
    bool upgradeTexture(Texture& t);
    std::string etcKey;                   // cache key of a pending compressed version
    size_t cpuBytes() const { return verts.capacity() * sizeof(Vertex) + idx.capacity() * 4 + rgba.capacity(); }
};

// A texture created in the current GL context (false after a context loss: the name is stale).
inline bool textureLive(const Texture& t) { return t.id != 0 && t.gen == mem::glGeneration().load(std::memory_order_relaxed); }

}  // namespace agr
