// =============================================================================
//  P-FORCE  |  Digital Gym Platform
//  File     : utils/Json.h
//  Ruolo    : Rappresentazione, parsing e serializzazione JSON minimale,
//             usata dal layer HTTP (main.cpp) per il body delle richieste/
//             risposte REST.
//
//  AGGIUNTA: introdotta insieme al layer HTTP (main.cpp) per collegare
//  gui/*.js ai Controller C++. Implementata a mano invece di importare una
//  libreria JSON esterna (es. nlohmann::json), per coerenza con il
//  principio architetturale già dichiarato nel progetto per la
//  serializzazione lato dashboard: "No external JSON libraries: dashboard
//  serialization uses manual ostringstream construction to avoid
//  dependencies". Qui la stessa filosofia si applica al lato server.
//
//  Scope intenzionalmente minimale: copre object/array/string/number/bool/
//  null, sufficiente per i DTO dei Controller. Non persegue conformità
//  RFC 8259 completa (es. unicode escape avanzato, numeri in notazione
//  scientifica estrema) — sufficiente per payload applicativi controllati.
//
//  Architettura : MVC — Utilities Layer (utils/)
//  Standard     : C++17
//
//  Progetto Universitario — Anno Accademico 2024/2025
// =============================================================================

#pragma once

#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace pforce::json {

class Value;
using Array  = std::vector<Value>;
using Object = std::map<std::string, Value>;

enum class Type { Null, Bool, Number, String, Array_, Object_ };

/**
 * @brief Nodo JSON generico (variant-like). Copiabile e spostabile.
 *
 * Costruzione tipica:
 *   Value v = Value::object({{"id", Value(1)}, {"nome", Value("Mario")}});
 *   Value arr = Value::array({Value(1), Value(2)});
 */
class Value {
public:
    Value() : m_type(Type::Null) {}
    Value(std::nullptr_t) : m_type(Type::Null) {}
    Value(bool b) : m_type(Type::Bool), m_bool(b) {}
    Value(int i) : m_type(Type::Number), m_num(static_cast<double>(i)) {}
    Value(int64_t i) : m_type(Type::Number), m_num(static_cast<double>(i)) {}
    Value(double d) : m_type(Type::Number), m_num(d) {}
    Value(const char* s) : m_type(Type::String), m_str(s) {}
    Value(std::string s) : m_type(Type::String), m_str(std::move(s)) {}

    static Value array(Array a)   { Value v; v.m_type = Type::Array_;  v.m_arr = std::move(a); return v; }
    static Value object(Object o) { Value v; v.m_type = Type::Object_; v.m_obj = std::move(o); return v; }

    [[nodiscard]] Type type() const noexcept { return m_type; }
    [[nodiscard]] bool isNull() const noexcept { return m_type == Type::Null; }

    // -------------------------------------------------------------------
    // Accesso a oggetti: op[] crea la chiave se assente (comodo per build),
    // at() è const e lancia se assente/di tipo diverso (comodo per read).
    // -------------------------------------------------------------------
    Value& operator[](const std::string& key) {
        if (m_type == Type::Null) { m_type = Type::Object_; }
        if (m_type != Type::Object_)
            throw std::runtime_error("json::Value: operator[] su nodo non-oggetto");
        return m_obj[key];
    }

    [[nodiscard]] const Value& at(const std::string& key) const {
        if (m_type != Type::Object_)
            throw std::runtime_error("json::Value: at() su nodo non-oggetto");
        auto it = m_obj.find(key);
        if (it == m_obj.end())
            throw std::runtime_error("json::Value: chiave '" + key + "' assente");
        return it->second;
    }

    [[nodiscard]] bool has(const std::string& key) const noexcept {
        return m_type == Type::Object_ && m_obj.find(key) != m_obj.end();
    }

    void push_back(Value v) {
        if (m_type == Type::Null) m_type = Type::Array_;
        if (m_type != Type::Array_)
            throw std::runtime_error("json::Value: push_back su nodo non-array");
        m_arr.push_back(std::move(v));
    }

    [[nodiscard]] const Array&  asArray()  const { return m_arr; }
    [[nodiscard]] const Object& asObject() const { return m_obj; }
    [[nodiscard]] bool          asBool()   const { return m_bool; }
    [[nodiscard]] double        asDouble() const { return m_num; }
    [[nodiscard]] int           asInt()    const { return static_cast<int>(m_num); }
    [[nodiscard]] int64_t       asInt64()  const { return static_cast<int64_t>(m_num); }
    [[nodiscard]] const std::string& asString() const { return m_str; }

    // -------------------------------------------------------------------
    // Getter "sicuri" con default — usati intensivamente nel layer HTTP
    // per leggere campi opzionali dal body JSON senza dover controllare
    // has() ad ogni chiamata.
    // -------------------------------------------------------------------
    [[nodiscard]] std::string getString(const std::string& key, const std::string& def = "") const {
        return (has(key) && at(key).type() == Type::String) ? at(key).asString() : def;
    }
    [[nodiscard]] int getInt(const std::string& key, int def = 0) const {
        return (has(key) && at(key).type() == Type::Number) ? at(key).asInt() : def;
    }
    [[nodiscard]] double getDouble(const std::string& key, double def = 0.0) const {
        return (has(key) && at(key).type() == Type::Number) ? at(key).asDouble() : def;
    }
    [[nodiscard]] bool getBool(const std::string& key, bool def = false) const {
        return (has(key) && at(key).type() == Type::Bool) ? at(key).asBool() : def;
    }

    /** @brief Serializza il nodo in una stringa JSON compatta. */
    [[nodiscard]] std::string dump() const;

    /**
     * @brief Effettua il parsing di una stringa JSON.
     * @throws std::runtime_error  Se la stringa non è JSON valido.
     */
    static Value parse(const std::string& text);

private:
    Type        m_type;
    bool        m_bool = false;
    double      m_num  = 0.0;
    std::string m_str;
    Array       m_arr;
    Object      m_obj;

    static void dumpTo(const Value& v, std::string& out);
    static std::string escapeString(const std::string& s);
};

} // namespace pforce::json
