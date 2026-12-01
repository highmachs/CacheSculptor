#include "validation/patch_validator.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace sculpt::validation {

WorktreeManager::WorktreeManager(std::filesystem::path repo_root)
    : repo_root_(std::move(repo_root)) {}

std::expected<std::filesystem::path, ValidationError>
WorktreeManager::prepare_slot(std::uint32_t slot_id) {
    auto slot_dir = repo_root_ / "wt" / ("slot" + std::to_string(slot_id));
    std::error_code ec;
    std::filesystem::create_directories(slot_dir.parent_path(), ec);
    if (ec) {
        return std::unexpected(ValidationError{1, "Failed to create wt directory: " + ec.message()});
    }
    return slot_dir;
}

std::expected<void, ValidationError> WorktreeManager::apply_patch_checked(
    const std::filesystem::path& slot_dir,
    const std::filesystem::path& patch_file,
    const std::vector<std::string>& allowed_files) {

    if (!std::filesystem::exists(patch_file)) {
        return std::unexpected(ValidationError{1, "Patch file not found: " + patch_file.string()});
    }

    std::ifstream ifs(patch_file);
    std::string line;
    while (std::getline(ifs, line)) {
        if (line.rfind("+++ b/", 0) == 0) {
            std::string rel = line.substr(6);
            if (std::find(allowed_files.begin(), allowed_files.end(), rel) == allowed_files.end()) {
                return std::unexpected(ValidationError{
                    2, "Patch touches file outside editable_files allowlist: " + rel});
            }
        }
    }

    std::ostringstream cmd;
    cmd << "git -C \"" << slot_dir.string() << "\" apply --check \"" << patch_file.string() << "\"";
    if (std::system(cmd.str().c_str()) != 0) {
        return std::unexpected(ValidationError{1, "git apply --check failed"});
    }
    return {};
}

} // namespace sculpt::validation
