#include "analysis/analyzer.hpp"
#include "core/json.hpp"
#include "core/sample_record.hpp"
#include "memory/layout_metadata.hpp"
#include "memory/object_registry.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace sculpt::cli {

namespace {
std::string read_file_str(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream oss;
    oss << f.rdbuf();
    return oss.str();
}
} // namespace

int cmd_analyze(const std::vector<std::string>& args) {
    std::filesystem::path run_dir;
    std::filesystem::path sarif_out;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--run" && i + 1 < args.size()) {
            run_dir = args[++i];
        } else if (args[i] == "--sarif" && i + 1 < args.size()) {
            sarif_out = args[++i];
        } else {
            std::fprintf(stderr, "Unknown argument for analyze: %s\n", args[i].c_str());
            return 4;
        }
    }
    if (run_dir.empty()) {
        std::fprintf(stderr, "analyze requires --run <dir>\n");
        return 4;
    }

    const auto run_json_path = run_dir / "run.json";
    const auto samples_path = run_dir / "samples.bin";
    const auto objects_path = run_dir / "objects.json";
    if (!std::filesystem::exists(run_json_path) || !std::filesystem::exists(samples_path)) {
        std::fprintf(stderr, "Missing run.json or samples.bin in %s\n", run_dir.string().c_str());
        return 4;
    }

    const auto run_parsed = sculpt::core::parse_json(read_file_str(run_json_path));
    if (!run_parsed || !run_parsed->is_object()) {
        std::fprintf(stderr, "Invalid run.json\n");
        return 4;
    }
    const std::string run_id = *run_parsed->as_object()->at("run_id").as_string();

    // Load samples.bin
    std::ifstream sf(samples_path, std::ios::binary);
    sculpt::core::FileHeader hdr{};
    sf.read(reinterpret_cast<char*>(&hdr), sizeof(hdr));
    if (!sf || hdr.version != 1 || hdr.record_size != sizeof(sculpt::core::Sample)) {
        std::fprintf(stderr, "Invalid samples.bin header\n");
        return 4;
    }
    if (hdr.dropped_count > 0) {
        std::fprintf(stderr, "Invalid run: dropped_count=%llu\n",
                     static_cast<unsigned long long>(hdr.dropped_count));
        return 4;
    }
    std::vector<sculpt::core::Sample> samples(hdr.record_count);
    if (hdr.record_count > 0) {
        sf.read(reinterpret_cast<char*>(samples.data()),
                static_cast<std::streamsize>(hdr.record_count * sizeof(sculpt::core::Sample)));
    }

    sculpt::memory::ObjectRegistry registry;
    if (std::filesystem::exists(objects_path)) {
        const auto obj_parsed = sculpt::core::parse_json(read_file_str(objects_path));
        if (obj_parsed && obj_parsed->is_object()) {
            if (const auto* arr = obj_parsed->as_object()->at("objects").as_array()) {
                for (const auto& item : *arr) {
                    const auto* o = item.as_object();
                    if (!o) continue;
                    sculpt::memory::ObjectInstance inst{};
                    inst.alloc_id = static_cast<std::uint64_t>(*o->at("alloc_id").as_int());
                    inst.type_name = *o->at("type").as_string();
                    inst.base = std::strtoull(o->at("base").as_string()->c_str(), nullptr, 16);
                    inst.size = static_cast<std::uint64_t>(*o->at("size").as_int());
                    inst.birth_ns = static_cast<std::uint64_t>(*o->at("birth_ns").as_int());
                    if (auto dn = o->at("death_ns").as_int()) {
                        inst.death_ns = static_cast<std::uint64_t>(*dn);
                    }
                    registry.add_instance(std::move(inst));
                }
            }
        }
    }

    std::vector<sculpt::memory::StructLayout> layouts;
    const auto findings = sculpt::analysis::run_all_analyzers(samples, registry, layouts);

    sculpt::core::JsonArray farr;
    for (const auto& f : findings) {
        sculpt::core::JsonArray fields_arr;
        for (const auto& fs : f.fields) {
            sculpt::core::JsonArray tids;
            for (const auto t : fs.threads) tids.emplace_back(static_cast<std::int64_t>(t));
            fields_arr.emplace_back(sculpt::core::JsonObject{
                {"name", fs.name},
                {"offset", static_cast<std::int64_t>(fs.offset)},
                {"size", static_cast<std::int64_t>(fs.size)},
                {"reads", static_cast<std::int64_t>(fs.reads)},
                {"writes", static_cast<std::int64_t>(fs.writes)},
                {"threads", std::move(tids)}
            });
        }
        sculpt::core::JsonObject fo;
        fo["id"] = static_cast<std::int64_t>(f.id);
        fo["kind"] = f.kind;
        fo["struct"] = f.struct_name;
        fo["file"] = f.file;
        fo["line"] = static_cast<std::int64_t>(f.line);
        fo["cache_line"] = static_cast<std::int64_t>(f.cache_line);
        fo["fields"] = std::move(fields_arr);
        fo["ownership_changes"] = static_cast<std::int64_t>(f.ownership_changes);
        fo["access_share"] = f.access_share;
        fo["action"] = f.action;
        fo["refusal_reason"] = f.refusal_reason.empty() ? sculpt::core::JsonValue(nullptr) : sculpt::core::JsonValue(f.refusal_reason);
        farr.emplace_back(std::move(fo));
    }

    sculpt::core::JsonObject out;
    out["schema_version"] = 1;
    out["run_id"] = run_id;
    out["findings"] = std::move(farr);

    std::ofstream fj(run_dir / "findings.json", std::ios::trunc);
    if (!fj) {
        std::fprintf(stderr, "Failed to write findings.json\n");
        return 1;
    }
    fj << sculpt::core::dump_json(sculpt::core::JsonValue(std::move(out)), 2) << "\n";

    if (!sarif_out.empty()) {
        sculpt::core::JsonArray results;
        for (const auto& f : findings) {
            results.emplace_back(sculpt::core::JsonObject{
                {"ruleId", f.kind},
                {"level", f.action == "patchable" ? "warning" : "note"},
                {"message", sculpt::core::JsonObject{
                    {"text", f.kind + " in struct " + f.struct_name + " (cache line " + std::to_string(f.cache_line) + ")"}
                }},
                {"locations", sculpt::core::JsonArray{
                    sculpt::core::JsonObject{
                        {"physicalLocation", sculpt::core::JsonObject{
                            {"artifactLocation", sculpt::core::JsonObject{{"uri", f.file}}},
                            {"region", sculpt::core::JsonObject{{"startLine", static_cast<std::int64_t>(f.line > 0 ? f.line : 1)}}}
                        }}
                    }
                }}
            });
        }
        sculpt::core::JsonObject sarif{
            {"$schema", "https://json.schemastore.org/sarif-2.1.0.json"},
            {"version", "2.1.0"},
            {"runs", sculpt::core::JsonArray{
                sculpt::core::JsonObject{
                    {"tool", sculpt::core::JsonObject{
                        {"driver", sculpt::core::JsonObject{
                            {"name", "CacheSculptor"},
                            {"version", "0.1.0"}
                        }}
                    }},
                    {"results", std::move(results)}
                }
            }}
        };
        std::ofstream sf_out(sarif_out, std::ios::trunc);
        if (!sf_out) {
            std::fprintf(stderr, "Failed to write SARIF output\n");
            return 1;
        }
        sf_out << sculpt::core::dump_json(sculpt::core::JsonValue(std::move(sarif)), 2) << "\n";
    }
    return 0;
}

} // namespace sculpt::cli
