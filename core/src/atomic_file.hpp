// Writing a file so that a power cut or a crash never leaves it empty or half written (private
// to the core).
#pragma once

#include "emboite/result.hpp"

#include <filesystem>
#include <string_view>

namespace emboite::detail {

/// Writes `bytes` to `path` through a temporary file in the same folder, flushed to the disk,
/// then renamed over the old file: readers see the old content or the new one, never a mix, and
/// a power cut cannot leave an empty file (audit #296). The folder is created when missing. When
/// `path` is a symbolic link, the file it points to is replaced and the link stays; the old
/// file's permissions are kept (POSIX).
[[nodiscard]] Status writeFileAtomically(const std::filesystem::path& path, std::string_view bytes);

} // namespace emboite::detail
