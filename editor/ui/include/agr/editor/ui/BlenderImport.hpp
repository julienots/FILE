#pragma once
#include <filesystem>

#include "agr/core/Result.hpp"

namespace agr::editor {

/// Convert an external .blend and return the new, validated GLB asset (never overwrites).
Result<std::filesystem::path> importBlend(const std::filesystem::path& source, const std::filesystem::path& directory);

} // namespace agr::editor
