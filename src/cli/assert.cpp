#include "core/json.hpp"
#include "symbols/layout_extractor.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace sculpt::cli {

namespace {

std::string read_all(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream oss;
    oss << f.rdbuf();
    return oss.str();
}

std::filesystem::path discover_target_json(const std::string& target_name) {
    for (const auto& base : {"fixtures", "benchmarks"}) {
        if (!std::filesystem::exists(base)) continue;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(base)) {
            if (entry.is_regular_file() && entry.path().filename() == "sculpt.target.json") {
                auto parsed = core::parse_json(read_all(entry.path()));
                if (!parsed || !parsed->as_object()) continue;
                const auto* o = parsed->as_object();
                auto check = [&](const char* key) {
                    auto it = o->find(key);
                    return it != o->end() && it->second.as_string() && *it->second.as_string() == target_name;
                };
                if (check("cmake_target") || check("name")) {
                    return entry.path();
                }
            }
        }
    }
    return {};
}

} // namespace

int cmd_assert(const std::vector<std::string>& args) {
    std::filesystem::path run_dir;
    std::filesystem::path lock_file = "layout.lock.json";
    std::filesystem::path target_json_path;

    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--run" && i + 1 < args.size()) {
            run_dir = args[++i];
        } else if (args[i] == "--lock" && i + 1 < args.size()) {
            lock_file = args[++i];
        } else if (args[i] == "--target" && i + 1 < args.size()) {
            target_json_path = args[++i];
        } else {
            std::fprintf(stderr, "Unknown argument for assert: %s\n", args[i].c_str());
            return 4;
        }
    }

    if (run_dir.empty() || !std::filesystem::exists(lock_file)) {
        std::fprintf(stderr, "assert requires --run <dir> and existing --lock <layout.lock.json>\n");
        return 4;
    }

    const auto lock_json = core::parse_json(read_all(lock_file));
    if (!lock_json || !lock_json->is_object()) {
        std::fprintf(stderr, "Invalid layout.lock.json\n");
        return 4;
    }
    const auto* lock_obj = lock_json->as_object();
    const std::size_t line_size = (lock_obj->count("line_size") && lock_obj->at("line_size").as_int())
        ? static_cast<std::size_t>(*lock_obj->at("line_size").as_int()) : 64;

    const auto findings_path = run_dir / "findings.json";
    if (!std::filesystem::exists(findings_path)) {
        std::fprintf(stderr, "Missing findings.json in %s\n", run_dir.string().c_str());
        return 4;
    }

    const auto f_json = core::parse_json(read_all(findings_path));
    if (!f_json || !f_json->is_object()) {
        std::fprintf(stderr, "Invalid findings.json\n");
        return 4;
    }

    // Extract actual layouts from target source
    std::vector<memory::StructLayout> actual_layouts;
    if (target_json_path.empty() && std::filesystem::exists(run_dir / "run.json")) {
        auto rj = core::parse_json(read_all(run_dir / "run.json"));
        if (rj && rj->as_object()) {
            if (auto it = rj->as_object()->find("target"); it != rj->as_object()->end() && it->second.as_string()) {
                target_json_path = discover_target_json(*it->second.as_string());
            }
        }
    }
    if (!target_json_path.empty() && std::filesystem::exists(target_json_path)) {
        auto tj = core::parse_json(read_all(target_json_path));
        if (tj && tj->as_object()) {
            if (auto it = tj->as_object()->find("editable_files"); it != tj->as_object()->end() && it->second.as_array()) {
                for (const auto& ef : *it->second.as_array()) {
                    if (!ef.as_string()) continue;
                    auto ext = symbols::extract_layouts_from_source(*ef.as_string());
                    if (!ext) {
                        std::fprintf(stderr, "assert failed: layout extraction error: %s\n", ext.error().message.c_str());
                        return 1;
                    }
                    actual_layouts.insert(actual_layouts.end(), ext->begin(), ext->end());
                }
            }
        }
    }

    // Sort actual layouts and fields deterministically by name and offset
    std::sort(actual_layouts.begin(), actual_layouts.end(),
              [](const memory::StructLayout& a, const memory::StructLayout& b) { return a.name < b.name; });
    for (auto& sl : actual_layouts) {
        std::sort(sl.fields.begin(), sl.fields.end(),
                  [](const memory::FieldLayout& a, const memory::FieldLayout& b) { return a.offset < b.offset; });
    }

    // Validate struct sizes, alignments, field offsets, and cache lines against layout.lock.json
    std::map<std::string, std::set<std::size_t>> allowed_shared_lines;
    if (auto sit = lock_obj->find("structs"); sit != lock_obj->end() && sit->second.as_array()) {
        for (const auto& sitem : *sit->second.as_array()) {
            const auto* so = sitem.as_object();
            if (!so || !so->count("name") || !so->at("name").as_string()) continue;
            const std::string sname = *so->at("name").as_string();

            if (auto slit = so->find("shared_lines"); slit != so->end() && slit->second.as_array()) {
                for (const auto& lv : *slit->second.as_array()) {
                    if (auto ln = lv.as_int()) allowed_shared_lines[sname].insert(static_cast<std::size_t>(*ln));
                }
            }

            if (actual_layouts.empty()) continue;
            const memory::StructLayout* found = nullptr;
            for (const auto& al : actual_layouts) {
                if (al.name == sname) {
                    found = &al;
                    break;
                }
            }
            if (!found) {
                std::fprintf(stderr, "assert failed: struct '%s' missing from extracted layout\n", sname.c_str());
                return 1;
            }
            if (auto sz = so->find("size"); sz != so->end() && sz->second.as_int()) {
                if (static_cast<std::size_t>(*sz->second.as_int()) != found->size) {
                    std::fprintf(stderr, "assert failed: %s size mismatch (lock=%lld actual=%zu)\n",
                                 sname.c_str(), static_cast<long long>(*sz->second.as_int()), found->size);
                    return 1;
                }
            }
            if (auto al = so->find("align"); al != so->end() && al->second.as_int()) {
                if (static_cast<std::size_t>(*al->second.as_int()) != found->align) {
                    std::fprintf(stderr, "assert failed: %s align mismatch (lock=%lld actual=%zu)\n",
                                 sname.c_str(), static_cast<long long>(*al->second.as_int()), found->align);
                    return 1;
                }
            }
            if (auto fit = so->find("fields"); fit != so->end() && fit->second.as_array()) {
                for (const auto& fv : *fit->second.as_array()) {
                    const auto* fo = fv.as_object();
                    if (!fo || !fo->count("name") || !fo->at("name").as_string()) continue;
                    const std::string fname = *fo->at("name").as_string();
                    const memory::FieldLayout* fl = nullptr;
                    for (const auto& af : found->fields) {
                        if (af.name == fname) {
                            fl = &af;
                            break;
                        }
                    }
                    if (!fl) {
                        std::fprintf(stderr, "assert failed: field %s::%s missing\n", sname.c_str(), fname.c_str());
                        return 1;
                    }
                    if (auto off = fo->find("offset"); off != fo->end() && off->second.as_int()) {
                        if (static_cast<std::size_t>(*off->second.as_int()) != fl->offset) {
                            std::fprintf(stderr, "assert failed: %s::%s offset mismatch (lock=%lld actual=%zu)\n",
                                         sname.c_str(), fname.c_str(),
                                         static_cast<long long>(*off->second.as_int()), fl->offset);
                            return 1;
                        }
                    }
                    if (auto ln = fo->find("line"); ln != fo->end() && ln->second.as_int()) {
                        const std::size_t actual_line = fl->offset / line_size;
                        if (static_cast<std::size_t>(*ln->second.as_int()) != actual_line) {
                            std::fprintf(stderr, "assert failed: %s::%s cache line mismatch (lock=%lld actual=%zu)\n",
                                         sname.c_str(), fname.c_str(),
                                         static_cast<long long>(*ln->second.as_int()), actual_line);
                            return 1;
                        }
                    }
                }
            }
        }
    }

    // Check findings.json for unlisted shared lines
    if (const auto* arr = f_json->as_object()->at("findings").as_array()) {
        for (const auto& item : *arr) {
            const auto* fo = item.as_object();
            if (!fo) continue;
            const auto* kind = fo->at("kind").as_string();
            if (kind && (*kind == "false_sharing" || *kind == "true_sharing")) {
                const std::string sname = fo->at("struct").as_string() ? *fo->at("struct").as_string() : "";
                const std::size_t cline = fo->at("cache_line").as_int()
                    ? static_cast<std::size_t>(*fo->at("cache_line").as_int()) : 0;
                const auto it = allowed_shared_lines.find(sname);
                if (it == allowed_shared_lines.end() || it->second.find(cline) == it->second.end()) {
                    std::fprintf(stderr, "assert failed: unlisted shared line %zu on %s (%s)\n",
                                 cline, sname.c_str(), kind->c_str());
                    return 1;
                }
            }
        }
    }

    std::printf("assert PASSED: layout.lock.json matches and no unlisted shared lines\n");
    return 0;
}

} // namespace sculpt::cli
