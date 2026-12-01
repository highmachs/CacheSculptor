#include "core/json.hpp"
#include "core/topology.hpp"
#include "profiler/backend.hpp"

#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace sculpt::cli {

int cmd_doctor(const std::vector<std::string>& args) {
    std::string json_out;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--json" && i + 1 < args.size()) {
            json_out = args[++i];
        } else {
            std::fprintf(stderr, "Unknown argument to doctor: %s\n", args[i].c_str());
            return 4;
        }
    }

    const auto topo = core::detect_topology();
    const auto power = core::check_ac_power();

    core::JsonObject root;
    root["schema_version"] = 1;

    if (topo) {
        core::JsonObject t;
        t["logical_cpus"] = static_cast<std::int64_t>(topo->cpus.size());
        t["physical_cores"] = static_cast<std::int64_t>(topo->physical_core_count);
        t["p_cores"] = static_cast<std::int64_t>(topo->p_core_count);
        t["e_cores"] = static_cast<std::int64_t>(topo->e_core_count);
        root["topology"] = std::move(t);
    } else {
        root["topology_error"] = topo.error();
    }

    root["ac_power"] = power.has_value();
    if (!power) {
        root["ac_power_error"] = power.error();
    }

    core::JsonObject backends;
    for (const auto& bname : {"sw", "vtune", "uprof", "etw", "perf"}) {
        auto b = profiler::select_backend(bname);
        core::JsonObject bo;
        if (b) {
            const auto cap = (*b)->probe();
            bo["status"] = cap.available ? "available" : "absent";
            bo["field_attribution"] = cap.field_attribution;
            bo["tool_version"] = cap.tool_version;
            bo["reason"] = cap.reason;
        } else {
            bo["status"] = "absent";
            bo["reason"] = b.error().message;
        }
        backends[bname] = std::move(bo);
    }
    root["backends"] = std::move(backends);

    const std::string dumped = core::dump_json(core::JsonValue(std::move(root)), 2);
    if (!json_out.empty()) {
        std::ofstream ofs(json_out, std::ios::trunc);
        if (!ofs) {
            std::fprintf(stderr, "Failed to write %s\n", json_out.c_str());
            return 4;
        }
        ofs << dumped << "\n";
    } else {
        std::printf("%s\n", dumped.c_str());
    }
    return 0;
}

} // namespace sculpt::cli
