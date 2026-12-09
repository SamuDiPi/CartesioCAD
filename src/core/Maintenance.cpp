#include "core/Maintenance.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <set>

namespace cartesio::maintenance {

namespace {

// Limiti per i dati letti da file o dall'assistente: testi, voci per scheda, schede e unità per libreria.
constexpr std::size_t kMaxName = 300;
constexpr std::size_t kMaxText = 8000;
constexpr std::size_t kMaxItems = 200;
constexpr std::size_t kMaxCards = 5000;
constexpr std::size_t kMaxUnits = 500;
constexpr std::size_t kMaxElements = 5000;

std::string lower(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {   // lettere accentate latine più comuni
            const auto n = static_cast<unsigned char>(s[i + 1]);
            const char* map = "aaaaaaaceeeeiiiidnooooo//uuuuyty";   // ×, ÷, Ø e ø separano (diametro)
            const unsigned idx = (n | 0x20) - 0xA0;
            if (n >= 0x80 && n <= 0xBF && idx < 32) {
                out += map[idx];
                ++i;
                continue;
            }
        }
        out += static_cast<char>(std::tolower(c));
    }
    return out;
}

std::string trim(std::string_view s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a])))
        ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])))
        --b;
    return std::string(s.substr(a, b - a));
}

// Taglia senza spezzare un carattere UTF-8.
std::string clip(std::string s, std::size_t max)
{
    s = trim(s);
    if (s.size() <= max)
        return s;
    std::size_t n = max;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80)
        --n;
    s.resize(n);
    return s;
}

std::vector<std::string> split(std::string_view s, char sep)
{
    std::vector<std::string> out;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= s.size(); ++i)
        if (i == s.size() || s[i] == sep) {
            out.push_back(trim(s.substr(start, i - start)));
            start = i + 1;
        }
    return out;
}

bool startsWith(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }

std::string str(const json::Value& o, const char* key, std::size_t max = kMaxText) { return clip(o[key].toString(), max); }

std::vector<std::string> names(const json::Value& v)
{
    std::vector<std::string> out;
    if (v.isString()) {
        for (const std::string& s : split(v.toString(), ';'))
            if (!s.empty() && out.size() < kMaxItems)
                out.push_back(clip(s, kMaxName));
        return out;
    }
    for (const json::Value& x : v.items())
        if (const std::string s = clip(x.toString(), kMaxName); !s.empty() && out.size() < kMaxItems)
            out.push_back(s);
    return out;
}

json::Value namesJson(const std::vector<std::string>& list)
{
    json::Value a = json::Value::array();
    for (const std::string& s : list)
        a.push(s);
    return a;
}

void setIf(json::Value& o, const char* key, const std::string& value)
{
    if (!value.empty())
        o.set(key, value);
}

} // namespace

// ------------------------------------------------------------------ nomi e frequenze

const char* whoName(Who w)
{
    switch (w) {
    case Who::User: return "utente";
    case Who::Technician: return "manutentore";
    case Who::Qualified: return "impresa abilitata";
    case Who::Verifier: return "organismo di verifica";
    }
    return "manutentore";
}

bool whoFromName(std::string_view name, Who& out)
{
    const std::string n = lower(trim(name));
    if (n.empty())
        return false;
    for (Who w : {Who::User, Who::Technician, Who::Qualified, Who::Verifier}) {
        const std::string full = whoName(w);
        if (full.rfind(n, 0) == 0 || n.rfind(full, 0) == 0) {
            out = w;
            return true;
        }
    }
    if (n.rfind("tecnic", 0) == 0 || n.rfind("personale", 0) == 0) {
        out = Who::Technician;
        return true;
    }
    if (n.rfind("organism", 0) == 0 || n.rfind("verific", 0) == 0) {
        out = Who::Verifier;
        return true;
    }
    return false;
}

Frequency Frequency::months(int m)
{
    if (m <= 0)
        return {0, Unit::WhenNeeded};
    if (m % 12 == 0)
        return {m / 12, Unit::Year};
    return {m, Unit::Month};
}

int Frequency::days() const
{
    switch (unit) {
    case Unit::Day: return value;
    case Unit::Week: return value * 7;
    case Unit::Month: return value * 30;
    case Unit::Year: return value * 365;
    case Unit::WhenNeeded: return 10000000;
    case Unit::OnFailure: return 10000001;
    }
    return 0;
}

std::string frequencyText(const Frequency& f)
{
    const auto every = [&f](const char* one, const char* many) {
        return f.value <= 1 ? std::string("ogni ") + one : "ogni " + std::to_string(f.value) + " " + many;
    };
    switch (f.unit) {
    case Frequency::Unit::Day: return every("giorno", "giorni");
    case Frequency::Unit::Week: return every("settimana", "settimane");
    case Frequency::Unit::Month: return every("mese", "mesi");
    case Frequency::Unit::Year: return every("anno", "anni");
    case Frequency::Unit::WhenNeeded: return "quando occorre";
    case Frequency::Unit::OnFailure: return "a guasto";
    }
    return "quando occorre";
}

bool parseFrequency(std::string_view text, Frequency& out)
{
    std::string t = lower(trim(text));
    if (t.empty())
        return false;
    if (startsWith(t, "quando") || t == "al bisogno" || t == "se necessario") {
        out = {0, Frequency::Unit::WhenNeeded};
        return true;
    }
    if (startsWith(t, "a guasto") || t == "guasto" || startsWith(t, "a rottura")) {
        out = {0, Frequency::Unit::OnFailure};
        return true;
    }
    if (startsWith(t, "ogni"))
        t = trim(t.substr(4));
    int value = 1;
    std::size_t i = 0;
    if (i < t.size() && std::isdigit(static_cast<unsigned char>(t[i]))) {
        value = 0;
        while (i < t.size() && std::isdigit(static_cast<unsigned char>(t[i]))) {
            value = value * 10 + (t[i] - '0');
            if (value > 1000)
                return false;
            ++i;
        }
    }
    const std::string unit = trim(t.substr(i));
    Frequency f{value, Frequency::Unit::Month};
    if (unit.empty()) {
        if (i == 0)
            return false;
        f = Frequency::months(value);   // numero solo: mesi
        out = f;
        return true;
    }
    if (startsWith(unit, "giorn"))
        f.unit = Frequency::Unit::Day;
    else if (startsWith(unit, "settiman"))
        f.unit = Frequency::Unit::Week;
    else if (startsWith(unit, "mes"))
        f.unit = Frequency::Unit::Month;
    else if (startsWith(unit, "ann"))
        f.unit = Frequency::Unit::Year;
    else
        return false;
    if (value < 1)
        return false;
    out = f;
    return true;
}

// ------------------------------------------------------------------ piano e librerie

const Card* Plan::card(const std::string& id) const
{
    for (const Card& c : cards)
        if (c.id == id)
            return &c;
    return nullptr;
}

Card* Plan::card(const std::string& id)
{
    for (Card& c : cards)
        if (c.id == id)
            return &c;
    return nullptr;
}

const Unit* Plan::unit(const std::string& id) const
{
    for (const Unit& u : units)
        if (u.id == id)
            return &u;
    return nullptr;
}

Unit* Plan::unit(const std::string& id)
{
    for (Unit& u : units)
        if (u.id == id)
            return &u;
    return nullptr;
}

const Unit* Library::unit(const std::string& id) const
{
    for (const Unit& u : units)
        if (u.id == id)
            return &u;
    return nullptr;
}

const Card* Library::card(const std::string& id) const
{
    for (const Card& c : cards)
        if (c.id == id)
            return &c;
    return nullptr;
}

std::string makeId(std::string_view text)
{
    std::string out;
    for (char ch : lower(trim(text))) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_')
            out += ch;
        else if ((std::isspace(static_cast<unsigned char>(ch)) || ch == '/' || ch == '.' || ch == '\'') && !out.empty() && out.back() != '-')
            out += '-';
    }
    while (!out.empty() && out.back() == '-')
        out.pop_back();
    if (out.size() > 40)
        out.resize(40);
    return out;
}

std::vector<std::string> words(std::string_view text)
{
    std::vector<std::string> out;
    std::string cur;
    for (char ch : lower(text)) {
        if (std::isalnum(static_cast<unsigned char>(ch))) {
            cur += ch;
        } else if (!cur.empty()) {
            out.push_back(cur);
            cur.clear();
        }
    }
    if (!cur.empty())
        out.push_back(cur);
    return out;
}

std::string matchCard(std::string_view text, const std::vector<Card>& cards)
{
    const std::vector<std::string> ws = words(text);
    std::string best;
    std::size_t bestScore = 0;
    for (const Card& c : cards) {
        for (const std::string& keyword : split(c.keywords, ';')) {
            const std::vector<std::string> kw = words(keyword);
            if (kw.empty())
                continue;
            std::size_t score = 0;
            bool all = true;
            for (const std::string& k : kw) {
                // Parole di tre lettere o meno (sigle): uguali; le altre: radice all'inizio della parola.
                const bool found = std::any_of(ws.begin(), ws.end(), [&k](const std::string& w) {
                    return k.size() <= 3 ? w == k : w.rfind(k, 0) == 0;
                });
                if (!found) {
                    all = false;
                    break;
                }
                score += k.size();
            }
            if (all && score > bestScore) {
                bestScore = score;
                best = c.id;
            }
        }
    }
    return best;
}

// ------------------------------------------------------------------ JSON di schede e unità

namespace {

json::Value requirementJson(const Requirement& r)
{
    json::Value o = json::Value::object();
    o.set("nome", r.name);
    setIf(o, "classe_requisiti", r.reqClass);
    setIf(o, "classe_esigenza", r.needClass);
    setIf(o, "descrizione", r.description);
    setIf(o, "prestazioni", r.performance);
    setIf(o, "livello_minimo", r.minimum);
    return o;
}

bool requirementFrom(const json::Value& v, Requirement& r, std::string* error, const std::string& where)
{
    r = Requirement{};
    if (v.isString()) {   // versione 1: una prestazione per riga
        r.name = clip(v.toString(), kMaxName);
    } else {
        r.name = str(v, "nome", kMaxName);
        r.reqClass = str(v, "classe_requisiti", kMaxName);
        r.needClass = str(v, "classe_esigenza", kMaxName);
        r.description = str(v, "descrizione");
        r.performance = str(v, "prestazioni");
        r.minimum = str(v, "livello_minimo");
    }
    if (r.name.empty()) {
        if (error)
            *error = where + ": un requisito senza nome";
        return false;
    }
    return true;
}

json::Value activityJson(const Activity& a, bool control)
{
    json::Value o = json::Value::object();
    o.set("nome", a.name);
    setIf(o, "descrizione", a.description);
    if (control)
        setIf(o, "tipologia", a.type);
    o.set("frequenza", frequencyText(a.frequency));
    o.set("esecutore", whoName(a.who));
    setIf(o, "ditte", a.trades);
    if (!a.requirements.empty())
        o.set("requisiti", namesJson(a.requirements));
    if (!a.anomalies.empty())
        o.set("anomalie", namesJson(a.anomalies));
    return o;
}

bool activityFrom(const json::Value& v, Activity& a, std::string* error, const std::string& where)
{
    a = Activity{};
    a.name = str(v, "nome", kMaxName);
    a.description = str(v, "descrizione");
    if (a.name.empty() && a.description.empty()) {
        if (error)
            *error = where + ": un'attività senza nome né descrizione";
        return false;
    }
    a.type = str(v, "tipologia", kMaxName);
    const json::Value& f = v["frequenza"];
    const json::Value& m = v["mesi"];   // versione 1
    if (!f.isNull()) {
        if (!parseFrequency(f.toString(), a.frequency)) {
            if (error)
                *error = where + ", " + a.title() + ": frequenza \"" + clip(f.toString(), 60) +
                         "\" non valida (es. \"6 mesi\", \"ogni anno\", \"quando occorre\", \"a guasto\")";
            return false;
        }
    } else if (!m.isNull()) {
        const double months = m.toNumber(-1.0);
        if (!(months >= 0.0 && months <= 1200.0)) {
            if (error)
                *error = where + ", " + a.title() + ": mesi da 0 (quando occorre) a 1200";
            return false;
        }
        a.frequency = Frequency::months(static_cast<int>(months));
    }
    const std::string who = str(v, "esecutore", kMaxName);
    if (!who.empty() && !whoFromName(who, a.who)) {
        if (error)
            *error = where + ", " + a.title() + ": esecutore \"" + clip(who, 60) +
                     "\" sconosciuto (utente, manutentore, impresa abilitata, organismo di verifica)";
        return false;
    }
    a.trades = str(v, "ditte", kMaxName);
    a.requirements = names(v["requisiti"]);
    a.anomalies = names(v["anomalie"]);
    return true;
}

template <class T, class F>
bool listFrom(const json::Value& v, std::vector<T>& out, F read)
{
    out.clear();
    for (const json::Value& x : v.items()) {
        if (out.size() >= kMaxItems)
            break;
        T item;
        if (!read(x, item))
            return false;
        out.push_back(std::move(item));
    }
    return true;
}

} // namespace

json::Value unitToJson(const Unit& u)
{
    json::Value o = json::Value::object();
    o.set("id", u.id);
    o.set("nome", u.name);
    setIf(o, "descrizione", u.description);
    json::Value reqs = json::Value::array();
    for (const Requirement& r : u.requirements)
        reqs.push(requirementJson(r));
    o.set("requisiti", std::move(reqs));
    setIf(o, "origine", u.origin);
    return o;
}

bool unitFromJson(const json::Value& v, Unit& u, std::string* error)
{
    u = Unit{};
    if (!v.isObject()) {
        if (error)
            *error = "un'unità tecnologica non è un oggetto";
        return false;
    }
    u.name = str(v, "nome", kMaxName);
    u.id = makeId(v.has("id") ? v.str("id") : u.name);
    if (u.id.empty() || u.name.empty()) {
        if (error)
            *error = "ogni unità tecnologica vuole id e nome";
        return false;
    }
    u.description = str(v, "descrizione");
    u.origin = str(v, "origine", kMaxName);
    const std::string where = "unità " + u.id;
    return listFrom(v["requisiti"], u.requirements,
                    [&](const json::Value& x, Requirement& r) { return requirementFrom(x, r, error, where); });
}

json::Value cardToJson(const Card& c)
{
    json::Value o = json::Value::object();
    o.set("id", c.id);
    o.set("nome", c.name);
    o.set("unita", c.unit);
    setIf(o, "descrizione", c.description);
    setIf(o, "uso", c.use);
    json::Value reqs = json::Value::array(), anomalies = json::Value::array(), controls = json::Value::array(),
                interventions = json::Value::array();
    for (const Requirement& r : c.requirements)
        reqs.push(requirementJson(r));
    for (const Anomaly& a : c.anomalies) {
        json::Value x = json::Value::object();
        x.set("nome", a.name);
        setIf(x, "descrizione", a.description);
        anomalies.push(std::move(x));
    }
    for (const Activity& a : c.controls)
        controls.push(activityJson(a, true));
    for (const Activity& a : c.interventions)
        interventions.push(activityJson(a, false));
    o.set("requisiti", std::move(reqs));
    o.set("anomalie", std::move(anomalies));
    o.set("controlli", std::move(controls));
    o.set("interventi", std::move(interventions));
    setIf(o, "riferimenti", c.references);
    setIf(o, "parole", c.keywords);
    setIf(o, "origine", c.origin);
    return o;
}

bool cardFromJson(const json::Value& v, Card& c, std::string* error)
{
    c = Card{};
    if (!v.isObject()) {
        if (error)
            *error = "una scheda non è un oggetto";
        return false;
    }
    c.name = str(v, "nome", kMaxName);
    c.id = makeId(v.has("id") ? v.str("id") : c.name);
    if (c.id.empty() || c.name.empty()) {
        if (error)
            *error = "ogni scheda vuole id e nome";
        return false;
    }
    c.unit = makeId(v.str("unita"));
    if (c.unit.empty() && v.has("famiglia"))   // versione 1
        c.unit = makeId(v.str("famiglia"));
    c.description = str(v, "descrizione");
    c.use = str(v, "uso");
    c.references = str(v, "riferimenti", 2000);
    c.keywords = str(v, v.has("parole") ? "parole" : "parole_chiave", 2000);
    c.origin = str(v, "origine", kMaxName);
    const std::string where = "scheda " + c.id;
    const json::Value& reqs = v.has("requisiti") ? v["requisiti"] : v["prestazioni"];   // versione 1: prestazioni
    if (!listFrom(reqs, c.requirements, [&](const json::Value& x, Requirement& r) { return requirementFrom(x, r, error, where); }))
        return false;
    if (!listFrom(v["anomalie"], c.anomalies, [&](const json::Value& x, Anomaly& a) {
            a.name = clip(x.isString() ? x.toString() : x.str("nome"), kMaxName);
            a.description = x.isString() ? std::string() : str(x, "descrizione");
            if (a.name.empty() && error)
                *error = where + ": un'anomalia senza nome";
            return !a.name.empty();
        }))
        return false;
    if (!listFrom(v["controlli"], c.controls, [&](const json::Value& x, Activity& a) { return activityFrom(x, a, error, where); }))
        return false;
    if (!listFrom(v["interventi"], c.interventions, [&](const json::Value& x, Activity& a) {
            if (!activityFrom(x, a, error, where))
                return false;
            a.type.clear();
            a.requirements.clear();
            a.anomalies.clear();
            return true;
        }))
        return false;
    return true;
}

// ------------------------------------------------------------------ librerie JSON

namespace {

// Le schede della versione 1 hanno la famiglia al posto dell'unità: l'unità si crea con quel nome.
void addFamilyUnits(const json::Value& cards, Library& lib)
{
    for (const json::Value& v : cards.items())
        if (v.has("famiglia") && !v.has("unita")) {
            const std::string name = str(v, "famiglia", kMaxName);
            const std::string id = makeId(name);
            if (!id.empty() && !lib.unit(id) && lib.units.size() < kMaxUnits)
                lib.units.push_back(Unit{id, name, {}, {}, {}});
        }
}

} // namespace

bool libraryFromJson(std::string_view text, Library& out, std::string* error)
{
    json::Value root;
    std::string why;
    if (!json::parse(text, root, &why)) {
        if (error)
            *error = "JSON non valido, " + why;
        return false;
    }
    if (!root.isObject()) {
        if (error)
            *error = "il file non contiene un oggetto JSON";
        return false;
    }
    const std::string format = root.str("formato");
    if (!format.empty() && format != "cartesiocad-manutenzione") {
        if (error)
            *error = "formato \"" + clip(format, 60) + "\" sconosciuto (atteso \"cartesiocad-manutenzione\")";
        return false;
    }
    if (root["versione"].toNumber(1) > 2) {
        if (error)
            *error = "libreria di una versione più recente di CartesioCAD";
        return false;
    }
    Library lib;
    lib.name = str(root, "nome", kMaxName);
    lib.source = str(root, "fonte", kMaxName);
    lib.author = str(root, "autore", kMaxName);
    lib.license = str(root, "licenza", kMaxName);
    lib.notes = str(root, "note");
    const json::Value& units = root["unita"];
    const json::Value& cards = root["schede"];
    if (units.size() > kMaxUnits || cards.size() > kMaxCards) {
        if (error)
            *error = "al massimo " + std::to_string(kMaxUnits) + " unità e " + std::to_string(kMaxCards) + " schede";
        return false;
    }
    for (const json::Value& v : units.items()) {
        Unit u;
        if (!unitFromJson(v, u, error))
            return false;
        lib.units.push_back(std::move(u));
    }
    addFamilyUnits(cards, lib);
    for (const json::Value& v : cards.items()) {
        Card c;
        if (!cardFromJson(v, c, error))
            return false;
        lib.cards.push_back(std::move(c));
    }
    if (lib.units.empty() && lib.cards.empty()) {
        if (error)
            *error = "la libreria non ha né unità né schede";
        return false;
    }
    out = std::move(lib);
    return true;
}

std::string libraryToJson(const Library& lib)
{
    json::Value root = json::Value::object();
    root.set("formato", "cartesiocad-manutenzione");
    root.set("versione", 2);
    root.set("nome", lib.name);
    root.set("fonte", lib.source);
    root.set("autore", lib.author);
    root.set("licenza", lib.license);
    setIf(root, "note", lib.notes);
    json::Value units = json::Value::array(), cards = json::Value::array();
    for (const Unit& u : lib.units) {
        json::Value o = unitToJson(u);
        o.set("origine", json::Value());   // l'origine è la libreria stessa
        json::Value clean = json::Value::object();
        for (const auto& [k, v] : o.members())
            if (k != "origine")
                clean.set(k, v);
        units.push(std::move(clean));
    }
    for (const Card& c : lib.cards) {
        const json::Value o = cardToJson(c);
        json::Value clean = json::Value::object();
        for (const auto& [k, v] : o.members())
            if (k != "origine")
                clean.set(k, v);
        cards.push(std::move(clean));
    }
    root.set("unita", std::move(units));
    root.set("schede", std::move(cards));
    return json::dump(root, 2) + "\n";
}

std::string licenseProblem(std::string_view license)
{
    const std::string l = lower(trim(license));
    if (l.empty())
        return "manca la licenza: indica con quale licenza sono pubblicati i dati, oppure \"personale\" se le schede "
               "le hai scritte tu o il tuo studio";
    for (const char* refused : {"riservat", "proprietar", "tutti i diritti", "all rights", "copyright", "confidenzial", "uso interno"})
        if (l.find(refused) != std::string::npos && l.find("permesso") == std::string::npos)
            return "la licenza \"" + clip(std::string(license), 80) + "\" non permette di riusare i dati: servono schede "
                   "tue, dati con una licenza aperta o un permesso scritto (\"permesso: ...\")";
    if (startsWith(l, "permesso")) {
        if (trim(l.substr(8)).size() < 6)
            return "indica il permesso: chi l'ha dato e quando (es. \"permesso: lettera del 12/03/2026 di ...\")";
        return {};
    }
    for (const char* ok : {"personale", "propria", "proprie", "scritte da", "cc0", "cc-by", "cc by", "creative commons", "gpl",
                           "lgpl", "agpl", "mit", "bsd", "apache", "odbl", "odc-by", "odc by", "pddl", "iodl",
                           "italian open data", "pubblico dominio", "public domain", "eupl", "mpl"})
        if (startsWith(l, ok))
            return {};
    return "licenza \"" + clip(std::string(license), 80) + "\" non riconosciuta. Valgono: \"personale\" (schede scritte da "
           "te o dal tuo studio), licenze aperte (CC0, CC BY, CC BY-SA, ODbL, IODL, GPL, MIT...) o \"permesso: ...\" con "
           "il permesso scritto di chi possiede i dati";
}

std::vector<std::string> checkLibrary(const Library& lib, const std::vector<Unit>& known)
{
    std::vector<std::string> problems;
    const auto add = [&problems](std::string p) {
        if (problems.size() < 50)
            problems.push_back(std::move(p));
    };
    std::set<std::string> unitIds, cardIds;
    for (const Unit& u : lib.units)
        if (!unitIds.insert(u.id).second)
            add("unità \"" + u.id + "\" ripetuta");
    const auto findUnit = [&](const std::string& id) -> const Unit* {
        if (const Unit* u = lib.unit(id))
            return u;
        for (const Unit& u : known)
            if (u.id == id)
                return &u;
        return nullptr;
    };
    for (const Card& c : lib.cards) {
        const std::string where = "scheda " + c.id;
        if (!cardIds.insert(c.id).second)
            add(where + " ripetuta");
        const Unit* u = findUnit(c.unit);
        if (c.unit.empty())
            add(where + ": manca l'unità tecnologica");
        else if (!u)
            add(where + ": l'unità \"" + c.unit + "\" non c'è");
        if (c.controls.empty() && c.interventions.empty())
            add(where + ": nessun controllo e nessun intervento");
        for (const Activity& a : c.controls) {
            for (const std::string& r : a.requirements) {
                const auto same = [&r](const Requirement& x) { return lower(x.name) == lower(r); };
                if (std::none_of(c.requirements.begin(), c.requirements.end(), same)
                    && (!u || std::none_of(u->requirements.begin(), u->requirements.end(), same)))
                    add(where + ", " + a.title() + ": il requisito \"" + r + "\" non c'è");
            }
            for (const std::string& n : a.anomalies)
                if (std::none_of(c.anomalies.begin(), c.anomalies.end(), [&n](const Anomaly& x) { return lower(x.name) == lower(n); }))
                    add(where + ", " + a.title() + ": l'anomalia \"" + n + "\" non c'è");
        }
    }
    return problems;
}

Library mergeLibraries(const std::vector<const Library*>& libs)
{
    Library out;
    for (const Library* lib : libs) {
        if (!lib)
            continue;
        if (out.name.empty()) {
            out.name = lib->name;
            out.source = lib->source;
            out.author = lib->author;
            out.license = lib->license;
        }
        for (const Unit& u : lib->units) {
            auto it = std::find_if(out.units.begin(), out.units.end(), [&u](const Unit& x) { return x.id == u.id; });
            if (it != out.units.end())
                *it = u;
            else
                out.units.push_back(u);
        }
        for (const Card& c : lib->cards) {
            auto it = std::find_if(out.cards.begin(), out.cards.end(), [&c](const Card& x) { return x.id == c.id; });
            if (it != out.cards.end())
                *it = c;
            else
                out.cards.push_back(c);
        }
    }
    return out;
}

// ------------------------------------------------------------------ librerie CSV

namespace {

bool formulaStart(std::string_view s)
{
    return !s.empty() && std::string_view("=+-@\t\r").find(s.front()) != std::string_view::npos;
}

// Toglie l'apostrofo che csvCell mette davanti alle celle che sembrerebbero formule.
std::string unguardCell(std::string s)
{
    if (s.size() > 1 && s.front() == '\'' && formulaStart(std::string_view(s).substr(1)))
        s.erase(0, 1);
    return s;
}

std::vector<std::vector<std::string>> parseCsv(std::string_view text, char sep)
{
    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> row;
    std::string cell;
    bool quoted = false, any = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quoted) {
            if (c == '"') {
                if (i + 1 < text.size() && text[i + 1] == '"') {
                    cell += '"';
                    ++i;
                } else {
                    quoted = false;
                }
            } else {
                cell += c;
            }
            continue;
        }
        if (c == '"') {
            quoted = true;
            any = true;
        } else if (c == sep) {
            row.push_back(unguardCell(trim(cell)));
            cell.clear();
            any = true;
        } else if (c == '\n' || c == '\r') {
            if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n')
                ++i;
            if (any || !cell.empty()) {
                row.push_back(unguardCell(trim(cell)));
                rows.push_back(std::move(row));
            }
            row.clear();
            cell.clear();
            any = false;
        } else {
            cell += c;
            any = true;
        }
    }
    if (any || !cell.empty()) {
        row.push_back(unguardCell(trim(cell)));
        rows.push_back(std::move(row));
    }
    return rows;
}

const char* kCsvColumns[] = {"tipo", "unita", "scheda", "nome", "descrizione", "tipologia", "frequenza", "esecutore", "ditte",
                             "classe_requisiti", "classe_esigenza", "prestazioni", "livello_minimo", "collegati", "uso",
                             "riferimenti", "parole"};

} // namespace

std::string csvCell(std::string s)
{
    if (formulaStart(s))
        s.insert(0, 1, '\'');
    if (s.find_first_of(";\"\n\r") == std::string::npos)
        return s;
    std::string q = "\"";
    for (char c : s)
        q += c == '"' ? std::string("\"\"") : std::string(1, c);
    return q + "\"";
}

bool libraryFromCsv(std::string_view text, Library& out, std::string* error)
{
    if (startsWith(text, "\xEF\xBB\xBF"))
        text.remove_prefix(3);
    const std::size_t eol = text.find_first_of("\r\n");
    const std::string_view header = text.substr(0, eol);
    const char sep = std::count(header.begin(), header.end(), ';') >= std::count(header.begin(), header.end(), ',') ? ';' : ',';
    const auto rows = parseCsv(text, sep);
    if (rows.empty()) {
        if (error)
            *error = "il file è vuoto";
        return false;
    }
    std::map<std::string, std::size_t> col;
    for (std::size_t i = 0; i < rows[0].size(); ++i)
        col[makeId(rows[0][i])] = i;
    for (const char* need : {"tipo", "nome"})
        if (!col.count(need)) {
            if (error)
                *error = std::string("manca la colonna \"") + need + "\" nella prima riga (intestazione)";
            return false;
        }
    // makeId cambia "_" in "_" e "classe requisiti" in "classe-requisiti": si accettano entrambe le forme.
    const auto get = [&col](const std::vector<std::string>& row, const char* name) -> std::string {
        auto it = col.find(name);
        if (it == col.end()) {
            std::string alt = name;
            std::replace(alt.begin(), alt.end(), '_', '-');
            it = col.find(alt);
        }
        if (it == col.end() || it->second >= row.size())
            return {};
        return clip(row[it->second], kMaxText);
    };
    Library lib;
    for (std::size_t r = 1; r < rows.size(); ++r) {
        const auto& row = rows[r];
        const std::string line = "riga " + std::to_string(r + 1);
        const std::string kind = makeId(get(row, "tipo"));
        const std::string name = clip(get(row, "nome"), kMaxName);
        if (kind.empty() && name.empty())
            continue;
        const auto fail = [&](const std::string& why) {
            if (error)
                *error = line + ": " + why;
            return false;
        };
        if (name.empty())
            return fail("manca il nome");
        const std::string unitId = makeId(get(row, "unita"));
        const std::string cardId = makeId(get(row, "scheda"));
        Card* card = nullptr;
        if (kind != "unita" && !cardId.empty()) {
            for (Card& c : lib.cards)
                if (c.id == cardId)
                    card = &c;
        }
        if (kind == "unita") {
            Unit u;
            u.id = unitId.empty() ? makeId(name) : unitId;
            u.name = name;
            u.description = get(row, "descrizione");
            if (lib.unit(u.id))
                return fail("unità \"" + u.id + "\" ripetuta");
            if (lib.units.size() >= kMaxUnits)
                return fail("troppe unità");
            lib.units.push_back(std::move(u));
        } else if (kind == "scheda") {
            Card c;
            c.id = cardId.empty() ? makeId(name) : cardId;
            c.name = name;
            c.unit = unitId;
            c.description = get(row, "descrizione");
            c.use = get(row, "uso");
            c.references = get(row, "riferimenti");
            c.keywords = get(row, "parole");
            if (lib.card(c.id))
                return fail("scheda \"" + c.id + "\" ripetuta");
            if (lib.cards.size() >= kMaxCards)
                return fail("troppe schede");
            lib.cards.push_back(std::move(c));
        } else if (kind == "requisito") {
            Requirement q{name, get(row, "classe_requisiti"), get(row, "classe_esigenza"), get(row, "descrizione"),
                          get(row, "prestazioni"), get(row, "livello_minimo")};
            if (cardId.empty()) {
                auto it = std::find_if(lib.units.begin(), lib.units.end(), [&unitId](const Unit& u) { return u.id == unitId; });
                if (it == lib.units.end())
                    return fail("l'unità \"" + unitId + "\" va scritta prima, in una riga di tipo unita");
                if (it->requirements.size() < kMaxItems)
                    it->requirements.push_back(std::move(q));
            } else {
                if (!card)
                    return fail("la scheda \"" + cardId + "\" va scritta prima, in una riga di tipo scheda");
                if (card->requirements.size() < kMaxItems)
                    card->requirements.push_back(std::move(q));
            }
        } else if (kind == "anomalia" || kind == "controllo" || kind == "intervento") {
            if (!card)
                return fail("la scheda \"" + cardId + "\" va scritta prima, in una riga di tipo scheda");
            if (kind == "anomalia") {
                if (card->anomalies.size() < kMaxItems)
                    card->anomalies.push_back({name, get(row, "descrizione")});
                continue;
            }
            Activity a;
            a.name = name;
            a.description = get(row, "descrizione");
            const std::string freq = get(row, "frequenza");
            if (!freq.empty() && !parseFrequency(freq, a.frequency))
                return fail("frequenza \"" + clip(freq, 60) + "\" non valida (es. \"6 mesi\", \"ogni anno\", \"quando occorre\")");
            const std::string who = get(row, "esecutore");
            if (!who.empty() && !whoFromName(who, a.who))
                return fail("esecutore \"" + clip(who, 60) + "\" sconosciuto (utente, manutentore, impresa abilitata, organismo di verifica)");
            a.trades = clip(get(row, "ditte"), kMaxName);
            if (kind == "controllo") {
                a.type = clip(get(row, "tipologia"), kMaxName);
                for (const std::string& part : split(get(row, "collegati"), '|')) {
                    const std::size_t colon = part.find(':');
                    if (colon == std::string::npos)
                        continue;
                    const std::string what = lower(trim(part.substr(0, colon)));
                    for (const std::string& n : split(part.substr(colon + 1), ';'))
                        if (!n.empty())
                            (startsWith(what, "requisit") ? a.requirements : a.anomalies).push_back(clip(n, kMaxName));
                }
                if (card->controls.size() < kMaxItems)
                    card->controls.push_back(std::move(a));
            } else if (card->interventions.size() < kMaxItems) {
                card->interventions.push_back(std::move(a));
            }
        } else {
            return fail("tipo \"" + clip(get(row, "tipo"), 40) + "\" sconosciuto (unita, scheda, requisito, anomalia, controllo, intervento)");
        }
    }
    if (lib.units.empty() && lib.cards.empty()) {
        if (error)
            *error = "nessuna unità e nessuna scheda";
        return false;
    }
    out = std::move(lib);
    return true;
}

std::string libraryToCsv(const Library& lib)
{
    std::string out = "\xEF\xBB\xBF";
    for (std::size_t i = 0; i < std::size(kCsvColumns); ++i)
        out += std::string(i ? ";" : "") + kCsvColumns[i];
    out += "\r\n";
    const auto line = [&out](std::map<std::string, std::string> v) {
        for (std::size_t i = 0; i < std::size(kCsvColumns); ++i)
            out += std::string(i ? ";" : "") + csvCell(v[kCsvColumns[i]]);
        out += "\r\n";
    };
    const auto requirement = [&line](const std::string& unit, const std::string& card, const Requirement& r) {
        line({{"tipo", "requisito"}, {"unita", unit}, {"scheda", card}, {"nome", r.name}, {"descrizione", r.description},
              {"classe_requisiti", r.reqClass}, {"classe_esigenza", r.needClass}, {"prestazioni", r.performance},
              {"livello_minimo", r.minimum}});
    };
    for (const Unit& u : lib.units) {
        line({{"tipo", "unita"}, {"unita", u.id}, {"nome", u.name}, {"descrizione", u.description}});
        for (const Requirement& r : u.requirements)
            requirement(u.id, "", r);
    }
    for (const Card& c : lib.cards) {
        line({{"tipo", "scheda"}, {"unita", c.unit}, {"scheda", c.id}, {"nome", c.name}, {"descrizione", c.description},
              {"uso", c.use}, {"riferimenti", c.references}, {"parole", c.keywords}});
        for (const Requirement& r : c.requirements)
            requirement(c.unit, c.id, r);
        for (const Anomaly& a : c.anomalies)
            line({{"tipo", "anomalia"}, {"unita", c.unit}, {"scheda", c.id}, {"nome", a.name}, {"descrizione", a.description}});
        for (int pass = 0; pass < 2; ++pass)
            for (const Activity& a : pass == 0 ? c.controls : c.interventions) {
                std::string linked;
                const auto join = [](const std::vector<std::string>& v) {
                    std::string s;
                    for (const std::string& x : v)
                        s += (s.empty() ? "" : "; ") + x;
                    return s;
                };
                if (!a.requirements.empty())
                    linked += "requisiti: " + join(a.requirements);
                if (!a.anomalies.empty())
                    linked += (linked.empty() ? "" : " | ") + std::string("anomalie: ") + join(a.anomalies);
                line({{"tipo", pass == 0 ? "controllo" : "intervento"}, {"unita", c.unit}, {"scheda", c.id}, {"nome", a.name},
                      {"descrizione", a.description}, {"tipologia", a.type}, {"frequenza", frequencyText(a.frequency)},
                      {"esecutore", whoName(a.who)}, {"ditte", a.trades}, {"collegati", linked}});
            }
    }
    return out;
}

// ------------------------------------------------------------------ libreria interna

namespace {
#include "maintenance_library.inc"   // generato da CMake: kBuiltinLibrary (data/manutenzione/cartesiocad-impianti-elettrici.json)
} // namespace

const Library& builtinLibrary()
{
    static const Library lib = [] {
        Library l;
        std::string error;
        const std::string_view text(reinterpret_cast<const char*>(kBuiltinLibrary), sizeof kBuiltinLibrary);
        if (!libraryFromJson(text, l, &error)) {
            std::fprintf(stderr, "libreria interna della manutenzione non valida: %s\n", error.c_str());
            l = Library{};
        }
        for (Unit& u : l.units)
            u.origin = "CartesioCAD";
        for (Card& c : l.cards)
            c.origin = "CartesioCAD";
        return l;
    }();
    return lib;
}

const std::vector<Card>& builtinCards() { return builtinLibrary().cards; }

// ------------------------------------------------------------------ JSON del piano

std::string planToJson(const Plan& p)
{
    json::Value o = json::Value::object();
    o.set("versione", 2);
    o.set("opera", p.work);
    o.set("committente", p.client);
    o.set("comune", p.municipality);
    o.set("provincia", p.province);
    o.set("redattore", p.author);
    o.set("studio", p.firm);
    o.set("data", p.date);
    setIf(o, "corpo", p.body);
    o.set("premessa", p.introduction);
    json::Value elements = json::Value::array(), units = json::Value::array(), cards = json::Value::array();
    for (const Element& e : p.elements) {
        json::Value x = json::Value::object();
        x.set("id", e.id);
        x.set("nome", e.name);
        x.set("scheda", e.card);
        x.set("quantita", e.quantity);
        x.set("unita", e.unit);
        setIf(x, "ubicazione", e.location);
        setIf(x, "origine", e.origin);
        setIf(x, "note", e.notes);
        elements.push(std::move(x));
    }
    for (const Unit& u : p.units)
        units.push(unitToJson(u));
    for (const Card& c : p.cards)
        cards.push(cardToJson(c));
    o.set("elementi", std::move(elements));
    o.set("unita", std::move(units));
    o.set("schede", std::move(cards));
    return json::dump(o);
}

bool planFromJson(std::string_view text, Plan& out, std::string* error)
{
    json::Value v;
    std::string why;
    if (!json::parse(text, v, &why)) {
        if (error)
            *error = "JSON non valido, " + why;
        return false;
    }
    return planFromJsonValue(v, out, error);
}

bool planFromJsonValue(const json::Value& o, Plan& out, std::string* error)
{
    if (!o.isObject()) {
        if (error)
            *error = "il piano non è un oggetto JSON";
        return false;
    }
    Plan p;
    p.work = str(o, "opera", kMaxName);
    p.client = str(o, "committente", kMaxName);
    p.municipality = str(o, o.has("comune") ? "comune" : "luogo", kMaxName);
    p.province = str(o, "provincia", kMaxName);
    p.author = str(o, "redattore", kMaxName);
    p.firm = str(o, "studio", kMaxName);
    p.date = str(o, "data", 40);
    p.body = str(o, "corpo", kMaxName);
    p.introduction = str(o, "premessa");
    const json::Value& elements = o["elementi"];
    if (elements.size() > kMaxElements || o["schede"].size() > kMaxCards || o["unita"].size() > kMaxUnits) {
        if (error)
            *error = "al massimo " + std::to_string(kMaxElements) + " elementi, " + std::to_string(kMaxCards) + " schede e " +
                     std::to_string(kMaxUnits) + " unità";
        return false;
    }
    for (const json::Value& x : elements.items()) {
        Element e;
        e.id = str(x, "id", 20);
        e.name = str(x, "nome", kMaxName);
        e.card = makeId(x.str("scheda"));
        e.location = str(x, "ubicazione", kMaxName);
        e.quantity = x["quantita"].toNumber(1.0);
        e.unit = x.has("unita") ? str(x, "unita", 20) : std::string("cad");
        e.origin = x.has("origine") ? str(x, "origine", 40) : std::string("manuale");
        e.notes = str(x, "note", 1000);
        if (e.id.empty() || e.name.empty()) {
            if (error)
                *error = "ogni elemento vuole id e nome";
            return false;
        }
        if (!(e.quantity >= 0.0 && e.quantity < 1e9)) {
            if (error)
                *error = "elemento " + e.id + ": quantità non valida";
            return false;
        }
        p.elements.push_back(std::move(e));
    }
    for (const json::Value& x : o["unita"].items()) {
        Unit u;
        if (!unitFromJson(x, u, error))
            return false;
        if (!p.unit(u.id))
            p.units.push_back(std::move(u));
    }
    const Library& builtin = builtinLibrary();
    for (const json::Value& x : o["schede"].items()) {
        Card c;
        if (!cardFromJson(x, c, error))
            return false;
        // Versione 1: le schede interne passano all'unità della libreria interna; le altre a un'unità con il nome
        // della famiglia.
        if (x.has("famiglia") && !x.has("unita")) {
            if (const Card* b = builtin.card(c.id); b && builtin.unit(b->unit))
                c.unit = b->unit;
            else if (!c.unit.empty() && !p.unit(c.unit))
                p.units.push_back(Unit{c.unit, str(x, "famiglia", kMaxName), {}, {}, "piano"});
        }
        if (!c.unit.empty() && !p.unit(c.unit)) {
            if (const Unit* u = builtin.unit(c.unit))
                p.units.push_back(*u);
        }
        if (p.card(c.id)) {
            if (error)
                *error = "scheda \"" + c.id + "\" ripetuta";
            return false;
        }
        p.cards.push_back(std::move(c));
    }
    out = std::move(p);
    return true;
}

// ------------------------------------------------------------------ elementi dal disegno

std::string nextElementId(const Plan& plan)
{
    std::set<std::string> used;
    for (const Element& e : plan.elements)
        used.insert(e.id);
    for (int n = 1;; ++n)
        if (!used.count("E" + std::to_string(n)))
            return "E" + std::to_string(n);
}

std::vector<Element> proposeElements(const DrawingFacts& facts, const std::vector<Card>& cards, std::vector<std::string>* unmatched)
{
    std::vector<Element> out;
    const auto push = [&out](std::string name, std::string card, std::string location, double qty, std::string unit, std::string origin) {
        Element e;
        e.id = "E" + std::to_string(out.size() + 1);
        e.name = std::move(name);
        e.card = std::move(card);
        e.location = std::move(location);
        e.quantity = qty;
        e.unit = std::move(unit);
        e.origin = std::move(origin);
        out.push_back(std::move(e));
    };
    const auto cardName = [&cards](const std::string& id, const std::string& fallback) {
        for (const Card& c : cards)
            if (c.id == id)
                return c.name;
        return fallback;
    };
    const std::string boardCard = matchCard("quadro", cards);
    for (const BoardFacts& b : facts.boards) {
        push("Quadro " + b.name, boardCard, b.name, 1.0, "cad", "quadri");
        for (const auto& [kind, n] : b.devices) {
            const std::string card = matchCard(kind, cards);
            if (card.empty()) {
                if (unmatched)
                    unmatched->push_back(kind + " (" + b.name + ")");
                continue;
            }
            push(cardName(card, kind) + " - " + b.name, card, b.name, n, "cad", "quadri");
        }
    }
    // Vie cavi e cavi: una riga per scheda e unità, con le quantità sommate.
    std::vector<std::pair<std::string, std::string>> order;
    std::map<std::pair<std::string, std::string>, double> sums;
    for (const auto& q : facts.routes) {
        const std::string card = matchCard(q.description, cards);
        if (card.empty()) {
            if (unmatched)
                unmatched->push_back(q.description);
            continue;
        }
        if (!(q.qty > 0.0))
            continue;
        const auto key = std::make_pair(card, q.unit);
        if (!sums.count(key))
            order.push_back(key);
        sums[key] += q.qty;
    }
    for (const auto& key : order)
        push(cardName(key.first, key.first), key.first, "", std::round(sums[key] * 100.0) / 100.0, key.second, "impianto");
    // Legenda dei punti: una riga per lettera riconosciuta.
    for (const auto& l : facts.legend) {
        const std::string card = matchCard(l.description, cards);
        if (card.empty()) {
            if (unmatched)
                unmatched->push_back("legenda " + l.letter + ": " + l.description);
            continue;
        }
        std::string name = l.description;
        if (!name.empty())
            name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        push(name + " (tipo " + l.letter + ")", card, "", std::max(0, l.points), "cad", "legenda");
    }
    // Blocchi riconosciuti dal nome.
    for (const auto& [block, n] : facts.blocks) {
        const std::string card = matchCard(block, cards);
        if (card.empty()) {
            if (unmatched)
                unmatched->push_back("blocco " + block);
            continue;
        }
        // Gli stessi punti già contati dalla legenda non si ripetono.
        if (std::any_of(out.begin(), out.end(), [&card](const Element& e) { return e.origin == "legenda" && e.card == card; }))
            continue;
        push(block, card, "", n, "cad", "blocchi");
    }
    // L'impianto di terra c'è in ogni impianto con quadri, anche se il disegno non lo mostra.
    const std::string earth = matchCard("impianto di terra", cards);
    if (!earth.empty() && std::none_of(out.begin(), out.end(), [&earth](const Element& e) { return e.card == earth; }))
        push(cardName(earth, "Impianto di terra"), earth, "", 1.0, "cad", "proposta");
    return out;
}

void completePlan(Plan& plan, const Library& library, bool prune)
{
    for (const Element& e : plan.elements)
        if (!e.card.empty() && !plan.card(e.card))
            if (const Card* c = library.card(e.card))
                plan.cards.push_back(*c);
    if (prune)
        plan.cards.erase(std::remove_if(plan.cards.begin(), plan.cards.end(),
                                        [&plan](const Card& c) {
                                            return std::none_of(plan.elements.begin(), plan.elements.end(),
                                                                [&c](const Element& e) { return e.card == c.id; });
                                        }),
                         plan.cards.end());
    for (const Card& c : plan.cards)
        if (!c.unit.empty() && !plan.unit(c.unit))
            if (const Unit* u = library.unit(c.unit))
                plan.units.push_back(*u);
    if (prune)
        plan.units.erase(std::remove_if(plan.units.begin(), plan.units.end(),
                                        [&plan](const Unit& u) {
                                            return std::none_of(plan.cards.begin(), plan.cards.end(),
                                                                [&u](const Card& c) { return c.unit == u.id; });
                                        }),
                         plan.units.end());
    // Nell'ordine della libreria; quelle che la libreria non ha restano in fondo.
    const auto rank = [](const auto& list, const std::string& id) {
        for (std::size_t i = 0; i < list.size(); ++i)
            if (list[i].id == id)
                return i;
        return list.size();
    };
    std::stable_sort(plan.units.begin(), plan.units.end(),
                     [&](const Unit& a, const Unit& b) { return rank(library.units, a.id) < rank(library.units, b.id); });
    std::stable_sort(plan.cards.begin(), plan.cards.end(),
                     [&](const Card& a, const Card& b) { return rank(library.cards, a.id) < rank(library.cards, b.id); });
}

std::vector<std::string> checkPlan(const Plan& plan)
{
    std::vector<std::string> problems;
    std::set<std::string> ids;
    for (const Element& e : plan.elements) {
        if (e.id.empty() || !ids.insert(e.id).second)
            problems.push_back("codice dell'elemento mancante o ripetuto: \"" + e.id + "\"");
        if (trim(e.name).empty())
            problems.push_back(e.id + ": manca il nome");
        if (e.card.empty())
            problems.push_back(e.id + " " + e.name + ": manca la scheda");
        else if (!plan.card(e.card))
            problems.push_back(e.id + " " + e.name + ": la scheda \"" + e.card + "\" non c'è");
    }
    std::set<std::string> cardIds;
    for (const Card& c : plan.cards) {
        if (c.id.empty() || !cardIds.insert(c.id).second)
            problems.push_back("codice della scheda mancante o ripetuto: \"" + c.id + "\"");
        const bool used = std::any_of(plan.elements.begin(), plan.elements.end(), [&c](const Element& e) { return e.card == c.id; });
        if (used && c.controls.empty() && c.interventions.empty())
            problems.push_back(c.name + ": nessun controllo e nessun intervento");
    }
    if (plan.elements.empty())
        problems.push_back("nessun elemento");
    return problems;
}

std::vector<std::string> creditLines(const Plan& plan, const std::vector<const Library*>& libraries, const Library* personal)
{
    std::set<const Library*> used;
    for (const Element& e : plan.elements) {
        if (!plan.card(e.card))
            continue;
        for (auto it = libraries.rbegin(); it != libraries.rend(); ++it)
            if (*it && (*it)->card(e.card)) {
                used.insert(*it);
                break;
            }
    }
    std::vector<std::string> lines;
    for (const Library* lib : libraries) {
        if (!lib || !used.count(lib) || lib == personal)
            continue;
        if (lib == &builtinLibrary()) {
            lines.push_back("\"" + lib->name + "\", libreria interna di CartesioCAD - licenza " + lib->license +
                            ", con il permesso di usarne liberamente i testi nei documenti prodotti");
            continue;
        }
        std::string line = "\"" + lib->name + "\"";
        if (!lib->author.empty())
            line += " - autore: " + lib->author;
        if (!lib->source.empty() && lib->source != lib->author)
            line += " - fonte: " + lib->source;
        line += " - licenza: " + (lib->license.empty() ? std::string("non indicata") : lib->license);
        lines.push_back(line);
    }
    return lines;
}

} // namespace cartesio::maintenance
