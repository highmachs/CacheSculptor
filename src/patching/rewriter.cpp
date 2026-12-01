#include "patching/patching.hpp"

#include <sstream>

namespace sculpt::patching {

std::expected<std::string, std::string> rewrite_struct_source(
    const std::string& source_text,
    const PatchPlan& plan) {
    if (plan.operations.empty()) {
        return std::unexpected("Empty patch plan");
    }

    std::string out = source_text;
    for (const auto& op : plan.operations) {
        if (op.op == "align_field") {
            const std::string align_attr = "alignas(" + std::to_string(op.alignment) + ") ";
            for (const auto& field : op.fields) {
                std::istringstream iss(out);
                std::ostringstream oss;
                std::string line;
                bool replaced = false;
                while (std::getline(iss, line)) {
                    if (!replaced && line.find(field) != std::string::npos &&
                        line.find("alignas(") == std::string::npos &&
                        line.find(';') != std::string::npos) {
                        const std::size_t first_non_ws = line.find_first_not_of(" \t");
                        if (first_non_ws != std::string::npos) {
                            line.insert(first_non_ws, align_attr);
                            replaced = true;
                        }
                    }
                    oss << line << "\n";
                }
                if (!replaced) {
                    return std::unexpected("Field not found for align_field: " + field);
                }
                out = oss.str();
            }
        } else {
            return std::unexpected("Unsupported rewrite op in direct source rewriter: " + op.op);
        }
    }
    return out;
}

} // namespace sculpt::patching
