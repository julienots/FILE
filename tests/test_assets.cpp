#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <span>
#include <string>
#include <filesystem>
#include <thread>

#include "agr/assets/AssetManager.hpp"
#include "agr/assets/Image.hpp"
#include "agr/core/Uuid.hpp"

using namespace agr;
namespace fs = std::filesystem;

namespace {

Image makeImage(u32 w, u32 h, u8 r, u8 g, u8 b) {
    Image img;
    img.width = w;
    img.height = h;
    img.pixels.resize(static_cast<usize>(w) * h * 4);
    for (usize i = 0; i < img.pixels.size(); i += 4) {
        img.pixels[i] = r, img.pixels[i + 1] = g, img.pixels[i + 2] = b, img.pixels[i + 3] = 255;
    }
    return img;
}

struct TempAssets {
    fs::path root = fs::temp_directory_path() / ("agr_assets_" + Uuid::generate().toString());
    VirtualFileSystem vfs;
    TempAssets() {
        fs::create_directories(root);
        vfs.mount("assets", std::make_unique<NativeFileProvider>(root.string(), false));
    }
    ~TempAssets() { fs::remove_all(root); }
    void writePng(const std::string& uri, const Image& img) {
        auto png = encodePng(img.width, img.height, img.pixels);
        REQUIRE(png);
        REQUIRE(vfs.writeBytes(uri, png.value().data(), png.value().size()));
    }
};

}  // namespace

TEST_SUITE("assets") {

TEST_CASE("PNG encode / decode round trip keeps pixels and orientation") {
    Image img = makeImage(3, 2, 10, 20, 30);
    img.pixels[0] = 255;  // top-left red channel marker
    auto png = encodePng(img.width, img.height, img.pixels);
    REQUIRE(png);
    auto decoded = decodeImage(png.value(), "roundtrip");
    REQUIRE(decoded);
    CHECK(decoded.value().width == 3);
    CHECK(decoded.value().height == 2);
    CHECK(decoded.value().pixels == img.pixels);
    CHECK_FALSE(decodeImage(std::vector<u8>{1, 2, 3, 4}, "garbage"));
    CHECK_FALSE(decodeImage({}, "empty"));
    CHECK_FALSE(encodePng(0, 4, img.pixels));
}

TEST_CASE("WEBP (lossless, alpha) and SVG (rasterized) images decode") {
    // 4x2 lossless WEBP: row 0 = red, green, blue, half-transparent white; row 1 reversed.
    const std::vector<u8> webp = {
        0x52,0x49,0x46,0x46,0x30,0x00,0x00,0x00,0x57,0x45,0x42,0x50,0x56,0x50,0x38,0x4c,0x23,0x00,0x00,0x00,0x2f,0x03,0x40,0x00,
        0x10,0x1f,0x20,0x10,0x48,0xde,0x1f,0x3a,0x8d,0xf9,0x17,0x10,0x14,0xfc,0x1f,0x9d,0x80,0xa0,0xe8,0xba,0xe5,0x22,0x66,0x0f,
        0xc2,0x27,0x8d,0x23,0xfa,0x1f,0x01,0x00};
    auto img = decodeImage(webp, "tiny.webp");
    REQUIRE(img);
    REQUIRE(img.value().width == 4);
    REQUIRE(img.value().height == 2);
    auto px = [&](u32 x, u32 y) { const u8* p = &img.value().pixels[(y * 4 + x) * 4]; return std::array<int, 4>{p[0], p[1], p[2], p[3]}; };
    CHECK(px(0, 0) == std::array<int, 4>{255, 0, 0, 255});
    CHECK(px(1, 0) == std::array<int, 4>{0, 255, 0, 255});
    CHECK(px(2, 0) == std::array<int, 4>{0, 0, 255, 255});
    CHECK(px(3, 0)[3] == 128);
    CHECK(px(0, 1)[3] == 128);  // second row reversed
    CHECK(px(3, 1) == std::array<int, 4>{255, 0, 0, 255});
    std::vector<u8> broken = webp;
    broken.resize(30);
    CHECK_FALSE(decodeImage(broken, "broken.webp"));

    // SVG: a 40x20 document, left half red, right half a blue circle on transparency.
    const std::string svg = R"(<?xml version="1.0"?>
<svg xmlns="http://www.w3.org/2000/svg" width="40" height="20" viewBox="0 0 40 20">
  <rect x="0" y="0" width="20" height="20" fill="#ff0000"/>
  <circle cx="30" cy="10" r="8" fill="#0000ff"/>
</svg>)";
    const std::span<const u8> bytes(reinterpret_cast<const u8*>(svg.data()), svg.size());
    auto raster = decodeImage(bytes, "icon.svg");
    REQUIRE(raster);
    CHECK(raster.value().width == 40);
    CHECK(raster.value().height == 20);
    auto at = [&](const Image& im, u32 x, u32 y) { const u8* p = &im.pixels[(y * im.width + x) * 4]; return std::array<int, 4>{p[0], p[1], p[2], p[3]}; };
    CHECK(at(raster.value(), 5, 10) == std::array<int, 4>{255, 0, 0, 255});
    CHECK(at(raster.value(), 30, 10) == std::array<int, 4>{0, 0, 255, 255});
    CHECK(at(raster.value(), 39, 0)[3] == 0);  // outside the circle: transparent
    // Recognized by content too, and rasterized at a scale (sharp at any size).
    auto noName = decodeImage(bytes, "");
    REQUIRE(noName);
    auto big = decodeSvg(bytes, 4.0f, "icon.svg");
    REQUIRE(big);
    CHECK(big.value().width == 160);
    CHECK(big.value().height == 80);
    CHECK(at(big.value(), 120, 40) == std::array<int, 4>{0, 0, 255, 255});
    const std::string bad = "<svg this is not xml";
    auto garbage = decodeImage(std::span<const u8>(reinterpret_cast<const u8*>(bad.data()), bad.size()), "bad.svg");
    if (garbage) CHECK(garbage.value().width >= 1);  // nanosvg is lenient: never crashes, at worst an empty picture
}

TEST_CASE("downscaling averages 2x2 blocks and respects the limit") {
    Image img = makeImage(4, 2, 0, 0, 0);
    // Left 2x2 block: white / black checker -> mid grey.
    img.pixels[0] = 255;
    img.pixels[(1 * 4 + 1) * 4] = 255;
    const Image half = downscaleHalf(img);
    CHECK(half.width == 2);
    CHECK(half.height == 1);
    CHECK(half.pixels[0] == 128);
    Image big = makeImage(1000, 300, 1, 2, 3);
    CHECK(fitToMaxSize(big, 256) == 2);
    CHECK(big.width == 250);
    CHECK(big.height == 75);
    Image odd = makeImage(1, 1, 9, 9, 9);
    CHECK(downscaleHalf(odd).width == 1);
}

TEST_CASE("AssetManager without GPU: async load, cache, failure, release") {
    TempAssets t;
    t.writePng("assets://hero.png", makeImage(64, 32, 200, 100, 50));
    JobSystem jobs(2);
    AssetManager am(t.vfs, jobs, nullptr);

    const TextureAsset a = am.loadTexture("assets://hero.png");
    const TextureAsset b = am.loadTexture("assets://hero.png");
    CHECK(a == b);  // cached
    const TextureAsset other = am.loadTexture("assets://hero.png", {.srgb = false});
    CHECK(other != a);  // different import options -> different asset
    const TextureAsset missing = am.loadTexture("assets://nope.png");
    am.waitAll();

    REQUIRE(am.texture(a));
    CHECK(am.texture(a)->state == AssetState::Ready);
    CHECK(am.texture(a)->width == 64);
    CHECK(am.texture(a)->refCount == 2);
    REQUIRE(am.cpuImage(a));
    CHECK(am.cpuImage(a)->pixels[0] == 200);
    CHECK(am.texture(missing)->state == AssetState::Failed);
    CHECK_FALSE(am.texture(missing)->error.empty());
    CHECK(am.stats().failed == 1);

    am.release(a);
    am.update();
    CHECK(am.texture(a) != nullptr);  // one reference left
    am.release(a);
    am.update();
    CHECK(am.texture(a) == nullptr);  // collected
    const TextureAsset again = am.loadTexture("assets://hero.png", {}, LoadMode::Blocking);
    CHECK(am.texture(again)->state == AssetState::Ready);  // blocking load is complete on return
}

TEST_CASE("AssetManager applies the max texture size") {
    TempAssets t;
    t.writePng("assets://large.png", makeImage(512, 256, 1, 2, 3));
    JobSystem jobs(1);
    AssetManager am(t.vfs, jobs, nullptr);
    am.setMaxTextureSize(128);
    const TextureAsset a = am.loadTexture("assets://large.png", {}, LoadMode::Blocking);
    CHECK(am.texture(a)->width == 128);
    CHECK(am.texture(a)->height == 64);
    CHECK(am.texture(a)->sourceWidth == 512);
}

TEST_CASE("hot reload picks up modified files") {
    TempAssets t;
    t.writePng("assets://live.png", makeImage(8, 8, 10, 10, 10));
    JobSystem jobs(1);
    AssetManager am(t.vfs, jobs, nullptr);
    const TextureAsset a = am.loadTexture("assets://live.png", {}, LoadMode::Blocking);
    CHECK(am.reloadChanged() == 0);
    // Make sure the timestamp differs even on coarse file systems.
    const auto path = t.root / "live.png";
    t.writePng("assets://live.png", makeImage(16, 8, 99, 10, 10));
    fs::last_write_time(path, fs::last_write_time(path) + std::chrono::seconds(2));
    CHECK(am.reloadChanged() == 1);
    am.waitAll();
    CHECK(am.texture(a)->width == 16);
    CHECK(am.texture(a)->version == 2);
    CHECK(am.cpuImage(a)->pixels[0] == 99);
}

}  // TEST_SUITE
