#pragma once
#include "agr/editor/Project.hpp"
#include "agr/math/Math.hpp"

namespace agr::editor {

Status bakeLightmap(const std::filesystem::path& model, const std::filesystem::path& output, u32 resolution, math::Vec3 sun);
Status exportWeb2D(const Project& project, const std::filesystem::path& runtime, const std::filesystem::path& output);

/// Build an offline Web game in a private staging directory and return the ZIP bytes.
Result<std::string> packageWeb2D(const Project& project, const std::filesystem::path& runtime);

} // namespace agr::editor
