// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : utils/Json.cpp
//  Ruolo    : Implementazione di parsing/serializzazione per json::Value.
//
//  Architettura : MVC — Utilities Layer (utils/)
//  Standard     : C++17
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#include "Json.h"

#include <cctype>
#include <cmath>
#include <sstream>

namespace pforce::json {

// =============================================================================
// SERIALIZZAZIONE
// =============================================================================

std::string Value::escapeString(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out;
}

void Value::dumpTo(const Value& v, std::string& out) {
    switch (v.m_type) {
        case Type::Null:
            out += "null";
            break;
        case Type::Bool:
            out += v.m_bool ? "true" : "false";
            break;
        case Type::Number: {
            // Se il valore è un intero esatto, serializza senza decimali
            // (evita "1.0" per ID e contatori, più leggibile lato JS).
            if (std::floor(v.m_num) == v.m_num &&
                std::abs(v.m_num) < 1e15) {
                out += std::to_string(static_cast<int64_t>(v.m_num));
            } else {
                std::ostringstream oss;
                oss << v.m_num;
                out += oss.str();
            }
            break;
        }
        case Type::String:
            out += '"';
            out += escapeString(v.m_str);
            out += '"';
            break;
        case Type::Array_: {
            out += '[';
            bool first = true;
            for (const auto& item : v.m_arr) {
                if (!first) out += ',';
                first = false;
                dumpTo(item, out);
            }
            out += ']';
            break;
        }
        case Type::Object_: {
            out += '{';
            bool first = true;
            for (const auto& [key, val] : v.m_obj) {
                if (!first) out += ',';
                first = false;
                out += '"';
                out += escapeString(key);
                out += "\":";
                dumpTo(val, out);
            }
            out += '}';
            break;
        }
    }
}

std::string Value::dump() const {
    std::string out;
    dumpTo(*this, out);
    return out;
}

// =============================================================================
// PARSING
//
// Parser ricorsivo discendente elementare. Non alloca un AST intermedio:
// costruisce direttamente gli oggetti Value durante la discesa.
// =============================================================================

namespace {

class Parser {
public:
    explicit Parser(const std::string& text) : m_text(text), m_pos(0) {}

    Value parseValue() {
        skipWhitespace();
        if (m_pos >= m_text.size())
            throw std::runtime_error("json::parse: input troncato");

        switch (m_text[m_pos]) {
            case '{': return parseObject();
            case '[': return parseArray();
            case '"': return Value(parseString());
            case 't': return parseLiteral("true",  Value(true));
            case 'f': return parseLiteral("false", Value(false));
            case 'n': return parseLiteral("null",  Value(nullptr));
            default:  return parseNumber();
        }
    }

    void expectEnd() {
        skipWhitespace();
        if (m_pos != m_text.size())
            throw std::runtime_error("json::parse: caratteri residui dopo il valore JSON");
    }

private:
    const std::string& m_text;
    size_t              m_pos;

    void skipWhitespace() {
        while (m_pos < m_text.size() &&
               std::isspace(static_cast<unsigned char>(m_text[m_pos]))) {
            ++m_pos;
        }
    }

    char peek() const {
        if (m_pos >= m_text.size())
            throw std::runtime_error("json::parse: fine input inattesa");
        return m_text[m_pos];
    }

    void expectChar(char c) {
        if (peek() != c)
            throw std::runtime_error(
                std::string("json::parse: atteso '") + c + "' alla posizione " +
                std::to_string(m_pos));
        ++m_pos;
    }

    Value parseLiteral(const std::string& lit, Value v) {
        if (m_text.compare(m_pos, lit.size(), lit) != 0)
            throw std::runtime_error("json::parse: literal non riconosciuto");
        m_pos += lit.size();
        return v;
    }

    std::string parseString() {
        expectChar('"');
        std::string out;
        while (true) {
            if (m_pos >= m_text.size())
                throw std::runtime_error("json::parse: stringa non terminata");
            char c = m_text[m_pos++];
            if (c == '"') break;
            if (c == '\\') {
                if (m_pos >= m_text.size())
                    throw std::runtime_error("json::parse: escape troncato");
                char esc = m_text[m_pos++];
                switch (esc) {
                    case '"':  out += '"';  break;
                    case '\\': out += '\\'; break;
                    case '/':  out += '/';  break;
                    case 'n':  out += '\n'; break;
                    case 'r':  out += '\r'; break;
                    case 't':  out += '\t'; break;
                    case 'b':  out += '\b'; break;
                    case 'f':  out += '\f'; break;
                    case 'u': {
                        // Unicode escape semplificato: supporta solo BMP,
                        // sufficiente per i payload applicativi P-Force
                        // (nessun emoji atteso nei campi form).
                        if (m_pos + 4 > m_text.size())
                            throw std::runtime_error("json::parse: \\u incompleto");
                        const int code = std::stoi(m_text.substr(m_pos, 4), nullptr, 16);
                        m_pos += 4;
                        if (code < 0x80) {
                            out += static_cast<char>(code);
                        } else if (code < 0x800) {
                            out += static_cast<char>(0xC0 | (code >> 6));
                            out += static_cast<char>(0x80 | (code & 0x3F));
                        } else {
                            out += static_cast<char>(0xE0 | (code >> 12));
                            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                            out += static_cast<char>(0x80 | (code & 0x3F));
                        }
                        break;
                    }
                    default:
                        throw std::runtime_error("json::parse: escape non valido");
                }
            } else {
                out += c;
            }
        }
        return out;
    }

    Value parseNumber() {
        const size_t start = m_pos;
        if (peek() == '-') ++m_pos;
        while (m_pos < m_text.size() && std::isdigit(static_cast<unsigned char>(m_text[m_pos])))
            ++m_pos;
        if (m_pos < m_text.size() && m_text[m_pos] == '.') {
            ++m_pos;
            while (m_pos < m_text.size() && std::isdigit(static_cast<unsigned char>(m_text[m_pos])))
                ++m_pos;
        }
        if (m_pos < m_text.size() && (m_text[m_pos] == 'e' || m_text[m_pos] == 'E')) {
            ++m_pos;
            if (m_pos < m_text.size() && (m_text[m_pos] == '+' || m_text[m_pos] == '-')) ++m_pos;
            while (m_pos < m_text.size() && std::isdigit(static_cast<unsigned char>(m_text[m_pos])))
                ++m_pos;
        }
        if (m_pos == start)
            throw std::runtime_error("json::parse: numero non valido");
        return Value(std::stod(m_text.substr(start, m_pos - start)));
    }

    Value parseArray() {
        expectChar('[');
        Array arr;
        skipWhitespace();
        if (peek() == ']') { ++m_pos; return Value::array(std::move(arr)); }

        while (true) {
            arr.push_back(parseValue());
            skipWhitespace();
            const char c = peek();
            if (c == ',') { ++m_pos; continue; }
            if (c == ']') { ++m_pos; break; }
            throw std::runtime_error("json::parse: atteso ',' o ']' in array");
        }
        return Value::array(std::move(arr));
    }

    Value parseObject() {
        expectChar('{');
        Object obj;
        skipWhitespace();
        if (peek() == '}') { ++m_pos; return Value::object(std::move(obj)); }

        while (true) {
            skipWhitespace();
            std::string key = parseString();
            skipWhitespace();
            expectChar(':');
            obj[key] = parseValue();
            skipWhitespace();
            const char c = peek();
            if (c == ',') { ++m_pos; continue; }
            if (c == '}') { ++m_pos; break; }
            throw std::runtime_error("json::parse: atteso ',' o '}' in object");
        }
        return Value::object(std::move(obj));
    }
};

} // namespace anonimo

Value Value::parse(const std::string& text) {
    Parser p(text);
    Value  v = p.parseValue();
    p.expectEnd();
    return v;
}

} // namespace pforce::json
