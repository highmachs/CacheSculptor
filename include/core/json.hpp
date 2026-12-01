#pragma once

#include <cstdint>
#include <expected>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace sculpt::core {

struct JsonValue;
using JsonArray = std::vector<JsonValue>;
using JsonObject = std::map<std::string, JsonValue, std::less<>>;

struct JsonValue {
    using Variant = std::variant<std::nullptr_t, bool, std::int64_t, double, std::string, JsonArray, JsonObject>;
    Variant data{nullptr};

    JsonValue() = default;
    JsonValue(std::nullptr_t) : data(nullptr) {}
    JsonValue(bool b) : data(b) {}
    JsonValue(int i) : data(static_cast<std::int64_t>(i)) {}
    JsonValue(std::int64_t i) : data(i) {}
    JsonValue(std::uint64_t u) : data(static_cast<std::int64_t>(u)) {}
    JsonValue(double d) : data(d) {}
    JsonValue(const char* s) : data(std::string(s)) {}
    JsonValue(std::string s) : data(std::move(s)) {}
    JsonValue(JsonArray a) : data(std::move(a)) {}
    JsonValue(JsonObject o) : data(std::move(o)) {}

    bool is_null() const noexcept { return std::holds_alternative<std::nullptr_t>(data); }
    bool is_bool() const noexcept { return std::holds_alternative<bool>(data); }
    bool is_int() const noexcept { return std::holds_alternative<std::int64_t>(data); }
    bool is_double() const noexcept { return std::holds_alternative<double>(data); }
    bool is_string() const noexcept { return std::holds_alternative<std::string>(data); }
    bool is_array() const noexcept { return std::holds_alternative<JsonArray>(data); }
    bool is_object() const noexcept { return std::holds_alternative<JsonObject>(data); }

    const JsonObject* as_object() const noexcept { return std::get_if<JsonObject>(&data); }
    const JsonArray* as_array() const noexcept { return std::get_if<JsonArray>(&data); }
    const std::string* as_string() const noexcept { return std::get_if<std::string>(&data); }
    std::optional<std::int64_t> as_int() const noexcept {
        if (auto* p = std::get_if<std::int64_t>(&data)) return *p;
        return std::nullopt;
    }
    std::optional<double> as_number() const noexcept {
        if (auto* p = std::get_if<double>(&data)) return *p;
        if (auto* p = std::get_if<std::int64_t>(&data)) return static_cast<double>(*p);
        return std::nullopt;
    }
    std::optional<bool> as_bool() const noexcept {
        if (auto* p = std::get_if<bool>(&data)) return *p;
        return std::nullopt;
    }
};

std::expected<JsonValue, std::string> parse_json(std::string_view input);
std::string dump_json(const JsonValue& val, int indent = 2);

std::expected<void, std::string> validate_required_and_known_keys(
    const JsonObject& obj,
    const std::vector<std::string_view>& required,
    const std::vector<std::string_view>& allowed);

} // namespace sculpt::core
