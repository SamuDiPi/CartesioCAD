#pragma once

// JSON minimo per il nucleo (che non usa Qt): lettura con controlli (profondità, caratteri di controllo, UTF-16
// accoppiato) e scrittura con le chiavi nell'ordine di inserimento. Basta per le librerie e i piani salvati nel
// disegno; i file sono dati dell'utente o di terzi, quindi ogni errore si segnala e niente va oltre i limiti.

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cartesio::json {

class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Value() = default;
    Value(std::nullptr_t) {}
    Value(bool b) : type_(Type::Bool), bool_(b) {}
    Value(int n) : type_(Type::Number), number_(n) {}
    Value(double n) : type_(Type::Number), number_(n) {}
    Value(const char* s) : type_(Type::String), string_(s) {}
    Value(std::string s) : type_(Type::String), string_(std::move(s)) {}
    Value(std::string_view s) : type_(Type::String), string_(s) {}

    static Value array() { Value v; v.type_ = Type::Array; return v; }
    static Value object() { Value v; v.type_ = Type::Object; return v; }

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool toBool(bool fallback = false) const { return type_ == Type::Bool ? bool_ : fallback; }
    double toNumber(double fallback = 0.0) const { return type_ == Type::Number ? number_ : fallback; }
    // Testo; anche un numero intero diventa testo ("12"), così un campo scritto come numero si legge lo stesso.
    std::string toString(std::string_view fallback = {}) const;

    // Array.
    const std::vector<Value>& items() const { return items_; }
    void push(Value v) { type_ = Type::Array; items_.push_back(std::move(v)); }
    std::size_t size() const { return type_ == Type::Array ? items_.size() : members_.size(); }

    // Oggetto: chiavi nell'ordine di inserimento; set() sostituisce il valore di una chiave che c'è già.
    const std::vector<std::pair<std::string, Value>>& members() const { return members_; }
    const Value* find(std::string_view key) const;
    const Value& operator[](std::string_view key) const;   // Null se manca
    bool has(std::string_view key) const { return find(key) != nullptr; }
    Value& set(std::string key, Value v);
    // Comodità: testo di una chiave ("" se manca o non è testo).
    std::string str(std::string_view key) const { return (*this)[key].toString(); }

private:
    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0.0;
    std::string string_;
    std::vector<Value> items_;
    std::vector<std::pair<std::string, Value>> members_;
};

// Legge un documento JSON; false con l'errore ("riga 3, colonna 7: manca ':'") se non è valido.
bool parse(std::string_view text, Value& out, std::string* error = nullptr);
// Scrive il valore; indent > 0 per andare a capo e rientrare.
std::string dump(const Value& v, int indent = 0);

} // namespace cartesio::json
