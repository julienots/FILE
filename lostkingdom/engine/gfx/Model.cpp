// AGR Engine — .lkm loader (see Model.h).
#include "Model.h"
#include "Etc2.h"
#include "../core/Platform.h"
#include "../third_party/stb_image.h"
#include <cstring>
#include <cstdlib>

namespace agr {

bool SkinnedModelData::loadLKM(const std::vector<uint8_t>& b) {
    verts.clear(); idx.clear(); joints.clear();
    size_t off = 0;
    auto need = [&](size_t n) { return off + n <= b.size(); };
    auto rd = [&](void* dst, size_t n) { if (!need(n)) return false; memcpy(dst, b.data() + off, n); off += n; return true; };
    char magic[4]; uint32_t nv = 0, ni = 0, nj = 0;
    if (!rd(magic, 4) || (memcmp(magic, "LKM1", 4) != 0 && memcmp(magic, "LKM2", 4) != 0)) { AGR_WARN("model: bad magic"); return false; }
    const size_t skinBytes = magic[3] == '2' ? 4 : 3;   // LKM2 adds a per-vertex flags byte (255 = cloth)
    if (!rd(&nv, 4) || !rd(&ni, 4) || !rd(&nj, 4) || !rd(&height, 4)) return false;
    if (nv == 0 || nv > 200000 || ni == 0 || ni > 1200000 || ni % 3 || nj > 64) { AGR_WARN("model: bad header"); return false; }
    size_t total = (size_t)nj * 12 + (size_t)nv * (12 + 3 + 4 + skinBytes) + (size_t)ni * 4;
    if (!need(total)) { AGR_WARN("model: truncated file"); return false; }
    joints.resize(nj);
    for (uint32_t i = 0; i < nj; i++) { float f[3]; rd(f, 12); joints[i] = {f[0], f[1], f[2]}; }
    verts.assign(nv, Vertex{});
    const uint8_t* pos = b.data() + off; off += (size_t)nv * 12;
    const int8_t* nrm = (const int8_t*)(b.data() + off); off += (size_t)nv * 3;
    const uint8_t* uv = b.data() + off; off += (size_t)nv * 4;
    const uint8_t* sk = b.data() + off; off += (size_t)nv * skinBytes;
    for (uint32_t i = 0; i < nv; i++) {
        Vertex& v = verts[i];
        float p[3]; memcpy(p, pos + i * 12, 12);
        v.px = p[0]; v.py = p[1]; v.pz = p[2];
        v.nx = nrm[i * 3]; v.ny = nrm[i * 3 + 1]; v.nz = nrm[i * 3 + 2]; v.nw = 0;
        v.r = v.g = v.b = v.a = 255;
        // 16-bit UVs packed into the material bytes (read back by the TEXTURED shader variant)
        v.rough = uv[i * 4]; v.metal = uv[i * 4 + 1]; v.emis = uv[i * 4 + 2]; v.wind = uv[i * 4 + 3];
        v.b0 = sk[i * skinBytes]; v.b1 = sk[i * skinBytes + 1]; v.w0 = sk[i * skinBytes + 2]; v.ex = skinBytes == 4 ? sk[i * skinBytes + 3] : 0;
        if (v.b0 >= nj || v.b1 >= nj) { AGR_WARN("model: bone index out of range"); return false; }
    }
    idx.resize(ni);
    memcpy(idx.data(), b.data() + off, (size_t)ni * 4);
    for (uint32_t i : idx) if (i >= nv) { AGR_WARN("model: index out of range"); verts.clear(); idx.clear(); return false; }
    triangles = ni / 3;
    return true;
}

bool SkinnedModelData::loadTexture(const std::vector<uint8_t>& enc) {
    int w, h, n;
    unsigned char* px = stbi_load_from_memory(enc.data(), (int)enc.size(), &w, &h, &n, 4);
    if (!px) { AGR_WARN("model: texture decode failed"); return false; }
    rgba.assign(px, px + (size_t)w * h * 4);
    texW = w; texH = h;
    stbi_image_free(px);
    return true;
}

bool SkinnedModelData::loadFiles(const std::string& lkm, const std::string& tex, const std::vector<uint8_t>* lkmBytes, bool decodeTexture) {
    std::vector<uint8_t> mb, tb;
    if (lkmBytes) { if (!loadLKM(*lkmBytes)) return false; }
    else if (!platform::readAsset(lkm, mb) || !loadLKM(mb)) return false;
    if (!platform::readAsset(tex, tb)) return false;
    if (decodeTexture && etc2::enabled()) {
        std::string key = etc2::cacheKey(tex, tb);
        if (etc2::cacheExists(key)) decodeTexture = false;   // uploaded from the cache
        else {
            etc2::MipChain chain;   // desktop tests encode now (same look every run); phones in the background
            if (platform::isHeadlessTest() && !getenv("LK_ETC2_ASYNC") && etc2::encodeNow(key, tex, chain)) decodeTexture = false;
            else { etc2::requestEncode(key, tex); etcKey = key; }   // the RGBA copy is dropped once cached (upgradeTexture)
        }
    }
    if (decodeTexture) { if (!loadTexture(tb)) return false; }
    else {
        int w = 0, h = 0, n = 0;
        if (!stbi_info_from_memory(tb.data(), (int)tb.size(), &w, &h, &n) || w <= 0 || h <= 0) { AGR_WARN("model: texture header invalid"); return false; }
        texW = w; texH = h;
    }
    lkmPath = lkm; texPath = tex;
    return true;
}

bool SkinnedModelData::ensureGeometry() {
    if (!verts.empty() && !idx.empty()) return true;
    if (lkmPath.empty()) return false;
    std::vector<uint8_t> mb;
    if (!platform::readAsset(lkmPath, mb)) return false;
    SkinnedModelData tmp;   // only the geometry comes back: the joints stay as they are (callers read them every frame)
    if (!tmp.loadLKM(mb)) return false;
    verts = std::move(tmp.verts); idx = std::move(tmp.idx);
    return true;
}

void SkinnedModelData::releaseGeometry() {
    if (lkmPath.empty()) return;
    std::vector<Vertex>().swap(verts);
    std::vector<uint32_t>().swap(idx);
}

bool SkinnedModelData::uploadTexture(Texture& t) {
    if (etc2::enabled() && !texPath.empty()) {
        std::vector<uint8_t> enc;
        if (platform::readAsset(texPath, enc)) {
            std::string key = etc2::cacheKey(texPath, enc);
            etc2::MipChain chain;
            bool have = etc2::loadCache(key, chain);
            // desktop tests: same look every run (LK_ETC2_ASYNC=1 tests the background path of the phones instead)
            if (!have && platform::isHeadlessTest() && !getenv("LK_ETC2_ASYNC")) have = etc2::encodeNow(key, texPath, chain);
            if (have && t.createCompressed(etc2::GL_COMPRESSED_RGB8_ETC2_FMT, chain.w, chain.h, chain.levels)) {
                texW = chain.w; texH = chain.h; etcKey.clear();
                std::vector<uint8_t>().swap(rgba);
                return true;
            }
            if (have) { AGR_WARN("ETC2 textures refused by the GL: RGBA8 from now on"); etc2::disable(); }
            else { etc2::requestEncode(key, texPath); etcKey = key; }
        }
    }
    if (rgba.empty() && !texPath.empty()) {
        std::vector<uint8_t> tb;
        if (!platform::readAsset(texPath, tb) || !loadTexture(tb)) return false;
    }
    if (rgba.empty() || texW <= 0 || texH <= 0) return false;
    t.create2D(texW, texH, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data(), true, false);
    if (!texPath.empty()) std::vector<uint8_t>().swap(rgba);   // re-read from the asset after a context loss
    return true;
}

bool SkinnedModelData::upgradeTexture(Texture& t) {
    if (etcKey.empty()) return false;
    if (!etc2::enabled()) { etcKey.clear(); return false; }
    if (!etc2::cacheExists(etcKey)) return false;
    if (!textureLive(t)) {   // not uploaded yet: the decoded copy is no longer needed (uploadTexture reads the cache)
        etcKey.clear();
        if (!texPath.empty()) std::vector<uint8_t>().swap(rgba);
        return false;
    }
    std::string key; key.swap(etcKey);
    etc2::MipChain chain;
    if (!etc2::loadCache(key, chain) || chain.w != texW || chain.h != texH) return false;
    if (!t.createCompressed(etc2::GL_COMPRESSED_RGB8_ETC2_FMT, chain.w, chain.h, chain.levels)) {
        AGR_WARN("ETC2 textures refused by the GL: RGBA8 from now on");
        etc2::disable();
        uploadTexture(t);   // the levels may have been half replaced: the RGBA8 version again
        return false;
    }
    return true;
}

}  // namespace agr
