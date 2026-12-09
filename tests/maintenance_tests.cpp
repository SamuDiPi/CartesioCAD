// Prove del piano di manutenzione (core/Maintenance, core/Json): libreria interna, JSON e CSV delle librerie,
// licenze, frequenze, riconoscimento degli elementi, elementi dal disegno, piani della versione 1, documento (HTML e
// Word), CSV e salvataggio nel disegno.
#include "core/Document.h"
#include "core/Json.h"
#include "core/Maintenance.h"
#include "core/io/Dxf.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <set>
#include <string>

using namespace cartesio;
using namespace cartesio::maintenance;

namespace {

int failures = 0;

#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::printf("FALLITO %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
            ++failures;                                                             \
        }                                                                           \
    } while (0)

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

std::size_t count(const std::string& s, const std::string& part)
{
    std::size_t n = 0, pos = 0;
    while ((pos = s.find(part, pos)) != std::string::npos)
        ++n, ++pos;
    return n;
}

void testJson()
{
    json::Value v;
    std::string err;
    CHECK(json::parse("\xEF\xBB\xBF {\"a\": [1, 2.5, -3e2, true, false, null], \"b\": \"x\\n\\u00e8\\ud83d\\ude00\\\"\", \"a\": 7}", v, &err));
    CHECK(v["a"].toNumber() == 7);   // chiave ripetuta: vale l'ultima
    CHECK(v["b"].toString() == "x\n\xC3\xA8\xF0\x9F\x98\x80\"");
    CHECK(v["manca"].isNull() && v.str("manca").empty());
    CHECK(json::parse(json::dump(v), v) && v["b"].toString() == "x\n\xC3\xA8\xF0\x9F\x98\x80\"");
    CHECK(json::dump(json::Value(12.0)) == "12" && json::dump(json::Value(0.5)) == "0.5");
    CHECK(!json::parse("{\"a\": }", v, &err) && contains(err, "riga 1"));
    CHECK(!json::parse("[1, 2", v, &err));
    CHECK(!json::parse("{\"a\": \"riga\nnuova\"}", v, &err) && contains(err, "controllo"));
    CHECK(!json::parse("\"\\ud800\"", v, &err));
    CHECK(!json::parse("{} x", v, &err) && contains(err, "dopo la fine"));
    CHECK(!json::parse("1e999", v, &err));
    CHECK(!json::parse(std::string(200, '[') + std::string(200, ']'), v, &err) && contains(err, "profondo"));
    CHECK(json::parse(std::string(30, '[') + std::string(30, ']'), v, &err));
    const std::string pretty = json::dump(json::parse("{\"k\":[1,{\"z\":\"\"}]}", v) ? v : json::Value(), 2);
    CHECK(contains(pretty, "\n  \"k\": [\n    1,"));
}

void testFrequencies()
{
    Frequency f;
    CHECK(parseFrequency("6 mesi", f) && f == (Frequency{6, Frequency::Unit::Month}));
    CHECK(parseFrequency("ogni 6 mesi", f) && f == (Frequency{6, Frequency::Unit::Month}));
    CHECK(parseFrequency("Ogni anno", f) && f == (Frequency{1, Frequency::Unit::Year}));
    CHECK(parseFrequency("ogni mese", f) && f == (Frequency{1, Frequency::Unit::Month}));
    CHECK(parseFrequency("ogni settimana", f) && f == (Frequency{1, Frequency::Unit::Week}));
    CHECK(parseFrequency("2 settimane", f) && f == (Frequency{2, Frequency::Unit::Week}));
    CHECK(parseFrequency("ogni 7 giorni", f) && f == (Frequency{7, Frequency::Unit::Day}));
    CHECK(parseFrequency("10 anni", f) && f == (Frequency{10, Frequency::Unit::Year}));
    CHECK(parseFrequency("quando occorre", f) && f.unit == Frequency::Unit::WhenNeeded && !f.periodic());
    CHECK(parseFrequency("Quando serve", f) && f.unit == Frequency::Unit::WhenNeeded);
    CHECK(parseFrequency("a guasto", f) && f.unit == Frequency::Unit::OnFailure);
    CHECK(parseFrequency("24", f) && f == (Frequency{2, Frequency::Unit::Year}));
    CHECK(parseFrequency("18", f) && f == (Frequency{18, Frequency::Unit::Month}));
    CHECK(!parseFrequency("spesso", f) && !parseFrequency("", f) && !parseFrequency("0 mesi", f) && !parseFrequency("99999 anni", f));
    CHECK(frequencyText({1, Frequency::Unit::Month}) == "ogni mese" && frequencyText({6, Frequency::Unit::Month}) == "ogni 6 mesi");
    CHECK(frequencyText({1, Frequency::Unit::Year}) == "ogni anno" && frequencyText({5, Frequency::Unit::Year}) == "ogni 5 anni");
    CHECK(frequencyText({1, Frequency::Unit::Week}) == "ogni settimana" && frequencyText({0, Frequency::Unit::OnFailure}) == "a guasto");
    CHECK(Frequency::months(0).unit == Frequency::Unit::WhenNeeded && Frequency::months(12) == (Frequency{1, Frequency::Unit::Year}));
    CHECK((Frequency{1, Frequency::Unit::Week}).days() < (Frequency{1, Frequency::Unit::Month}).days());
    CHECK((Frequency{30, Frequency::Unit::Year}).days() < Frequency::months(0).days());
    Who w;
    CHECK(whoFromName("Impresa", w) && w == Who::Qualified && whoFromName("utente", w) && w == Who::User && !whoFromName("idraulico", w));
    CHECK(makeId("Quadri e apparecchi BT / più") == "quadri-e-apparecchi-bt-piu" && makeId("  ") .empty());
}

void testCards()
{
    const Library& lib = builtinLibrary();
    const auto& cards = builtinCards();
    CHECK(lib.units.size() >= 18 && cards.size() >= 90);
    CHECK(lib.license == "GPL-3.0-or-later" && licenseProblem(lib.license).empty());
    const auto problems = checkLibrary(lib);
    for (const std::string& p : problems)
        std::printf("libreria interna: %s\n", p.c_str());
    CHECK(problems.empty());
    std::set<std::string> ids;
    for (const Card& c : cards) {
        CHECK(ids.insert(c.id).second);
        CHECK(!c.name.empty() && !c.unit.empty() && !c.description.empty() && !c.use.empty());
        CHECK(!c.requirements.empty() && !c.anomalies.empty() && !c.controls.empty() && !c.keywords.empty());
        CHECK(c.origin == "CartesioCAD");
        for (const Activity& a : c.controls)
            CHECK(!a.name.empty() && !a.type.empty());
    }
    // Le schede della versione 1 ci sono ancora, con lo stesso codice.
    for (const char* id : {"quadro-bt", "interruttore-mt", "interruttore-diff", "interruttore-potenza", "sezionatore", "fusibili",
                           "spd", "strumenti", "cavi", "tubazioni", "canali", "cavidotti", "terra", "lps", "prese-comandi",
                           "illuminazione", "illuminazione-sicurezza", "ups", "gruppo-elettrogeno", "fotovoltaico"})
        CHECK(lib.card(id) != nullptr);
    CHECK(matchCard("Quadro generale QGBT", cards) == "quadro-bt");
    CHECK(matchCard("differenziale", cards) == "interruttore-diff");
    CHECK(matchCard("magnetotermico", cards) == "interruttore-mt");
    CHECK(matchCard("Tubo cavidotto Ø110", cards) == "cavidotti");
    CHECK(matchCard("Tubo rigido Ø25", cards) == "tubazioni");
    CHECK(matchCard("Passerella a filo 300x60", cards) == "canali");
    CHECK(matchCard("FG16OM16 3G2,5", cards) == "cavi");
    CHECK(matchCard("Lampada di emergenza autonoma", cards) == "illuminazione-sicurezza");
    CHECK(matchCard("Plafoniera LED 36 W", cards) == "illuminazione");
    CHECK(matchCard("Presa bipasso 10/16 A", cards) == "prese-comandi");
    CHECK(matchCard("PL_01", cards).empty());
    CHECK(matchCard("Scaricatore di sovratensione", cards) == "spd");
    CHECK(matchCard("Nodo equipotenziale", cards) == "terra");
    CHECK(matchCard("Rivelatore di fumo ottico", cards) == "rivelatori-incendio");
    CHECK(matchCard("Pulsante di allarme incendio", cards) == "pulsanti-incendio");
    CHECK(matchCard("Trasformatore in resina 630 kVA", cards) == "trasformatore-resina");
    CHECK(matchCard("Inverter fotovoltaico", cards) == "inverter-fv");
    CHECK(matchCard("Presa dati RJ45", cards) == "cablaggio-strutturato");
    CHECK(matchCard("Telecamera dome", cards) == "telecamere");
    CHECK(matchCard("ATTIVITÀ ÈÀ", cards).empty());
    CHECK(words("Città, PIÙ  Ø25") == (std::vector<std::string>{"citta", "piu", "25"}));
}

void testLibraries()
{
    const Library& builtin = builtinLibrary();
    // JSON: andata e ritorno identici.
    Library back;
    std::string err;
    const std::string text = libraryToJson(builtin);
    CHECK(libraryFromJson(text, back, &err));
    CHECK(back.cards.size() == builtin.cards.size() && back.units.size() == builtin.units.size());
    CHECK(libraryToJson(back) == text);
    // CSV: andata e ritorno con gli stessi dati.
    Library csv;
    CHECK(libraryFromCsv(libraryToCsv(builtin), csv, &err));
    if (!err.empty())
        std::printf("CSV: %s\n", err.c_str());
    csv.name = builtin.name;
    csv.source = builtin.source;
    csv.author = builtin.author;
    csv.license = builtin.license;
    csv.notes = builtin.notes;
    const std::string fromCsv = libraryToJson(csv);
    CHECK(fromCsv == text);
    if (fromCsv != text) {
        std::size_t i = 0;
        while (i < fromCsv.size() && i < text.size() && fromCsv[i] == text[i])
            ++i;
        std::printf("CSV diverso da qui:\n%s\n---\n%s\n", text.substr(i > 200 ? i - 200 : 0, 400).c_str(),
                    fromCsv.substr(i > 200 ? i - 200 : 0, 400).c_str());
    }
    // Una libreria dell'utente in CSV scritto a mano (separatore ",", colonne in altro ordine).
    const std::string mine = "nome,tipo,unita,scheda,frequenza,esecutore,collegati,descrizione\n"
                             "Impianti di cantiere,unita,cantiere,,,,,\n"
                             "Quadro di cantiere ASC,scheda,cantiere,asc,,,,\"Quadro, con prese\"\n"
                             "Grado IP,requisito,cantiere,asc,,,,\n"
                             "Prese rotte,anomalia,cantiere,asc,,,,\n"
                             "Controllo quotidiano,controllo,cantiere,asc,ogni giorno,utente,requisiti: Grado IP | anomalie: Prese rotte,\n"
                             "Sostituzione prese,intervento,cantiere,asc,a guasto,impresa abilitata,,\n";
    Library user;
    CHECK(libraryFromCsv(mine, user, &err));
    CHECK(user.units.size() == 1 && user.cards.size() == 1);
    if (user.cards.size() == 1) {
        const Card& c = user.cards[0];
        CHECK(c.description == "Quadro, con prese" && c.controls.size() == 1 && c.interventions.size() == 1);
        CHECK(c.controls[0].who == Who::User && c.controls[0].frequency == (Frequency{1, Frequency::Unit::Day}));
        CHECK(c.controls[0].requirements == std::vector<std::string>{"Grado IP"} && c.controls[0].anomalies == std::vector<std::string>{"Prese rotte"});
    }
    CHECK(checkLibrary(user).empty());
    CHECK(!libraryFromCsv("tipo;nome\ncontrollo;Prova\n", user, &err) && contains(err, "riga 2"));
    CHECK(!libraryFromCsv("tipo;nome;frequenza;scheda\nscheda;X;;x\ncontrollo;Prova;spesso;x\n", user, &err) && contains(err, "frequenza"));
    CHECK(!libraryFromCsv("nome\nX\n", user, &err) && contains(err, "tipo"));
    CHECK(!libraryFromCsv("tipo;nome\nboh;X\n", user, &err) && contains(err, "sconosciuto"));
    // Collegamenti e unità mancanti.
    Library broken = user;
    if (!broken.cards.empty()) {
        broken.cards[0].unit = "manca";
        broken.cards[0].controls[0].anomalies = {"Fantasma"};
        const auto problems = checkLibrary(broken);
        CHECK(problems.size() == 2);
        CHECK(checkLibrary(broken, std::vector<Unit>{Unit{"manca", "Manca", "", {}, ""}}).size() == 1);
    }
    // JSON della versione 1 (libreria personale di prima): famiglia e attività in mesi.
    Library old;
    CHECK(libraryFromJson("{\"versione\":1,\"schede\":[{\"id\":\"mia\",\"nome\":\"Mia\",\"famiglia\":\"Quadri e protezioni\","
                          "\"prestazioni\":[\"P1\"],\"anomalie\":[\"A1\"],\"controlli\":[{\"descrizione\":\"Guardare\",\"mesi\":6,"
                          "\"esecutore\":\"utente\"}],\"interventi\":[{\"descrizione\":\"Pulire\",\"mesi\":0}],\"parole_chiave\":\"mia\"}]}",
                          old, &err));
    CHECK(old.units.size() == 1 && old.units[0].id == "quadri-e-protezioni" && old.units[0].name == "Quadri e protezioni");
    if (old.cards.size() == 1) {
        const Card& c = old.cards[0];
        CHECK(c.unit == "quadri-e-protezioni" && c.requirements.size() == 1 && c.requirements[0].name == "P1");
        CHECK(c.controls[0].frequency == (Frequency{6, Frequency::Unit::Month}) && c.controls[0].who == Who::User);
        CHECK(c.interventions[0].frequency.unit == Frequency::Unit::WhenNeeded && c.keywords == "mia");
    }
    CHECK(!libraryFromJson("{\"formato\":\"altro\",\"schede\":[]}", old, &err) && contains(err, "formato"));
    CHECK(!libraryFromJson("{\"versione\":3,\"schede\":[]}", old, &err) && contains(err, "recente"));
    CHECK(!libraryFromJson("{\"schede\":[{\"id\":\"x\",\"nome\":\"X\",\"controlli\":[{\"nome\":\"c\",\"frequenza\":\"mai\"}]}]}", old, &err)
          && contains(err, "mai"));
    CHECK(!libraryFromJson("[]", old, &err));
    // Unione: la scheda con lo stesso codice sostituisce quella interna al suo posto.
    Library over;
    over.cards.push_back(*builtin.card("quadro-bt"));
    over.cards[0].name = "Quadro modificato";
    over.cards.push_back(Card{"nuova", "Nuova", "quadri-bt", "", "", {}, {}, {}, {}, "", "", ""});
    const Library merged = mergeLibraries({&builtin, &over});
    CHECK(merged.cards.size() == builtin.cards.size() + 1);
    CHECK(merged.card("quadro-bt") && merged.card("quadro-bt")->name == "Quadro modificato");
    CHECK(merged.cards.back().id == "nuova" && merged.license == builtin.license);
}

void testLicenses()
{
    CHECK(licenseProblem("personale").empty() && licenseProblem("CC BY 4.0").empty() && licenseProblem("CC-BY-SA-4.0").empty());
    CHECK(licenseProblem("GPL-3.0-or-later").empty() && licenseProblem("ODbL").empty() && licenseProblem("IODL 2.0").empty());
    CHECK(licenseProblem("Scritte dal mio studio").empty() && licenseProblem("CC0").empty());
    CHECK(licenseProblem("permesso: lettera del 12/03/2026 del produttore").empty());
    CHECK(!licenseProblem("").empty() && !licenseProblem("permesso").empty());
    CHECK(contains(licenseProblem("Tutti i diritti riservati"), "non permette"));
    CHECK(contains(licenseProblem("Copyright della ditta"), "non permette"));
    CHECK(contains(licenseProblem("boh"), "non riconosciuta"));
}

// Una libreria ricevuta da altri non deve far eseguire formule a chi apre il CSV esportato (CWE-1236).
void testCsvFormulas()
{
    CHECK(csvCell("=HYPERLINK(\"http://x\")") == "\"'=HYPERLINK(\"\"http://x\"\")\"");
    CHECK(csvCell("+QG1") == "'+QG1" && csvCell("-1") == "'-1" && csvCell("@SUM(A1)") == "'@SUM(A1)");
    CHECK(csvCell("\t=1") == "'\t=1" && csvCell("Quadro +QG1") == "Quadro +QG1" && csvCell("a;b") == "\"a;b\"");

    Library lib = builtinLibrary();
    lib.cards[0].name = "=cmd|' /C calc'!A0";
    lib.cards[0].description = "+39 sempre";
    lib.cards[0].controls[0].description = "-2 gradi; @nota";
    lib.units[0].name = "@Quadri";
    const std::string csv = libraryToCsv(lib);
    for (const char* bad : {";=", ";\"=", ";+", ";\"+", ";-", ";\"-", ";@", ";\"@", "\n=", "\n+", "\n-", "\n@"})
        CHECK(!contains(csv, bad));
    Library back;
    std::string err;
    CHECK(libraryFromCsv(csv, back, &err));
    back.name = lib.name;
    back.source = lib.source;
    back.author = lib.author;
    back.license = lib.license;
    back.notes = lib.notes;
    CHECK(libraryToJson(back) == libraryToJson(lib));
}

// Le librerie da cui vengono le schede usate si citano nel manuale d'uso (licenze come CC BY lo chiedono).
void testCredits()
{
    const Library& builtin = builtinLibrary();
    Library other;
    other.name = "Schede di prova";
    other.author = "Studio di prova";
    other.source = "sito dello studio";
    other.license = "CC BY 4.0";
    other.units = {builtin.units[0]};
    other.cards = {builtin.cards[0]};
    other.cards[0].id = "scheda-di-prova";
    Library personal;
    personal.name = "Libreria personale";
    personal.license = "personale";
    personal.cards = {builtin.cards[1]};
    personal.cards[0].id = "mia-scheda";

    Plan plan;
    plan.work = "Prova";
    plan.cards = {builtin.cards[2], other.cards[0], personal.cards[0], builtin.cards[3]};
    plan.cards[1].description = "Modificata nel piano: resta della libreria di prova.";
    plan.cards[1].origin = "piano";
    plan.units = builtin.units;
    for (const Card& c : plan.cards) {
        Element e;
        e.id = "E" + std::to_string(plan.elements.size() + 1);
        e.name = c.name;
        e.card = c.id;
        if (c.id != builtin.cards[3].id)   // scheda nel piano ma non usata da nessun elemento
            plan.elements.push_back(e);
    }
    const std::vector<const Library*> libs{&builtin, &other, &personal};
    std::vector<std::string> lines = creditLines(plan, libs, &personal);
    CHECK(lines.size() == 2);
    if (lines.size() == 2) {
        CHECK(contains(lines[0], "libreria interna di CartesioCAD") && contains(lines[0], "GPL-3.0-or-later") &&
              contains(lines[0], "documenti prodotti"));
        CHECK(lines[1] == "\"Schede di prova\" - autore: Studio di prova - fonte: sito dello studio - licenza: CC BY 4.0");
    }
    // Solo la scheda personale: niente da citare.
    Plan mine = plan;
    mine.elements = {plan.elements[2]};
    CHECK(creditLines(mine, libs, &personal).empty());

    plan.credits = lines;
    const auto parts = buildDocument(plan);
    std::string use, maintenance;
    for (const Block& b : parts[0].blocks)
        use += b.text + "\n";
    for (const Block& b : parts[1].blocks)
        maintenance += b.text + "\n";
    CHECK(contains(use, "FONTI DELLE SCHEDE") && contains(use, "Studio di prova"));
    CHECK(!contains(maintenance, "FONTI DELLE SCHEDE"));
    CHECK(contains(builtin.notes, "sezione 7 della GNU GPL v3"));
}

void testProposeElements()
{
    DrawingFacts f;
    f.boards.push_back({"QGBT", {{"magnetotermico", 12}, {"differenziale", 4}, {"scaricatore", 1}, {"misteriosa", 2}}});
    f.routes.push_back({"Tubo rigido Ø25", "m", 120.0});
    f.routes.push_back({"Tubo rigido Ø32", "m", 30.5});
    f.routes.push_back({"Cassetta di derivazione 100x100", "cad", 14.0});
    f.routes.push_back({"FG16OM16 3G2,5", "m", 400.0});
    f.routes.push_back({"Tubo cavidotto Ø110", "m", 0.0});
    f.legend.push_back({"A", "punto luce a soffitto", 23});
    f.legend.push_back({"Z", "alimentazione lama d'aria", 2});
    f.blocks.push_back({"EMERGENZA_SE", 8});
    f.blocks.push_back({"XYZ01", 3});
    f.blocks.push_back({"PUNTO_LUCE", 40});   // già nella legenda (tipo A): non si ripete
    std::vector<std::string> unmatched;
    const auto els = proposeElements(f, builtinCards(), &unmatched);
    const auto find = [&els](const std::string& card) -> const Element* {
        for (const Element& e : els)
            if (e.card == card)
                return &e;
        return nullptr;
    };
    CHECK(els.size() >= 9);
    CHECK(els[0].id == "E1" && els[0].name == "Quadro QGBT" && els[0].card == "quadro-bt" && els[0].origin == "quadri");
    CHECK(find("interruttore-mt") && find("interruttore-mt")->quantity == 12 && find("interruttore-mt")->location == "QGBT");
    CHECK(find("interruttore-diff") && find("interruttore-diff")->quantity == 4);
    CHECK(find("tubazioni") && find("tubazioni")->quantity == 150.5 && find("tubazioni")->unit == "m");
    // Le cassette (cad) restano una riga a parte rispetto ai tubi (m).
    int tubes = 0;
    for (const Element& e : els)
        tubes += e.card == "tubazioni";
    CHECK(tubes == 2);
    CHECK(find("cavi") && find("cavi")->quantity == 400.0);
    CHECK(!find("cavidotti"));   // quantità nulla
    CHECK(find("illuminazione") && find("illuminazione")->quantity == 23 && contains(find("illuminazione")->name, "tipo A"));
    CHECK(std::count_if(els.begin(), els.end(), [](const Element& e) { return e.card == "illuminazione"; }) == 1);
    CHECK(find("illuminazione-sicurezza") && find("illuminazione-sicurezza")->quantity == 8);
    CHECK(find("terra") && find("terra")->origin == "proposta");
    bool mystery = false, block = false, legend = false;
    for (const std::string& u : unmatched) {
        mystery = mystery || contains(u, "misteriosa");
        block = block || contains(u, "XYZ01");
        legend = legend || contains(u, "lama d'aria");
    }
    CHECK(mystery && block && legend);
    std::set<std::string> ids;
    for (const Element& e : els)
        CHECK(ids.insert(e.id).second);
    Plan p;
    p.elements = els;
    CHECK(nextElementId(p) == "E" + std::to_string(els.size() + 1));
}

Plan samplePlan()
{
    Plan p;
    p.work = "Scuola media <ampliamento> & palestra";
    p.client = "Comune";
    p.municipality = "Torino";
    p.province = "Torino";
    p.author = "Ing. Rossi";
    p.firm = "Studio Rossi - via Roma 1, Torino";
    p.date = "09/12/2026";
    p.elements.push_back({"E1", "Quadro QGBT", "quadro-bt", "QGBT", 1.0, "cad", "quadri", ""});
    p.elements.push_back({"E2", "Differenziali - QGBT", "interruttore-diff", "QGBT", 4.0, "cad", "quadri", ""});
    p.elements.push_back({"E3", "Impianto di terra", "terra", "", 1.0, "cad", "proposta", ""});
    p.elements.push_back({"E4", "Rivelatori di fumo", "rivelatori-incendio", "piano terra", 25.0, "cad", "blocchi", ""});
    completePlan(p, builtinLibrary(), true);
    return p;
}

void testCheck()
{
    Plan p = samplePlan();
    CHECK(checkPlan(p).empty());
    CHECK(p.cards.size() == 4 && p.units.size() == 3);
    // Nell'ordine della libreria: quadri prima della terra, la terra prima della rivelazione incendi.
    if (p.units.size() == 3)
        CHECK(p.units[0].id == "quadri-bt" && p.units[1].id == "terra" && p.units[2].id == "rivelazione-incendi");
    p.elements.push_back({"E3", "", "", "", 1.0, "cad", "", ""});
    p.elements.push_back({"E5", "Boh", "nessuna", "", 1.0, "cad", "", ""});
    const auto problems = checkPlan(p);
    CHECK(problems.size() == 4);
    Plan empty;
    CHECK(!checkPlan(empty).empty());
    // Togliendo l'elemento si tolgono anche scheda e unità.
    Plan q = samplePlan();
    q.elements.pop_back();
    completePlan(q, builtinLibrary(), true);
    CHECK(q.cards.size() == 3 && q.units.size() == 2 && !q.card("rivelatori-incendio"));
}

std::string allText(const Part& part)
{
    std::string text;
    for (const Block& b : part.blocks) {
        text += b.text + "\n";
        for (const auto& r : b.rows)
            for (const auto& c : r)
                text += c + "\n";
    }
    return text;
}

void testDocument()
{
    const Plan p = samplePlan();
    const auto parts = buildDocument(p);
    CHECK(parts.size() == 5);
    if (parts.size() != 5)
        return;
    CHECK(parts[0].name == "Manuale d'uso" && parts[1].name == "Manuale di manutenzione" && parts[2].name == "Sottoprogramma delle prestazioni"
          && parts[3].name == "Sottoprogramma dei controlli" && parts[4].name == "Sottoprogramma degli interventi");
    const std::string use = allText(parts[0]), manual = allText(parts[1]), perf = allText(parts[2]), controls = allText(parts[3]),
                      interventions = allText(parts[4]);
    for (const Part& part : parts) {
        const std::string t = allText(part);
        CHECK(contains(t, "PIANO DI MANUTENZIONE") && contains(t, "Allegato I.7") && contains(t, "IL TECNICO"));
        CHECK(contains(t, "OGGETTO: Scuola media") && contains(t, "(Ing. Rossi)") && contains(t, "Studio Rossi"));
        CHECK(part.blocks.size() > 10 && !part.index.empty());
    }
    // Codici: corpo 01, unità 01.01-01.03, schede 01.01.01...
    CHECK(contains(use, "Corpo d'opera: 01") && contains(use, "01.01 Quadri e apparecchi di bassa tensione"));
    CHECK(contains(use, "Elemento manutenibile: 01.01.01") && contains(use, "Elemento manutenibile: 01.01.02"));
    CHECK(contains(use, "Elemento manutenibile: 01.02.01") && contains(use, "Elemento manutenibile: 01.03.01"));
    CHECK(contains(use, "01.01.01.A01 ") && contains(use, "MODALITÀ D'USO CORRETTO:") && contains(use, "ANOMALIE RISCONTRABILI"));
    CHECK(contains(use, "CONTROLLI ESEGUIBILI DALL'UTENTE") && contains(use, "COLLOCAZIONE NELL'OPERA"));
    CHECK(contains(use, "E2 Differenziali - QGBT (QGBT, 4 cad)") && contains(use, "E4 Rivelatori di fumo (piano terra, 25 cad)"));
    CHECK(!contains(use, "CONTROLLI ESEGUIBILI DA PERSONALE SPECIALIZZATO"));
    CHECK(contains(manual, "REQUISITI E PRESTAZIONI (UNITÀ TECNOLOGICA)") && contains(manual, "01.01.R01 "));
    CHECK(contains(manual, "REQUISITI E PRESTAZIONI (ELEMENTO MANUTENIBILE)") && contains(manual, "01.01.01.R01 "));
    CHECK(contains(manual, "CONTROLLI ESEGUIBILI DA PERSONALE SPECIALIZZATO") && contains(manual, "Cadenza: ") && contains(manual, "Tipologia: "));
    CHECK(contains(manual, "Esecutore: ") && contains(manual, "Requisiti da verificare: 1) ") && contains(manual, "Livello minimo della prestazione: "));
    CHECK(contains(manual, "organismo di verifica"));
    CHECK(!contains(manual, "CONTROLLI ESEGUIBILI DALL'UTENTE"));
    CHECK(contains(perf, "Classe di requisiti:") && contains(perf, "Requisito: ") && contains(perf, "Controllo: "));
    CHECK(contains(controls, "01 - Impianti elettrici e speciali\n01.01 - Quadri e apparecchi di bassa tensione") && contains(controls, "01.01.02.C"));
    CHECK(contains(interventions, "Intervento: ") && !contains(interventions, "Tipologia"));
    // Il controllo dell'utente del differenziale c'è nel manuale d'uso con il suo codice.
    const Card* rcd = p.card("interruttore-diff");
    CHECK(rcd != nullptr);
    if (rcd) {
        std::size_t userControl = rcd->controls.size();
        for (std::size_t i = 0; i < rcd->controls.size(); ++i)
            if (rcd->controls[i].who == Who::User && userControl == rcd->controls.size())
                userControl = i;
        CHECK(userControl < rcd->controls.size());
        if (userControl < rcd->controls.size())
            CHECK(contains(use, "01.01.02.C0" + std::to_string(userControl + 1) + " " + rcd->controls[userControl].name));
    }
    // Ogni segnalibro dell'indice è in un blocco della sua parte.
    std::set<std::string> anchors;
    for (const Part& part : parts)
        for (const IndexEntry& e : part.index) {
            CHECK(anchors.insert(e.anchor).second);
            CHECK(std::any_of(part.blocks.begin(), part.blocks.end(), [&e](const Block& b) { return b.anchor == e.anchor; }));
        }
    // HTML.
    std::map<std::string, int> pages;
    for (const IndexEntry& e : parts[0].index)
        pages[e.anchor] = 7;
    const std::string html = partHtml(parts[0], &pages);
    CHECK(contains(html, "Scuola media &lt;ampliamento&gt; &amp; palestra") && !contains(html, "<ampliamento>"));
    CHECK(contains(html, "page-break-before:always") && contains(html, "<a name=\"m1\"></a>"));
    CHECK(contains(html, "INDICE") && contains(html, "pag. 7") && !contains(html, "pag. ..."));
    CHECK(contains(partHtml(parts[0], nullptr), "pag. ..."));
    // Word: una sezione per parte, piè di pagina per parte, indice con i riferimenti alle pagine.
    const auto files = documentDocx(parts, "Piano di manutenzione", "Ing. Rossi");
    CHECK(files.size() == 12);
    bool doc = false, types = false, settings = false;
    for (const auto& [name, content] : files) {
        if (name == "word/document.xml") {
            doc = true;
            CHECK(contains(content, "Scuola media &lt;ampliamento&gt; &amp; palestra"));
            CHECK(contains(content, "<w:pageBreakBefore/>") && contains(content, "<w:tblHeader/>"));
            CHECK(count(content, "<w:sectPr>") == 5 && count(content, "<w:titlePg/>") == 5 && count(content, "w:start=\"0\"") == 5);
            CHECK(count(content, "<w:tbl>") == count(content, "</w:tbl>") && count(content, "<w:tbl>") > 0);
            CHECK(count(content, "<w:bookmarkStart ") == count(content, "<w:bookmarkEnd ") && count(content, "<w:bookmarkStart ") == anchors.size());
            CHECK(count(content, "PAGEREF m") == anchors.size());
            CHECK(content.find('\x01') == std::string::npos);
        }
        if (name == "word/footer1.xml")
            CHECK(contains(content, "Manuale d'uso</w:t>") && contains(content, " PAGE "));
        if (name == "word/footer5.xml")
            CHECK(contains(content, "Sottoprogramma degli interventi"));
        types = types || (name == "[Content_Types].xml" && count(content, "footer+xml") == 5);
        settings = settings || (name == "word/settings.xml" && contains(content, "updateFields"));
    }
    CHECK(doc && types && settings);
    const std::string csv = programCsv(p);
    CHECK(csv.rfind("\xEF\xBB\xBF" "Codice;Unità tecnologica;Elemento manutenibile;Tipo;", 0) == 0);
    CHECK(contains(csv, "01.01.02.C01;Quadri e apparecchi di bassa tensione;Interruttore differenziale;controllo;"));
    CHECK(contains(csv, ";E2\r\n") && contains(csv, ";intervento;"));
}

void testPlanJson()
{
    const Plan p = samplePlan();
    Plan back;
    std::string err;
    CHECK(planFromJson(planToJson(p), back, &err));
    CHECK(planToJson(back) == planToJson(p));
    CHECK(back.municipality == "Torino" && back.firm == p.firm && back.units.size() == p.units.size());
    // Piano della versione 1 salvato nei disegni di prima: luogo, famiglia, mesi, prestazioni come righe.
    const std::string v1 =
        "{\"versione\":1,\"opera\":\"Vecchia\",\"luogo\":\"Arese\",\"redattore\":\"R\",\"elementi\":[{\"id\":\"E1\",\"nome\":\"Q\","
        "\"scheda\":\"quadro-bt\",\"quantita\":1,\"unita\":\"cad\"},{\"id\":\"E2\",\"nome\":\"X\",\"scheda\":\"mia\",\"quantita\":2,"
        "\"unita\":\"cad\"}],\"schede\":[{\"id\":\"quadro-bt\",\"nome\":\"Quadro\",\"famiglia\":\"Quadri e protezioni\",\"prestazioni\":"
        "[\"IP\"],\"anomalie\":[\"Caldo\"],\"controlli\":[{\"descrizione\":\"Guardare\",\"mesi\":6,\"esecutore\":\"utente\"}],"
        "\"interventi\":[]},{\"id\":\"mia\",\"nome\":\"Mia\",\"famiglia\":\"Speciali\",\"controlli\":[{\"descrizione\":\"Provare\","
        "\"mesi\":24,\"esecutore\":\"manutentore\"}]}]}";
    CHECK(planFromJson(v1, back, &err));
    CHECK(back.municipality == "Arese" && back.cards.size() == 2);
    if (back.cards.size() == 2) {
        CHECK(back.cards[0].unit == "quadri-bt" && back.unit("quadri-bt") != nullptr);   // scheda interna: unità della libreria
        CHECK(back.cards[1].unit == "speciali" && back.unit("speciali") && back.unit("speciali")->name == "Speciali");
        CHECK(back.cards[0].requirements.size() == 1 && back.cards[0].controls[0].frequency == (Frequency{6, Frequency::Unit::Month}));
        CHECK(back.cards[1].controls[0].frequency == (Frequency{2, Frequency::Unit::Year}));
    }
    CHECK(checkPlan(back).empty());
    CHECK(buildDocument(back).size() == 5);
    CHECK(!planFromJson("{\"elementi\":[{\"id\":\"\"}]}", back, &err));
    CHECK(!planFromJson("{\"elementi\":[{\"id\":\"E1\",\"nome\":\"A\",\"quantita\":-1}]}", back, &err));
    CHECK(!planFromJson("nonjson", back, &err) && contains(err, "JSON"));
}

void testStoredInDrawing()
{
    Document doc;
    std::string json = "{\"opera\":\"Scuola — ampliamento\",\"elementi\":[";
    for (int i = 0; i < 60; ++i)
        json += std::string(i ? "," : "") + "{\"id\":\"E" + std::to_string(i) + "\",\"nome\":\"Quadro Ø \\\"x\\\" più\"}";
    json += "]}";
    doc.resetCheckpoint();
    doc.setMaintenance(json);
    doc.setSchedule("{\"titolo\":\"c\"}");
    doc.checkpoint();
    const auto path = std::filesystem::temp_directory_path() / "cartesio_manut_rt.dxf";
    CHECK(writeDxf(doc, path, nullptr, nullptr, DxfVersion::R2000));
    Document back;
    CHECK(readDxf(path, back).ok);
    CHECK(back.maintenance() == json);
    CHECK(back.schedule() == "{\"titolo\":\"c\"}");
    std::filesystem::remove(path);
    doc.setMaintenance("{}");
    doc.checkpoint();
    doc.undo();
    CHECK(doc.maintenance() == json);
}

} // namespace

int main()
{
    testJson();
    testFrequencies();
    testCards();
    testLibraries();
    testLicenses();
    testCsvFormulas();
    testCredits();
    testProposeElements();
    testCheck();
    testDocument();
    testPlanJson();
    testStoredInDrawing();
    if (failures == 0)
        std::printf("Piano di manutenzione: tutte le prove superate\n");
    return failures == 0 ? 0 : 1;
}
