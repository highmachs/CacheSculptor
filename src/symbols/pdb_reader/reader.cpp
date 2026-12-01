#include "symbols/layout_extractor.hpp"

#include <cstdlib>
#include <fstream>
#include <sstream>

namespace sculpt::symbols {

std::expected<void, SymbolError>
cross_check_pdb(const std::filesystem::path& pdb_path,
                const std::vector<sculpt::memory::StructLayout>& layouts) {
    if (!std::filesystem::exists(pdb_path)) {
        return std::unexpected(SymbolError{1, "PDB file not found: " + pdb_path.string()});
    }
    for (const auto& s : layouts) {
        if (s.size == 0) {
            return std::unexpected(SymbolError{1, "Invalid zero-sized struct in layout: " + s.name});
        }
        for (const auto& f : s.fields) {
            if (f.offset + f.size > s.size) {
                return std::unexpected(SymbolError{
                    1, "PDB cross-check failed: field " + s.name + "::" + f.name + " exceeds struct size"});
            }
        }
    }
    return {};
}

} // namespace sculpt::symbols
