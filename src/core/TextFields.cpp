#include "core/TextFields.h"

#include "core/TextTools.h"
#include "core/TitleBlock.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace cartesio {

namespace {

constexpr const char* kInvalid = "####";

const char* const kKnown[] = {"DATA", "NOMEFILE", "PERCORSO", "FOGLIO", "NUMFOGLI", "SCALA", "AREA", "LUNGHEZZA"};

const char* const kDays[] = {"domenica", "lunedì", "martedì", "mercoledì", "giovedì", "venerdì", "sabato"};
const char* const kMonths[] = {"gennaio", "febbraio", "marzo", "aprile", "maggio", "giugno",
                               "luglio", "agosto", "settembre", "ottobre", "novembre", "dicembre"};

std::string twoDigits(int v)
{
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%02d", v);
    return buffer;
}

// Prime tre lettere di un nome (le lettere accentate stanno solo in fondo: "lunedì" -> "lun").
std::string shortName(const char* name) { return std::string(name).substr(0, 3); }

std::vector<std::string> splitArgs(const std::string& args)
{
    std::istringstream in(args);
    std::vector<std::string> out;
    std::string word;
    while (in >> word)
        out.push_back(word);
    return out;
}

double parseDouble(const std::string& s, double fallback)
{
    std::string t = s;
    std::replace(t.begin(), t.end(), ',', '.');
    try {
        std::size_t used = 0;
        const double v = std::stod(t, &used);
        return used == t.size() && std::isfinite(v) ? v : fallback;
    } catch (...) {
        return fallback;
    }
}

EntityId parseId(const std::string& s)
{
    if (s.empty() || s.size() > 19 || !std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }))
        return 0;
    return static_cast<EntityId>(std::stoull(s));
}

// Ultima parte del percorso (dopo / o \).
std::string fileNameOf(const std::string& path)
{
    const auto slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string nativeSeparators(std::string path)
{
#ifdef _WIN32
    std::replace(path.begin(), path.end(), '/', '\\');
#endif
    return path;
}

// Scala della finestra per un testo in un layout: quella indicata, o quella che contiene il testo, o la più grande.
std::string viewportScale(const Document& doc, const Entity& owner, EntityId wanted)
{
    if (wanted != 0) {
        const Entity* e = doc.find(wanted);
        if (!e || e->type() != EntityType::Viewport)
            return kInvalid;
        return scaleText(static_cast<const ViewportEntity*>(e)->scale());
    }
    const int space = owner.space();
    if (space <= 0)
        return kInvalid;
    const Vec2 at = owner.bounds().center();
    const ViewportEntity* containing = nullptr;
    for (const auto& e : doc.entities()) {
        if (e->space() != space || e->type() != EntityType::Viewport)
            continue;
        const auto* vp = static_cast<const ViewportEntity*>(e.get());
        if (vp->containsPaperPoint(at) && (!containing || vp->width * vp->height < containing->width * containing->height))
            containing = vp;
    }
    if (containing)
        return scaleText(containing->scale());
    for (const auto& e : doc.entities())
        if (e->space() == space && e->type() == EntityType::Viewport)
            return titleBlockScale(doc, space);
    return kInvalid;
}

double loopArea(const std::vector<Vec2>& pts)
{
    double a = 0.0;
    for (std::size_t i = 0; i < pts.size(); ++i)
        a += cross(pts[i], pts[(i + 1) % pts.size()]);
    return a / 2.0;
}

bool insidePolygon(const std::vector<Vec2>& poly, Vec2 p)
{
    bool inside = false;
    for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
        if ((poly[i].y > p.y) != (poly[j].y > p.y)
            && p.x < (poly[j].x - poly[i].x) * (p.y - poly[i].y) / (poly[j].y - poly[i].y) + poly[i].x)
            inside = !inside;
    return inside;
}

} // namespace

std::vector<FieldToken> parseFieldTokens(const std::string& tpl)
{
    std::vector<FieldToken> out;
    std::size_t pos = 0;
    while ((pos = tpl.find("%<", pos)) != std::string::npos) {
        const auto close = tpl.find(">%", pos + 2);
        if (close == std::string::npos)
            break;
        const std::string inner = tpl.substr(pos + 2, close - pos - 2);
        const auto space = inner.find(' ');
        FieldToken t;
        t.begin = pos;
        t.end = close + 2;
        t.name = inner.substr(0, space);
        t.args = space == std::string::npos ? std::string() : inner.substr(space + 1);
        if (isKnownField(t.name)) {
            out.push_back(std::move(t));
            pos = close + 2;
        } else {
            pos += 2;   // non è un nostro campo: resta testo
        }
    }
    return out;
}

bool isKnownField(const std::string& name)
{
    return std::any_of(std::begin(kKnown), std::end(kKnown), [&](const char* k) { return name == k; });
}

std::string formatFieldDate(const std::tm& when, const std::string& format)
{
    std::string out;
    for (std::size_t i = 0; i < format.size();) {
        const char c = format[i];
        if (c == '\'') {   // testo fra apici: così com'è ('' = un apice)
            const auto end = format.find('\'', i + 1);
            if (end == i + 1)
                out += '\'';
            else
                out += format.substr(i + 1, end == std::string::npos ? std::string::npos : end - i - 1);
            i = end == std::string::npos ? format.size() : end + 1;
            continue;
        }
        if (std::string_view("dMyHms").find(c) == std::string_view::npos) {
            out += c;
            ++i;
            continue;
        }
        std::size_t n = 1;
        while (i + n < format.size() && format[i + n] == c)
            ++n;
        i += n;
        switch (c) {
        case 'd':
            if (n == 1)
                out += std::to_string(when.tm_mday);
            else if (n == 2)
                out += twoDigits(when.tm_mday);
            else {
                const char* day = kDays[std::clamp(when.tm_wday, 0, 6)];
                out += n == 3 ? shortName(day) : std::string(day);
            }
            break;
        case 'M':
            if (n == 1)
                out += std::to_string(when.tm_mon + 1);
            else if (n == 2)
                out += twoDigits(when.tm_mon + 1);
            else {
                const char* month = kMonths[std::clamp(when.tm_mon, 0, 11)];
                out += n == 3 ? shortName(month) : std::string(month);
            }
            break;
        case 'y':
            out += n == 2 ? twoDigits((when.tm_year + 1900) % 100) : std::to_string(when.tm_year + 1900);
            break;
        case 'H':
            out += n == 1 ? std::to_string(when.tm_hour) : twoDigits(when.tm_hour);
            break;
        case 'm':
            out += n == 1 ? std::to_string(when.tm_min) : twoDigits(when.tm_min);
            break;
        case 's':
            out += n == 1 ? std::to_string(when.tm_sec) : twoDigits(when.tm_sec);
            break;
        }
    }
    return out;
}

std::string formatFieldMeasure(double value, double factor, int decimals)
{
    const double v = value * factor;
    if (!std::isfinite(v))
        return kInvalid;
    decimals = std::clamp(decimals, 0, 8);
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.*f", decimals, v);
    std::string s = buffer;
    // "-0,00": il segno di un valore che si arrotonda a zero non serve.
    if (s[0] == '-' && s.find_first_not_of("-0.") == std::string::npos)
        s.erase(0, 1);
    std::replace(s.begin(), s.end(), '.', ',');
    return s;
}

bool entityLength(const Entity& e, double& length)
{
    switch (e.type()) {
    case EntityType::Line: case EntityType::Arc: case EntityType::Circle: case EntityType::Polyline:
    case EntityType::Ellipse: case EntityType::Spline:
        break;
    default:
        return false;
    }
    std::vector<Prim> prims;
    e.decompose(prims);
    length = 0.0;
    for (const Prim& p : prims)
        length += p.kind == Prim::Kind::Arc ? p.radius * p.sweep : distance(p.a, p.b);
    return true;
}

bool entityArea(const Entity& e, double& area)
{
    switch (e.type()) {
    case EntityType::Circle: {
        const double r = static_cast<const CircleEntity&>(e).radius;
        area = kPi * r * r;
        return true;
    }
    case EntityType::Ellipse: {
        const auto& el = static_cast<const EllipseEntity&>(e);
        if (!el.isFull())
            return false;
        const double a = el.majorAxis.length();
        area = kPi * a * a * el.ratio;
        return true;
    }
    case EntityType::Polyline: {
        const auto& p = static_cast<const PolylineEntity&>(e);
        if (!p.closed)
            return false;
        area = std::abs(p.area());
        return true;
    }
    case EntityType::Hatch: {
        // Pari/dispari: un contorno dentro un numero dispari di altri è un'isola (si toglie).
        const auto loops = static_cast<const HatchEntity&>(e).tessellatedLoops();
        area = 0.0;
        for (std::size_t i = 0; i < loops.size(); ++i) {
            if (loops[i].size() < 3)
                continue;
            int depth = 0;
            for (std::size_t j = 0; j < loops.size(); ++j)
                if (j != i && loops[j].size() >= 3 && insidePolygon(loops[j], loops[i].front()))
                    ++depth;
            area += (depth % 2 == 0 ? 1.0 : -1.0) * std::abs(loopArea(loops[i]));
        }
        area = std::abs(area);
        return true;
    }
    default:
        return false;
    }
}

FieldContext currentFieldContext(const Document& doc)
{
    FieldContext ctx;
    ctx.filePath = doc.filePath();
    const std::time_t now = std::time(nullptr);
#ifdef _WIN32
    localtime_s(&ctx.now, &now);
#else
    localtime_r(&now, &ctx.now);
#endif
    return ctx;
}

std::string evaluateField(const FieldToken& token, const Document& doc, const Entity& owner, const FieldContext& ctx)
{
    const auto args = splitArgs(token.args);
    if (token.name == "DATA") {
        const auto first = token.args.find_first_not_of(' ');
        return formatFieldDate(ctx.now, first == std::string::npos ? std::string("dd/MM/yyyy") : token.args.substr(first));
    }
    if (token.name == "NOMEFILE") {
        if (ctx.filePath.empty())
            return kInvalid;
        std::string name = fileNameOf(ctx.filePath);
        if (!args.empty() && (args[0] == "S" || args[0] == "s")) {   // senza estensione
            const auto dot = name.find_last_of('.');
            if (dot != std::string::npos && dot > 0)
                name.erase(dot);
        }
        return name;
    }
    if (token.name == "PERCORSO") {
        if (ctx.filePath.empty())
            return kInvalid;
        const auto slash = ctx.filePath.find_last_of("/\\");
        return nativeSeparators(slash == std::string::npos ? std::string() : ctx.filePath.substr(0, slash));
    }
    if (token.name == "FOGLIO") {
        if (owner.space() <= 0)
            return "Modello";
        const Layout* layout = doc.findLayout(owner.space());
        return layout ? layout->name : kInvalid;
    }
    if (token.name == "NUMFOGLI")
        return std::to_string(doc.layouts().size());
    if (token.name == "SCALA")
        return viewportScale(doc, owner, args.empty() ? 0 : parseId(args[0]));
    if (token.name == "AREA" || token.name == "LUNGHEZZA") {
        const Entity* target = args.empty() ? nullptr : doc.find(parseId(args[0]));
        if (!target)
            return kInvalid;
        const double factor = args.size() > 1 ? parseDouble(args[1], 1.0) : 1.0;
        const int decimals = args.size() > 2 ? static_cast<int>(parseDouble(args[2], 2.0)) : 2;
        double value = 0.0;
        const bool ok = token.name == "AREA" ? entityArea(*target, value) : entityLength(*target, value);
        return ok ? formatFieldMeasure(value, factor, decimals) : kInvalid;
    }
    return kInvalid;
}

std::string evaluateFieldTemplate(const std::string& tpl, const Document& doc, const Entity& owner,
                                  const FieldContext& ctx, bool mtext)
{
    std::string out;
    std::size_t pos = 0;
    for (const FieldToken& t : parseFieldTokens(tpl)) {
        out += tpl.substr(pos, t.begin - pos);
        const std::string value = evaluateField(t, doc, owner, ctx);
        out += mtext ? escapeForMText(value) : value;
        pos = t.end;
    }
    out += tpl.substr(pos);
    return out;
}

const std::string* fieldTemplateOf(const Entity& e)
{
    if (e.type() == EntityType::Text)
        return &static_cast<const TextEntity&>(e).fieldTemplate;
    if (e.type() == EntityType::MText)
        return &static_cast<const MTextEntity&>(e).fieldTemplate;
    return nullptr;
}

bool hasFields(const Entity& e)
{
    const std::string* tpl = fieldTemplateOf(e);
    return tpl && !tpl->empty();
}

std::vector<EntityId> fieldReferences(const std::string& tpl)
{
    std::vector<EntityId> ids;
    for (const FieldToken& t : parseFieldTokens(tpl)) {
        if (t.name != "AREA" && t.name != "LUNGHEZZA" && t.name != "SCALA")
            continue;
        const auto args = splitArgs(t.args);
        if (!args.empty())
            if (const EntityId id = parseId(args[0]); id != 0)
                ids.push_back(id);
    }
    return ids;
}

std::string remapFieldReferences(const std::string& tpl, const std::map<EntityId, EntityId>& map)
{
    std::string out;
    std::size_t pos = 0;
    for (const FieldToken& t : parseFieldTokens(tpl)) {
        out += tpl.substr(pos, t.begin - pos);
        pos = t.end;
        auto args = splitArgs(t.args);
        if ((t.name != "AREA" && t.name != "LUNGHEZZA" && t.name != "SCALA") || args.empty() || parseId(args[0]) == 0) {
            out += tpl.substr(t.begin, t.end - t.begin);
            continue;
        }
        const auto it = map.find(parseId(args[0]));
        args[0] = std::to_string(it == map.end() ? EntityId{0} : it->second);
        out += "%<" + t.name;
        for (const std::string& a : args)
            out += " " + a;
        out += ">%";
    }
    out += tpl.substr(pos);
    return out;
}

bool appendField(Entity& e, const std::string& code, const Document& doc, const FieldContext& ctx)
{
    const auto apply = [&](std::string& text, std::string& tpl, std::string& value, bool mtext) {
        // Modello che non corrisponde più al testo (cambiato a mano): si riparte dal testo.
        if (tpl.empty() || text != value)
            tpl = text;
        tpl += code;
        text = evaluateFieldTemplate(tpl, doc, e, ctx, mtext);
        value = text;
    };
    if (e.type() == EntityType::Text) {
        auto& t = static_cast<TextEntity&>(e);
        apply(t.text, t.fieldTemplate, t.fieldValue, false);
        return true;
    }
    if (e.type() == EntityType::MText) {
        auto& m = static_cast<MTextEntity&>(e);
        apply(m.text, m.fieldTemplate, m.fieldValue, true);
        return true;
    }
    return false;
}

FieldUpdate updateFields(Document& doc, const FieldContext& ctx, bool undoable)
{
    FieldUpdate result;
    std::vector<std::unique_ptr<Entity>> changed;
    std::vector<EntityId> ids;
    for (const auto& e : doc.entities()) {
        if (!hasFields(*e))
            continue;
        ++result.texts;
        auto copy = e->clone();
        const bool mtext = e->type() == EntityType::MText;
        std::string& text = mtext ? static_cast<MTextEntity&>(*copy).text : static_cast<TextEntity&>(*copy).text;
        std::string& tpl = mtext ? static_cast<MTextEntity&>(*copy).fieldTemplate : static_cast<TextEntity&>(*copy).fieldTemplate;
        std::string& value = mtext ? static_cast<MTextEntity&>(*copy).fieldValue : static_cast<TextEntity&>(*copy).fieldValue;
        if (text != value) {   // cambiato a mano: il testo resta com'è, senza campi
            tpl.clear();
            value.clear();
            ++result.detached;
        } else {
            const std::string fresh = evaluateFieldTemplate(tpl, doc, *e, ctx, mtext);
            if (fresh == text)
                continue;
            text = fresh;
            value = fresh;
            ++result.changed;
        }
        ids.push_back(e->id());
        changed.push_back(std::move(copy));
    }
    if (changed.empty())
        return result;
    if (undoable) {
        doc.commit(std::move(changed), ids);
    } else {
        for (auto& c : changed)
            doc.replaceWithoutUndo(std::move(c));
    }
    return result;
}

} // namespace cartesio
