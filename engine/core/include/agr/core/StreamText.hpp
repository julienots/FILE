#pragma once

#include <istream>
#include <sstream>
#include <string>
#include <utility>

namespace agr {

/// Read from the current stream position, including embedded zeroes. Streaming
/// the buffer in blocks avoids a per-character iterator loop and GCC's spurious
/// null-dereference diagnostics on optimized istreambuf_iterator ranges.
inline std::string readStreamText(std::istream& source) {
    std::ostringstream bytes;
    if (source.rdbuf()) bytes << source.rdbuf();
    return std::move(bytes).str();
}

} // namespace agr
