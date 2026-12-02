#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace sculpt::core {

std::string sha256_bytes(const void* data, std::size_t len);
std::string sha256_string(std::string_view sv);
std::expected<std::string, std::string> sha256_file(const std::filesystem::path& path);

} // namespace sculpt::core
