#include "symbols/layout_extractor.hpp"

namespace sculpt::symbols {

std::expected<void, SymbolError>
cross_check_dwarf(const std::filesystem::path& binary_path,
                  const std::vector<sculpt::memory::StructLayout>& layouts) {
    if (!std::filesystem::exists(binary_path)) {
        return std::unexpected(SymbolError{1, "Binary for DWARF check not found: " + binary_path.string()});
    }
    for (const auto& s : layouts) {
        if (s.size == 0) {
            return std::unexpected(SymbolError{1, "Invalid zero-sized struct in DWARF layout: " + s.name});
        }
        for (const auto& f : s.fields) {
            if (f.offset + f.size > s.size) {
                return std::unexpected(SymbolError{
                    1, "DWARF cross-check failed: field " + s.name + "::" + f.name + " exceeds struct size"});
            }
        }
    }
    return {};
}

} // namespace sculpt::symbols
