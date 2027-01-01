#pragma once
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace ember {

// Lookups never fail: a missing key or index gives a null value, and null converts to the fallback.
class Json {
public:
    static Json parse(std::string_view text);

    bool isNull() const { return std::holds_alternative<std::monostate>(m_value); }
    bool has(std::string_view key) const { return !(*this)[key].isNull(); }
    size_t size() const;
    const Json& operator[](size_t index) const;
    const Json& operator[](std::string_view key) const;

    double number(double fallback = 0) const;
    bool boolean(bool fallback = false) const;
    std::string text(std::string_view fallback = {}) const;

private:
    friend class JsonParser;
    using Array = std::vector<Json>;
    using Object = std::vector<std::pair<std::string, Json>>;
    std::variant<std::monostate, bool, double, std::string, Array, Object> m_value;
};

}
