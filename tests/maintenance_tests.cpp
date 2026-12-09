// Prove del piano di manutenzione (core/Maintenance): schede interne, riconoscimento degli elementi, elementi dal
// disegno, testi della finestra, documento (HTML e Word), CSV e salvataggio nel disegno.
#include "core/Document.h"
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

void testCards()
{
    const auto& cards = builtinCards();
    CHECK(cards.size() >= 18);
    std::set<std::string> ids;
    for (const Card& c : cards) {
        CHECK(ids.insert(c.id).second);
        CHECK(!c.name.empty() && !c.family.empty() && !c.description.empty() && !c.use.empty());
        CHECK(!c.performance.empty() && !c.anomalies.empty() && !c.controls.empty() && !c.keywords.empty());
        CHECK(c.origin == "CartesioCAD");
    }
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
    CHECK(matchCard("ATTIVITÀ ÈÀ", cards).empty());
    CHECK(words("Città, PIÙ  Ø25") == (std::vector<std::string>{"citta", "piu", "25"}));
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

void testTexts()
{
    std::vector<Activity> list;
    std::string err;
    CHECK(parseActivities("Prova del tasto; 6; utente\nPulizia;12;manutentore\n\nSostituzione; quando serve; impresa", list, &err));
    CHECK(list.size() == 3);
    if (list.size() == 3) {
        CHECK(list[0].months == 6 && list[0].who == Who::User);
        CHECK(list[1].months == 12 && list[1].who == Who::Technician);
        CHECK(list[2].months == 0 && list[2].who == Who::Qualified);
    }
    std::vector<Activity> again;
    CHECK(parseActivities(formatActivities(list), again, nullptr) && formatActivities(again) == formatActivities(list));
    CHECK(parseActivities("Solo descrizione", list, nullptr) && list.size() == 1 && list[0].months == 12 && list[0].who == Who::Technician);
    CHECK(!parseActivities("Prova; spesso; utente", list, &err) && contains(err, "riga 1"));
    CHECK(!parseActivities("Prova; 6; idraulico", list, &err) && contains(err, "idraulico"));
    CHECK(!parseActivities("; 6; utente", list, nullptr));
    CHECK(!parseActivities("Prova; 999", list, nullptr));
    CHECK(frequencyText(0) == "quando serve" && frequencyText(1) == "ogni mese" && frequencyText(6) == "ogni 6 mesi");
    CHECK(frequencyText(12) == "ogni anno" && frequencyText(60) == "ogni 5 anni" && frequencyText(18) == "ogni 18 mesi");
    CHECK(parseLines("- uno\n\n* due \ntre") == (std::vector<std::string>{"uno", "due", "tre"}));
}

Plan samplePlan()
{
    Plan p;
    p.work = "Scuola media <ampliamento> & palestra";
    p.client = "Comune";
    p.author = "Ing. Rossi";
    p.date = "09/12/2026";
    for (const char* id : {"quadro-bt", "interruttore-diff", "terra"})
        for (const Card& c : builtinCards())
            if (c.id == id)
                p.cards.push_back(c);
    p.elements.push_back({"E1", "Quadro QGBT", "quadro-bt", "QGBT", 1.0, "cad", "quadri", ""});
    p.elements.push_back({"E2", "Differenziali - QGBT", "interruttore-diff", "QGBT", 4.0, "cad", "quadri", ""});
    p.elements.push_back({"E3", "Impianto di terra", "terra", "", 1.0, "cad", "proposta", ""});
    return p;
}

void testCheck()
{
    Plan p = samplePlan();
    CHECK(checkPlan(p).empty());
    p.elements.push_back({"E3", "", "", "", 1.0, "cad", "", ""});
    p.elements.push_back({"E5", "Boh", "nessuna", "", 1.0, "cad", "", ""});
    const auto problems = checkPlan(p);
    CHECK(problems.size() == 4);
    Plan empty;
    CHECK(!checkPlan(empty).empty());
}

void testDocument()
{
    const Plan p = samplePlan();
    const auto blocks = buildDocument(p);
    std::string text;
    int pageBreaks = 0, tables = 0;
    for (const Block& b : blocks) {
        text += b.text + "\n";
        for (const auto& r : b.rows)
            for (const auto& c : r)
                text += c + "\n";
        pageBreaks += b.kind == Block::Kind::PageBreak;
        tables += b.kind == Block::Kind::Table;
    }
    CHECK(pageBreaks == 3);
    CHECK(contains(text, "Manuale d'uso") && contains(text, "Manuale di manutenzione") && contains(text, "Programma di manutenzione"));
    CHECK(contains(text, "Sottoprogramma delle prestazioni") && contains(text, "Sottoprogramma dei controlli")
          && contains(text, "Sottoprogramma degli interventi"));
    CHECK(contains(text, "Prova di intervento con il tasto di prova (ogni 6 mesi)"));   // controllo dell'utente
    CHECK(contains(text, "organismo di verifica"));
    CHECK(tables >= 8);
    const std::string html = documentHtml(blocks, "Piano");
    CHECK(contains(html, "Scuola media &lt;ampliamento&gt; &amp; palestra"));
    CHECK(contains(html, "page-break-before:always"));
    CHECK(!contains(html, "<ampliamento>"));
    const auto parts = documentDocx(blocks, "Piano di manutenzione", "Ing. Rossi");
    CHECK(parts.size() == 7);
    bool doc = false, types = false;
    for (const auto& [name, content] : parts) {
        if (name == "word/document.xml") {
            doc = true;
            CHECK(contains(content, "Scuola media &lt;ampliamento&gt; &amp; palestra"));
            CHECK(contains(content, "<w:pageBreakBefore/>") && contains(content, "<w:tblHeader/>"));
            CHECK(contains(content, "footerReference"));
            // Ogni tabella si chiude.
            std::size_t open = 0, close = 0, pos = 0;
            while ((pos = content.find("<w:tbl>", pos)) != std::string::npos)
                ++open, ++pos;
            pos = 0;
            while ((pos = content.find("</w:tbl>", pos)) != std::string::npos)
                ++close, ++pos;
            CHECK(open == close && open > 0);
        }
        if (name == "word/footer1.xml")
            CHECK(contains(content, "Piano di manutenzione - pagina </w:t>"));   // lo spazio prima del numero resta
        types = types || (name == "[Content_Types].xml" && contains(content, "footer+xml"));
    }
    CHECK(doc && types);
    const std::string csv = programCsv(p);
    CHECK(csv.rfind("\xEF\xBB\xBF" "Scheda;Elementi;Tipo;", 0) == 0);
    CHECK(contains(csv, "Interruttore differenziale;E2;controllo;Prova di intervento con il tasto di prova;ogni 6 mesi;6;utente"));
    CHECK(contains(csv, "Impianto di terra;E3;intervento;"));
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
    testCards();
    testProposeElements();
    testTexts();
    testCheck();
    testDocument();
    testStoredInDrawing();
    if (failures == 0)
        std::printf("Piano di manutenzione: tutte le prove superate\n");
    return failures == 0 ? 0 : 1;
}
