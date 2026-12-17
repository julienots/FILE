#include "GL.h"
#include "../core/Platform.h"
#include <cstring>

namespace agr {

GpuCaps gGpu;

void glCheck(const char* where) {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) AGR_WARN("GL error 0x%x at %s", e, where);
}

void GpuCaps::detect() {
    renderer = (const char*)glGetString(GL_RENDERER);
    version = (const char*)glGetString(GL_VERSION);
    GLint n = 0; glGetIntegerv(GL_NUM_EXTENSIONS, &n);
    for (GLint i = 0; i < n; i++) {
        const char* e = (const char*)glGetStringi(GL_EXTENSIONS, i);
        if (!e) continue;
        if (!strcmp(e, "GL_EXT_color_buffer_float")) floatColorBuffer = true;
        if (!strcmp(e, "GL_EXT_color_buffer_half_float")) halfFloatColorBuffer = true;
    }
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
    AGR_LOG("GPU: %s | %s | float RT=%d half RT=%d", renderer.c_str(), version.c_str(), floatColorBuffer, halfFloatColorBuffer);
}

static GLuint compileStage(GLenum type, const std::string& src, const std::string& name) {
    GLuint s = glCreateShader(type);
    const char* c = src.c_str();
    glShaderSource(s, 1, &c, nullptr);
    glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[4096]; glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        AGR_ERR("Shader '%s' (%s) compile error:\n%s", name.c_str(), type == GL_VERTEX_SHADER ? "vs" : "fs", log);
        // print numbered source for debugging
        int line = 1; std::string cur;
        for (char ch : src) { if (ch == '\n') { AGR_ERR("%4d: %s", line++, cur.c_str()); cur.clear(); } else cur += ch; }
        glDeleteShader(s);
        return 0;
    }
    return s;
}

bool Shader::build(const std::string& n, const std::string& vs, const std::string& fs, const std::string& defines) {
    name = n;
    std::string head = "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\nprecision mediump sampler2DArray;\nprecision mediump sampler2DShadow;\n" + defines + "\n";
    GLuint v = compileStage(GL_VERTEX_SHADER, head + vs, n);
    GLuint f = compileStage(GL_FRAGMENT_SHADER, head + fs, n);
    if (!v || !f) return false;
    prog = glCreateProgram();
    glAttachShader(prog, v); glAttachShader(prog, f);
    glBindAttribLocation(prog, 0, "aPos");
    glBindAttribLocation(prog, 1, "aNormal");
    glBindAttribLocation(prog, 2, "aColor");
    glBindAttribLocation(prog, 3, "aMat");
    glBindAttribLocation(prog, 4, "aSkin");
    glBindAttribLocation(prog, 5, "iPosRot");
    glBindAttribLocation(prog, 6, "iScale");
    glBindAttribLocation(prog, 7, "iTint");
    glBindAttribLocation(prog, 8, "iP0");
    glBindAttribLocation(prog, 9, "iP1");
    glBindAttribLocation(prog, 10, "iP2");
    glBindAttribLocation(prog, 11, "iP3");
    glLinkProgram(prog);
    glDeleteShader(v); glDeleteShader(f);
    GLint ok = 0; glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[4096]; glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        AGR_ERR("Shader '%s' link error: %s", n.c_str(), log);
        glDeleteProgram(prog); prog = 0;
        return false;
    }
    GLuint blk = glGetUniformBlockIndex(prog, "Frame");
    if (blk != GL_INVALID_INDEX) glUniformBlockBinding(prog, blk, 0);
    return true;
}

void Shader::destroy() { if (prog) glDeleteProgram(prog); prog = 0; cache.clear(); }

GLint Shader::loc(const char* u) {
    auto it = cache.find(u);
    if (it != cache.end()) return it->second;
    GLint l = glGetUniformLocation(prog, u);
    cache[u] = l;
    return l;
}

size_t mem::bytesPerPixel(unsigned f) {
    switch (f) {
        case GL_R8: case GL_ALPHA: case GL_LUMINANCE: return 1;
        case GL_RG8: case GL_R16F: case GL_RGB565: case GL_RGBA4: case GL_RGB5_A1: case GL_DEPTH_COMPONENT16: return 2;
        case GL_RGB8: return 4;   // drivers pad RGB8 to 32 bits
        case GL_RGBA16F: case GL_RG32F: return 8;
        case GL_RGBA32F: return 16;
        case GL_DEPTH32F_STENCIL8: return 8;
        default: return 4;        // RGBA8, RGB10_A2, R11G11B10F, DEPTH24, DEPTH24_STENCIL8, R32F...
    }
}

void Mesh::recount() {
    long long b = (long long)gpuBytes();
    if (gen_ == mem::glGeneration().load()) mem::gpuAdd(mem::GPU_BUFFER, b - counted_);
    else mem::gpuAdd(mem::GPU_BUFFER, b);
    counted_ = b;
    gen_ = mem::glGeneration().load();
}

void Mesh::steal(Mesh& o) {
    vao = o.vao; vbo = o.vbo; ibo = o.ibo; instVbo = o.instVbo;
    indexCount = o.indexCount; vertexCount = o.vertexCount; instanceCount = o.instanceCount; instanceCapacity = o.instanceCapacity;
    index32 = o.index32; bounds = o.bounds; dynamic_ = o.dynamic_; gen_ = o.gen_; counted_ = o.counted_;
    o.vao = o.vbo = o.ibo = o.instVbo = 0;
    o.indexCount = o.vertexCount = o.instanceCount = o.instanceCapacity = 0; o.counted_ = 0;
}

void Mesh::upload(const std::vector<Vertex>& v, const std::vector<uint32_t>& idx, bool dynamic) {
    dynamic_ = dynamic;
    if (vao && gen_ != mem::glGeneration().load()) { vao = vbo = ibo = instVbo = 0; instanceCount = instanceCapacity = 0; counted_ = 0; }   // names of a lost context
    if (!vao) { glGenVertexArrays(1, &vao); glGenBuffers(1, &vbo); glGenBuffers(1, &ibo); }
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(Vertex), v.data(), dynamic ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
    const GLsizei st = sizeof(Vertex);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, GL_BYTE, GL_TRUE, st, (void*)12);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, st, (void*)16);
    glEnableVertexAttribArray(3); glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, st, (void*)20);
    glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_FALSE, st, (void*)24);
    index32 = v.size() > 65535;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    if (index32) {
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * 4, idx.data(), GL_STATIC_DRAW);
    } else {
        std::vector<uint16_t> s(idx.begin(), idx.end());
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, s.size() * 2, s.data(), dynamic ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
    }
    glBindVertexArray(0);
    indexCount = (int)idx.size();
    vertexCount = (int)v.size();
    bounds = AABB();
    for (auto& p : v) bounds.add({p.px, p.py, p.pz});
    recount();
}

void Mesh::updateVertices(const std::vector<Vertex>& v) {
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    if ((int)v.size() != vertexCount) glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(Vertex), v.data(), GL_DYNAMIC_DRAW);
    else glBufferSubData(GL_ARRAY_BUFFER, 0, v.size() * sizeof(Vertex), v.data());
    vertexCount = (int)v.size();
    recount();
}

void Mesh::setInstances(const std::vector<InstanceData>& inst) {
    glBindVertexArray(vao);
    if (!instVbo) glGenBuffers(1, &instVbo);
    glBindBuffer(GL_ARRAY_BUFFER, instVbo);
    if ((int)inst.size() > instanceCapacity) {
        glBufferData(GL_ARRAY_BUFFER, inst.size() * sizeof(InstanceData), inst.data(), GL_DYNAMIC_DRAW);
        instanceCapacity = (int)inst.size();
    } else if (!inst.empty()) {
        glBufferSubData(GL_ARRAY_BUFFER, 0, inst.size() * sizeof(InstanceData), inst.data());
    }
    const GLsizei st = sizeof(InstanceData);
    glEnableVertexAttribArray(5); glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, st, (void*)0); glVertexAttribDivisor(5, 1);
    glEnableVertexAttribArray(6); glVertexAttribPointer(6, 1, GL_FLOAT, GL_FALSE, st, (void*)16); glVertexAttribDivisor(6, 1);
    // tint packed in the same attribute location range: use location 6 as vec4 (scale, r, g, b) is not possible with mixed types,
    // so tint is read through a second pointer on location 7.
    glEnableVertexAttribArray(7); glVertexAttribPointer(7, 4, GL_UNSIGNED_BYTE, GL_TRUE, st, (void*)20); glVertexAttribDivisor(7, 1);
    glBindVertexArray(0);
    instanceCount = (int)inst.size();
    recount();
}

void Mesh::draw() const {
    if (!valid()) return;
    glBindVertexArray(vao);
    GLenum it = index32 ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT;
    if (instVbo) { if (instanceCount > 0) glDrawElementsInstanced(GL_TRIANGLES, indexCount, it, nullptr, instanceCount); }
    else glDrawElements(GL_TRIANGLES, indexCount, it, nullptr);
}

void Mesh::draw(int instances) const {
    if (!instVbo || instances < 0) { draw(); return; }
    if (!valid() || instances <= 0) return;
    glBindVertexArray(vao);
    glDrawElementsInstanced(GL_TRIANGLES, indexCount, index32 ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT, nullptr, std::min(instances, instanceCount));
}

void Mesh::destroy() {
    if (gen_ == mem::glGeneration().load()) {
        if (vao) glDeleteVertexArrays(1, &vao);
        if (vbo) glDeleteBuffers(1, &vbo);
        if (ibo) glDeleteBuffers(1, &ibo);
        if (instVbo) glDeleteBuffers(1, &instVbo);
        if (counted_) mem::gpuAdd(mem::GPU_BUFFER, -counted_);
    }
    vao = vbo = ibo = instVbo = 0; indexCount = vertexCount = instanceCount = instanceCapacity = 0; counted_ = 0;
}

void Texture::destroy() {
    if (id && gen == mem::glGeneration().load()) { glDeleteTextures(1, &id); mem::gpuAdd(kind, -bytes); }
    id = 0; bytes = 0;
}

void Texture::retag(int k) {
    if (id && gen == mem::glGeneration().load()) { mem::gpuAdd(kind, -bytes); mem::gpuAdd(k, bytes); }
    kind = (uint8_t)k;
}

void Texture::create2D(int w_, int h_, GLenum internalFmt, GLenum fmt, GLenum type, const void* data, bool mips, bool repeat, bool linear) {
    w = w_; h = h_; target = GL_TEXTURE_2D;
    if (id && gen != mem::glGeneration().load()) { id = 0; bytes = 0; }   // name of a lost context
    if (!id) { glGenTextures(1, &id); gen = mem::glGeneration().load(); }
    {
        long long b = (long long)w * h * (long long)mem::bytesPerPixel(internalFmt);
        if (mips) b = b * 4 / 3;
        mem::gpuAdd(kind, b - bytes); bytes = b;
    }
    glBindTexture(GL_TEXTURE_2D, id);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFmt, w, h, 0, fmt, type, data);
    GLenum wrap = repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    if (mips) { glGenerateMipmap(GL_TEXTURE_2D); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); }
    else glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
}

bool Texture::createCompressed(GLenum format, int w_, int h_, const std::vector<std::vector<uint8_t>>& levels) {
    if (levels.empty()) return false;
    if (id && gen != mem::glGeneration().load()) { id = 0; bytes = 0; }
    bool fresh = !id;
    if (!id) { glGenTextures(1, &id); gen = mem::glGeneration().load(); }
    glBindTexture(GL_TEXTURE_2D, id);
    while (glGetError() != GL_NO_ERROR) {}
    int lw = w_, lh = h_;
    for (size_t i = 0; i < levels.size(); i++) {
        glCompressedTexImage2D(GL_TEXTURE_2D, (GLint)i, format, lw, lh, 0, (GLsizei)levels[i].size(), levels[i].data());
        lw = std::max(1, lw / 2); lh = std::max(1, lh / 2);
    }
    if (glGetError() != GL_NO_ERROR) {
        if (fresh) { glDeleteTextures(1, &id); id = 0; }
        return false;
    }
    w = w_; h = h_; target = GL_TEXTURE_2D;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (GLint)levels.size() - 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    long long b = 0;
    for (auto& l : levels) b += (long long)l.size();
    mem::gpuAdd(kind, b - bytes); bytes = b;
    return true;
}

void Texture::createArray(int w_, int h_, int n, const std::vector<std::vector<uint8_t>>& L, bool repeat) {
    w = w_; h = h_; layers = n; target = GL_TEXTURE_2D_ARRAY;
    if (id && gen != mem::glGeneration().load()) { id = 0; bytes = 0; }
    if (!id) { glGenTextures(1, &id); gen = mem::glGeneration().load(); }
    { long long b = (long long)w * h * n * 4 * 4 / 3; mem::gpuAdd(kind, b - bytes); bytes = b; }
    glBindTexture(GL_TEXTURE_2D_ARRAY, id);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, w, h, n, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    for (int i = 0; i < n; i++) glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, i, w, h, 1, GL_RGBA, GL_UNSIGNED_BYTE, L[i].data());
    GLenum wrap = repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, wrap);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
}

bool RenderTarget::create(int w_, int h_, GLenum colorFmt, bool withDepth, bool depthCompare, bool) {
    destroy();
    w = w_; h = h_;
    glGenFramebuffers(1, &fbo); fboGen = mem::glGeneration().load();
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    if (colorFmt) {
        GLenum fmt = GL_RGBA, type = GL_UNSIGNED_BYTE;
        if (colorFmt == GL_RGBA16F) type = GL_HALF_FLOAT;
        else if (colorFmt == GL_R11F_G11F_B10F) { fmt = GL_RGB; type = GL_HALF_FLOAT; }
        else if (colorFmt == GL_RGB10_A2) type = GL_UNSIGNED_INT_2_10_10_10_REV;
        color.create2D(w, h, colorFmt, fmt, type, nullptr, false, false, true);
        color.retag(mem::GPU_TARGET);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color.id, 0);
    } else {
        GLenum none = GL_NONE; glDrawBuffers(1, &none); glReadBuffer(GL_NONE);
    }
    if (withDepth) {
        depth.create2D(w, h, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr, false, false, depthCompare);
        depth.retag(mem::GPU_TARGET);
        if (depthCompare) {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        }
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth.id, 0);
    }
    GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (st != GL_FRAMEBUFFER_COMPLETE) { AGR_ERR("FBO incomplete 0x%x (%dx%d fmt 0x%x)", st, w, h, colorFmt); destroy(); return false; }
    return true;
}

void RenderTarget::destroy() {
    if (fbo && fboGen == mem::glGeneration().load()) glDeleteFramebuffers(1, &fbo);
    fbo = 0; color.destroy(); depth.destroy();
}

void RenderTarget::bind() const { glBindFramebuffer(GL_FRAMEBUFFER, fbo); glViewport(0, 0, w, h); }

}  // namespace agr
