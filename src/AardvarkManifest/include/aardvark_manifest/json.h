#pragma once

#include <cstdint>
#include <initializer_list>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace aardvark::manifest {

class ParseError : public std::runtime_error {
public:
    ParseError(std::size_t offset, const char* message);
    std::size_t offset() const noexcept { return offset_; }

private:
    std::size_t offset_;
};

class Value {
public:
    using Array = std::vector<Value>;
    using Object = std::map<std::string, Value, std::less<>>;
    static constexpr std::size_t default_maximum_depth = 128;

    Value() noexcept = default;
    Value(std::nullptr_t) noexcept {}
    Value(bool value) : data_(value) {}
    Value(double value) : data_(value) {}
    Value(const char* value) : data_(std::string(value)) {}
    Value(std::string value) : data_(std::move(value)) {}
    Value(Array value) : data_(std::move(value)) {}
    Value(Object value) : data_(std::move(value)) {}
    Value(std::initializer_list<std::pair<std::string, Value>> entries);

    template<class T, std::enable_if_t<std::is_integral_v<T> && !std::is_same_v<T, bool>, int> = 0>
    Value(T value) : data_(static_cast<std::conditional_t<std::is_signed_v<T>, std::int64_t, std::uint64_t>>(value)) {}

    static Value array(std::initializer_list<Value> values = {}) { return Array(values); }
    static Value parse(std::string_view text, std::size_t maximum_depth = default_maximum_depth);
    std::string dump(int indent = -1) const;
    std::string dump(int indent, std::size_t maximum_depth) const;

    bool is_null() const noexcept { return std::holds_alternative<std::nullptr_t>(data_); }
    bool is_array() const noexcept { return std::holds_alternative<Array>(data_); }
    bool is_object() const noexcept { return std::holds_alternative<Object>(data_); }
    bool is_string() const noexcept { return std::holds_alternative<std::string>(data_); }
    bool contains(std::string_view key) const;
    std::size_t size() const noexcept;
    bool empty() const noexcept { return size() == 0; }

    const Value& at(std::string_view key) const;
    Value& at(std::string_view key);
    const Value& at(std::size_t index) const { return elements().at(index); }
    Value& operator[](std::string_view key);
    const Array& elements() const { return std::get<Array>(data_); }
    const Object& members() const { return std::get<Object>(data_); }
    Array::const_iterator begin() const { return elements().begin(); }
    Array::const_iterator end() const { return elements().end(); }
    Array::const_reverse_iterator rbegin() const { return elements().rbegin(); }
    Array::const_reverse_iterator rend() const { return elements().rend(); }
    void push_back(Value value) { std::get<Array>(data_).push_back(std::move(value)); }

    template<class T>
    T get() const {
        if constexpr (std::is_same_v<T, std::vector<std::string>>) {
            T strings;
            strings.reserve(elements().size());
            for (const auto& item : elements()) strings.push_back(item.get<std::string>());
            return strings;
        } else if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool>) {
            if (const auto* positive = std::get_if<std::uint64_t>(&data_)) {
                if (*positive <= static_cast<std::uint64_t>((std::numeric_limits<T>::max)())) return static_cast<T>(*positive);
            } else if (const auto* signed_value = std::get_if<std::int64_t>(&data_)) {
                if constexpr (std::is_signed_v<T>) {
                    if (*signed_value >= (std::numeric_limits<T>::min)() && *signed_value <= (std::numeric_limits<T>::max)())
                        return static_cast<T>(*signed_value);
                } else if (*signed_value >= 0 && static_cast<std::uint64_t>(*signed_value) <= (std::numeric_limits<T>::max)()) {
                    return static_cast<T>(*signed_value);
                }
            }
            throw std::out_of_range("JSON integer is outside the requested type.");
        } else {
            return std::get<T>(data_);
        }
    }

    template<class T, std::enable_if_t<std::is_same_v<T, std::string> || std::is_integral_v<T>, int> = 0>
    operator T() const { return get<T>(); }

    friend bool operator==(const Value& left, const Value& right);
    friend bool operator!=(const Value& left, const Value& right) { return !(left == right); }

private:
    using Data = std::variant<std::nullptr_t, bool, std::int64_t, std::uint64_t, double, std::string, Array, Object>;
    Data data_{nullptr};
    void write(std::string& output, int indent, std::size_t depth, std::size_t maximum_depth) const;
};

}
