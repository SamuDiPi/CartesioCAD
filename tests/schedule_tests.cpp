// Prove del cronoprogramma (core/Schedule): date e calendario italiano, durate dalle rese, precedenze, squadre,
// maltempo, margini e percorso critico, avanzamento, prezzario, CSV e disegno del Gantt. Casi calcolati a mano.
#include "core/Document.h"
#include "core/Entity.h"
#include "core/Schedule.h"
#include "core/io/Dxf.h"

#include <filesystem>

#include <cmath>
#include <cstdio>
#include <string>

using namespace cartesio;
using namespace cartesio::schedule;

namespace {

int failures = 0;

#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::printf("FALLITO %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
            ++failures;                                                             \
        }                                                                           \
    } while (0)

int D(int y, int m, int d) { return dayFromDate(y, m, d); }

Task work(const std::string& id, double qty, double hpu, int workers = 2, int crews = 1)
{
    Task t;
    t.id = id;
    t.name = "Lavorazione " + id;
    t.items.push_back({"voce " + id, qty, "m", hpu, Source::Site, {}});
    t.workers = workers;
    t.crews = crews;
    return t;
}

Link fs(const std::string& id, int lag = 0) { return {id, LinkType::FinishStart, lag}; }

void testDates()
{
    CHECK(D(1970, 1, 1) == 0);
    int y, m, d;
    dateFromDay(D(2027, 3, 1), y, m, d);
    CHECK(y == 2027 && m == 3 && d == 1);
    CHECK(weekday(D(2026, 12, 9)) == 2);    // mercoledì
    CHECK(weekday(D(2027, 1, 11)) == 0);    // lunedì
    CHECK(easterSunday(2026) == D(2026, 4, 5));
    CHECK(easterSunday(2027) == D(2027, 3, 28));
    CHECK(easterSunday(2028) == D(2028, 4, 16));
    CHECK(formatDate(D(2027, 1, 12)) == "12/01/2027");
    CHECK(isoDate(D(2027, 1, 12)) == "2027-01-12");
    CHECK(parseDate("2027-01-12") == D(2027, 1, 12));
    CHECK(parseDate("12/01/2027") == D(2027, 1, 12));
    CHECK(parseDate("29/02/2028") == D(2028, 2, 29));
    CHECK(!parseDate("29/02/2027"));
    CHECK(!parseDate("31/04/2027"));
    CHECK(!parseDate("domani"));
    CHECK(!parseDate("12/01/27"));
}

void testCalendar()
{
    Calendar c;
    CHECK(c.closedReason(D(2027, 1, 9)) == "sabato");
    CHECK(c.closedReason(D(2027, 1, 10)) == "domenica");
    CHECK(c.closedReason(D(2027, 1, 6)) == "Epifania");
    CHECK(c.closedReason(D(2027, 3, 29)) == "Lunedì dell'Angelo");
    CHECK(c.closedReason(D(2027, 6, 2)) == "Festa della Repubblica");
    CHECK(c.isWorkingDay(D(2027, 1, 7)));
    c.patronMonth = 12;
    c.patronDay = 7;   // es. Sant'Ambrogio
    CHECK(c.closedReason(D(2026, 12, 7)) == "santo patrono");
    c.closures.push_back({D(2027, 8, 9), D(2027, 8, 20), "ferie estive"});
    CHECK(c.closedReason(D(2027, 8, 11)) == "ferie estive");
    // Lavorativi fra lunedì 11 e venerdì 22 gennaio 2027: 10.
    CHECK(c.workingDaysBetween(D(2027, 1, 11), D(2027, 1, 22)) == 10);
    CHECK(c.nextWorkingDay(D(2027, 1, 9)) == D(2027, 1, 11));
    CHECK(c.previousWorkingDay(D(2027, 1, 10)) == D(2027, 1, 8));
    CHECK(c.shiftWorkingDays(D(2027, 1, 8), 1) == D(2027, 1, 11));
    CHECK(c.shiftWorkingDays(D(2027, 1, 11), -1) == D(2027, 1, 8));
    // Il 5 gennaio (martedì) + 1 lavorativo salta l'Epifania.
    CHECK(c.shiftWorkingDays(D(2027, 1, 5), 1) == D(2027, 1, 7));
    // 3 giorni-squadra da lunedì 11: finisce mercoledì 13; 3,2 giorni: giovedì 14.
    CHECK(c.finishWork(D(2027, 1, 11), 3.0, false) == D(2027, 1, 13));
    CHECK(c.finishWork(D(2027, 1, 11), 3.2, false) == D(2027, 1, 14));
    // All'aperto con metà dei giorni persi a gennaio: 3 giorni ne chiedono 6 lavorativi.
    c.weatherLoss[0] = 0.5;
    CHECK(c.finishWork(D(2027, 1, 11), 3.0, true) == D(2027, 1, 18));
    CHECK(c.finishWork(D(2027, 1, 11), 3.0, false) == D(2027, 1, 13));
    Calendar six;
    six.saturday = true;
    CHECK(six.isWorkingDay(D(2027, 1, 9)) && !six.isWorkingDay(D(2027, 1, 10)));
}

void testDurationsAndLinks()
{
    Plan plan;
    plan.start = D(2027, 1, 11);   // lunedì
    // A: 160 m × 0,25 h/m = 40 h; 2 operai × 8 h = 16 h/giorno -> 2,5 giorni -> lun 11 - mer 13.
    Task a = work("A", 160.0, 0.25);
    // B dopo A: 32 h con 2 operai = 2 giorni -> gio 14 - ven 15.
    Task b = work("B", 64.0, 0.5);
    b.predecessors = {fs("A")};
    // C dopo A con 2 giorni di ritardo: 1 giorno -> lun 18 (gio 14 + 2 lavorativi).
    Task c = work("C", 16.0, 1.0);
    c.predecessors = {fs("A", 2)};
    // M traguardo dopo B e C.
    Task m;
    m.id = "M";
    m.name = "Fine lavori";
    m.kind = TaskKind::Milestone;
    m.predecessors = {fs("B"), fs("C")};
    plan.tasks = {a, b, c, m};
    const Result r = computePlan(plan);
    CHECK(r.ok);
    CHECK(r.task("A")->start == D(2027, 1, 11) && r.task("A")->finish == D(2027, 1, 13));
    CHECK(std::abs(r.task("A")->crewDays - 2.5) < 1e-9);
    CHECK(std::abs(r.task("A")->manDays - 5.0) < 1e-9);
    CHECK(r.task("B")->start == D(2027, 1, 14) && r.task("B")->finish == D(2027, 1, 15));
    CHECK(r.task("C")->start == D(2027, 1, 18) && r.task("C")->finish == D(2027, 1, 18));
    CHECK(r.task("M")->start == D(2027, 1, 18));
    CHECK(r.finish == D(2027, 1, 18));
    CHECK(r.workingDays == 6 && r.calendarDays == 8);
    // Percorso critico A - C - M; B ha un giorno di margine.
    CHECK(r.task("A")->critical && r.task("C")->critical && r.task("M")->critical);
    CHECK(!r.task("B")->critical && r.task("B")->totalFloat == 1);
    CHECK(r.task("B")->lateFinish == D(2027, 1, 18));
    CHECK(std::abs(r.manDays - (5.0 + 4.0 + 2.0)) < 1e-9);
    CHECK(r.peakWorkers == 2);

    // Inizio-inizio con 1 giorno e fine-fine.
    Plan p2;
    p2.start = D(2027, 1, 11);
    Task x = work("X", 80.0, 1.0);      // 5 giorni: lun 11 - ven 15
    Task y = work("Y", 16.0, 1.0);      // 1 giorno, SS+1 -> mar 12
    y.predecessors = {{"X", LinkType::StartStart, 1}};
    Task z = work("Z", 16.0, 1.0);      // 1 giorno, FF con X -> ven 15
    z.predecessors = {{"X", LinkType::FinishFinish, 0}};
    p2.tasks = {x, y, z};
    const Result r2 = computePlan(p2);
    CHECK(r2.ok);
    CHECK(r2.task("Y")->start == D(2027, 1, 12));
    CHECK(r2.task("Z")->finish == D(2027, 1, 15) && r2.task("Z")->start == D(2027, 1, 15));
    CHECK(r2.peakWorkers == 4);

    // Errori: codice ripetuto, precedenza inesistente, ciclo.
    Plan bad;
    bad.start = D(2027, 1, 11);
    Task b1 = work("P", 8.0, 1.0);
    b1.predecessors = {fs("Q")};
    Task b2 = work("Q", 8.0, 1.0);
    b2.predecessors = {fs("P")};
    bad.tasks = {b1, b2};
    const Result rb = computePlan(bad);
    CHECK(!rb.ok && !rb.errors.empty() && rb.errors[0].find("circolari") != std::string::npos);
    bad.tasks = {b1};
    CHECK(!computePlan(bad).ok);
    Plan none;
    CHECK(!computePlan(none).ok);
}

void testCrewsAndDeliveries()
{
    // Due lavorazioni indipendenti della stessa impresa con una sola squadra: la seconda aspetta.
    Plan plan;
    plan.start = D(2027, 1, 11);
    plan.companies = {{"Elettrica", 1}};
    Task a = work("A", 32.0, 1.0);   // 2 giorni
    a.company = "Elettrica";
    Task b = work("B", 48.0, 1.0);   // 3 giorni
    b.company = "Elettrica";
    // Quadro: fornitura di 20 giorni naturali dall'inizio, poi posa (1 giorno).
    Task q;
    q.id = "Q";
    q.name = "Consegna quadro";
    q.kind = TaskKind::Delivery;
    q.fixedDays = 20;
    Task posa = work("P", 16.0, 1.0);
    posa.company = "Elettrica";
    posa.predecessors = {fs("Q")};
    plan.tasks = {a, b, q, posa};
    const Result r = computePlan(plan);
    CHECK(r.ok);
    // B è più lunga, quindi a parità di priorità vale l'ordine: prima A (lun-mar), poi B (mer-ven).
    const TaskResult* ra = r.task("A");
    const TaskResult* rbb = r.task("B");
    CHECK(ra && rbb);
    CHECK((ra->finish < rbb->start) || (rbb->finish < ra->start));
    CHECK(std::max(ra->finish, rbb->finish) == D(2027, 1, 15));
    // Consegna dall'11 al 30 gennaio (sabato), posa lunedì 1 febbraio.
    CHECK(r.task("Q")->finish == D(2027, 1, 30));
    CHECK(r.task("P")->start == D(2027, 2, 1));
    CHECK(r.task("Q")->critical && r.task("P")->critical);
    CHECK(r.peakWorkers == 2);
    // Con due squadre le due lavorazioni vanno insieme.
    plan.companies = {{"Elettrica", 2}};
    const Result r2 = computePlan(plan);
    CHECK(r2.task("A")->start == D(2027, 1, 11) && r2.task("B")->start == D(2027, 1, 11));
    CHECK(r2.peakWorkers == 4);
}

void testProgressBaselineAndRates()
{
    Plan plan;
    plan.start = D(2027, 1, 11);
    Task a = work("A", 80.0, 1.0);   // 5 giorni: 11-15
    Task b = work("B", 32.0, 1.0);   // 2 giorni: 18-19
    b.predecessors = {fs("A")};
    plan.tasks = {a, b};
    Result r = computePlan(plan);
    CHECK(r.ok && r.finish == D(2027, 1, 19));
    setBaseline(plan, r, D(2027, 1, 4));
    CHECK(plan.baseline["B"].second == D(2027, 1, 19));
    // Avanzamento al 15/01: A iniziata il 12 e fatta al 60%: restano 2 giorni dal 15 -> fine lunedì 18.
    plan.statusDate = D(2027, 1, 15);
    plan.tasks[0].actualStart = D(2027, 1, 12);
    plan.tasks[0].progress = 0.6;
    r = computePlan(plan);
    CHECK(r.ok);
    CHECK(r.task("A")->start == D(2027, 1, 12) && r.task("A")->finish == D(2027, 1, 18));
    CHECK(r.task("A")->status == "in corso");
    CHECK(r.task("B")->start == D(2027, 1, 19) && r.task("B")->finish == D(2027, 1, 20));
    CHECK(r.task("B")->slip == 1);
    // A finita il 19: 6 giorni reali invece di 5 -> resa osservata 1,2 h/m.
    plan.tasks[0].actualFinish = D(2027, 1, 19);
    const auto rates = observedRates(plan);
    CHECK(rates.size() == 1 && std::abs(rates[0].hoursPerUnit - 1.2) < 1e-9);
    r = computePlan(plan);
    CHECK(r.task("A")->status == "finita" && !r.task("A")->critical);
    CHECK(r.task("B")->start == D(2027, 1, 20));
}

void testWarnings()
{
    Plan plan;
    plan.start = D(2027, 1, 11);
    Task a = work("A", 160.0, 0.5);
    a.company = "Elettrica";
    a.area = "Piano terra";
    Task b = work("B", 160.0, 0.5);
    b.company = "Edile";
    b.area = "piano terra";
    b.items[0].source = Source::Estimate;
    Task c;
    c.id = "C";
    c.name = "Senza durata";
    plan.tasks = {a, b, c};
    const Result r = computePlan(plan);
    CHECK(r.ok);
    CHECK(r.interferences.size() == 1 && r.interferences[0].days == 5);
    bool companies = false, estimate = false, unknown = false;
    for (const std::string& w : r.warnings) {
        companies = companies || w.find("2 imprese") != std::string::npos;
        estimate = estimate || w.find("durata stimata") != std::string::npos;
        unknown = unknown || w.find("durata non nota") != std::string::npos;
    }
    CHECK(companies && estimate && unknown);
    CHECK(r.task("B")->durationSource == Source::Estimate);
}

void testPriceList()
{
    // Prezzario con incidenza della manodopera: 12,00 € × 35% / 30 €/h = 0,14 h/m.
    const std::string csv = "\xEF\xBB\xBF" "Codice;Descrizione;U.M.;Prezzo;Incidenza manodopera %\r\n"
                            "E.01.010;\"Tubo in PVC rigido, posa a vista; diametro 25 mm\";m;12,00;35\r\n"
                            "E.01.020;Cavo FG16OM16 3G2,5 in tubo;m;3,50;0,4\r\n"
                            "E.02.001;Quadro di distribuzione;cad;1.250,00;20%\r\n";
    const PriceList list = parsePriceListCsv(csv, 30.0);
    CHECK(list.error.empty());
    CHECK(list.items.size() == 3);
    CHECK(std::abs(list.items[0].hoursPerUnit - 0.14) < 1e-9);
    CHECK(std::abs(list.items[1].laborPct - 40.0) < 1e-9);
    CHECK(std::abs(list.items[2].price - 1250.0) < 1e-9);
    CHECK(std::abs(list.items[2].hoursPerUnit - 1250.0 * 0.2 / 30.0) < 1e-9);
    CHECK(searchPriceList(list, "tubo rigido 25", 10).size() == 1);
    CHECK(searchPriceList(list, "PVC", 10).size() == 1);
    CHECK(searchPriceList(list, "e.0", 2).size() == 2);
    // Ore per unità scritte nel file (separatore virgola).
    const PriceList hours = parsePriceListCsv("codice,descrizione,um,ore\nA1,Posa canale,m,0.3\n", 0.0);
    CHECK(hours.error.empty() && hours.items.size() == 1 && std::abs(hours.items[0].hoursPerUnit - 0.3) < 1e-9);
    // Senza costo orario non si ricavano le ore.
    CHECK(!parsePriceListCsv(csv, 0.0).error.empty());
    CHECK(!parsePriceListCsv("a;b\n1;2\n", 30.0).error.empty());
}

void testOutputs()
{
    Plan plan;
    plan.title = "Prova";
    plan.start = D(2027, 1, 11);
    Task a = work("A", 160.0, 0.25);
    Task m;
    m.id = "M";
    m.name = "Fine";
    m.kind = TaskKind::Milestone;
    m.predecessors = {fs("A")};
    plan.tasks = {a, m};
    const Result r = computePlan(plan);
    const std::string csv = scheduleCsv(plan, r);
    CHECK(csv.find("A;Lavorazione A;lavoro;") != std::string::npos);
    CHECK(csv.find("11/01/2027;13/01/2027;3;2;5;0;sì;cantiere") != std::string::npos);
    Document doc;
    BBox box;
    const auto ents = drawGantt(doc, plan, r, {0.0, 0.0}, &box);
    CHECK(ents.size() > 30);
    CHECK(box.isValid() && box.max.y <= 0.0 + 1e-9 && box.min.x >= -1e-9);
    CHECK(doc.findLayer("CRONO-CRITICO") >= 0 && doc.findLayer("CRONO-BARRE") >= 0);
    int texts = 0;
    for (const auto& e : ents)
        texts += e->type() == EntityType::Text ? 1 : 0;
    CHECK(texts > 10);
    // Riempimenti nell'ordine del contorno (non "a farfalla"): area con il segno, mai nulla.
    int solids = 0;
    for (const auto& e : ents)
        if (e->type() == EntityType::Solid) {
            const auto& c = static_cast<const SolidEntity&>(*e).corners;
            double area = 0.0;
            for (int i = 0; i < 4; ++i)
                area += c[i].x * c[(i + 1) % 4].y - c[(i + 1) % 4].x * c[i].y;
            CHECK(std::abs(area) > 1e-6);
            ++solids;
        }
    CHECK(solids > 3);
}

// Il cronoprogramma salvato nel disegno torna uguale dal DXF (anche lungo e con lettere accentate) e si annulla.
void testStoredInDrawing()
{
    Document doc;
    std::string json = "{\"titolo\":\"Scuola — ampliamento\",\"lavorazioni\":[";
    for (int i = 0; i < 80; ++i)
        json += std::string(i ? "," : "") + "{\"id\":\"A" + std::to_string(i) + "\",\"nome\":\"Posa tubi Ø25 più cassette \\\"x\\\"\"}";
    json += "]}";
    doc.resetCheckpoint();
    doc.setSchedule(json);
    doc.checkpoint();
    const auto path = std::filesystem::temp_directory_path() / "cartesio_crono_rt.dxf";
    CHECK(writeDxf(doc, path, nullptr, nullptr, DxfVersion::R2000));
    Document back;
    CHECK(readDxf(path, back).ok);
    CHECK(back.schedule() == json);
    std::filesystem::remove(path);
    doc.setSchedule("{}");
    doc.checkpoint();
    doc.undo();
    CHECK(doc.schedule() == json);
}

void testDialogTexts()
{
    std::string err;
    const auto links = parseLinks("A1, A2 SS+3; A3 ff -1\nM0 +2", &err);
    CHECK(links && links->size() == 4);
    if (links && links->size() == 4) {
        CHECK((*links)[0].task == "A1" && (*links)[0].type == LinkType::FinishStart && (*links)[0].lag == 0);
        CHECK((*links)[1].task == "A2" && (*links)[1].type == LinkType::StartStart && (*links)[1].lag == 3);
        CHECK((*links)[2].task == "A3" && (*links)[2].type == LinkType::FinishFinish && (*links)[2].lag == -1);
        CHECK((*links)[3].task == "M0" && (*links)[3].lag == 2);
        CHECK(formatLinks(*links) == "A1, A2 SS+3, A3 FF-1, M0 +2");
        const auto again = parseLinks(formatLinks(*links), nullptr);
        CHECK(again && formatLinks(*again) == formatLinks(*links));
    }
    CHECK(parseLinks("", nullptr) && parseLinks("", nullptr)->empty());
    CHECK(!parseLinks("A1 XX", &err) && !err.empty());
    CHECK(!parseLinks("A1 3", nullptr));
    CHECK(!parseLinks("A1 +400", nullptr));
    CHECK(!parseLinks("+3", nullptr));

    const auto items = parseItems("Tubo rigido 25; 120,5; m; 0,15; prezzario; 15.A01.003; rev. 2\n\nScatola; 8; cad\nQuadro; 1; cad; 6", &err);
    CHECK(items && items->size() == 3);
    if (items && items->size() == 3) {
        CHECK((*items)[0].quantity == 120.5 && (*items)[0].hoursPerUnit == 0.15 && (*items)[0].source == Source::PriceList);
        CHECK((*items)[0].reference == "15.A01.003; rev. 2");
        CHECK((*items)[1].hoursPerUnit == 0.0 && (*items)[1].source == Source::None);
        CHECK((*items)[2].hoursPerUnit == 6.0 && (*items)[2].source == Source::Manual);
        const auto again = parseItems(formatItems(*items), &err);
        CHECK(again && again->size() == 3 && formatItems(*again) == formatItems(*items));
    }
    CHECK(!parseItems("Tubo; tanti; m", &err) && err.find("riga 1") == 0);
    CHECK(!parseItems("; 3; m", nullptr));
    CHECK(!parseItems("Tubo; 3; m; 2; chissà", nullptr));
}

} // namespace

int main()
{
    testDates();
    testCalendar();
    testDurationsAndLinks();
    testCrewsAndDeliveries();
    testProgressBaselineAndRates();
    testWarnings();
    testPriceList();
    testOutputs();
    testStoredInDrawing();
    testDialogTexts();
    if (failures == 0)
        std::printf("Cronoprogramma: tutte le prove superate\n");
    return failures == 0 ? 0 : 1;
}
