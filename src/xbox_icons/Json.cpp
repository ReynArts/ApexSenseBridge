#include "Json.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <stdexcept>

namespace asb::icons {
namespace {

class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}

    Json document() {
        Json value = element();
        space();
        if (at_ != text_.size()) fail();
        return value;
    }

private:
    [[noreturn]] void fail() const { throw std::runtime_error("JSON: unexpected text at " + std::to_string(at_)); }
    void space() { while (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\n' || text_[at_] == '\r' || text_[at_] == '\t')) ++at_; }
    char peek() { space(); if (at_ >= text_.size()) fail(); return text_[at_]; }
    bool take(char c) { if (peek() != c) return false; ++at_; return true; }
    void need(char c) { if (!take(c)) fail(); }
    bool word(std::string_view w) { if (text_.substr(at_, w.size()) != w) return false; at_ += w.size(); return true; }

    Json element() {
        switch (peek()) {
        case '{': {
            ++at_; Json out{Json::Object{}};
            if (take('}')) return out;
            do { peek(); const std::string key = string(); need(':'); out.set(key, element()); } while (take(','));
            need('}'); return out;
        }
        case '[': {
            ++at_; Json::Array out;
            if (take(']')) return Json{std::move(out)};
            do out.push_back(element()); while (take(','));
            need(']'); return Json{std::move(out)};
        }
        case '"': return Json{string()};
        case 't': if (word("true")) return Json{true}; fail();
        case 'f': if (word("false")) return Json{false}; fail();
        case 'n': if (word("null")) return Json{}; fail();
        default: {
            std::int64_t whole = 0; double value = 0; const char* const from = text_.data() + at_; const char* const last = text_.data() + text_.size();
            const auto asWhole = std::from_chars(from, last, whole); const auto any = std::from_chars(from, last, value);
            if (any.ec != std::errc{}) fail();
            at_ += static_cast<std::size_t>(any.ptr - from); return asWhole.ec == std::errc{} && asWhole.ptr == any.ptr ? Json{whole} : Json{value};
        }
        }
    }

    unsigned hex4() {
        unsigned value = 0; if (at_ + 4 > text_.size()) fail();
        const char* from = text_.data() + at_; if (std::from_chars(from, from + 4, value, 16).ptr != from + 4) fail();
        at_ += 4; return value;
    }

    std::string string() {
        if (at_ >= text_.size() || text_[at_++] != '"') fail();
        std::string out;
        while (true) {
            if (at_ >= text_.size()) fail();
            const char c = text_[at_++];
            if (c == '"') return out;
            if (c != '\\') { out += c; continue; }
            if (at_ >= text_.size()) fail();
            switch (const char e = text_[at_++]) {
            case 'n': out += '\n'; break; case 't': out += '\t'; break; case 'r': out += '\r'; break; case 'b': out += '\b'; break; case 'f': out += '\f'; break;
            case 'u': {
                unsigned code = hex4();
                if (code >= 0xD800 && code < 0xDC00 && word("\\u")) code = 0x10000 + ((code - 0xD800) << 10) + (hex4() - 0xDC00);
                if (code < 0x80) out += static_cast<char>(code);
                else if (code < 0x800) { out += static_cast<char>(0xC0 | code >> 6); out += static_cast<char>(0x80 | (code & 63)); }
                else if (code < 0x10000) { out += static_cast<char>(0xE0 | code >> 12); out += static_cast<char>(0x80 | (code >> 6 & 63)); out += static_cast<char>(0x80 | (code & 63)); }
                else { out += static_cast<char>(0xF0 | code >> 18); out += static_cast<char>(0x80 | (code >> 12 & 63)); out += static_cast<char>(0x80 | (code >> 6 & 63)); out += static_cast<char>(0x80 | (code & 63)); }
                break;
            }
            default: out += e;
            }
        }
    }

    std::string_view text_;
    std::size_t at_ = 0;
};

// The shortest digits that give the same number again: never without a point or an exponent.
std::string digits(double value) {
    char text[64]; const double size = std::abs(value); const bool plain = size == 0 || (size >= 1e-4 && size < 1e16);
    std::string out(text, std::to_chars(text, text + sizeof text, value, plain ? std::chars_format::fixed : std::chars_format::scientific).ptr);
    return plain && out.find('.') == std::string::npos ? out + ".0" : out;
}

// Nothing but ASCII.
std::string quoted(std::string_view text) {
    std::string out = "\"";
    for (std::size_t i = 0; i < text.size();) {
        const auto first = static_cast<unsigned char>(text[i]); const std::size_t n = first < 0x80 ? 1 : first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4;
        unsigned code = n == 1 ? first : first & (0x7Fu >> n);
        for (std::size_t k = i + 1; k < std::min(i + n, text.size()); ++k) code = code << 6 | (static_cast<unsigned char>(text[k]) & 63u);
        i += n;
        switch (code) {
        case '"': out += "\\\""; break; case '\\': out += "\\\\"; break; case '\n': out += "\\n"; break; case '\t': out += "\\t"; break; case '\r': out += "\\r"; break; case '\b': out += "\\b"; break; case '\f': out += "\\f"; break;
        default:
            if (code >= 32 && code < 127) out += static_cast<char>(code);
            else if (code < 0x10000) out += std::format("\\u{:04x}", code);
            else out += std::format("\\u{:04x}\\u{:04x}", 0xD800 + ((code - 0x10000) >> 10), 0xDC00 + (code & 0x3FF));
        }
    }
    return out + '"';
}

} // namespace

Json Json::parse(std::string_view text) { return Reader(text).document(); }
bool Json::boolean() const { const auto* v = std::get_if<bool>(&value_); return v && *v; }
double Json::number() const { const auto* v = std::get_if<double>(&value_); const auto* whole = std::get_if<std::int64_t>(&value_); return v ? *v : whole ? static_cast<double>(*whole) : 0; }
const std::string& Json::text() const { static const std::string none; const auto* v = std::get_if<std::string>(&value_); return v ? *v : none; }
const Json::Array& Json::array() const { static const Array none; const auto* v = std::get_if<Array>(&value_); return v ? *v : none; }
const Json::Object& Json::object() const { static const Object none; const auto* v = std::get_if<Object>(&value_); return v ? *v : none; }
const Json& Json::operator[](std::string_view key) const { static const Json none; const auto& o = object(); const auto it = std::ranges::find(o, key, &Object::value_type::first); return it == o.end() ? none : it->second; }

void Json::set(std::string_view key, Json value) {
    if (!std::holds_alternative<Object>(value_)) value_ = Object{};
    auto& o = std::get<Object>(value_); const auto it = std::ranges::find(o, key, &Object::value_type::first);
    if (it == o.end()) o.emplace_back(key, std::move(value)); else it->second = std::move(value);
}

std::string Json::dump() const { std::string out; write(out, 1); return out; }

void Json::write(std::string& out, std::size_t depth) const {
    const auto list = [&](char open, char close, const auto& items, const auto& item) { // one line for each, moved in by one more space
        out += open;
        for (bool first = true; const auto& q : items) { out += std::exchange(first, false) ? "\n" : ",\n"; out.append(depth, ' '); item(q); }
        if (!items.empty()) { out += '\n'; out.append(depth - 1, ' '); }
        out += close;
    };
    if (const auto* whole = std::get_if<std::int64_t>(&value_)) out += std::to_string(*whole);
    else if (const auto* value = std::get_if<double>(&value_)) out += digits(*value);
    else if (const auto* text = std::get_if<std::string>(&value_)) out += quoted(*text);
    else if (const auto* array = std::get_if<Array>(&value_)) list('[', ']', *array, [&](const Json& q) { q.write(out, depth + 1); });
    else if (const auto* object = std::get_if<Object>(&value_)) list('{', '}', *object, [&](const auto& q) { out += quoted(q.first) + ": "; q.second.write(out, depth + 1); });
    else out += isNull() ? "null" : boolean() ? "true" : "false";
}

} // namespace asb::icons
