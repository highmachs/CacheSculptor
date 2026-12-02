#include "patching/patching.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <vector>

namespace sculpt::patching {

namespace {

std::string trim(const std::string& s) {
    std::size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    std::size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

struct StructSpan {
    std::size_t start_line{0};
    std::size_t end_line{0};
    std::vector<std::string> lines;
};

bool find_struct_block(const std::string& src, const std::string& struct_name, StructSpan& out) {
    std::istringstream iss(src);
    std::string line;
    out.lines.clear();
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        out.lines.push_back(line);
    }

    const std::string p1 = "struct " + struct_name;
    const std::string p2 = "class " + struct_name;
    bool found_start = false;
    int brace_depth = 0;

    for (std::size_t i = 0; i < out.lines.size(); ++i) {
        const std::string t = trim(out.lines[i]);
        if (!found_start) {
            auto match_kw = [&](const std::string& kw) {
                if (t.rfind(kw, 0) != 0) return false;
                if (t.size() == kw.size()) return true;
                const char next = t[kw.size()];
                return next == ' ' || next == '{' || next == '\t' || next == ':';
            };
            if (match_kw(p1) || match_kw(p2)) {
                found_start = true;
                out.start_line = i;
                for (char ch : out.lines[i]) {
                    if (ch == '{') ++brace_depth;
                    else if (ch == '}') --brace_depth;
                }
                if (brace_depth == 0 && out.lines[i].find("};") != std::string::npos) {
                    out.end_line = i;
                    return true;
                }
            }
        } else {
            for (char ch : out.lines[i]) {
                if (ch == '{') ++brace_depth;
                else if (ch == '}') --brace_depth;
            }
            if (brace_depth <= 0 && out.lines[i].find('}') != std::string::npos) {
                out.end_line = i;
                return true;
            }
        }
    }
    return false;
}

struct ParsedMember {
    std::string raw_line;
    std::string type_str;
    std::string name;
};

std::vector<ParsedMember> parse_members(const StructSpan& span) {
    std::vector<ParsedMember> members;
    for (std::size_t i = span.start_line + 1; i < span.end_line; ++i) {
        std::string t = trim(span.lines[i]);
        if (t.empty() || t.rfind("//", 0) == 0 || t.rfind('#', 0) == 0) continue;
        if (t == "public:" || t == "private:" || t == "protected:") continue;
        if (t.find(';') == std::string::npos) continue;
        // Skip methods
        if (t.find('(') != std::string::npos && t.find('{') == std::string::npos) continue;

        // Strip trailing comment and ';'
        auto semi = t.find(';');
        std::string decl = trim(t.substr(0, semi));
        // Strip default initializer { ... } or = ...
        auto eq = decl.find('=');
        if (eq != std::string::npos) decl = trim(decl.substr(0, eq));
        auto brace = decl.find('{');
        if (brace != std::string::npos) decl = trim(decl.substr(0, brace));

        // Strip alignas(...)
        while (decl.rfind("alignas(", 0) == 0) {
            auto cp = decl.find(')');
            if (cp == std::string::npos) break;
            decl = trim(decl.substr(cp + 1));
        }

        // Handle array suffix [N]
        std::string array_suffix;
        auto lb = decl.find('[');
        if (lb != std::string::npos) {
            array_suffix = decl.substr(lb);
            decl = trim(decl.substr(0, lb));
        }

        auto sp = decl.rfind(' ');
        if (sp == std::string::npos) continue;
        std::string ftype = trim(decl.substr(0, sp));
        std::string fname = trim(decl.substr(sp + 1));
        if (fname.empty()) continue;

        members.push_back(ParsedMember{span.lines[i], ftype + array_suffix, fname});
    }
    return members;
}

std::string join_lines(const std::vector<std::string>& lines) {
    std::ostringstream oss;
    for (const auto& l : lines) {
        oss << l << "\n";
    }
    return oss.str();
}

} // namespace

std::expected<std::string, std::string> rewrite_struct_source(
    const std::string& source_text,
    const PatchPlan& plan) {
    if (plan.operations.empty()) {
        return std::unexpected("Empty patch plan");
    }

    std::string out = source_text;
    for (const auto& op : plan.operations) {
        if (op.op == "align_field") {
            if (op.alignment != 64 && op.alignment != 128) {
                return std::unexpected("Invalid alignment for align_field: " + std::to_string(op.alignment));
            }
            const std::string align_attr = "alignas(" + std::to_string(op.alignment) + ") ";
            StructSpan span;
            const bool has_span = !plan.target_struct.empty() && find_struct_block(out, plan.target_struct, span);

            for (const auto& field : op.fields) {
                std::istringstream iss(out);
                std::ostringstream oss;
                std::string line;
                std::size_t lineno = 0;
                bool replaced = false;
                while (std::getline(iss, line)) {
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    const bool in_scope = !has_span || (lineno > span.start_line && lineno < span.end_line);
                    if (!replaced && in_scope && line.find(field) != std::string::npos &&
                        line.find("alignas(") == std::string::npos &&
                        line.find(';') != std::string::npos) {
                        const std::size_t first_non_ws = line.find_first_not_of(" \t");
                        if (first_non_ws != std::string::npos) {
                            line.insert(first_non_ws, align_attr);
                            replaced = true;
                        }
                    }
                    oss << line << "\n";
                    ++lineno;
                }
                if (!replaced) {
                    return std::unexpected("Field not found for align_field: " + field);
                }
                out = oss.str();
                if (has_span) {
                    find_struct_block(out, plan.target_struct, span);
                }
            }
        } else if (op.op == "split_hot_cold") {
            if (plan.target_struct.empty()) {
                return std::unexpected("split_hot_cold requires target_struct");
            }
            StructSpan span;
            if (!find_struct_block(out, plan.target_struct, span)) {
                return std::unexpected("Target struct not found for split_hot_cold: " + plan.target_struct);
            }
            const auto members = parse_members(span);
            if (members.empty()) {
                return std::unexpected("No members parsed for split_hot_cold: " + plan.target_struct);
            }

            std::vector<std::string> hot_lines;
            std::vector<std::string> cold_lines;
            for (const auto& m : members) {
                if (std::find(op.fields.begin(), op.fields.end(), m.name) != op.fields.end()) {
                    hot_lines.push_back(m.raw_line);
                } else {
                    cold_lines.push_back(m.raw_line);
                }
            }
            if (hot_lines.empty()) {
                return std::unexpected("None of the specified hot fields matched in " + plan.target_struct);
            }

            std::vector<std::string> generated;
            generated.push_back("struct " + plan.target_struct + "Hot {");
            for (const auto& hl : hot_lines) generated.push_back(hl);
            generated.push_back("};");
            generated.push_back("");
            generated.push_back("struct " + plan.target_struct + "Cold {");
            for (const auto& cl : cold_lines) generated.push_back(cl);
            generated.push_back("};");
            generated.push_back("");

            span.lines.insert(span.lines.begin() + static_cast<std::ptrdiff_t>(span.start_line),
                              generated.begin(), generated.end());
            out = join_lines(span.lines);
        } else if (op.op == "aos_to_soa") {
            if (plan.target_struct.empty()) {
                return std::unexpected("aos_to_soa requires target_struct");
            }
            StructSpan span;
            if (!find_struct_block(out, plan.target_struct, span)) {
                return std::unexpected("Target struct not found for aos_to_soa: " + plan.target_struct);
            }
            const auto members = parse_members(span);
            if (members.empty()) {
                return std::unexpected("No members parsed for aos_to_soa: " + plan.target_struct);
            }

            std::vector<std::string> generated;
            if (out.find("#include <vector>") == std::string::npos) {
                generated.push_back("#include <vector>");
            }
            generated.push_back("struct " + plan.target_struct + "SoA {");
            for (const auto& m : members) {
                if (m.type_str.find('[') != std::string::npos) {
                    return std::unexpected("Array member not supported directly in SoA vectorization: " + m.name);
                }
                generated.push_back("    std::vector<" + m.type_str + "> " + m.name + ";");
            }
            generated.push_back("};");
            generated.push_back("");

            span.lines.insert(span.lines.begin() + static_cast<std::ptrdiff_t>(span.start_line),
                              generated.begin(), generated.end());
            out = join_lines(span.lines);
        } else {
            return std::unexpected("Unsupported rewrite op: " + op.op);
        }
    }
    return out;
}

} // namespace sculpt::patching
