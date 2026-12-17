// AGR Engine — OpenGL ES 3.0 resource wrappers.
#pragma once
#include <GLES3/gl3.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <cstdint>
#include "../core/Math.h"
#include "../core/MemStats.h"

namespace agr {

// ---------------------------------------------------------------------------
// Vertex layout shared by every lit mesh (28 bytes):
//   position (3f) | normal (4 x snorm8) | albedo rgba8 | material rgba8 | skin (bone0, bone1, weight0, extra)
// material: r = roughness, g = metallic, b = emissive, a = wind weight (or terrain splat)
// For terrain the material/skin bytes carry splat weights (see TerrainShader).
// ---------------------------------------------------------------------------
struct Vertex {
    float px, py, pz;
    int8_t nx, ny, nz, nw;
    uint8_t r, g, b, a;
    uint8_t rough, metal, emis, wind;
    uint8_t b0, b1, w0, ex;
};
static_assert(sizeof(Vertex) == 28, "Vertex must be 28 bytes");

// Per-instance data for instanced foliage / props (24 bytes).
struct InstanceData {
    float x, y, z, rotY;
    float scale;
    uint8_t r, g, b, a;  // tint
};

class Shader {
public:
    GLuint prog = 0;
    std::string name;
    bool build(const std::string& name, const std::string& vs, const std::string& fs, const std::string& defines);
    void destroy();
    GLint loc(const char* uniform);
    void use() const { glUseProgram(prog); }
    void set(const char* u, float v) { GLint l = loc(u); if (l >= 0) glUniform1f(l, v); }
    void set(const char* u, int v) { GLint l = loc(u); if (l >= 0) glUniform1i(l, v); }
    void set(const char* u, vec2 v) { GLint l = loc(u); if (l >= 0) glUniform2f(l, v.x, v.y); }
    void set(const char* u, vec3 v) { GLint l = loc(u); if (l >= 0) glUniform3f(l, v.x, v.y, v.z); }
    void set(const char* u, vec4 v) { GLint l = loc(u); if (l >= 0) glUniform4f(l, v.x, v.y, v.z, v.w); }
    void set(const char* u, const mat4& m) { GLint l = loc(u); if (l >= 0) glUniformMatrix4fv(l, 1, GL_FALSE, m.m); }
    void setMat4Array(const char* u, const float* data, int count) { GLint l = loc(u); if (l >= 0) glUniformMatrix4fv(l, count, GL_FALSE, data); }
    void setVec4Array(const char* u, const float* data, int count) { GLint l = loc(u); if (l >= 0) glUniform4fv(l, count, data); }
private:
    std::unordered_map<std::string, GLint> cache;
};

// 3.13.0 a Mesh owns its GL buffers: it deletes them when destroyed (move-only). The old code dropped
// shared_ptr<Mesh> (capes, trails, hair, felled trees, the mesh cache on low memory) without glDelete, so
// every despawned character leaked its buffers. Names from an older GL context are never deleted.
class Mesh {
public:
    Mesh() = default;
    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;
    Mesh(Mesh&& o) noexcept { steal(o); }
    Mesh& operator=(Mesh&& o) noexcept { if (this != &o) { destroy(); steal(o); } return *this; }
    ~Mesh() { destroy(); }
    GLuint vao = 0, vbo = 0, ibo = 0, instVbo = 0;
    int indexCount = 0, vertexCount = 0, instanceCount = 0, instanceCapacity = 0;
    bool index32 = false;
    AABB bounds;
    void upload(const std::vector<Vertex>& v, const std::vector<uint32_t>& idx, bool dynamic = false);
    void updateVertices(const std::vector<Vertex>& v);  // for dynamic meshes (cape, trails)
    void setInstances(const std::vector<InstanceData>& inst);
    void draw() const;
    void draw(int instances) const;   // 2.3.6 instanced meshes: draw only the first N instances (distance thinning)
    void destroy();
    bool valid() const { return vao != 0 && indexCount > 0 && gen_ == mem::glGeneration().load(std::memory_order_relaxed); }   // 3.13.0 not after a context loss
    size_t gpuBytes() const { return (size_t)vertexCount * sizeof(Vertex) + (size_t)indexCount * (index32 ? 4 : 2) + (size_t)instanceCapacity * sizeof(InstanceData); }
private:
    bool dynamic_ = false;
    uint32_t gen_ = 0;          // GL generation of the names
    long long counted_ = 0;     // bytes added to the GPU estimate
    void recount();
    void steal(Mesh& o);
};

struct Texture {
    GLuint id = 0;
    int w = 0, h = 0, layers = 1;
    GLenum target = GL_TEXTURE_2D;
    void create2D(int w, int h, GLenum internalFmt, GLenum fmt, GLenum type, const void* data, bool mips, bool repeat, bool linear = true);
    void createArray(int w, int h, int layers, const std::vector<std::vector<uint8_t>>& rgbaLayers, bool repeat);
    void bind(int unit) const { glActiveTexture(GL_TEXTURE0 + unit); glBindTexture(target, id); }
    // 3.13.0 compressed mip chain (ETC2 RGB8, levels from the largest); replaces the storage of a live texture
    // in place (same name: materials holding the id see the new data). False if the GL refused it.
    bool createCompressed(GLenum format, int w, int h, const std::vector<std::vector<uint8_t>>& levels);
    void destroy();
    long long bytes = 0;     // 3.13.0 GPU estimate of this texture (counted in mem::gpuBytes)
    uint8_t kind = mem::GPU_TEXTURE;
    uint32_t gen = 0;        // GL generation of `id`
    void retag(int newKind);   // move the counted bytes to another category (render targets)
};

struct RenderTarget {
    GLuint fbo = 0;
    Texture color, depth;
    int w = 0, h = 0;
    uint32_t fboGen = 0;
    bool live() const { return fbo != 0 && fboGen == mem::glGeneration().load(std::memory_order_relaxed); }   // 3.13.0 false after a context loss
    bool create(int w, int h, GLenum colorFmt, bool withDepth, bool depthCompare = false, bool colorOnly = true);
    void destroy();
    void bind() const;
};

// Run-time capability detection.
struct GpuCaps {
    bool floatColorBuffer = false;
    bool halfFloatColorBuffer = false;
    int maxTextureSize = 2048;
    std::string renderer, version;
    void detect();
};
extern GpuCaps gGpu;

void glCheck(const char* where);

}  // namespace agr
