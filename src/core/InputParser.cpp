#include "core/InputParser.h"

#include <cctype>
#include <cmath>

namespace cartesio {

namespace {

std::string_view trim(std::string_view s)
{
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
        s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
        s.remove_suffix(1);
    return s;
}

// Primo carattere fra quelli indicati fuori dalle parentesi: in "max(1,2),3" la virgola che separa x e y è la
// seconda, la prima appartiene alla funzione.
std::size_t findTopLevel(std::string_view s, std::string_view chars)
{
    int depth = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '(')
            ++depth;
        else if (c == ')')
            --depth;
        else if (depth == 0 && chars.find(c) != std::string_view::npos)
            return i;
    }
    return std::string_view::npos;
}

class Reader {
public:
    Reader(const ExpressionOptions& options, std::string* error) : options_(options), error_(error) {}

    std::optional<double> number(std::string_view s, const char* what = nullptr)
    {
        s = trim(s);
        if (s.empty())
            return fail(what ? std::string("Manca ") + what + "." : std::string("Manca un valore."));
        const auto r = evaluateExpression(s, options_);
        if (!r.value)
            return fail(what ? std::string(what) + ": " + r.error : r.error);
        return r.value;
    }

    // "x,y" oppure "distanza<angolo"
    std::optional<Vec2> coordinates(std::string_view s)
    {
        if (const auto lt = findTopLevel(s, "<"); lt != std::string_view::npos) {
            const auto dist = number(s.substr(0, lt), "la distanza");
            const auto angle = dist ? number(s.substr(lt + 1), "l'angolo") : std::nullopt;
            if (!dist || !angle)
                return std::nullopt;
            return Vec2::polar(*dist, degToRad(*angle));
        }

        const auto comma = findTopLevel(s, ",");
        if (comma == std::string_view::npos)
            return std::nullopt;
        const auto x = number(s.substr(0, comma), "la X");
        const auto y = x ? number(s.substr(comma + 1), "la Y") : std::nullopt;
        if (!x || !y)
            return std::nullopt;
        return Vec2{*x, *y};
    }

    std::nullopt_t fail(std::string message)
    {
        if (error_ && error_->empty())
            *error_ = std::move(message);
        return std::nullopt;
    }

private:
    const ExpressionOptions& options_;
    std::string* error_;
};

// Una parola come la intendeva la riga di comando prima dei calcoli: lettere, cifre, "_" e "-".
bool isWord(std::string_view s)
{
    if (s.empty())
        return false;
    for (char c : s) {
        const auto uc = static_cast<unsigned char>(c);
        if (!std::isalnum(uc) && c != '_' && c != '-')
            return false;
    }
    return true;
}

bool hasDigit(std::string_view s)
{
    for (char c : s)
        if (std::isdigit(static_cast<unsigned char>(c)))
            return true;
    return false;
}

} // namespace

std::optional<ParsedInput> parseInput(std::string_view text, std::optional<Vec2> lastPoint,
                                      const ExpressionOptions& options, std::string* error)
{
    if (error)
        error->clear();
    ParsedInput result;
    const std::string_view s = trim(text);
    Reader read(options, error);

    if (s.empty())
        return result; // Kind::Empty

    if (s.front() == '@') {
        const Vec2 base = lastPoint.value_or(Vec2{});
        const std::string_view rest = trim(s.substr(1));
        if (rest.empty()) {
            result.kind = ParsedInput::Kind::Point;
            result.point = base;
            return result;
        }
        const auto offset = read.coordinates(rest);
        if (!offset)
            return read.fail("Coordinate relative non valide.");
        result.kind = ParsedInput::Kind::Point;
        result.point = base + *offset;
        return result;
    }

    if (findTopLevel(s, ",<") != std::string_view::npos) {
        const auto p = read.coordinates(s);
        if (!p)
            return std::nullopt;
        result.kind = ParsedInput::Kind::Point;
        result.point = *p;
        return result;
    }

    // Parola. Il prefisso "_" (nomi internazionali, es. "_LINE") viene ignorato. Le parole senza cifre (opzioni,
    // nomi di comando, "-LAYER", "PI") restano parole; quelle con cifre ("2-1", "10mm") sono prima provate come
    // calcolo e, se non lo sono, tornano parole come prima (es. "A1").
    std::string_view word = s;
    if (word.front() == '_')
        word.remove_prefix(1);
    const bool plainWord = isWord(word) && !hasDigit(word);

    if (!plainWord) {
        std::string ignored;
        Reader quiet(options, isWord(word) ? &ignored : error);
        if (const auto v = quiet.number(s)) {
            result.kind = ParsedInput::Kind::Value;
            result.value = *v;
            return result;
        }
    }

    if (!isWord(word))
        return std::nullopt;
    for (char c : word)
        result.word.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    result.kind = ParsedInput::Kind::Word;
    return result;
}

} // namespace cartesio
