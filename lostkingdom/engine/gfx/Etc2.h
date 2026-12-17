// AGR Engine — 3.13.0 ETC2 RGB8 texture compression (mandatory in OpenGL ES 3.0): 8 times smaller on the GPU
// than RGBA8 (0.5 byte per texel). The encoder emits the ETC1-compatible modes (individual / differential),
// which ETC2 decoders read identically; every block tries both sub-block layouts, both modes, all 8 intensity
// tables and base colours around the mean, and keeps the smallest error.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace agr {
namespace etc2 {

constexpr unsigned GL_COMPRESSED_RGB8_ETC2_FMT = 0x9274;

// Encodes one RGBA8 image (alpha ignored); w and h need not be multiples of 4 (the edges are replicated).
void encodeImage(const uint8_t* rgba, int w, int h, std::vector<uint8_t>& out);
// Decodes ETC1-mode blocks back to RGBA8 (tests).
void decodeImage(const uint8_t* blocks, int w, int h, std::vector<uint8_t>& rgba);
inline size_t levelBytes(int w, int h) { return (size_t)((w + 3) / 4) * ((h + 3) / 4) * 8; }

// A full mip chain (2x2 box filter like glGenerateMipmap), each level compressed.
struct MipChain {
    int w = 0, h = 0;
    std::vector<std::vector<uint8_t>> levels;
    size_t bytes() const { size_t t = 0; for (auto& l : levels) t += l.size(); return t; }
};
void encodeMips(const uint8_t* rgba, int w, int h, MipChain& out);

// Disk cache (platform::writableDir()/texcache): the key mixes the asset path and a hash of its bytes, so a
// changed or modded image is encoded again.
std::string cacheKey(const std::string& assetPath, const std::vector<uint8_t>& encodedBytes);
bool loadCache(const std::string& key, MipChain& out);
bool saveCache(const std::string& key, const MipChain& chain);

bool cacheExists(const std::string& key);
// Encodes an asset image into the cache on one low-priority background thread (deduplicated).
void requestEncode(const std::string& key, const std::string& assetPath);
// Decodes, encodes and caches an asset image now (headless tests: deterministic screenshots).
bool encodeNow(const std::string& key, const std::string& assetPath, MipChain& out);

// Enabled unless LK_NO_ETC2 is set (desktop comparisons) or the GL refused a compressed upload once.
bool enabled();
void disable();

}  // namespace etc2
}  // namespace agr
