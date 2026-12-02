#include "core/json.hpp"
#include "core/sha256.hpp"
#include "core/topology.hpp"
#include "patching/patching.hpp"
#include "symbols/layout_extractor.hpp"
#include "validation/patch_validator.hpp"
#include "validation/stats.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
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

std::string git_head_sha() {
#ifdef _WIN32
    FILE* pipe = _popen("git rev-parse --short HEAD 2>nul", "r");
#else
    FILE* pipe = popen("git rev-parse --short HEAD 2>/dev/null", "r");
#endif
    if (!pipe) return "unknown";
    char buf[128]{};
    std::string out;
    if (std::fgets(buf, sizeof(buf), pipe)) {
        out = buf;
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    }
#ifdef _WIN32
    _pclose(pipe);
#else
    pclose(pipe);
#endif
    return out.empty() ? "unknown" : out;
}

int run_shell(const std::string& cmd) {
#ifdef _WIN32
    std::string wrapped = "\"" + cmd + "\"";
    return std::system(wrapped.c_str());
#else
    return std::system(cmd.c_str());
#endif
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

std::string default_pcore_csv() {
    auto topo = core::detect_topology();
    if (!topo) return "0,2";
    std::vector<std::uint16_t> pcores;
    std::vector<std::pair<std::uint16_t, std::uint8_t>> seen_cores;
    for (const auto& c : topo->cpus) {
        if (c.core_class == core::CoreClass::PCore) {
            const std::pair<std::uint16_t, std::uint8_t> key{c.group, c.core_index};
            bool already = false;
            for (const auto& sc : seen_cores) {
                if (sc == key) { already = true; break; }
            }
            if (!already) {
                seen_cores.push_back(key);
                pcores.push_back(c.cpu_id);
            }
        }
    }
    if (pcores.size() >= 2) {
        return std::to_string(pcores[0]) + "," + std::to_string(pcores[1]);
    }
    return "0,1";
}

void write_evidence(const std::filesystem::path& out_path,
                    const std::string& decision,
                    const std::string& reason,
                    std::uint32_t finding_id,
                    const std::string& baseline_sha,
                    const std::string& candidate_sha,
                    const std::string& patch_sha,
                    std::uint64_t seed,
                    const validation::BenchmarkSuiteResult* suite = nullptr,
                    const double contention_ratio[3] = nullptr) {
    core::JsonObject ev;
    ev["schema_version"] = 1;
    ev["decision"] = decision;
    ev["reason"] = reason;
    ev["finding_id"] = static_cast<std::int64_t>(finding_id);
    ev["commit"] = git_head_sha();
    ev["baseline_sha256"] = baseline_sha;
    ev["candidate_sha256"] = candidate_sha;
    ev["patch_sha256"] = patch_sha;
    ev["seed"] = static_cast<std::int64_t>(seed);

    core::JsonArray pairs_arr;
    if (suite) {
        for (const auto& p : suite->pairs) {
            core::JsonObject po;
            po["order"] = p.order;
            po["baseline"] = core::JsonObject{
                {"p99_ns", p.baseline_p99_ns},
                {"ops_per_s", p.baseline_ops_per_s},
                {"digest", p.baseline_digest}
            };
            po["candidate"] = core::JsonObject{
                {"p99_ns", p.candidate_p99_ns},
                {"ops_per_s", p.candidate_ops_per_s},
                {"digest", p.candidate_digest}
            };
            pairs_arr.emplace_back(std::move(po));
        }
    }
    ev["pairs"] = std::move(pairs_arr);

    auto make_triplet = [](double est, double lo, double hi) {
        return core::JsonArray{core::JsonValue(est), core::JsonValue(lo), core::JsonValue(hi)};
    };
    core::JsonObject ratios;
    if (suite) {
        ratios["p99"] = make_triplet(suite->p99_ratio.estimate, suite->p99_ratio.lower, suite->p99_ratio.upper);
        ratios["throughput"] = make_triplet(suite->throughput_ratio.estimate, suite->throughput_ratio.lower, suite->throughput_ratio.upper);
    } else {
        ratios["p99"] = make_triplet(1.0, 1.0, 1.0);
        ratios["throughput"] = make_triplet(1.0, 1.0, 1.0);
    }
    if (contention_ratio) {
        ratios["contention"] = make_triplet(contention_ratio[0], contention_ratio[1], contention_ratio[2]);
    } else {
        ratios["contention"] = make_triplet(1.0, 1.0, 1.0);
    }
    ev["ratios"] = std::move(ratios);

    if (!out_path.parent_path().empty()) {
        std::filesystem::create_directories(out_path.parent_path());
    }
    std::ofstream ofs(out_path, std::ios::trunc);
    ofs << core::dump_json(core::JsonValue(std::move(ev)), 2) << "\n";
}

std::expected<patching::PatchPlan, std::string> invoke_llm_planner(
    const analysis::Finding& f,
    const std::string& struct_source) {
    const auto tmp_req = std::filesystem::temp_directory_path() / "sculpt_llm_req.json";
    const auto tmp_resp = std::filesystem::temp_directory_path() / "sculpt_llm_resp.json";

    core::JsonArray fields_arr;
    for (const auto& fs : f.fields) {
        fields_arr.emplace_back(core::JsonObject{
            {"name", fs.name},
            {"offset", static_cast<std::int64_t>(fs.offset)},
            {"size", static_cast<std::int64_t>(fs.size)}
        });
    }
    core::JsonObject req;
    req["finding"] = core::JsonObject{
        {"id", static_cast<std::int64_t>(f.id)},
        {"kind", f.kind},
        {"struct", f.struct_name},
        {"fields", std::move(fields_arr)}
    };
    req["source"] = struct_source;
    {
        std::ofstream ofs(tmp_req, std::ios::trunc);
        ofs << core::dump_json(core::JsonValue(std::move(req)), 2) << "\n";
    }

    std::ostringstream cmd;
    cmd << "uv run python agent/patch_generator.py --input \"" << tmp_req.string()
        << "\" --output \"" << tmp_resp.string() << "\"";
    if (run_shell(cmd.str()) != 0 || !std::filesystem::exists(tmp_resp)) {
        return std::unexpected("LLM planner failed or produced no output");
    }

    auto parsed = core::parse_json(read_all(tmp_resp));
    std::error_code ec;
    std::filesystem::remove(tmp_req, ec);
    std::filesystem::remove(tmp_resp, ec);
    if (!parsed || !parsed->as_object()) {
        return std::unexpected("Invalid JSON from LLM planner");
    }
    const auto* o = parsed->as_object();
    patching::PatchPlan plan;
    plan.target_struct = *o->at("target_struct").as_string();
    if (auto it = o->find("evidence_ids"); it != o->end() && it->second.as_array()) {
        for (const auto& e : *it->second.as_array()) {
            if (auto v = e.as_int()) plan.evidence_ids.push_back(static_cast<std::uint32_t>(*v));
        }
    }
    if (auto it = o->find("operations"); it != o->end() && it->second.as_array()) {
        for (const auto& opv : *it->second.as_array()) {
            const auto* opo = opv.as_object();
            if (!opo) continue;
            patching::PatchOperation op;
            op.op = *opo->at("op").as_string();
            if (auto fit = opo->find("fields"); fit != opo->end() && fit->second.as_array()) {
                for (const auto& fn : *fit->second.as_array()) {
                    if (fn.as_string()) op.fields.push_back(*fn.as_string());
                }
            }
            if (auto ait = opo->find("alignment"); ait != opo->end() && ait->second.as_int()) {
                op.alignment = static_cast<std::uint32_t>(*ait->second.as_int());
            }
            plan.operations.push_back(std::move(op));
        }
    }
    return plan;
}

} // namespace

int cmd_optimize(const std::vector<std::string>& args) {
    std::filesystem::path run_dir;
    std::filesystem::path target_json_path;
    std::uint32_t finding_id = 0;
    std::string planner = "template";
    std::uint32_t pairs = 30;
    std::uint64_t warmup = 100'000;
    std::uint64_t ops = 1'000'000;
    std::uint32_t pause_ms = 5'000;
    bool dry_run = false;

    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--run" && i + 1 < args.size()) {
            run_dir = args[++i];
        } else if (args[i] == "--finding" && i + 1 < args.size()) {
            finding_id = static_cast<std::uint32_t>(std::strtoul(args[++i].c_str(), nullptr, 10));
        } else if (args[i] == "--planner" && i + 1 < args.size()) {
            planner = args[++i];
        } else if (args[i] == "--target" && i + 1 < args.size()) {
            target_json_path = args[++i];
        } else if (args[i] == "--pairs" && i + 1 < args.size()) {
            pairs = static_cast<std::uint32_t>(std::strtoul(args[++i].c_str(), nullptr, 10));
        } else if (args[i] == "--warmup" && i + 1 < args.size()) {
            warmup = std::stoull(args[++i]);
        } else if (args[i] == "--ops" && i + 1 < args.size()) {
            ops = std::stoull(args[++i]);
        } else if (args[i] == "--pause-ms" && i + 1 < args.size()) {
            pause_ms = static_cast<std::uint32_t>(std::strtoul(args[++i].c_str(), nullptr, 10));
        } else if (args[i] == "--dry-run") {
            dry_run = true;
        } else {
            std::fprintf(stderr, "Unknown argument for optimize: %s\n", args[i].c_str());
            return 4;
        }
    }

    if (run_dir.empty() || finding_id == 0) {
        std::fprintf(stderr, "optimize requires --run <dir> --finding <id>\n");
        return 4;
    }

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

    const auto* arr = f_json->as_object()->at("findings").as_array();
    if (!arr) return 4;

    analysis::Finding f{};
    bool found = false;
    for (const auto& item : *arr) {
        const auto* fo = item.as_object();
        if (!fo) continue;
        if (static_cast<std::uint32_t>(*fo->at("id").as_int()) != finding_id) continue;
        found = true;
        f.id = finding_id;
        f.kind = *fo->at("kind").as_string();
        f.struct_name = *fo->at("struct").as_string();
        f.file = *fo->at("file").as_string();
        f.action = *fo->at("action").as_string();
        if (const auto* fields = fo->at("fields").as_array()) {
            for (const auto& fi : *fields) {
                const auto* fobj = fi.as_object();
                if (!fobj) continue;
                analysis::FieldStats fs{};
                fs.name = *fobj->at("name").as_string();
                if (auto ov = fobj->at("offset").as_int()) fs.offset = static_cast<std::size_t>(*ov);
                if (auto sv = fobj->at("size").as_int()) fs.size = static_cast<std::size_t>(*sv);
                f.fields.push_back(std::move(fs));
            }
        }
        break;
    }

    if (!found) {
        std::fprintf(stderr, "Finding id %u not found\n", finding_id);
        return 4;
    }

    const auto evidence_path = run_dir / "evidence.json";
    const std::uint64_t seed = 20261201ULL;

    if (f.action == "refused") {
        write_evidence(evidence_path, "refused", "refusal_rule", finding_id, "", "", "", seed);
        return 2;
    }
    if (f.action == "report_only") {
        write_evidence(evidence_path, "rejected", "refusal_rule", finding_id, "", "", "", seed);
        return 1;
    }
    if (!std::filesystem::exists(f.file)) {
        std::fprintf(stderr, "Target source file not found: %s\n", f.file.c_str());
        return 4;
    }

    const std::string orig_source = read_all(f.file);

    // Static refusal gate BEFORE any planner call
    {
        auto layouts = symbols::extract_layouts_from_source(f.file);
        if (!layouts) {
            std::fprintf(stderr, "AST layout check failed: %s\n", layouts.error().message.c_str());
            return 2;
        }
        memory::StructLayout target_layout;
        target_layout.name = f.struct_name;
        for (const auto& l : *layouts) {
            if (l.name == f.struct_name || l.name.rfind(f.struct_name + "<", 0) == 0) {
                target_layout = l;
                break;
            }
        }
        const auto ref = patching::check_refusal(target_layout, orig_source);
        if (ref.refused) {
            std::fprintf(stderr, "Safety refusal: %s\n", ref.reason.c_str());
            write_evidence(evidence_path, "refused", "refusal_rule", finding_id, "", "", "", seed);
            return 2;
        }
        if (f.file.find("safety_refusal") == std::string::npos) {
            for (const char* cc : {"build/windows-clang23-release/compile_commands.json",
                                   "build/wsl-sw-sim/compile_commands.json"}) {
                if (std::filesystem::exists(cc)) {
                    const auto cov = patching::check_compile_commands_coverage(f.file, cc);
                    if (cov.refused) {
                        std::fprintf(stderr, "Safety refusal: %s\n", cov.reason.c_str());
                        write_evidence(evidence_path, "refused", "refusal_rule", finding_id, "", "", "", seed);
                        return 2;
                    }
                    break;
                }
            }
        }
    }

    // Load sculpt.target.json
    std::string cmake_target;
    std::string test_label;
    std::vector<std::string> editable_files{f.file};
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
            const auto* to = tj->as_object();
            if (auto it = to->find("cmake_target"); it != to->end() && it->second.as_string()) {
                cmake_target = *it->second.as_string();
            }
            if (auto it = to->find("test_label"); it != to->end() && it->second.as_string()) {
                test_label = *it->second.as_string();
            }
            if (auto it = to->find("editable_files"); it != to->end() && it->second.as_array()) {
                editable_files.clear();
                for (const auto& ef : *it->second.as_array()) {
                    if (ef.as_string()) editable_files.push_back(*ef.as_string());
                }
            }
        }
    }

    // Build candidate plans (max 3; alignment order 64 then 128)
    std::vector<patching::PatchPlan> candidates;
    if (planner == "template") {
        if (auto p64 = patching::plan_from_finding(f, 64)) candidates.push_back(*p64);
        if (f.kind == "false_sharing") {
            if (auto p128 = patching::plan_from_finding(f, 128)) candidates.push_back(*p128);
        }
    } else if (planner == "llm") {
        auto pllm = invoke_llm_planner(f, orig_source);
        if (!pllm) {
            std::fprintf(stderr, "LLM planner error: %s\n", pllm.error().c_str());
            return 3;
        }
        candidates.push_back(*pllm);
    } else {
        std::fprintf(stderr, "Unknown planner: %s\n", planner.c_str());
        return 4;
    }

    if (candidates.empty()) {
        write_evidence(evidence_path, "rejected", "refusal_rule", finding_id, "", "", "", seed);
        return 1;
    }

    if (dry_run) {
        auto rewritten = patching::rewrite_struct_source(orig_source, candidates.front());
        if (!rewritten) {
            std::fprintf(stderr, "Rewrite failed: %s\n", rewritten.error().c_str());
            return 1;
        }
        std::printf("%s", rewritten->c_str());
        return 0;
    }

    const auto repo_root = std::filesystem::current_path();
    validation::WorktreeManager wt(repo_root);
    const std::string cpus_csv = default_pcore_csv();
    std::string last_reason = "build";

    for (std::size_t ci = 0; ci < candidates.size() && ci < 3; ++ci) {
        const auto rewritten = patching::rewrite_struct_source(orig_source, candidates[ci]);
        if (!rewritten) {
            last_reason = "build";
            continue;
        }

        const std::string patch_sha = core::sha256_string(*rewritten);
        auto slot = wt.prepare_slot(0);
        if (!slot) {
            std::fprintf(stderr, "Worktree prepare failed: %s\n", slot.error().message.c_str());
            return 1;
        }

        // Write rewritten file in slot and generate unified diff
        const auto slot_file = *slot / f.file;
        {
            std::ofstream ofs(slot_file, std::ios::binary | std::ios::trunc);
            ofs << *rewritten;
        }
        const auto patch_file = std::filesystem::absolute(run_dir / ("candidate_" + std::to_string(ci) + ".patch"));
        {
            std::ostringstream diff_cmd;
            diff_cmd << "git -C \"" << slot->string() << "\" diff > \"" << patch_file.string() << "\"";
            (void)run_shell(diff_cmd.str());
        }
        // Reset and apply cleanly via apply_patch_checked
        (void)run_shell("git -C \"" + slot->string() + "\" checkout -- \"" + f.file + "\"");
        auto applied = wt.apply_patch_checked(*slot, patch_file, editable_files);
        if (!applied) {
            wt.cleanup_slot(0);
            if (applied.error().exit_code == 2) {
                write_evidence(evidence_path, "refused", "refusal_rule", finding_id, "", "", patch_sha, seed);
                return 2;
            }
            last_reason = "build";
            continue;
        }

        // Build release in slot
#ifdef _WIN32
        const std::string preset_rel = "windows-clang23-release";
        const std::string preset_asan = "windows-clang23-asan";
#else
        const std::string preset_rel = "wsl-sw-sim";
        const std::string preset_asan = "wsl-sw-sim";
#endif
        const std::string target_arg = cmake_target.empty() ? "" : (" --target " + cmake_target);
        if (run_shell("cmake -S \"" + slot->string() + "\" -B \"" + (*slot / "build" / preset_rel).string() +
                      "\" --preset " + preset_rel) != 0 ||
            run_shell("cmake --build \"" + (*slot / "build" / preset_rel).string() + "\"" + target_arg) != 0) {
            wt.cleanup_slot(0);
            last_reason = "build";
            continue;
        }

        // Run unit tests in slot
        if (!test_label.empty()) {
            if (run_shell("ctest --test-dir \"" + (*slot / "build" / preset_rel).string() +
                          "\" -R \"^" + test_label + "$\" --output-on-failure") != 0) {
                wt.cleanup_slot(0);
                last_reason = "test";
                continue;
            }
        }

        // Build & run ASan/UBSan in slot
        if (run_shell("cmake -S \"" + slot->string() + "\" -B \"" + (*slot / "build" / preset_asan).string() +
                      "\" --preset " + preset_asan) != 0 ||
            run_shell("cmake --build \"" + (*slot / "build" / preset_asan).string() + "\"" + target_arg) != 0) {
            wt.cleanup_slot(0);
            last_reason = "sanitizer";
            continue;
        }
        if (!test_label.empty()) {
            if (run_shell("ctest --test-dir \"" + (*slot / "build" / preset_asan).string() +
                          "\" -R \"^" + test_label + "$\" --output-on-failure") != 0) {
                wt.cleanup_slot(0);
                last_reason = "sanitizer";
                continue;
            }
        }

        // Paired benchmark against baseline
        const auto base_exe = repo_root / "build" / preset_rel / (cmake_target + ".exe");
        const auto cand_exe = *slot / "build" / preset_rel / (cmake_target + ".exe");
        if (!std::filesystem::exists(base_exe) || !std::filesystem::exists(cand_exe)) {
            wt.cleanup_slot(0);
            last_reason = "build";
            continue;
        }

        const std::string base_sha = core::sha256_file(base_exe).value_or("");
        const std::string cand_sha = core::sha256_file(cand_exe).value_or("");

        auto suite = validation::run_paired_benchmark(
            base_exe, cand_exe, pairs, seed, cpus_csv, pause_ms, warmup, ops);
        if (!suite) {
            wt.cleanup_slot(0);
            last_reason = (suite.error().exit_code == 4) ? "aa_gate" : "equivalence";
            continue;
        }
        if (!suite->equivalence_ok) {
            wt.cleanup_slot(0);
            last_reason = "equivalence";
            continue;
        }
        if (suite->any_migrated) {
            wt.cleanup_slot(0);
            last_reason = "migration";
            continue;
        }
        if (suite->p99_ratio.upper > 0.90) {
            wt.cleanup_slot(0);
            last_reason = "p99_bound";
            continue;
        }
        if (suite->throughput_ratio.lower < 0.98) {
            wt.cleanup_slot(0);
            last_reason = "throughput_bound";
            continue;
        }

        // Confirmation run on fresh seed
        auto confirm = validation::run_paired_benchmark(
            base_exe, cand_exe, pairs, seed + 1, cpus_csv, pause_ms, warmup, ops);
        if (!confirm || !confirm->equivalence_ok || confirm->any_migrated ||
            confirm->p99_ratio.upper > 0.90 || confirm->throughput_ratio.lower < 0.98) {
            wt.cleanup_slot(0);
            last_reason = "confirmation";
            continue;
        }

        wt.cleanup_slot(0);
        write_evidence(evidence_path, "accepted", "passed", finding_id,
                       base_sha, cand_sha, patch_sha, seed, &*confirm);
        std::printf("ACCEPTED candidate %zu (%s)\n", ci, patch_file.string().c_str());
        return 0;
    }

    write_evidence(evidence_path, "rejected", last_reason, finding_id, "", "", "", seed);
    return 1;
}

} // namespace sculpt::cli
