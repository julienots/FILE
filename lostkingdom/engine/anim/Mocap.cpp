#include "Mocap.h"
#include <cstring>
#include <cmath>
#include <algorithm>

namespace agr {

namespace {
struct Reader {
    const std::vector<uint8_t>& b;
    size_t o = 0;
    bool ok = true;
    template <class T> T get() {
        T v{};
        if (o + sizeof(T) > b.size()) { ok = false; return v; }
        std::memcpy(&v, b.data() + o, sizeof(T)); o += sizeof(T);
        return v;
    }
};
}  // namespace

bool MocapLibrary::load(const std::vector<uint8_t>& bytes) {
    list.clear();
    if (bytes.size() < 8 || std::memcmp(bytes.data(), "LKA1", 4) != 0) return false;
    Reader r{bytes, 4};
    uint32_t n = r.get<uint32_t>();
    if (n > 1024) return false;
    const int NB = 21;   // the humanoid skeleton (tools/mocap_lib.py)
    for (uint32_t i = 0; i < n && r.ok; i++) {
        MocapClip c;
        uint8_t len = r.get<uint8_t>();
        if (r.o + len > bytes.size()) return false;
        c.name.assign((const char*)bytes.data() + r.o, len); r.o += len;
        c.flags = r.get<uint8_t>();
        c.fps = r.get<float>();
        c.frames = r.get<uint16_t>();
        c.anchor = r.get<float>();
        c.stride = r.get<float>();
        c.swing = r.get<float>();
        c.bones = NB;
        if (!r.ok || c.frames < 2 || !(c.fps > 1.f && c.fps < 1000.f)) return false;
        c.root.resize(c.frames); c.rot.resize((size_t)c.frames * NB);
        for (int f = 0; f < c.frames && r.ok; f++) {
            int16_t p[3];
            for (int k = 0; k < 3; k++) p[k] = r.get<int16_t>();
            c.root[f] = vec3(p[0], p[1], p[2]) * 0.001f;
            for (int b = 0; b < NB; b++) {
                int16_t q[4];
                for (int k = 0; k < 4; k++) q[k] = r.get<int16_t>();
                c.rot[(size_t)f * NB + b] = normalize(quat(q[0] / 32767.f, q[1] / 32767.f, q[2] / 32767.f, q[3] / 32767.f));
            }
        }
        if (!r.ok) return false;
        list.push_back(std::move(c));
    }
    return r.ok;
}

const MocapClip* MocapLibrary::find(const std::string& name) const {
    for (const MocapClip& c : list)
        if (c.name == name) return &c;
    return nullptr;
}

void MocapClip::sample(float u, Pose& out, int nBones, const float* mask, bool withRoot) const {
    if (frames < 2) return;
    // a loop has `frames` distinct poses over [0,1) and wraps to frame 0; a one-shot spans frame 0..frames-1
    float x;
    int f0, f1;
    if (flags & LOOP) {
        u -= std::floor(u);
        x = u * frames;
        f0 = std::min((int)x, frames - 1); f1 = (f0 + 1) % frames;
    } else {
        u = std::min(1.f, std::max(0.f, u));
        x = u * (frames - 1);
        f0 = std::min((int)x, frames - 2); f1 = f0 + 1;
    }
    float t = x - f0;
    int n = std::min(nBones, bones);
    for (int b = 0; b < n; b++) {
        float w = mask ? mask[b] : 1.f;
        if (w <= 0.f) continue;
        quat q = nlerp(rot[(size_t)f0 * bones + b], rot[(size_t)f1 * bones + b], t);
        out.rot[b] = w >= 1.f ? q : nlerp(out.rot[b], q, w);
    }
    if (withRoot) {
        vec3 r = lerp(root[f0], root[f1], t);
        float w = mask ? mask[0] : 1.f;
        out.rootOffset = lerp(out.rootOffset, r, w);
    }
}

bool bakeIntoClip(const MocapClip& m, Clip& c, int nBones, const float* boneMask, float anchorTo, bool keepRoot) {
    if (m.frames < 2 || m.bones < nBones) return false;
    // piecewise-linear time warp: capture time s (0..1) -> clip time t, sending m.anchor to anchorTo
    float a = m.anchor, b = anchorTo;
    bool warp = a > 0.02f && a < 0.98f && b > 0.02f && b < 0.98f;
    auto toClip = [&](float s) { return !warp ? s : (s <= a ? s / a * b : b + (s - a) / (1.f - a) * (1.f - b)); };
    int nb = std::min(nBones, m.bones);
    for (int bone = 0; bone < nb; bone++) {
        if (boneMask && boneMask[bone] <= 0.f) continue;
        auto& ch = c.channels[bone];
        ch.clear();
        for (int f = 0; f < m.frames; f++) {
            float s = (float)f / (m.frames - 1);
            ch.push_back({toClip(s), m.rot[(size_t)f * m.bones + bone], Ease::Linear});
        }
    }
    if (keepRoot) {
        c.rootKeys.clear();
        for (int f = 0; f < m.frames; f++) c.rootKeys.push_back({toClip((float)f / (m.frames - 1)), m.root[f]});
    }
    return true;
}

}  // namespace agr
