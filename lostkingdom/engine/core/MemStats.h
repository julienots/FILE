// AGR Engine — 3.13.0 memory accounting: process RSS (read from /proc, Linux and Android) and an estimate of
// the GPU bytes the engine allocated (textures, render targets, vertex / index / instance buffers), plus named
// CPU counters the game fills (decoded audio, model data, chunk data...). Cheap: atomics updated at creation.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

namespace agr {
namespace mem {

enum GpuKind { GPU_TEXTURE = 0, GPU_TARGET, GPU_BUFFER, GPU_KIND_COUNT };
inline std::atomic<long long>& gpuCounter(int k) { static std::atomic<long long> c[GPU_KIND_COUNT]; return c[k]; }
inline void gpuAdd(int k, long long bytes) { gpuCounter(k).fetch_add(bytes, std::memory_order_relaxed); }
inline long long gpuBytes(int k) { long long v = gpuCounter(k).load(std::memory_order_relaxed); return v > 0 ? v : 0; }
inline long long gpuTotal() { long long t = 0; for (int k = 0; k < GPU_KIND_COUNT; k++) t += gpuBytes(k); return t; }
// all GL objects are gone (context lost): the counters restart from zero with the next context
inline void gpuReset() { for (int k = 0; k < GPU_KIND_COUNT; k++) gpuCounter(k).store(0); }

// GL object generation: bumped when the context is lost (or torn down). A GL name created in an older
// generation must never be deleted (it may now name an object of the new context).
inline std::atomic<uint32_t>& glGeneration() { static std::atomic<uint32_t> g{1}; return g; }

// Bytes per texel of a sized internal format (estimate; compressed formats are counted by their block size).
size_t bytesPerPixel(unsigned internalFormat);

// Resident set (current and peak) in KiB from /proc/self/status; 0 when unavailable.
struct Rss { long current = 0, peak = 0; };
Rss readRss();

// Gives freed heap pages back to the system (malloc_trim on glibc, M_PURGE on Android 9+).
void trimAllocator();

// One line: "mem: rss 412 MB (peak 455) | gpu ~ 180 MB (tex 120 rt 40 buf 20)" + the extra text.
std::string report(const std::string& extra = "");

}  // namespace mem
}  // namespace agr
