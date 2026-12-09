#include "core/Json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace cartesio::json {

namespace {

constexpr int kMaxDepth = 64;

const Value& nullValue()
{
    static const Value v;
    return v;
}

void appendUtf8(std::string& out, unsigned cp)
{
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

class Parser {
public:
    explicit Parser(std::string_view s) : s_(s) {}

    bool document(Value& out, std::string* error)
    {
        // Il segno dell'ordine dei byte UTF-8 dei file scritti con alcuni editor si salta.
        if (s_.substr(0, 3) == "\xEF\xBB\xBF")
            pos_ = 3;
        space();
        if (!value(out, 0))
            return fail(error);
        space();
        if (pos_ != s_.size()) {
            message_ = "testo dopo la fine del documento";
            return fail(error);
        }
        return true;
    }

private:
    bool fail(std::string* error) const
    {
        if (error) {
            int line = 1, col = 1;
            for (std::size_t i = 0; i < pos_ && i < s_.size(); ++i) {
                if (s_[i] == '\n') {
                    ++line;
                    col = 1;
                } else if ((static_cast<unsigned char>(s_[i]) & 0xC0) != 0x80) {
                    ++col;
                }
            }
            *error = "riga " + std::to_string(line) + ", colonna " + std::to_string(col) + ": " + message_;
        }
        return false;
    }

    bool bad(const char* m)
    {
        message_ = m;
        return false;
    }

    void space()
    {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r'))
            ++pos_;
    }

    bool literal(std::string_view word)
    {
        if (s_.substr(pos_, word.size()) != word)
            return bad("valore non valido");
        pos_ += word.size();
        return true;
    }

    bool value(Value& out, int depth)
    {
        if (depth > kMaxDepth)
            return bad("annidamento troppo profondo");
        if (pos_ >= s_.size())
            return bad("documento incompleto");
        const char c = s_[pos_];
        if (c == '{')
            return object(out, depth);
        if (c == '[')
            return array(out, depth);
        if (c == '"') {
            std::string str;
            if (!string(str))
                return false;
            out = Value(std::move(str));
            return true;
        }
        if (c == 't') {
            out = Value(true);
            return literal("true");
        }
        if (c == 'f') {
            out = Value(false);
            return literal("false");
        }
        if (c == 'n') {
            out = Value();
            return literal("null");
        }
        if (c == '-' || (c >= '0' && c <= '9'))
            return number(out);
        return bad("valore non valido");
    }

    bool number(Value& out)
    {
        const std::size_t start = pos_;
        if (s_[pos_] == '-')
            ++pos_;
        const auto digits = [this] {
            const std::size_t a = pos_;
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9')
                ++pos_;
            return pos_ > a;
        };
        if (!digits())
            return bad("numero non valido");
        if (pos_ < s_.size() && s_[pos_] == '.') {
            ++pos_;
            if (!digits())
                return bad("numero non valido");
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-'))
                ++pos_;
            if (!digits())
                return bad("numero non valido");
        }
        const std::string text(s_.substr(start, pos_ - start));
        const double v = std::strtod(text.c_str(), nullptr);
        if (!std::isfinite(v))
            return bad("numero fuori scala");
        out = Value(v);
        return true;
    }

    bool hex4(unsigned& out)
    {
        if (pos_ + 4 > s_.size())
            return bad("sequenza \\u incompleta");
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char h = s_[pos_++];
            out <<= 4;
            if (h >= '0' && h <= '9')
                out |= static_cast<unsigned>(h - '0');
            else if (h >= 'a' && h <= 'f')
                out |= static_cast<unsigned>(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F')
                out |= static_cast<unsigned>(h - 'A' + 10);
            else
                return bad("sequenza \\u non valida");
        }
        return true;
    }

    bool string(std::string& out)
    {
        ++pos_;   // "
        while (true) {
            if (pos_ >= s_.size())
                return bad("testo senza le virgolette di chiusura");
            const auto c = static_cast<unsigned char>(s_[pos_]);
            if (c == '"') {
                ++pos_;
                return true;
            }
            if (c < 0x20)
                return bad("carattere di controllo nel testo (gli a capo si scrivono \\n)");
            if (c != '\\') {
                out += static_cast<char>(c);
                ++pos_;
                continue;
            }
            if (++pos_ >= s_.size())
                return bad("testo senza le virgolette di chiusura");
            const char e = s_[pos_++];
            switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                unsigned cp = 0;
                if (!hex4(cp))
                    return false;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    unsigned lo = 0;
                    if (s_.substr(pos_, 2) != "\\u")
                        return bad("coppia UTF-16 incompleta");
                    pos_ += 2;
                    if (!hex4(lo))
                        return false;
                    if (lo < 0xDC00 || lo > 0xDFFF)
                        return bad("coppia UTF-16 non valida");
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    return bad("coppia UTF-16 non valida");
                }
                appendUtf8(out, cp);
                break;
            }
            default: return bad("sequenza di escape non valida");
            }
        }
    }

    bool array(Value& out, int depth)
    {
        ++pos_;   // [
        out = Value::array();
        space();
        if (pos_ < s_.size() && s_[pos_] == ']') {
            ++pos_;
            return true;
        }
        while (true) {
            Value item;
            space();
            if (!value(item, depth + 1))
                return false;
            out.push(std::move(item));
            space();
            if (pos_ >= s_.size())
                return bad("manca ']'");
            if (s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (s_[pos_] == ']') {
                ++pos_;
                return true;
            }
            return bad("manca ',' o ']'");
        }
    }

    bool object(Value& out, int depth)
    {
        ++pos_;   // {
        out = Value::object();
        space();
        if (pos_ < s_.size() && s_[pos_] == '}') {
            ++pos_;
            return true;
        }
        while (true) {
            space();
            if (pos_ >= s_.size() || s_[pos_] != '"')
                return bad("manca il nome della chiave tra virgolette");
            std::string key;
            if (!string(key))
                return false;
            space();
            if (pos_ >= s_.size() || s_[pos_] != ':')
                return bad("manca ':'");
            ++pos_;
            space();
            Value item;
            if (!value(item, depth + 1))
                return false;
            out.set(std::move(key), std::move(item));
            space();
            if (pos_ >= s_.size())
                return bad("manca '}'");
            if (s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (s_[pos_] == '}') {
                ++pos_;
                return true;
            }
            return bad("manca ',' o '}'");
        }
    }

    std::string_view s_;
    std::size_t pos_ = 0;
    std::string message_;
};

void quote(std::string& out, std::string_view s)
{
    out += '"';
    for (char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        switch (ch) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof buf, "\\u%04x", c);
                out += buf;
            } else {
                out += ch;
            }
        }
    }
    out += '"';
}

void write(std::string& out, const Value& v, int indent, int level)
{
    const auto newline = [&out, indent](int lvl) {
        if (indent > 0) {
            out += '\n';
            out.append(static_cast<std::size_t>(indent * lvl), ' ');
        }
    };
    switch (v.type()) {
    case Value::Type::Null: out += "null"; break;
    case Value::Type::Bool: out += v.toBool() ? "true" : "false"; break;
    case Value::Type::Number: out += v.toString(); break;
    case Value::Type::String: quote(out, v.toString()); break;
    case Value::Type::Array:
        out += '[';
        for (std::size_t i = 0; i < v.items().size(); ++i) {
            if (i)
                out += ',';
            newline(level + 1);
            write(out, v.items()[i], indent, level + 1);
        }
        if (!v.items().empty())
            newline(level);
        out += ']';
        break;
    case Value::Type::Object:
        out += '{';
        for (std::size_t i = 0; i < v.members().size(); ++i) {
            if (i)
                out += ',';
            newline(level + 1);
            quote(out, v.members()[i].first);
            out += indent > 0 ? ": " : ":";
            write(out, v.members()[i].second, indent, level + 1);
        }
        if (!v.members().empty())
            newline(level);
        out += '}';
        break;
    }
}

} // namespace

std::string Value::toString(std::string_view fallback) const
{
    if (type_ == Type::String)
        return string_;
    if (type_ == Type::Number) {
        char buf[40];
        if (std::fabs(number_) < 1e15 && number_ == std::floor(number_))
            std::snprintf(buf, sizeof buf, "%.0f", number_);
        else
            std::snprintf(buf, sizeof buf, "%.15g", number_);
        return buf;
    }
    return std::string(fallback);
}

const Value* Value::find(std::string_view key) const
{
    if (type_ != Type::Object)
        return nullptr;
    for (const auto& [k, v] : members_)
        if (k == key)
            return &v;
    return nullptr;
}

const Value& Value::operator[](std::string_view key) const
{
    const Value* v = find(key);
    return v ? *v : nullValue();
}

Value& Value::set(std::string key, Value v)
{
    type_ = Type::Object;
    for (auto& [k, x] : members_)
        if (k == key) {
            x = std::move(v);
            return x;
        }
    members_.emplace_back(std::move(key), std::move(v));
    return members_.back().second;
}

bool parse(std::string_view text, Value& out, std::string* error)
{
    Value v;
    if (!Parser(text).document(v, error))
        return false;
    out = std::move(v);
    return true;
}

std::string dump(const Value& v, int indent)
{
    std::string out;
    write(out, v, indent, 0);
    return out;
}

} // namespace cartesio::json
