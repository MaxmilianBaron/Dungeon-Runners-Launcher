#include "aardvark_manifest/json.h"

#include <charconv>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace aardvark::manifest {
namespace {

using CodePoint = std::uint32_t;
constexpr std::size_t maximum_supported_depth = 512;

void validate_depth_limit(std::size_t maximum_depth) {
    if (maximum_depth > maximum_supported_depth)
        throw std::invalid_argument("JSON depth limit cannot exceed 512.");
}

void append_utf8(std::string& output, CodePoint value) {
    if (value <= 0x7f) {
        output.push_back(static_cast<char>(value));
    } else if (value <= 0x7ff) {
        output.push_back(static_cast<char>(0xc0 | (value >> 6)));
        output.push_back(static_cast<char>(0x80 | (value & 0x3f)));
    } else {
        if (value <= 0xffff) {
            output.push_back(static_cast<char>(0xe0 | (value >> 12)));
        } else {
            output.push_back(static_cast<char>(0xf0 | (value >> 18)));
            output.push_back(static_cast<char>(0x80 | ((value >> 12) & 0x3f)));
        }
        output.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | (value & 0x3f)));
    }
}

std::size_t utf8_size(std::string_view text, std::size_t offset) {
    const auto lead = static_cast<unsigned char>(text[offset]);
    if (lead < 0x80) return 1;
    if (lead < 0xc2 || lead > 0xf4) throw ParseError(offset, "Invalid UTF-8");
    const std::size_t count = lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
    if (text.size() - offset < count) throw ParseError(offset, "Truncated UTF-8");
    CodePoint code = lead & (0x7f >> count);
    for (std::size_t index = 1; index < count; ++index) {
        const auto next = static_cast<unsigned char>(text[offset + index]);
        if ((next & 0xc0) != 0x80) throw ParseError(offset + index, "Invalid UTF-8");
        code = (code << 6) | (next & 0x3f);
    }
    const CodePoint minimum = count == 2 ? 0x80 : count == 3 ? 0x800 : 0x10000;
    if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
        throw ParseError(offset, "Invalid Unicode code point");
    return count;
}

class Reader {
public:
    Reader(std::string_view text, std::size_t maximum_depth) : text_(text), maximum_depth_(maximum_depth) {}

    Value document() {
        if (text_.size() >= 3 && text_.substr(0, 3) == "\xef\xbb\xbf") offset_ = 3;
        auto result = value(0);
        space();
        if (offset_ != text_.size()) fail("Trailing characters");
        return result;
    }

private:
    std::string_view text_;
    std::size_t maximum_depth_;
    std::size_t offset_ = 0;

    [[noreturn]] void fail(const char* message) const { throw ParseError(offset_, message); }
    char peek() const { return offset_ < text_.size() ? text_[offset_] : '\0'; }
    static bool digit(char value) { return value >= '0' && value <= '9'; }
    bool consume(char value) {
        if (offset_ == text_.size() || text_[offset_] != value) return false;
        ++offset_;
        return true;
    }

    void space() {
        while (offset_ < text_.size()) {
            const char current = text_[offset_];
            if (current != ' ' && current != '\t' && current != '\n' && current != '\r') return;
            ++offset_;
        }
    }

    void literal(std::string_view token) {
        if (text_.substr(offset_, token.size()) != token) fail("Invalid literal");
        offset_ += token.size();
    }

    CodePoint hex_word() {
        CodePoint code = 0;
        for (unsigned index = 0; index < 4; ++index) {
            const char current = peek();
            if (digit(current)) code = (code << 4) | (current - '0');
            else if (current >= 'a' && current <= 'f') code = (code << 4) | (current - 'a' + 10);
            else if (current >= 'A' && current <= 'F') code = (code << 4) | (current - 'A' + 10);
            else fail("Invalid Unicode escape");
            ++offset_;
        }
        return code;
    }

    CodePoint unicode() {
        const auto high = hex_word();
        if (high < 0xd800 || high > 0xdfff) return high;
        if (high > 0xdbff || !consume('\\') || !consume('u')) fail("Unpaired Unicode surrogate");
        const auto low = hex_word();
        if (low < 0xdc00 || low > 0xdfff) fail("Unpaired Unicode surrogate");
        return 0x10000 + ((high - 0xd800) << 10) + (low - 0xdc00);
    }

    std::string string() {
        if (!consume('"')) fail("Expected a string");
        std::string result;
        while (!consume('"')) {
            if (offset_ == text_.size()) fail("Unterminated string");
            if (!consume('\\')) {
                if (static_cast<unsigned char>(peek()) < 0x20) fail("Unescaped control character");
                const auto count = utf8_size(text_, offset_);
                result.append(text_.substr(offset_, count));
                offset_ += count;
                continue;
            }
            const char escape = peek();
            if (offset_ == text_.size()) fail("Truncated escape");
            ++offset_;
            switch (escape) {
            case '"': case '\\': case '/': result.push_back(escape); break;
            case 'b': result.push_back('\b'); break;
            case 'f': result.push_back('\f'); break;
            case 'n': result.push_back('\n'); break;
            case 'r': result.push_back('\r'); break;
            case 't': result.push_back('\t'); break;
            case 'u': append_utf8(result, unicode()); break;
            default: fail("Invalid escape");
            }
        }
        return result;
    }

    void digits() {
        if (!digit(peek())) fail("Expected a digit");
        do { ++offset_; } while (digit(peek()));
    }

    Value number() {
        const auto start = offset_;
        const bool negative = consume('-');
        if (!consume('0')) digits();
        const bool fraction = consume('.');
        if (fraction) digits();
        const bool exponent = consume('e') || consume('E');
        if (exponent) {
            if (!consume('+')) consume('-');
            digits();
        }
        const auto token = text_.substr(start, offset_ - start);
        const char* end = token.data() + token.size();
        if (!fraction && !exponent) {
            if (negative) {
                std::int64_t signed_value = 0;
                if (std::from_chars(token.data(), end, signed_value).ec == std::errc{}) return signed_value;
            } else {
                std::uint64_t unsigned_value = 0;
                if (std::from_chars(token.data(), end, unsigned_value).ec == std::errc{}) return unsigned_value;
            }
            fail("Integer exceeds 64 bits");
        }
        std::istringstream stream{std::string(token)};
        stream.imbue(std::locale::classic());
        double floating = 0;
        if (!(stream >> floating) || !std::isfinite(floating)) fail("Floating-point number is out of range");
        return floating;
    }

    Value array(std::size_t depth) {
        Value::Array items;
        space();
        if (consume(']')) return items;
        do {
            items.push_back(value(depth + 1));
            space();
        } while (consume(','));
        if (!consume(']')) fail("Expected a comma or closing bracket");
        return items;
    }

    Value object(std::size_t depth) {
        Value::Object fields;
        space();
        if (consume('}')) return fields;
        do {
            space();
            auto key = string();
            space();
            if (!consume(':')) fail("Expected a colon");
            if (fields.find(key) != fields.end()) fail("Duplicate JSON field");
            fields.emplace(std::move(key), value(depth + 1));
            space();
        } while (consume(','));
        if (!consume('}')) fail("Expected a comma or closing brace");
        return fields;
    }

    Value value(std::size_t depth) {
        space();
        const char token = peek();
        if (depth >= maximum_depth_ && (token == '[' || token == '{'))
            fail("JSON nesting is too deep");
        switch (token) {
        case 'n': literal("null"); return nullptr;
        case 'f': literal("false"); return false;
        case 't': literal("true"); return true;
        case '"': return string();
        case '[':
            ++offset_;
            return array(depth);
        case '{':
            ++offset_;
            return object(depth);
        default:
            if (token == '-' || digit(token)) return number();
            fail("Expected a JSON value");
        }
    }
};

void quote(std::string& output, std::string_view text) {
    constexpr char hex[] = "0123456789abcdef";
    output += '"';
    for (std::size_t offset = 0; offset < text.size();) {
        const auto character = static_cast<unsigned char>(text[offset]);
        if (character == '"' || character == '\\') {
            output += '\\';
            output += static_cast<char>(character);
            ++offset;
        } else if (character < 0x20) {
            output += "\\u00";
            output += hex[character >> 4];
            output += hex[character & 15];
            ++offset;
        } else {
            const auto count = utf8_size(text, offset);
            output.append(text.substr(offset, count));
            offset += count;
        }
    }
    output += '"';
}

void newline(std::string& output, int indent, std::size_t depth) {
    if (indent < 0) return;
    output += '\n';
    output.append(depth * static_cast<std::size_t>(indent), ' ');
}

}

ParseError::ParseError(std::size_t offset, const char* message)
    : std::runtime_error(std::string(message) + " at byte " + std::to_string(offset)), offset_(offset) {}

Value::Value(std::initializer_list<std::pair<std::string, Value>> entries) : data_(Object{}) {
    auto& object = std::get<Object>(data_);
    for (const auto& entry : entries) {
        if (!object.emplace(entry).second) throw std::invalid_argument("Duplicate JSON field.");
    }
}

Value Value::parse(std::string_view text, std::size_t maximum_depth) {
    validate_depth_limit(maximum_depth);
    return Reader(text, maximum_depth).document();
}

bool Value::contains(std::string_view key) const {
    const auto* object = std::get_if<Object>(&data_);
    return object && object->find(key) != object->end();
}

std::size_t Value::size() const noexcept {
    if (const auto* items = std::get_if<Array>(&data_)) return items->size();
    if (const auto* object = std::get_if<Object>(&data_)) return object->size();
    return is_null() ? 0 : 1;
}

const Value& Value::at(std::string_view key) const {
    const auto& object = members();
    const auto found = object.find(key);
    if (found == object.end()) throw std::out_of_range("Missing JSON field: " + std::string(key));
    return found->second;
}

Value& Value::at(std::string_view key) {
    return const_cast<Value&>(static_cast<const Value&>(*this).at(key));
}

Value& Value::operator[](std::string_view key) {
    if (is_null()) data_ = Object{};
    return std::get<Object>(data_)[std::string(key)];
}

bool operator==(const Value& left, const Value& right) {
    const auto* signed_left = std::get_if<std::int64_t>(&left.data_);
    const auto* unsigned_right = std::get_if<std::uint64_t>(&right.data_);
    if (signed_left && unsigned_right) return *signed_left >= 0 && static_cast<std::uint64_t>(*signed_left) == *unsigned_right;
    if (std::holds_alternative<std::uint64_t>(left.data_) && std::holds_alternative<std::int64_t>(right.data_)) return right == left;
    return left.data_ == right.data_;
}

void Value::write(std::string& output, int indent, std::size_t depth, std::size_t maximum_depth) const {
    if (depth >= maximum_depth && (is_array() || is_object()))
        throw std::runtime_error("JSON nesting is too deep.");
    if (const auto* array = std::get_if<Array>(&data_)) {
        output += '[';
        for (std::size_t index = 0; index < array->size(); ++index) {
            if (index) output += ',';
            newline(output, indent, depth + 1);
            (*array)[index].write(output, indent, depth + 1, maximum_depth);
        }
        if (!array->empty()) newline(output, indent, depth);
        output += ']';
    } else if (const auto* object = std::get_if<Object>(&data_)) {
        output += '{';
        bool first = true;
        for (const auto& entry : *object) {
            if (!first) output += ',';
            first = false;
            newline(output, indent, depth + 1);
            quote(output, entry.first);
            output += ':';
            if (indent >= 0) output += ' ';
            entry.second.write(output, indent, depth + 1, maximum_depth);
        }
        if (!object->empty()) newline(output, indent, depth);
        output += '}';
    } else if (const auto* string = std::get_if<std::string>(&data_)) {
        quote(output, *string);
    } else if (const auto* floating = std::get_if<double>(&data_)) {
        if (!std::isfinite(*floating)) throw std::invalid_argument("JSON requires a finite number.");
        std::ostringstream stream;
        stream.imbue(std::locale::classic());
        stream << std::setprecision(std::numeric_limits<double>::max_digits10) << *floating;
        const auto number = stream.str();
        output += number;
        if (number.find_first_of(".eE") == std::string::npos) output += ".0";
    } else if (const auto* signed_value = std::get_if<std::int64_t>(&data_)) {
        output += std::to_string(*signed_value);
    } else if (const auto* unsigned_value = std::get_if<std::uint64_t>(&data_)) {
        output += std::to_string(*unsigned_value);
    } else if (const auto* boolean = std::get_if<bool>(&data_)) {
        output += *boolean ? "true" : "false";
    } else {
        output += "null";
    }
}

std::string Value::dump(int indent) const {
    return dump(indent, default_maximum_depth);
}

std::string Value::dump(int indent, std::size_t maximum_depth) const {
    if (indent < -1 || indent > 16) throw std::invalid_argument("Unsupported JSON indentation.");
    validate_depth_limit(maximum_depth);
    std::string output;
    write(output, indent, 0, maximum_depth);
    return output;
}

}
