#include "core/json.hpp"
#include "core/sha256.hpp"
#include "core/topology.hpp"
#include "profiler/backend.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#endif

namespace sculpt::cli {

namespace {

std::string expand_env_vars(std::string s) {
    for (const char* var : {"USERPROFILE", "LOCALAPPDATA"}) {
        const std::string token = std::string("${") + var + "}";
        if (const char* val = std::getenv(var)) {
            std::string rep(val);
            for (char& ch : rep) {
                if (ch == '\\') ch = '/';
            }
            std::size_t pos = 0;
            while ((pos = s.find(token, pos)) != std::string::npos) {
                s.replace(pos, token.size(), rep);
                pos += rep.size();
            }
        }
    }
    return s;
}

std::filesystem::path find_trial_target() {
    std::vector<std::filesystem::path> candidates;
#ifdef _WIN32
    candidates.push_back("build/windows-clang23-trace/fs_adjacent.exe");
    char exe_buf[MAX_PATH]{};
    if (GetModuleFileNameA(nullptr, exe_buf, MAX_PATH) > 0) {
        const auto exe_dir = std::filesystem::path(exe_buf).parent_path();
        candidates.push_back(exe_dir / "fs_adjacent.exe");
    }
    candidates.push_back("build/windows-clang23-release/fs_adjacent.exe");
#else
    candidates.push_back("build/wsl-sw-sim/fs_adjacent");
    candidates.push_back("build/linux-perf/fs_adjacent");
#endif
    for (const auto& p : candidates) {
        if (std::filesystem::exists(p)) {
            return p;
        }
    }
    return {};
}

bool probe_tcp_loopback(std::uint16_t port) {
#ifdef _WIN32
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        return false;
    }
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        WSACleanup();
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    u_long nonblock = 1;
    ioctlsocket(s, FIONBIO, &nonblock);
    int res = connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    bool connected = (res == 0);
    if (!connected && WSAGetLastError() == WSAEWOULDBLOCK) {
        fd_set wfds{};
        FD_ZERO(&wfds);
        FD_SET(s, &wfds);
        timeval tv{0, 200000}; // 200ms
        if (select(0, nullptr, &wfds, nullptr, &tv) > 0) {
            int err = 0;
            int len = sizeof(err);
            getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len);
            connected = (err == 0);
        }
    }
    closesocket(s);
    WSACleanup();
    return connected;
#else
    (void)port;
    return false;
#endif
}

std::string probe_gpu_name() {
#ifdef _WIN32
    FILE* pipe = _popen("nvidia-smi --query-gpu=name --format=csv,noheader 2>nul", "r");
#else
    FILE* pipe = popen("nvidia-smi --query-gpu=name --format=csv,noheader 2>/dev/null", "r");
#endif
    if (!pipe) return {};
    char buf[256]{};
    std::string out;
    if (std::fgets(buf, sizeof(buf), pipe)) {
        out = buf;
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) {
            out.pop_back();
        }
    }
#ifdef _WIN32
    _pclose(pipe);
#else
    pclose(pipe);
#endif
    return out;
}

} // namespace

int cmd_doctor(const std::vector<std::string>& args) {
    std::string json_out;
    std::filesystem::path lock_path = "toolchain.lock.json";
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--json" && i + 1 < args.size()) {
            json_out = args[++i];
        } else if (args[i] == "--lock" && i + 1 < args.size()) {
            lock_path = args[++i];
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

    // Check toolchain.lock.json
    bool toolchain_ok = true;
    core::JsonArray tool_checks;
    if (std::filesystem::exists(lock_path)) {
        std::ifstream ifs(lock_path);
        std::ostringstream ss;
        ss << ifs.rdbuf();
        auto parsed = core::parse_json(ss.str());
        if (!parsed || !parsed->as_object()) {
            toolchain_ok = false;
            root["toolchain_error"] = "Invalid toolchain.lock.json";
        } else {
            const auto* obj = parsed->as_object();
            if (auto it = obj->find("tools"); it != obj->end() && it->second.as_array()) {
                for (const auto& item : *it->second.as_array()) {
                    const auto* to = item.as_object();
                    if (!to) continue;
                    core::JsonObject tc;
                    const std::string tname = to->count("name") && to->at("name").as_string()
                        ? *to->at("name").as_string() : "unknown";
                    const std::string raw_tpath = to->count("path") && to->at("path").as_string()
                        ? *to->at("path").as_string() : "";
                    const std::string tpath = expand_env_vars(raw_tpath);
                    const std::string expected_sha = to->count("sha256") && to->at("sha256").as_string()
                        ? *to->at("sha256").as_string() : "";
                    tc["name"] = tname;
                    tc["path"] = raw_tpath;
                    if (tpath.empty() || !std::filesystem::exists(tpath)) {
                        tc["status"] = "missing";
                        toolchain_ok = false;
                    } else {
                        auto actual = core::sha256_file(tpath);
                        if (!actual) {
                            tc["status"] = "error";
                            tc["error"] = actual.error();
                            toolchain_ok = false;
                        } else if (!expected_sha.empty() && *actual != expected_sha) {
                            tc["status"] = "drift";
                            tc["expected_sha256"] = expected_sha;
                            tc["actual_sha256"] = *actual;
                            toolchain_ok = false;
                        } else {
                            tc["status"] = "ok";
                            tc["sha256"] = *actual;
                        }
                    }
                    tool_checks.emplace_back(std::move(tc));
                }
            }
        }
    } else {
        toolchain_ok = false;
        root["toolchain_error"] = "toolchain.lock.json not found";
    }
    root["toolchain_ok"] = toolchain_ok;
    root["toolchain"] = std::move(tool_checks);

    // Probe backends + 2s trial collection
    const auto trial_target = find_trial_target();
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

            if (cap.available && !trial_target.empty()) {
                const auto trial_dir = std::filesystem::temp_directory_path() /
                    ("sculpt_doctor_trial_" + std::string(bname));
                std::error_code ec;
                std::filesystem::remove_all(trial_dir, ec);
                const auto t0 = std::chrono::steady_clock::now();
                profiler::CollectRequest req{trial_target, {"--warmup", "100", "--ops", "1000"}, trial_dir};
                auto cres = (*b)->collect(req);
                const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - t0).count();
                bo["trial_ms"] = static_cast<std::int64_t>(ms);
                if (cres) {
                    bo["trial_status"] = "passed";
                } else {
                    bo["status"] = "blocked";
                    bo["trial_status"] = "failed";
                    bo["reason"] = cres.error().message;
                }
                std::filesystem::remove_all(trial_dir, ec);
            }
        } else {
            bo["status"] = "absent";
            bo["reason"] = b.error().message;
        }
        backends[bname] = std::move(bo);
    }
    root["backends"] = std::move(backends);

    // Probe GPU and llama-server (127.0.0.1:8080) without running any GPU workload
    const std::string gpu_name = probe_gpu_name();
    core::JsonObject gpu_obj;
    gpu_obj["status"] = gpu_name.empty() ? "absent" : "available";
    if (!gpu_name.empty()) gpu_obj["name"] = gpu_name;
    root["gpu"] = std::move(gpu_obj);

    core::JsonObject llm_obj;
    llm_obj["endpoint"] = "127.0.0.1:8080";
    llm_obj["status"] = probe_tcp_loopback(8080) ? "available" : "absent";
    root["llama_server"] = std::move(llm_obj);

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
    return toolchain_ok ? 0 : 3;
}

} // namespace sculpt::cli
