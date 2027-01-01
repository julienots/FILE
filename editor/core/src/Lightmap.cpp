#include "agr/editor/Production.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include "agr/assets/Image.hpp"
#include "agr/assets/Model.hpp"

namespace agr::editor {
namespace fs = std::filesystem;
namespace {
using math::Vec2;
using math::Vec3;
struct Face {
    Vec3 a, e1, e2;
    bool blocks(Vec3 origin, Vec3 sun) const {
        const auto h = cross(sun, e2);
        const float det = dot(e1, h);
        if (std::abs(det) < 1e-10f) return false;
        const auto s = origin-a;
        const float u = dot(s,h)/det;
        if (u < 0 || u > 1) return false;
        const auto q = cross(s,e1);
        const float v = dot(sun,q)/det;
        return v >= 0 && u+v <= 1 && dot(e2,q)/det > 1e-5f;
    }
};
float area(Vec2 u, Vec2 v) { return u.x*v.y-u.y*v.x; }
} // namespace

Status bakeLightmap(const fs::path& model, const fs::path& output, u32 resolution, Vec3 sun) {
    auto invalid = [](const char* why) { return makeError(Error::Code::InvalidArgument, why); };
    if (resolution < 8 || resolution > 2048 || !std::isfinite(dot(sun,sun)) || dot(sun,sun) < 1e-8f || output.extension() != ".png")
        return invalid("Expected 8..2048 texels, a nonzero sun direction and PNG output");
    std::error_code ec;
    if (fs::exists(output,ec)) return makeError(Error::Code::AlreadyExists, "Output exists");
    const auto src = fs::absolute(model,ec);
    if (ec) return invalid("Invalid model path");
    VirtualFileSystem files;
    files.mount("assets", std::make_unique<NativeFileProvider>(src.parent_path().string(), true));
    auto result = importModel(files,"assets://" + src.filename().string());
    if (!result) return result.error();
    if (result.value().meshes.size()!=1) return invalid("Use one static mesh with a shared UV atlas");
    const auto& mesh = result.value().meshes.front();
    if (mesh.indices.empty() || mesh.indices.size()%3 || !mesh.morphTargets.empty() || !mesh.skinWeights.empty()) return invalid("Expected static triangles");
    std::vector<Face> faces;
    for (auto index : mesh.indices) if (index >= mesh.vertices.size()) return invalid("Invalid triangle");
    for (usize t = 0; t < mesh.indices.size(); t += 3) {
        const auto a = mesh.vertices[mesh.indices[t]].position;
        faces.push_back({a,mesh.vertices[mesh.indices[t+1]].position-a,mesh.vertices[mesh.indices[t+2]].position-a});
    }
    const int size = static_cast<int>(resolution);
    const float pixels = static_cast<float>(resolution);
    std::vector<u8> rgba(resolution*resolution*4,0);
    sun = normalize(sun);
    usize written = 0;
    for (usize i = 0; i < faces.size(); ++i) {
        const auto& a = mesh.vertices[mesh.indices[3*i]];
        const auto& b = mesh.vertices[mesh.indices[3*i+1]];
        const auto& c = mesh.vertices[mesh.indices[3*i+2]];
        const auto& f = faces[i];
        for (auto uv : {a.uv,b.uv,c.uv})
            if (!(uv.x >= 0 && uv.x <= 1 && uv.y >= 0 && uv.y <= 1)) return invalid("UVs must lie in the unit square");
        const auto ab = b.uv-a.uv, ac = c.uv-a.uv;
        const float det = area(ab,ac);
        if (std::abs(det)<1e-12f) return invalid("Missing or degenerate UVs");
        const int right = std::min(size, static_cast<int>(std::ceil(std::max({a.uv.x,b.uv.x,c.uv.x})*pixels)));
        const int bottom = std::min(size, static_cast<int>(std::ceil(std::max({a.uv.y,b.uv.y,c.uv.y})*pixels)));
        for (int y=static_cast<int>(std::min({a.uv.y,b.uv.y,c.uv.y})*pixels); y<bottom; ++y)
            for (int x=static_cast<int>(std::min({a.uv.x,b.uv.x,c.uv.x})*pixels); x<right; ++x) {
                const auto d = Vec2{(float(x)+0.5f)/pixels,(float(y)+0.5f)/pixels}-a.uv;
                const float u = area(d,ac)/det, v = area(ab,d)/det, w = 1-u-v;
                if (std::min({w,u,v}) < -1e-6f) continue;
                const auto offset = static_cast<usize>(y*size+x)*4;
                if (rgba[offset+3]) {
                    if (std::min({w,u,v}) > 1e-5f) return invalid("Overlapping UV islands; unwrap the static mesh first");
                    continue;
                }
                Vec3 n = normalize(a.normal*w+b.normal*u+c.normal*v);
                if (dot(n,n)<0.1f) n = normalize(cross(f.e1,f.e2));
                const Vec3 origin = f.a+f.e1*u+f.e2*v+n*0.0001f;
                float direct = std::clamp(dot(n,sun),0.0f,1.0f);
                for (usize j=0; j<faces.size() && direct>0; ++j)
                    if (i!=j && faces[j].blocks(origin,sun)) direct = 0;
                const u8 value = static_cast<u8>(255.0f*std::pow(0.08f+0.92f*direct,1.0f/2.2f)+0.5f);
                rgba[offset] = rgba[offset+1] = rgba[offset+2] = value;
                rgba[offset+3] = 255;
                ++written;
            }
    }
    if (!written) return invalid("No texel covered at this resolution");
    auto png = encodePng(resolution,resolution,rgba);
    if (!png) return png.error();
    std::ofstream out(output,std::ios::binary);
    out.write(reinterpret_cast<const char*>(png.value().data()),static_cast<std::streamsize>(png.value().size()));
    if (!out.flush()) return makeError(Error::Code::IOError,"Cannot write PNG");
    return {};
}
} // namespace agr::editor
