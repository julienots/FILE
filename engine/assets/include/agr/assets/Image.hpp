#pragma once
#include <span>
#include <string_view>
#include <vector>

#include "agr/core/FileSystem.hpp"
#include "agr/core/Result.hpp"

namespace agr {

/// CPU image, always RGBA8, top row first.
struct Image {
    u32 width = 0;
    u32 height = 0;
    std::vector<u8> pixels;

    bool empty() const { return pixels.empty(); }
    usize byteSize() const { return pixels.size(); }
};

/// Decodes PNG, JPEG, TGA, BMP, PSD (flattened), GIF (first frame), HDR (tone-clamped),
/// WEBP (lossy, lossless, alpha; libwebp) and SVG (rasterized at its own size; nanosvg).
/// SVG is recognized by a ".svg" name or an <svg> element at the start of the data.
Result<Image> decodeImage(std::span<const u8> encoded, std::string_view nameForErrors = "");
/// Rasterizes an SVG document at `scale` times its size (width / height attributes, else
/// 100 x 100), at most 8192 pixels per side. Vector shapes, gradients, strokes; no text.
Result<Image> decodeSvg(std::span<const u8> encoded, float scale = 1.0f, std::string_view nameForErrors = "");

/// Width and height read from the file header only (no decoding; SVG: its document size).
struct ImageSize {
    u32 width = 0, height = 0;
};
Result<ImageSize> imageSize(std::span<const u8> encoded, std::string_view nameForErrors = "");

/// CPU image in linear light, RGB float, top row first (HDR environment maps).
struct ImageF {
    u32 width = 0;
    u32 height = 0;
    std::vector<float> rgb;
};
/// Radiance .hdr files keep their full range; 8-bit formats (PNG, JPEG...) are converted from
/// sRGB to linear (0..1).
Result<ImageF> decodeImageLinear(std::span<const u8> encoded, std::string_view nameForErrors = "");

/// Halves width and height with a 2x2 box filter (odd edges are clamped).
Image downscaleHalf(const Image& src);
/// Repeatedly halves until both dimensions are <= maxSize. Returns the number of halvings.
u32 fitToMaxSize(Image& image, u32 maxSize);

/// Grayscale with 16 bits per pixel (heightmaps): 16-bit PNGs keep their precision, other images
/// give their luminance scaled to 0..65535.
struct ImageGray16 {
    u32 width = 0;
    u32 height = 0;
    std::vector<u16> values;
};
Result<ImageGray16> decodeGray16(std::span<const u8> encoded, std::string_view nameForErrors = "");
/// decodeGray16(), or for names ending in .r16 / .raw a square RAW file of little-endian 16-bit
/// values (World Machine, Gaea, Unity terrains).
Result<ImageGray16> decodeHeightmap(std::span<const u8> file, std::string_view name);

/// PNG encoding (screenshots, thumbnails, generated assets).
Result<ByteBuffer> encodePng(u32 width, u32 height, std::span<const u8> rgba);
/// Radiance .hdr encoding of linear RGB floats (environment maps, tests).
Result<ByteBuffer> encodeHdr(u32 width, u32 height, std::span<const float> rgb);

} // namespace agr
