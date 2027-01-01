#include "Json.h"
#include <charconv>
#include <format>
#include <stdexcept>

namespace ember {

class JsonParser {
public:
    explicit JsonParser(std::string_view text) : m_text(text) {}

    Json document() {
        Json result = value(0);
        skipSpace();
        if (m_at != m_text.size()) fail("unexpected text after the end");
        return result;
    }

private:
    static constexpr int MaxDepth = 128;

    [[noreturn]] void fail(const char* reason) const {
        throw std::runtime_error(std::format("invalid JSON at character {}: {}", m_at, reason));
    }
    char peek() const { return m_at < m_text.size() ? m_text[m_at] : '\0'; }
    void skipSpace() {
        while (m_at < m_text.size() && std::string_view(" \t\r\n").find(m_text[m_at]) != std::string_view::npos) ++m_at;
    }
    bool accept(char c) {
        skipSpace();
        if (peek() != c) return false;
        ++m_at;
        return true;
    }
    void expect(char c) {
        if (!accept(c)) fail("unexpected character");
    }
    bool acceptWord(std::string_view word) {
        if (!m_text.substr(m_at).starts_with(word)) return false;
        m_at += word.size();
        return true;
    }

    Json value(int depth) {
        if (depth > MaxDepth) fail("nested too deeply");
        skipSpace();
        Json result;
        if (peek() == '{') {
            ++m_at;
            Json::Object object;
            if (!accept('}')) {
                do {
                    skipSpace();
                    std::string key = string();
                    expect(':');
                    object.emplace_back(std::move(key), value(depth + 1));
                } while (accept(','));
                expect('}');
            }
            result.m_value = std::move(object);
        } else if (peek() == '[') {
            ++m_at;
            Json::Array array;
            if (!accept(']')) {
                do array.push_back(value(depth + 1));
                while (accept(','));
                expect(']');
            }
            result.m_value = std::move(array);
        } else if (peek() == '"') {
            result.m_value = string();
        } else if (acceptWord("true")) {
            result.m_value = true;
        } else if (acceptWord("false")) {
            result.m_value = false;
        } else if (!acceptWord("null")) {
            double number = 0;
            const char* begin = m_text.data() + m_at;
            const auto [end, error] = std::from_chars(begin, m_text.data() + m_text.size(), number);
            if (error != std::errc()) fail("expected a value");
            m_at += end - begin;
            result.m_value = number;
        }
        return result;
    }

    unsigned hex4() {
        unsigned code = 0;
        const char* begin = m_text.data() + m_at;
        if (m_text.size() - m_at < 4 || std::from_chars(begin, begin + 4, code, 16).ptr != begin + 4)
            fail("bad \\u escape");
        m_at += 4;
        return code;
    }

    static void appendUtf8(std::string& out, unsigned code) {
        if (code < 0x80) {
            out += char(code);
        } else if (code < 0x800) {
            out += char(0xC0 | code >> 6);
            out += char(0x80 | (code & 63));
        } else if (code < 0x10000) {
            out += char(0xE0 | code >> 12);
            out += char(0x80 | (code >> 6 & 63));
            out += char(0x80 | (code & 63));
        } else {
            out += char(0xF0 | code >> 18);
            out += char(0x80 | (code >> 12 & 63));
            out += char(0x80 | (code >> 6 & 63));
            out += char(0x80 | (code & 63));
        }
    }

    std::string string() {
        if (peek() != '"') fail("expected a string");
        ++m_at;
        std::string out;
        while (true) {
            if (m_at >= m_text.size()) fail("unfinished string");
            const char c = m_text[m_at++];
            if (c == '"') return out;
            if (c != '\\') {
                out += c;
                continue;
            }
            const char escape = peek();
            ++m_at;
            switch (escape) {
            case '"':
            case '\\':
            case '/': out += escape; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                unsigned code = hex4();
                if (code >= 0xD800 && code < 0xDC00 && acceptWord("\\u")) {
                    const unsigned low = hex4();
                    code = 0x10000 + ((code - 0xD800) << 10) + ((low - 0xDC00) & 0x3FF);
                }
                appendUtf8(out, code);
                break;
            }
            default: fail("bad escape");
            }
        }
    }

    std::string_view m_text;
    size_t m_at = 0;
};

Json Json::parse(std::string_view text) { return JsonParser(text).document(); }

static const Json Null;

size_t Json::size() const {
    if (const auto* array = std::get_if<Array>(&m_value)) return array->size();
    if (const auto* object = std::get_if<Object>(&m_value)) return object->size();
    return 0;
}

const Json& Json::operator[](size_t index) const {
    const auto* array = std::get_if<Array>(&m_value);
    return array && index < array->size() ? (*array)[index] : Null;
}

const Json& Json::operator[](std::string_view key) const {
    if (const auto* object = std::get_if<Object>(&m_value))
        for (const auto& [name, value] : *object)
            if (name == key) return value;
    return Null;
}

double Json::number(double fallback) const {
    const double* value = std::get_if<double>(&m_value);
    return value ? *value : fallback;
}

bool Json::boolean(bool fallback) const {
    const bool* value = std::get_if<bool>(&m_value);
    return value ? *value : fallback;
}

std::string Json::text(std::string_view fallback) const {
    const std::string* value = std::get_if<std::string>(&m_value);
    return value ? *value : std::string(fallback);
}

}
