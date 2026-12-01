#pragma once

#include "memory/layout_metadata.hpp"

#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace sculpt::symbols {

struct SymbolError {
    int exit_code{1};
    std::string message;
};

std::expected<std::vector<sculpt::memory::StructLayout>, SymbolError>
extract_layouts_from_source(const std::filesystem::path& source_path,
                            const std::filesystem::path& compile_commands_dir = {});

std::expected<void, SymbolError>
cross_check_pdb(const std::filesystem::path& pdb_path,
                const std::vector<sculpt::memory::StructLayout>& layouts);

std::expected<void, SymbolError>
cross_check_dwarf(const std::filesystem::path& binary_path,
                  const std::vector<sculpt::memory::StructLayout>& layouts);

} // namespace sculpt::symbols
