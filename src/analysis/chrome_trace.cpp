#include "analysis/chrome_trace.hpp"

#include <fstream>
#include <iomanip>
#include <sstream>

namespace sculpt::analysis {

namespace {

const char* event_name(sculpt::core::EventKind k) noexcept {
    switch (k) {
        case sculpt::core::EventKind::HW_HITM_LOCAL: return "HW_HITM_LOCAL";
        case sculpt::core::EventKind::HW_HITM_REMOTE: return "HW_HITM_REMOTE";
        case sculpt::core::EventKind::HW_LLC_MISS: return "HW_LLC_MISS";
        case sculpt::core::EventKind::HW_L1D_MISS: return "HW_L1D_MISS";
        case sculpt::core::EventKind::SW_WRITE_WRITE_CONTENTION: return "SW_WW_CONTENTION";
        case sculpt::core::EventKind::SW_READ_WRITE_CONTENTION: return "SW_RW_CONTENTION";
        case sculpt::core::EventKind::SW_LOAD: return "SW_LOAD";
        case sculpt::core::EventKind::SW_STORE: return "SW_STORE";
    }
    return "UNKNOWN";
}

} // namespace

std::expected<void, std::string> export_chrome_trace(
    const std::vector<sculpt::core::Sample>& samples,
    const std::filesystem::path& out_path) {

    std::ofstream ofs(out_path, std::ios::trunc);
    if (!ofs) {
        return std::unexpected("Failed to open Chrome trace output: " + out_path.string());
    }

    ofs << "{\"traceEvents\":[";
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto& s = samples[i];
        if (i > 0) ofs << ",";
        const double ts_us = static_cast<double>(s.timestamp_ns) / 1000.0;
        ofs << "{\"name\":\"" << event_name(s.event_kind) << "\""
            << ",\"cat\":\"memory\""
            << ",\"ph\":\"i\""
            << ",\"s\":\"t\""
            << ",\"ts\":" << std::fixed << std::setprecision(3) << ts_us
            << ",\"pid\":" << s.pid
            << ",\"tid\":" << s.tid
            << ",\"args\":{\"addr\":\"0x" << std::hex << s.data_address << std::dec << "\""
            << ",\"size\":" << static_cast<unsigned>(s.access_size)
            << ",\"cpu\":" << s.cpu_id
            << ",\"weight\":" << s.weight << "}}";
    }
    ofs << "]}\n";
    if (!ofs) {
        return std::unexpected("Failed to write Chrome trace output");
    }
    return {};
}

} // namespace sculpt::analysis
