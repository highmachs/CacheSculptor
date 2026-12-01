#pragma once

#include "core/sample_record.hpp"

#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace sculpt::analysis {

std::expected<void, std::string> export_chrome_trace(
    const std::vector<sculpt::core::Sample>& samples,
    const std::filesystem::path& out_path);

} // namespace sculpt::analysis
