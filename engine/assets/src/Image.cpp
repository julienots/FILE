#include "agr/assets/Image.hpp"
#include "agr/core/Etc2.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>

#if defined(__GNUC__)
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wcast-align"
    #pragma GCC diagnostic ignored "-Wshadow"
    #pragma GCC diagnostic ignored "-Wnull-dereference"
    #pragma GCC diagnostic ignored "-Wmissing-field-initializers"
    #pragma GCC diagnostic ignored "-Wunused-function"
    #pragma GCC diagnostic ignored "-Wsign-compare"
    #pragma GCC diagnostic ignored "-Wconversion"
    #if !defined(__clang__)
        #pragma GCC diagnostic ignored "-Wduplicated-branches"
    #endif
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_FAILURE_USERMSG
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>
#include <cstdio>
#define NANOSVG_IMPLEMENTATION
#define NANOSVGRAST_IMPLEMENTATION
#include <nanosvg.h>
#include <nanosvgrast.h>
#if defined(__GNUC__)
    #pragma GCC diagnostic pop
#endif
#include <webp/decode.h>

namespace agr {

namespace {

bool isWebp(std::span<const u8> d) {
    return d.size() >= 12 && std::memcmp(d.data(), "RIFF", 4) == 0 && std::memcmp(d.data() + 8, "WEBP", 4) == 0;
}

bool endsWithNoCase(std::string_view text, std::string_view suffix) {
    if (text.size() < suffix.size()) return false;
    for (usize i = 0; i < suffix.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(text[text.size() - suffix.size() + i])) != suffix[i]) return false;
    return true;
}

/// SVG: by name, or by an "<svg" element near the start (after an XML prolog / comments).
bool isSvg(std::span<const u8> d, std::string_view name) {
    if (endsWithNoCase(name, ".svg")) return true;
    const std::string_view head(reinterpret_cast<const char*>(d.data()), std::min<usize>(d.size(), 1024));
    return head.find("<svg") != std::string_view::npos;
}

Result<Image> decodeWebp(std::span<const u8> encoded, std::string_view name) {
    int w = 0, h = 0;
    if (!WebPGetInfo(encoded.data(), encoded.size(), &w, &h) || w <= 0 || h <= 0)
        return makeError(Error::Code::ParseError, "cannot decode image '" + std::string(name) + "': invalid WEBP header");
    Image img;
    img.width = static_cast<u32>(w);
    img.height = static_cast<u32>(h);
    img.pixels.resize(static_cast<usize>(w) * static_cast<usize>(h) * 4);
    if (!WebPDecodeRGBAInto(encoded.data(), encoded.size(), img.pixels.data(), img.pixels.size(), w * 4))
        return makeError(Error::Code::ParseError, "cannot decode image '" + std::string(name) + "': corrupt WEBP data");
    return img;
}

} // namespace

Result<Image> decodeSvg(std::span<const u8> encoded, float scale, std::string_view name) {
    std::string text(reinterpret_cast<const char*>(encoded.data()), encoded.size());  // nanosvg parses in place
    NSVGimage* doc = nsvgParse(text.data(), "px", 96.0f);
    if (!doc) return makeError(Error::Code::ParseError, "cannot decode image '" + std::string(name) + "': invalid SVG");
    if (doc->width <= 0.0f || doc->height <= 0.0f) {  // no size: the 100x100 default of browsers
        doc->width = doc->width > 0.0f ? doc->width : 100.0f;
        doc->height = doc->height > 0.0f ? doc->height : 100.0f;
    }
    scale = std::max(scale, 0.01f);
    // Guard against huge documents: at most 8192 pixels per side.
    scale = std::min(scale, 8192.0f / std::max(doc->width, doc->height));
    Image img;
    img.width = std::max<u32>(1, static_cast<u32>(std::lround(doc->width * scale)));
    img.height = std::max<u32>(1, static_cast<u32>(std::lround(doc->height * scale)));
    img.pixels.assign(static_cast<usize>(img.width) * img.height * 4, 0);
    NSVGrasterizer* rast = nsvgCreateRasterizer();
    if (!rast) {
        nsvgDelete(doc);
        return makeError(Error::Code::Unknown, "SVG rasterizer allocation failed");
    }
    nsvgRasterize(rast, doc, 0.0f, 0.0f, scale, img.pixels.data(), static_cast<int>(img.width), static_cast<int>(img.height),
                  static_cast<int>(img.width * 4));
    nsvgDeleteRasterizer(rast);
    nsvgDelete(doc);
    return img;
}

Result<ImageSize> imageSize(std::span<const u8> encoded, std::string_view name) {
    if (encoded.empty() || encoded.size() > static_cast<usize>(INT32_MAX)) return makeError(Error::Code::ParseError, "no image data: '" + std::string(name) + "'");
    if (etc2::isKtx(encoded)) {
        auto ktx = etc2::readKtx(encoded);
        if (!ktx) return ktx.error();
        return ImageSize{ktx.value().width, ktx.value().height};
    }
    if (isWebp(encoded)) {
        int w = 0, h = 0;
        if (!WebPGetInfo(encoded.data(), encoded.size(), &w, &h)) return makeError(Error::Code::ParseError, "invalid WEBP header: '" + std::string(name) + "'");
        return ImageSize{static_cast<u32>(w), static_cast<u32>(h)};
    }
    if (isSvg(encoded, name)) {
        std::string text(reinterpret_cast<const char*>(encoded.data()), encoded.size());
        NSVGimage* doc = nsvgParse(text.data(), "px", 96.0f);
        if (!doc) return makeError(Error::Code::ParseError, "invalid SVG: '" + std::string(name) + "'");
        const ImageSize s{static_cast<u32>(doc->width > 0 ? doc->width : 100.0f), static_cast<u32>(doc->height > 0 ? doc->height : 100.0f)};
        nsvgDelete(doc);
        return s;
    }
    int w = 0, h = 0, c = 0;
    if (!stbi_info_from_memory(encoded.data(), static_cast<int>(encoded.size()), &w, &h, &c))
        return makeError(Error::Code::ParseError, "cannot read image header '" + std::string(name) + "': " + stbi_failure_reason());
    return ImageSize{static_cast<u32>(w), static_cast<u32>(h)};
}

Result<Image> decodeImage(std::span<const u8> encoded, std::string_view name) {
    if (encoded.empty()) return makeError(Error::Code::ParseError, "empty image data: '" + std::string(name) + "'");
    if (encoded.size() > static_cast<usize>(INT32_MAX)) return makeError(Error::Code::Unsupported, "image file too large");
    if (etc2::isKtx(encoded)) {  // compressed texture (exported games): level 0 decoded
        auto ktx = etc2::readKtx(encoded);
        if (!ktx) return makeError(ktx.error().code, std::string(name) + ": " + ktx.error().message);
        Image img;
        img.width = ktx.value().width;
        img.height = ktx.value().height;
        img.pixels.resize(static_cast<usize>(img.width) * img.height * 4);
        etc2::decodeEtc2Rgba(ktx.value().levels[0].data(), img.width, img.height, img.pixels.data());
        return img;
    }
    if (isWebp(encoded)) return decodeWebp(encoded, name);
    if (isSvg(encoded, name)) return decodeSvg(encoded, 1.0f, name);
    int w = 0, h = 0, channels = 0;
    stbi_uc* data = stbi_load_from_memory(encoded.data(), static_cast<int>(encoded.size()), &w, &h, &channels, 4);
    if (!data) {
        return makeError(Error::Code::ParseError,
                         "cannot decode image '" + std::string(name) + "': " + stbi_failure_reason());
    }
    Image img;
    img.width = static_cast<u32>(w);
    img.height = static_cast<u32>(h);
    img.pixels.assign(data, data + static_cast<usize>(w) * static_cast<usize>(h) * 4);
    stbi_image_free(data);
    return img;
}

Result<ImageF> decodeImageLinear(std::span<const u8> encoded, std::string_view name) {
    if (encoded.empty()) return makeError(Error::Code::ParseError, "empty image data: '" + std::string(name) + "'");
    if (encoded.size() > static_cast<usize>(INT32_MAX)) return makeError(Error::Code::Unsupported, "image file too large");
    const int size = static_cast<int>(encoded.size());
    ImageF img;
    int w = 0, h = 0, channels = 0;
    if (stbi_is_hdr_from_memory(encoded.data(), size)) {
        float* data = stbi_loadf_from_memory(encoded.data(), size, &w, &h, &channels, 3);
        if (!data) return makeError(Error::Code::ParseError, "cannot decode image '" + std::string(name) + "': " + stbi_failure_reason());
        img.rgb.assign(data, data + static_cast<usize>(w) * static_cast<usize>(h) * 3);
        stbi_image_free(data);
        for (float& v : img.rgb) v = std::isfinite(v) ? std::max(v, 0.0f) : 0.0f;
    } else {
        stbi_uc* data = stbi_load_from_memory(encoded.data(), size, &w, &h, &channels, 3);
        if (!data) return makeError(Error::Code::ParseError, "cannot decode image '" + std::string(name) + "': " + stbi_failure_reason());
        float table[256];
        for (int i = 0; i < 256; ++i) {
            const float c = static_cast<float>(i) / 255.0f;
            table[i] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        }
        const usize n = static_cast<usize>(w) * static_cast<usize>(h) * 3;
        img.rgb.resize(n);
        for (usize i = 0; i < n; ++i) img.rgb[i] = table[data[i]];
        stbi_image_free(data);
    }
    img.width = static_cast<u32>(w);
    img.height = static_cast<u32>(h);
    return img;
}

Image downscaleHalf(const Image& src) {
    Image dst;
    dst.width = std::max(1u, src.width / 2);
    dst.height = std::max(1u, src.height / 2);
    dst.pixels.resize(static_cast<usize>(dst.width) * dst.height * 4);
    for (u32 y = 0; y < dst.height; ++y) {
        for (u32 x = 0; x < dst.width; ++x) {
            const u32 x0 = std::min(x * 2, src.width - 1), x1 = std::min(x * 2 + 1, src.width - 1);
            const u32 y0 = std::min(y * 2, src.height - 1), y1 = std::min(y * 2 + 1, src.height - 1);
            for (u32 c = 0; c < 4; ++c) {
                auto at = [&](u32 px, u32 py) { return static_cast<u32>(src.pixels[(static_cast<usize>(py) * src.width + px) * 4 + c]); };
                dst.pixels[(static_cast<usize>(y) * dst.width + x) * 4 + c] =
                    static_cast<u8>((at(x0, y0) + at(x1, y0) + at(x0, y1) + at(x1, y1) + 2) / 4);
            }
        }
    }
    return dst;
}

u32 fitToMaxSize(Image& image, u32 maxSize) {
    u32 halvings = 0;
    maxSize = std::max(1u, maxSize);
    while (image.width > maxSize || image.height > maxSize) {
        image = downscaleHalf(image);
        ++halvings;
    }
    return halvings;
}

Result<ByteBuffer> encodePng(u32 width, u32 height, std::span<const u8> rgba) {
    if (width == 0 || height == 0 || rgba.size() < static_cast<usize>(width) * height * 4)
        return makeError(Error::Code::InvalidArgument, "encodePng: invalid image size");
    ByteBuffer out;
    auto write = [](void* ctx, void* data, int size) {
        auto* buffer = static_cast<ByteBuffer*>(ctx);
        const auto* bytes = static_cast<const u8*>(data);
        buffer->insert(buffer->end(), bytes, bytes + size);
    };
    const int ok = stbi_write_png_to_func(write, &out, static_cast<int>(width), static_cast<int>(height), 4, rgba.data(),
                                          static_cast<int>(width * 4));
    if (!ok) return makeError(Error::Code::Unknown, "PNG encoding failed");
    return out;
}

Result<ByteBuffer> encodeHdr(u32 width, u32 height, std::span<const float> rgb) {
    if (width == 0 || height == 0 || rgb.size() < static_cast<usize>(width) * height * 3)
        return makeError(Error::Code::InvalidArgument, "encodeHdr: invalid image size");
    // Radiance RGBE, flat (uncompressed) scanlines, top row first.
    const std::string header = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " + std::to_string(height) + " +X " + std::to_string(width) + "\n";
    ByteBuffer out(header.begin(), header.end());
    out.reserve(out.size() + static_cast<usize>(width) * height * 4);
    for (usize i = 0; i < static_cast<usize>(width) * height; ++i) {
        const float r = std::max(rgb[i * 3], 0.0f), g = std::max(rgb[i * 3 + 1], 0.0f), b = std::max(rgb[i * 3 + 2], 0.0f);
        const float m = std::max({r, g, b});
        if (!(m >= 1e-32f) || !std::isfinite(m)) {
            out.insert(out.end(), {0, 0, 0, 0});
            continue;
        }
        int e = 0;
        const float scale = std::frexp(m, &e) * 256.0f / m;
        out.push_back(static_cast<u8>(std::min(255.0f, r * scale)));
        out.push_back(static_cast<u8>(std::min(255.0f, g * scale)));
        out.push_back(static_cast<u8>(std::min(255.0f, b * scale)));
        out.push_back(static_cast<u8>(std::clamp(e + 128, 0, 255)));
    }
    return out;
}

} // namespace agr

namespace agr {

Result<ImageGray16> decodeGray16(std::span<const u8> encoded, std::string_view name) {
    int w = 0, h = 0, channels = 0;
    ImageGray16 out;
    if (stbi_is_16_bit_from_memory(encoded.data(), static_cast<int>(encoded.size()))) {
        stbi_us* data = stbi_load_16_from_memory(encoded.data(), static_cast<int>(encoded.size()), &w, &h, &channels, 1);
        if (!data) return makeError(Error::Code::ParseError, "cannot decode image '" + std::string(name) + "': " + stbi_failure_reason());
        out.values.assign(data, data + static_cast<usize>(w) * static_cast<usize>(h));
        stbi_image_free(data);
    } else {
        auto img = decodeImage(encoded, name);
        if (!img) return img.error();
        w = static_cast<int>(img.value().width), h = static_cast<int>(img.value().height);
        out.values.resize(static_cast<usize>(w) * static_cast<usize>(h));
        const auto& p = img.value().pixels;
        for (usize i = 0; i < out.values.size(); ++i) {
            const float l = 0.2126f * p[i * 4] + 0.7152f * p[i * 4 + 1] + 0.0722f * p[i * 4 + 2];
            out.values[i] = static_cast<u16>(std::lround(l / 255.0f * 65535.0f));
        }
    }
    out.width = static_cast<u32>(w), out.height = static_cast<u32>(h);
    return out;
}

Result<ImageGray16> decodeHeightmap(std::span<const u8> file, std::string_view name) {
    std::string lower(name);
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (!lower.ends_with(".r16") && !lower.ends_with(".raw")) return decodeGray16(file, name);
    const usize count = file.size() / 2;
    const u32 n = static_cast<u32>(std::lround(std::sqrt(static_cast<double>(count))));
    if (n < 2 || static_cast<usize>(n) * n * 2 != file.size())
        return makeError(Error::Code::InvalidArgument, std::string(name) + ": a RAW heightmap must be square 16-bit (n x n x 2 bytes)");
    ImageGray16 out;
    out.width = out.height = n;
    out.values.resize(count);
    for (usize i = 0; i < count; ++i) out.values[i] = static_cast<u16>(file[2 * i] | (file[2 * i + 1] << 8));
    return out;
}

} // namespace agr
