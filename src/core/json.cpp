#include "core/json.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace sculpt::core {

namespace {

class Parser {
public:
    explicit Parser(std::string_view s) : s_(s) {}

    std::expected<JsonValue, std::string> parse() {
        skip_ws();
        auto v = parse_value();
        if (!v) return v;
        skip_ws();
        if (pos_ != s_.size()) {
            return std::unexpected("Trailing characters after JSON value");
        }
        return v;
    }

private:
    std::string_view s_;
    std::size_t pos_{0};

    void skip_ws() noexcept {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) {
            ++pos_;
        }
    }

    char peek() const noexcept { return pos_ < s_.size() ? s_[pos_] : '\0'; }

    std::expected<JsonValue, std::string> parse_value() {
        skip_ws();
        if (pos_ >= s_.size()) return std::unexpected("Unexpected end of JSON");
        const char c = peek();
        if (c == '{') return parse_object();
        if (c == '[') return parse_array();
        if (c == '"') {
            auto str = parse_string();
            if (!str) return std::unexpected(str.error());
            return JsonValue(std::move(*str));
        }
        if (c == 't') return parse_literal("true", JsonValue(true));
        if (c == 'f') return parse_literal("false", JsonValue(false));
        if (c == 'n') return parse_literal("null", JsonValue(nullptr));
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) return parse_number();
        return std::unexpected(std::string("Unexpected character in JSON: ") + c);
    }

    std::expected<JsonValue, std::string> parse_literal(std::string_view lit, JsonValue val) {
        if (s_.substr(pos_, lit.size()) == lit) {
            pos_ += lit.size();
            return val;
        }
        return std::unexpected("Invalid literal");
    }

    std::expected<std::string, std::string> parse_string() {
        if (peek() != '"') return std::unexpected("Expected '\"'");
        ++pos_;
        std::string out;
        while (pos_ < s_.size()) {
            const char c = s_[pos_++];
            if (c == '"') return out;
            if (c == '\\') {
                if (pos_ >= s_.size()) return std::unexpected("Unterminated escape");
                const char esc = s_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    default: return std::unexpected("Unsupported escape sequence");
                }
            } else {
                out.push_back(c);
            }
        }
        return std::unexpected("Unterminated string");
    }

    std::expected<JsonValue, std::string> parse_number() {
        const std::size_t start = pos_;
        if (s_[pos_] == '-') ++pos_;
        while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        bool is_float = false;
        if (pos_ < s_.size() && s_[pos_] == '.') {
            is_float = true;
            ++pos_;
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            is_float = true;
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        }
        const std::string_view tok = s_.substr(start, pos_ - start);
        if (is_float) {
            std::string tmp(tok);
            char* endptr = nullptr;
            const double d = std::strtod(tmp.c_str(), &endptr);
            if (!endptr || endptr != tmp.c_str() + tmp.size()) {
                return std::unexpected("Invalid float");
            }
            return JsonValue(d);
        }
        std::int64_t i = 0;
        auto [ptr, ec] = std::from_chars(tok.data(), tok.data() + tok.size(), i);
        if (ec != std::errc{} || ptr != tok.data() + tok.size()) {
            return std::unexpected("Invalid integer");
        }
        return JsonValue(i);
    }

    std::expected<JsonValue, std::string> parse_array() {
        ++pos_; // '['
        JsonArray arr;
        skip_ws();
        if (peek() == ']') {
            ++pos_;
            return JsonValue(std::move(arr));
        }
        while (true) {
            auto v = parse_value();
            if (!v) return v;
            arr.push_back(std::move(*v));
            skip_ws();
            if (peek() == ']') {
                ++pos_;
                return JsonValue(std::move(arr));
            }
            if (peek() != ',') return std::unexpected("Expected ',' or ']' in array");
            ++pos_;
        }
    }

    std::expected<JsonValue, std::string> parse_object() {
        ++pos_; // '{'
        JsonObject obj;
        skip_ws();
        if (peek() == '}') {
            ++pos_;
            return JsonValue(std::move(obj));
        }
        while (true) {
            skip_ws();
            auto key = parse_string();
            if (!key) return std::unexpected(key.error());
            skip_ws();
            if (peek() != ':') return std::unexpected("Expected ':' in object");
            ++pos_;
            auto val = parse_value();
            if (!val) return val;
            obj.insert_or_assign(std::move(*key), std::move(*val));
            skip_ws();
            if (peek() == '}') {
                ++pos_;
                return JsonValue(std::move(obj));
            }
            if (peek() != ',') return std::unexpected("Expected ',' or '}' in object");
            ++pos_;
        }
    }
};

void escape_string(std::string_view s, std::string& out) {
    out.push_back('"');
    for (const char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out.push_back(c); break;
        }
    }
    out.push_back('"');
}

void dump_impl(const JsonValue& v, std::string& out, int indent, int depth) {
    if (v.is_null()) {
        out += "null";
    } else if (auto b = v.as_bool()) {
        out += (*b ? "true" : "false");
    } else if (auto i = v.as_int()) {
        out += std::to_string(*i);
    } else if (v.is_double()) {
        std::ostringstream oss;
        oss << std::setprecision(15) << *v.as_number();
        out += oss.str();
    } else if (auto* s = v.as_string()) {
        escape_string(*s, out);
    } else if (auto* arr = v.as_array()) {
        if (arr->empty()) {
            out += "[]";
            return;
        }
        out.push_back('[');
        for (std::size_t idx = 0; idx < arr->size(); ++idx) {
            if (idx > 0) out.push_back(',');
            if (indent > 0) {
                out.push_back('\n');
                out.append(static_cast<std::size_t>((depth + 1) * indent), ' ');
            }
            dump_impl((*arr)[idx], out, indent, depth + 1);
        }
        if (indent > 0) {
            out.push_back('\n');
            out.append(static_cast<std::size_t>(depth * indent), ' ');
        }
        out.push_back(']');
    } else if (auto* obj = v.as_object()) {
        if (obj->empty()) {
            out += "{}";
            return;
        }
        out.push_back('{');
        bool first = true;
        for (const auto& [k, val] : *obj) {
            if (!first) out.push_back(',');
            first = false;
            if (indent > 0) {
                out.push_back('\n');
                out.append(static_cast<std::size_t>((depth + 1) * indent), ' ');
            }
            escape_string(k, out);
            out += (indent > 0 ? ": " : ":");
            dump_impl(val, out, indent, depth + 1);
        }
        if (indent > 0) {
            out.push_back('\n');
            out.append(static_cast<std::size_t>(depth * indent), ' ');
        }
        out.push_back('}');
    }
}

} // namespace

std::expected<JsonValue, std::string> parse_json(std::string_view input) {
    Parser p(input);
    return p.parse();
}

std::string dump_json(const JsonValue& val, int indent) {
    std::string out;
    dump_impl(val, out, indent, 0);
    return out;
}

std::expected<void, std::string> validate_required_and_known_keys(
    const JsonObject& obj,
    const std::vector<std::string_view>& required,
    const std::vector<std::string_view>& allowed) {
    for (const auto req : required) {
        if (obj.find(req) == obj.end()) {
            return std::unexpected(std::string("Missing required key: ") + std::string(req));
        }
    }
    for (const auto& [k, _] : obj) {
        const bool is_req = std::ranges::find(required, std::string_view(k)) != required.end();
        const bool is_all = std::ranges::find(allowed, std::string_view(k)) != allowed.end();
        if (!is_req && !is_all) {
            return std::unexpected(std::string("Unknown key: ") + k);
        }
    }
    return {};
}

} // namespace sculpt::core
