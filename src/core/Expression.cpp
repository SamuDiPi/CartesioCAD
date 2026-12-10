#include "core/Expression.h"

#include "core/Vec2.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <vector>

namespace cartesio {

namespace {

constexpr std::size_t kMaxArguments = 32;

bool isLetter(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }
bool isDigit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }
bool isSpace(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

std::string lower(std::string_view s)
{
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// Seno e coseno in gradi, esatti sui multipli di 90° (sin(180) = 0, non 1.2e-16): nel disegno quei valori
// finiscono in coordinate e un residuo minuscolo diventerebbe una linea quasi orizzontale.
bool exactQuarter(double deg, int& quarter)
{
    const double r = std::fmod(deg, 360.0);
    const double q = r / 90.0;
    if (q != std::floor(q))
        return false;
    quarter = (static_cast<int>(q) % 4 + 4) % 4;
    return true;
}

double sinDeg(double deg)
{
    static constexpr double kQuarter[4] = {0.0, 1.0, 0.0, -1.0};
    int q = 0;
    return exactQuarter(deg, q) ? kQuarter[q] : std::sin(degToRad(deg));
}

double cosDeg(double deg)
{
    static constexpr double kQuarter[4] = {1.0, 0.0, -1.0, 0.0};
    int q = 0;
    return exactQuarter(deg, q) ? kQuarter[q] : std::cos(degToRad(deg));
}

class Parser {
public:
    Parser(std::string_view text, const ExpressionOptions& options) : s_(text), options_(options) {}

    std::optional<double> run()
    {
        const auto v = expression();
        if (!v)
            return std::nullopt;
        skipSpaces();
        if (pos_ < s_.size())
            return fail(unexpected());
        return v;
    }

    const std::string& error() const { return error_; }

private:
    std::nullopt_t fail(std::string message)
    {
        if (error_.empty())
            error_ = std::move(message);
        return std::nullopt;
    }

    std::string unexpected() const
    {
        if (pos_ >= s_.size())
            return "Calcolo incompleto: manca un valore alla fine.";
        return "Carattere inatteso \"" + std::string(1, s_[pos_]) + "\" in posizione " + std::to_string(pos_ + 1) + ".";
    }

    void skipSpaces()
    {
        while (pos_ < s_.size() && isSpace(s_[pos_]))
            ++pos_;
    }

    bool accept(char c)
    {
        skipSpaces();
        if (pos_ < s_.size() && s_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    // Il valore di ogni passaggio deve restare finito: un infinito a metà (10^400/10^400) darebbe NaN alla fine
    // con un messaggio meno chiaro.
    std::optional<double> finite(double v)
    {
        if (!std::isfinite(v))
            return fail("Risultato non valido: il numero è troppo grande o non è definito.");
        return v;
    }

    // Guardia sull'annidamento: ogni parentesi, funzione, segno davanti o potenza consuma un livello.
    struct Depth {
        explicit Depth(int& d) : d_(d) { ++d_; }
        ~Depth() { --d_; }
        int& d_;
    };

    std::optional<double> expression()
    {
        auto left = term();
        while (left) {
            if (accept('+'))
                left = combine(*left, term(), '+');
            else if (accept('-'))
                left = combine(*left, term(), '-');
            else
                break;
        }
        return left;
    }

    std::optional<double> term()
    {
        auto left = unary();
        while (left) {
            if (accept('*'))
                left = combine(*left, unary(), '*');
            else if (accept('/'))
                left = combine(*left, unary(), '/');
            else
                break;
        }
        return left;
    }

    std::optional<double> combine(double a, std::optional<double> b, char op)
    {
        if (!b)
            return std::nullopt;
        switch (op) {
        case '+': return finite(a + *b);
        case '-': return finite(a - *b);
        case '*': return finite(a * *b);
        default:
            if (*b == 0.0)
                return fail("Divisione per zero.");
            return finite(a / *b);
        }
    }

    bool tooDeep()
    {
        if (depth_ <= kMaxExpressionDepth)
            return false;
        fail("Calcolo troppo annidato (al massimo " + std::to_string(kMaxExpressionDepth) + " livelli).");
        return true;
    }

    std::optional<double> unary()
    {
        const bool minus = accept('-');
        if (!minus && !accept('+'))
            return power();
        Depth guard(depth_);
        if (tooDeep())
            return std::nullopt;
        const auto v = unary();
        return v && minus ? std::optional<double>(-*v) : v;
    }

    // La potenza lega più del meno davanti e si associa a destra: -2^2 = -4, 2^3^2 = 2^9.
    std::optional<double> power()
    {
        const auto base = postfix();
        if (!base || !accept('^'))
            return base;
        Depth guard(depth_);
        if (tooDeep())
            return std::nullopt;
        const auto exponent = unary();
        if (!exponent)
            return std::nullopt;
        if (*base == 0.0 && *exponent < 0.0)
            return fail("Divisione per zero (zero elevato a un esponente negativo).");
        if (*base < 0.0 && *exponent != std::floor(*exponent))
            return fail("Potenza non definita: base negativa con esponente non intero.");
        return finite(std::pow(*base, *exponent));
    }

    // Un valore seguito eventualmente da un'unità di misura (1.5m, (2+3)cm).
    std::optional<double> postfix()
    {
        const auto v = primary();
        if (!v)
            return std::nullopt;
        skipSpaces();
        const std::size_t save = pos_;
        if (pos_ < s_.size() && isLetter(s_[pos_])) {
            const std::string name = identifier();
            const double metres = name == "mm" ? 0.001 : name == "cm" ? 0.01 : name == "m" ? 1.0 : 0.0;
            if (metres == 0.0) {
                pos_ = save;
                return fail("Nome inatteso \"" + name + "\" dopo un numero (manca un operatore?).");
            }
            if (options_.metersPerUnit <= 0.0 || !std::isfinite(options_.metersPerUnit))
                return fail("Il disegno non ha unità di misura impostate: impossibile convertire \"" + name + "\".");
            return finite(*v * metres / options_.metersPerUnit);
        }
        return v;
    }

    std::optional<double> primary()
    {
        skipSpaces();
        if (pos_ >= s_.size())
            return fail(unexpected());
        const char c = s_[pos_];
        if (c == '(') {
            ++pos_;
            Depth guard(depth_);
            if (tooDeep())
                return std::nullopt;
            const auto v = expression();
            if (!v)
                return std::nullopt;
            if (!accept(')'))
                return fail("Manca la parentesi chiusa \")\".");
            return v;
        }
        if (isDigit(c) || c == '.')
            return number();
        if (isLetter(c))
            return named();
        return fail(unexpected());
    }

    // Cifre, punto decimale facoltativo, esponente facoltativo (1e3, 2.5E-2). L'esponente si prende solo se è
    // completo, così "2em" resta "2" seguito da un nome (e dà un errore chiaro).
    std::optional<double> number()
    {
        const std::size_t start = pos_;
        while (pos_ < s_.size() && isDigit(s_[pos_]))
            ++pos_;
        if (pos_ < s_.size() && s_[pos_] == '.') {
            ++pos_;
            while (pos_ < s_.size() && isDigit(s_[pos_]))
                ++pos_;
        }
        if (pos_ - start == 1 && s_[start] == '.')
            return fail("Numero non valido: un punto da solo.");
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            std::size_t k = pos_ + 1;
            if (k < s_.size() && (s_[k] == '+' || s_[k] == '-'))
                ++k;
            if (k < s_.size() && isDigit(s_[k])) {
                while (k < s_.size() && isDigit(s_[k]))
                    ++k;
                pos_ = k;
            }
        }
        double value = 0.0;
        const char* first = s_.data() + start;
        const char* last = s_.data() + pos_;
        const auto [ptr, ec] = std::from_chars(first, last, value);
        if (ec == std::errc::result_out_of_range)
            return fail("Numero troppo grande o troppo piccolo: \"" + std::string(first, last) + "\".");
        if (ec != std::errc() || ptr != last)
            return fail("Numero non valido: \"" + std::string(first, last) + "\".");
        return finite(value);
    }

    std::string identifier()
    {
        const std::size_t start = pos_;
        while (pos_ < s_.size() && (isLetter(s_[pos_]) || isDigit(s_[pos_]) || s_[pos_] == '_'))
            ++pos_;
        return lower(s_.substr(start, pos_ - start));
    }

    std::optional<double> named()
    {
        const std::string name = identifier();
        if (!accept('(')) {
            if (name == "pi")
                return kPi;
            return fail("Nome sconosciuto \"" + name + "\" (funzioni: sqrt, sin, cos, tan, asin, acos, atan, abs, "
                        "round, min, max; costante: pi).");
        }
        Depth guard(depth_);
        if (tooDeep())
            return std::nullopt;
        std::vector<double> args;
        if (!accept(')')) {
            do {
                if (args.size() >= kMaxArguments)
                    return fail("Troppi valori in " + name + "().");
                const auto v = expression();
                if (!v)
                    return std::nullopt;
                args.push_back(*v);
            } while (accept(','));
            if (!accept(')'))
                return fail("Manca la parentesi chiusa \")\" dopo " + name + "(.");
        }
        return call(name, args);
    }

    std::optional<double> call(const std::string& name, const std::vector<double>& a)
    {
        const auto count = [&](std::size_t lo, std::size_t hi) {
            return a.size() >= lo && a.size() <= hi;
        };
        const auto wrongCount = [&](const char* expected) {
            return fail(name + "() vuole " + expected + ".");
        };

        if (name == "sqrt") {
            if (!count(1, 1))
                return wrongCount("un valore");
            if (a[0] < 0.0)
                return fail("Radice quadrata di un numero negativo.");
            return finite(std::sqrt(a[0]));
        }
        if (name == "sin" || name == "cos" || name == "tan") {
            if (!count(1, 1))
                return wrongCount("un angolo in gradi");
            if (name == "sin")
                return finite(sinDeg(a[0]));
            if (name == "cos")
                return finite(cosDeg(a[0]));
            const double c = cosDeg(a[0]);
            if (std::abs(c) < 1e-12)
                return fail("Tangente non definita a 90° (e multipli dispari).");
            return finite(sinDeg(a[0]) / c);
        }
        if (name == "asin" || name == "acos") {
            if (!count(1, 1))
                return wrongCount("un valore fra -1 e 1");
            if (a[0] < -1.0 || a[0] > 1.0)
                return fail(name + "() vuole un valore fra -1 e 1.");
            return finite(radToDeg(name == "asin" ? std::asin(a[0]) : std::acos(a[0])));
        }
        if (name == "atan") {
            if (count(1, 1))
                return finite(radToDeg(std::atan(a[0])));
            if (count(2, 2)) {
                if (a[0] == 0.0 && a[1] == 0.0)
                    return fail("atan(0,0) non è definito.");
                return finite(radToDeg(std::atan2(a[0], a[1])));
            }
            return wrongCount("un valore, oppure y e x");
        }
        if (name == "abs") {
            if (!count(1, 1))
                return wrongCount("un valore");
            return std::abs(a[0]);
        }
        if (name == "round") {
            if (count(1, 1))
                return finite(std::round(a[0]));
            if (!count(2, 2))
                return wrongCount("un valore e, se serve, il numero di decimali");
            if (a[1] != std::floor(a[1]) || a[1] < 0.0 || a[1] > 12.0)
                return fail("round(): i decimali devono essere un intero fra 0 e 12.");
            const double scale = std::pow(10.0, a[1]);
            return finite(std::round(a[0] * scale) / scale);
        }
        if (name == "min" || name == "max") {
            if (a.empty())
                return wrongCount("almeno un valore");
            return name == "min" ? *std::min_element(a.begin(), a.end()) : *std::max_element(a.begin(), a.end());
        }
        return fail("Funzione sconosciuta \"" + name + "\" (funzioni: sqrt, sin, cos, tan, asin, acos, atan, abs, "
                    "round, min, max).");
    }

    std::string_view s_;
    const ExpressionOptions& options_;
    std::size_t pos_ = 0;
    int depth_ = 0;
    std::string error_;
};

} // namespace

ExpressionResult evaluateExpression(std::string_view text, const ExpressionOptions& options)
{
    ExpressionResult result;
    if (text.size() > kMaxExpressionLength) {
        result.error = "Calcolo troppo lungo (al massimo " + std::to_string(kMaxExpressionLength) + " caratteri).";
        return result;
    }
    try {
        Parser parser(text, options);
        result.value = parser.run();
        if (!result.value)
            result.error = parser.error().empty() ? "Calcolo non valido." : parser.error();
        else if (!std::isfinite(*result.value)) {
            result.value.reset();
            result.error = "Risultato non valido: il numero è troppo grande o non è definito.";
        }
    } catch (...) {   // solo memoria esaurita, in pratica: il calcolo non deve mai far cadere il programma
        result.value.reset();
        result.error = "Calcolo non riuscito.";
    }
    return result;
}

double metersPerInsUnit(int code)
{
    switch (code) {
    case 1: return 0.0254;     // pollici
    case 2: return 0.3048;     // piedi
    case 4: return 0.001;      // millimetri
    case 5: return 0.01;       // centimetri
    case 6: return 1.0;        // metri
    case 7: return 1000.0;     // chilometri
    case 10: return 0.9144;    // iarde
    case 13: return 1e-6;      // micron
    case 14: return 0.1;       // decimetri
    default: return 0.0;       // senza unità o non gestite
    }
}

} // namespace cartesio
