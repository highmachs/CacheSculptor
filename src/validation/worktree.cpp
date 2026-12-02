#include "validation/patch_validator.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace sculpt::validation {

namespace {

int run_git(const std::filesystem::path& repo, const std::string& subcmd) {
    std::ostringstream cmd;
#ifdef _WIN32
    cmd << "\"git -C \"" << repo.string() << "\" " << subcmd << "\"";
#else
    cmd << "git -C \"" << repo.string() << "\" " << subcmd;
#endif
    return std::system(cmd.str().c_str());
}

} // namespace

WorktreeManager::WorktreeManager(std::filesystem::path repo_root)
    : repo_root_(std::move(repo_root)) {}

void WorktreeManager::cleanup_slot(std::uint32_t slot_id) {
    auto slot_dir = repo_root_ / "wt" / ("slot" + std::to_string(slot_id));
    if (std::filesystem::exists(slot_dir)) {
        (void)run_git(repo_root_, "worktree remove --force \"" + slot_dir.string() + "\"");
        std::error_code ec;
        std::filesystem::remove_all(slot_dir, ec);
    }
    (void)run_git(repo_root_, "worktree prune");
}

std::expected<std::filesystem::path, ValidationError>
WorktreeManager::prepare_slot(std::uint32_t slot_id) {
    auto slot_dir = repo_root_ / "wt" / ("slot" + std::to_string(slot_id));
    std::error_code ec;
    std::filesystem::create_directories(slot_dir.parent_path(), ec);
    if (ec) {
        return std::unexpected(ValidationError{1, "Failed to create wt directory: " + ec.message()});
    }

    cleanup_slot(slot_id);

    const int rc = run_git(repo_root_, "worktree add --detach \"" + slot_dir.string() + "\" HEAD");
    if (rc != 0 || !std::filesystem::exists(slot_dir)) {
        return std::unexpected(ValidationError{1, "git worktree add failed for " + slot_dir.string()});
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
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("+++ b/", 0) == 0) {
            std::string rel = line.substr(6);
            if (std::find(allowed_files.begin(), allowed_files.end(), rel) == allowed_files.end()) {
                return std::unexpected(ValidationError{
                    2, "Patch touches file outside editable_files allowlist: " + rel});
            }
        }
    }

    if (run_git(slot_dir, "apply --check \"" + patch_file.string() + "\"") != 0) {
        return std::unexpected(ValidationError{1, "git apply --check failed"});
    }
    if (run_git(slot_dir, "apply \"" + patch_file.string() + "\"") != 0) {
        return std::unexpected(ValidationError{1, "git apply failed"});
    }
    return {};
}

} // namespace sculpt::validation
