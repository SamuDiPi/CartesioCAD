#include "core/TextTools.h"

#include <algorithm>
#include <cctype>
#include <numeric>

namespace cartesio {

namespace {

bool isDigit(char c) { return c >= '0' && c <= '9'; }

// Codici "\X...;" con un valore fino al punto e virgola (font, altezza, larghezza, colore...).
bool codeWithValue(char c) { return std::string_view("fFHWQTACcpS").find(c) != std::string_view::npos; }

// Fine della formattazione iniziale di un testo multilinea: "{" e i codici "\X...;" in testa. Il numero messo davanti
// va dopo, così prende la stessa formattazione del testo.
std::size_t leadingCodesEnd(const std::string& s)
{
    std::size_t i = 0;
    while (i < s.size()) {
        if (s[i] == '{') {
            ++i;
        } else if (s[i] == '\\' && i + 1 < s.size() && codeWithValue(s[i + 1]) && s[i + 1] != 'S') {
            const auto end = s.find(';', i);
            if (end == std::string::npos)
                break;
            i = end + 1;
        } else {
            break;
        }
    }
    return i;
}

// Fine del testo multilinea prima delle graffe di chiusura (il numero messo in fondo resta dentro il gruppo).
std::size_t trailingBracesStart(const std::string& s)
{
    std::size_t i = s.size();
    while (i > 0 && s[i - 1] == '}' && !(i >= 2 && s[i - 2] == '\\'))
        --i;
    return i;
}

} // namespace

std::string paddedNumber(long long n, int digits)
{
    const bool negative = n < 0;
    // Il valore assoluto di LLONG_MIN non sta in un long long: si passa per unsigned.
    const unsigned long long magnitude = negative ? 0ULL - static_cast<unsigned long long>(n) : static_cast<unsigned long long>(n);
    std::string s = std::to_string(magnitude);
    const std::size_t width = static_cast<std::size_t>(std::clamp(digits, 0, 30));
    if (s.size() < width)
        s.insert(0, width - s.size(), '0');
    return negative ? "-" + s : s;
}

bool lastNumberSpan(const std::string& text, bool mtext, std::size_t& begin, std::size_t& length)
{
    bool found = false;
    std::size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        // %%nnn (carattere per codice) e %%d, %%c, %%p: non sono numeri del testo.
        if (c == '%' && i + 2 < text.size() && text[i + 1] == '%') {
            std::size_t k = i + 2;
            if (isDigit(text[k]))
                while (k < text.size() && k < i + 5 && isDigit(text[k]))
                    ++k;
            else
                ++k;
            i = k;
            continue;
        }
        if (mtext && c == '\\' && i + 1 < text.size()) {
            const char code = text[i + 1];
            if (codeWithValue(code)) {
                const auto end = text.find(';', i);
                i = end == std::string::npos ? text.size() : end + 1;
            } else if (code == 'U' && i + 2 < text.size() && text[i + 2] == '+') {
                i = std::min(text.size(), i + 7);
            } else {
                i += 2;
            }
            continue;
        }
        if (isDigit(c)) {
            const std::size_t start = i;
            while (i < text.size() && isDigit(text[i]))
                ++i;
            begin = start;
            length = i - start;
            found = true;
            continue;
        }
        ++i;
    }
    return found;
}

std::string applyNumber(const std::string& text, long long n, const NumberingOptions& options, bool mtext)
{
    const auto piece = [&](const std::string& s) { return mtext ? escapeForMText(s) : s; };
    const std::string number = paddedNumber(n, options.digits);
    const std::string token = piece(options.prefix) + number + piece(options.suffix);
    switch (options.mode) {
    case NumberingOptions::Mode::Replace:
        return mtext ? mtextWithPlainText(text, options.prefix + number + options.suffix) : token;
    case NumberingOptions::Mode::Before: {
        const std::size_t at = mtext ? leadingCodesEnd(text) : 0;
        return text.substr(0, at) + token + text.substr(at);
    }
    case NumberingOptions::Mode::After: {
        const std::size_t at = mtext ? trailingBracesStart(text) : text.size();
        return text.substr(0, at) + token + text.substr(at);
    }
    case NumberingOptions::Mode::Inner: {
        std::size_t begin = 0, length = 0;
        if (!lastNumberSpan(text, mtext, begin, length)) {
            const std::size_t at = mtext ? trailingBracesStart(text) : text.size();
            return text.substr(0, at) + token + text.substr(at);
        }
        int digits = options.digits;
        if (digits <= 0 && length > 1 && text[begin] == '0')
            digits = static_cast<int>(length);   // "03" resta a due cifre
        std::string result = text;
        // Un numero negativo al posto di uno con il meno davanti: il meno vecchio si toglie.
        std::size_t from = begin;
        if (n < 0 && from > 0 && text[from - 1] == '-')
            --from;
        result.replace(from, begin + length - from, paddedNumber(n, digits));
        return result;
    }
    }
    return text;
}

std::vector<std::size_t> numberingOrder(const std::vector<Vec2>& positions, NumberingOptions::Order order, double tolerance)
{
    std::vector<std::size_t> idx(positions.size());
    std::iota(idx.begin(), idx.end(), std::size_t{0});
    if (order == NumberingOptions::Order::Selection)
        return idx;
    const double tol = std::max(0.0, tolerance);
    const bool byX = order == NumberingOptions::Order::ByX;
    std::stable_sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) {
        const Vec2 p = positions[a], q = positions[b];
        if (byX) {
            if (std::abs(p.x - q.x) > tol)
                return p.x < q.x;
            return p.y > q.y + tol;
        }
        if (std::abs(p.y - q.y) > tol)
            return p.y > q.y;
        return p.x < q.x - tol;
    });
    return idx;
}

std::vector<long long> numberSequence(std::size_t count, long long start, long long step)
{
    std::vector<long long> out;
    out.reserve(count);
    long long n = start;
    for (std::size_t i = 0; i < count; ++i, n += step)
        out.push_back(n);
    return out;
}

// ------------------------------------------------------------------ allineamento

Vec2 textInsertionPoint(const TextEntity& t)
{
    return t.hAlign == TextEntity::Left && t.vAlign == TextEntity::Baseline ? t.position : t.alignPoint;
}

void moveTextInsertion(TextEntity& t, Vec2 p)
{
    const Vec2 delta = p - textInsertionPoint(t);
    t.position = t.position + delta;
    t.alignPoint = t.alignPoint + delta;
}

std::vector<Vec2> alignedPositions(const std::vector<Vec2>& points, TextAlignMode mode, Vec2 a, Vec2 b)
{
    std::vector<Vec2> out = points;
    const Vec2 d = b - a;
    const double len2 = d.dot(d);
    switch (mode) {
    case TextAlignMode::SameX:
        for (Vec2& p : out)
            p.x = a.x;
        break;
    case TextAlignMode::SameY:
        for (Vec2& p : out)
            p.y = a.y;
        break;
    case TextAlignMode::OnLine:
        if (len2 <= 0.0)
            break;
        for (Vec2& p : out)
            p = a + d * ((p - a).dot(d) / len2);
        break;
    case TextAlignMode::Distribute: {
        if (out.empty())
            break;
        // L'ordine lungo a-b decide chi va dove (così i testi non si incrociano).
        std::vector<std::size_t> idx(out.size());
        std::iota(idx.begin(), idx.end(), std::size_t{0});
        std::stable_sort(idx.begin(), idx.end(), [&](std::size_t i, std::size_t j) {
            return (points[i] - a).dot(d) < (points[j] - a).dot(d);
        });
        const double n = static_cast<double>(out.size() - 1);
        for (std::size_t k = 0; k < idx.size(); ++k)
            out[idx[k]] = n > 0.0 ? a + d * (static_cast<double>(k) / n) : a;
        break;
    }
    }
    return out;
}

// ------------------------------------------------------------------ unione

std::string escapeForMText(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        if (c == '\\' || c == '{' || c == '}')
            out += '\\';
        out += c;
    }
    return out;
}

std::unique_ptr<MTextEntity> mergeTexts(const std::vector<const TextEntity*>& texts)
{
    std::vector<const TextEntity*> sorted;
    for (const TextEntity* t : texts)
        if (t)
            sorted.push_back(t);
    if (sorted.empty())
        return nullptr;
    // Dall'alto in basso: righe con la linea di base entro mezza altezza sono la stessa riga, da sinistra a destra.
    const double tol = sorted.front()->height * 0.5;
    std::stable_sort(sorted.begin(), sorted.end(), [tol](const TextEntity* a, const TextEntity* b) {
        const Vec2 p = a->origin(), q = b->origin();
        if (std::abs(p.y - q.y) > tol)
            return p.y > q.y;
        return p.x < q.x;
    });
    const TextEntity& first = *sorted.front();
    std::string content;
    for (const TextEntity* t : sorted) {
        if (!content.empty())
            content += "\\P";
        content += escapeForMText(t->text);
    }
    const auto box = first.box();
    auto m = std::make_unique<MTextEntity>(box[3], first.height, content, 0.0);
    m->rotation = first.effectiveRotation();
    m->style = first.style;
    m->attachment = 1;
    m->copyStyleFrom(first);
    m->setSpace(first.space());
    if (first.annotative()) {
        m->setAnnoScales(first.annoScales());
        m->setAnnoFactor(first.annoFactor());
    }
    return m;
}

// ------------------------------------------------------------------ altezza e giustificazione

void setTextHeight(Entity& e, double height)
{
    if (!(height > 0.0))
        return;
    if (e.type() == EntityType::Text)
        static_cast<TextEntity&>(e).height = height;   // posizione e punto di allineamento restano
    else if (e.type() == EntityType::MText)
        static_cast<MTextEntity&>(e).height = height;
    else if (e.type() == EntityType::AttDef)
        static_cast<AttDefEntity&>(e).text.height = height;
}

bool setTextJustification(TextEntity& t, int hAlign, int vAlign)
{
    if (hAlign == TextEntity::Aligned || hAlign == TextEntity::Fit || hAlign < 0 || hAlign > TextEntity::Middle
        || vAlign < TextEntity::Baseline || vAlign > TextEntity::Top)
        return false;
    if (t.hAlign == TextEntity::Aligned || t.hAlign == TextEntity::Fit) {
        // Da "allineato" o "adatta" si passa a un testo normale con la rotazione e l'altezza che si vedono.
        t.rotation = t.effectiveRotation();
    }
    if (hAlign == TextEntity::Middle)
        vAlign = TextEntity::Baseline;   // "Mezzo" ha già la sua posizione verticale
    const Vec2 before = t.origin();
    t.hAlign = hAlign;
    t.vAlign = vAlign;
    t.position = before;   // per sinistra / linea di base è il punto che conta; per le altre il primo punto del DXF
    t.alignPoint = before;
    // L'origine dipende linearmente dal punto di allineamento: basta una correzione.
    const Vec2 after = t.origin();
    t.alignPoint = t.alignPoint + (before - after);
    return true;
}

bool setMTextAttachment(MTextEntity& m, int attachment)
{
    if (attachment < 1 || attachment > 9)
        return false;
    const Vec2 before = m.box()[0];
    m.attachment = attachment;
    m.position = m.position + (before - m.box()[0]);
    return true;
}

bool parseJustification(const std::string& code, int& hAlign, int& vAlign, int& attachment)
{
    std::string c;
    for (char ch : code)
        c += static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    struct Entry {
        const char* code;
        int h, v, attach;
    };
    static const Entry kEntries[] = {
        {"S", TextEntity::Left, TextEntity::Baseline, 7},
        {"C", TextEntity::Center, TextEntity::Baseline, 8},
        {"D", TextEntity::Right, TextEntity::Baseline, 9},
        {"M", TextEntity::Middle, TextEntity::Baseline, 5},
        {"AS", TextEntity::Left, TextEntity::Top, 1},
        {"AC", TextEntity::Center, TextEntity::Top, 2},
        {"AD", TextEntity::Right, TextEntity::Top, 3},
        {"MS", TextEntity::Left, TextEntity::VMiddle, 4},
        {"MC", TextEntity::Center, TextEntity::VMiddle, 5},
        {"MD", TextEntity::Right, TextEntity::VMiddle, 6},
        {"BS", TextEntity::Left, TextEntity::Bottom, 7},
        {"BC", TextEntity::Center, TextEntity::Bottom, 8},
        {"BD", TextEntity::Right, TextEntity::Bottom, 9},
    };
    for (const Entry& e : kEntries)
        if (c == e.code) {
            hAlign = e.h;
            vAlign = e.v;
            attachment = e.attach;
            return true;
        }
    return false;
}

} // namespace cartesio
