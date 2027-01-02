#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace asb::icons {

// Just enough to read known.json and games.json, and to write known.json.
class Json {
public:
    using Array = std::vector<Json>;
    using Object = std::vector<std::pair<std::string, Json>>; // in the order of the file, so that it is written back in the same one

    Json() = default;
    explicit Json(std::variant<std::nullptr_t, bool, std::int64_t, double, std::string, Array, Object> value) : value_(std::move(value)) {}

    [[nodiscard]] static Json parse(std::string_view text); // throws std::runtime_error
    [[nodiscard]] std::string dump() const;                // indented by one space a level

    [[nodiscard]] bool isNull() const { return std::holds_alternative<std::nullptr_t>(value_); }
    [[nodiscard]] bool boolean() const;     // false for anything but true
    [[nodiscard]] double number() const;    // 0 for anything but a number
    [[nodiscard]] const std::string& text() const; // empty for anything but a text
    [[nodiscard]] const Array& array() const;      // empty for anything but a list
    [[nodiscard]] const Object& object() const;    // empty for anything but an object
    [[nodiscard]] const Json& operator[](std::string_view key) const; // null when it is not there
    void set(std::string_view key, Json value); // of an object: in the place of the old value, or as the last one

private:
    void write(std::string& out, std::size_t depth) const;

    std::variant<std::nullptr_t, bool, std::int64_t, double, std::string, Array, Object> value_ = nullptr; // 1 and 1.0 stay what they are
};

} // namespace asb::icons
