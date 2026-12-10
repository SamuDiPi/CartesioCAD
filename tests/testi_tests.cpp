// Prove degli strumenti per i testi (core/TextTools) e dei campi (core/TextFields): numerazione, allineamento, unione,
// altezza e giustificazione, formati di data e misure, aggiornamento dei campi, salvataggio e lettura DXF (collegamenti
// agli oggetti, campi di altri programmi conservati, file senza i nostri dati) e i comandi dalla riga di comando.
#include "core/Document.h"
#include "core/TextFields.h"
#include "core/TextTools.h"
#include "core/commands/CommandManager.h"
#include "core/io/Dxf.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

using namespace cartesio;

namespace {

int failures = 0;

#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::printf("FALLITO %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
            ++failures;                                                             \
        }                                                                           \
    } while (0)

bool near(Vec2 a, Vec2 b, double tol = 1e-9) { return distance(a, b) <= tol; }

std::filesystem::path tempFile(const char* name)
{
    return std::filesystem::temp_directory_path() / name;
}

const TextEntity* textOf(const Document& doc, EntityId id)
{
    const Entity* e = doc.find(id);
    return e && e->type() == EntityType::Text ? static_cast<const TextEntity*>(e) : nullptr;
}

const MTextEntity* mtextOf(const Document& doc, EntityId id)
{
    const Entity* e = doc.find(id);
    return e && e->type() == EntityType::MText ? static_cast<const MTextEntity*>(e) : nullptr;
}

std::tm someDay()
{
    std::tm t{};
    t.tm_year = 2026 - 1900;
    t.tm_mon = 2;    // marzo
    t.tm_mday = 5;
    t.tm_wday = 4;   // giovedì
    t.tm_hour = 9;
    t.tm_min = 7;
    t.tm_sec = 3;
    return t;
}

// ------------------------------------------------------------------ numerazione

void testNumbering()
{
    CHECK(paddedNumber(3, 0) == "3");
    CHECK(paddedNumber(3, 2) == "03");
    CHECK(paddedNumber(123, 2) == "123");
    CHECK(paddedNumber(-4, 3) == "-004");

    std::size_t b = 0, n = 0;
    CHECK(lastNumberSpan("QE C-3", false, b, n) && b == 5 && n == 1);
    CHECK(lastNumberSpan("L12 morsetto 105", false, b, n) && b == 13 && n == 3);
    CHECK(!lastNumberSpan("QUADRO", false, b, n));
    CHECK(!lastNumberSpan("%%c%%130", false, b, n));                  // codici %%: non sono numeri del testo
    CHECK(lastNumberSpan("{\\H2.5;\\W0.8;C-7}", true, b, n) && n == 1); // codici del testo multilinea saltati
    CHECK(!lastNumberSpan("{\\H2.5;\\W0.8;ABC}", true, b, n));

    NumberingOptions o;
    o.mode = NumberingOptions::Mode::Inner;
    CHECK(applyNumber("QE C-3", 12, o) == "QE C-12");
    CHECK(applyNumber("C-03", 4, o) == "C-04");                        // gli zeri davanti restano
    CHECK(applyNumber("PL", 5, o) == "PL5");                          // senza numero: in fondo
    CHECK(applyNumber("{\\H2.5;QE C-3}", 8, o, true) == "{\\H2.5;QE C-8}");
    o.digits = 3;
    CHECK(applyNumber("X1", 7, o) == "X007");
    o.digits = 2;
    o.mode = NumberingOptions::Mode::Replace;
    o.prefix = "M";
    CHECK(applyNumber("vecchio", 1, o) == "M01");
    CHECK(applyNumber("{\\H3;vecchio}", 2, o, true) == "{\\H3;M02}");
    o.mode = NumberingOptions::Mode::Before;
    o.prefix.clear();
    o.suffix = " ";
    CHECK(applyNumber("PRESA", 3, o) == "03 PRESA");
    CHECK(applyNumber("{\\H3;PRESA}", 3, o, true) == "{\\H3;03 PRESA}");
    o.mode = NumberingOptions::Mode::After;
    o.prefix = "-";
    o.suffix.clear();
    CHECK(applyNumber("PL", 9, o) == "PL-09");
    CHECK(applyNumber("{\\H3;PL}", 9, o, true) == "{\\H3;PL-09}");

    const std::vector<Vec2> pts{{10, 0}, {0, 5}, {0, 10}, {5, 10.1}};
    const auto byX = numberingOrder(pts, NumberingOptions::Order::ByX, 0.5);
    CHECK((byX == std::vector<std::size_t>{2, 1, 3, 0}));
    const auto byY = numberingOrder(pts, NumberingOptions::Order::ByY, 0.5);
    CHECK((byY == std::vector<std::size_t>{2, 3, 1, 0}));               // 10 e 10.1: stessa riga, da sinistra
    const auto sel = numberingOrder(pts, NumberingOptions::Order::Selection);
    CHECK((sel == std::vector<std::size_t>{0, 1, 2, 3}));
    CHECK((numberSequence(3, 10, -2) == std::vector<long long>{10, 8, 6}));
}

// ------------------------------------------------------------------ allineamento, unione, altezza, giustificazione

void testTextTools()
{
    const std::vector<Vec2> pts{{1, 1}, {5, 3}, {2, 8}};
    auto x = alignedPositions(pts, TextAlignMode::SameX, {4, 0});
    CHECK(x[0].x == 4 && x[1].x == 4 && x[2].x == 4 && x[2].y == 8);
    auto y = alignedPositions(pts, TextAlignMode::SameY, {0, 7});
    CHECK(y[0].y == 7 && y[1].y == 7 && y[1].x == 5);
    auto line = alignedPositions(pts, TextAlignMode::OnLine, {0, 0}, {10, 0});
    CHECK(near(line[1], {5, 0}) && near(line[2], {2, 0}));
    auto dist = alignedPositions(pts, TextAlignMode::Distribute, {0, 0}, {0, 10});
    // Lungo l'asse Y: (1,1) prima, (5,3) seconda, (2,8) ultima.
    CHECK(near(dist[0], {0, 0}) && near(dist[1], {0, 5}) && near(dist[2], {0, 10}));

    // Giustificazione: il riquadro resta dov'è, cambia il punto di inserimento.
    TextEntity t({10, 20}, 2.5, "PROVA", 0.3);
    const auto before = t.box();
    CHECK(setTextJustification(t, TextEntity::Right, TextEntity::Top));
    const auto after = t.box();
    for (int i = 0; i < 4; ++i)
        CHECK(near(before[i], after[i], 1e-9));
    CHECK(!near(textInsertionPoint(t), {10, 20}, 1e-6));
    CHECK(setTextJustification(t, TextEntity::Middle, TextEntity::Baseline));
    CHECK(near(t.box()[0], before[0], 1e-9));
    CHECK(setTextJustification(t, TextEntity::Left, TextEntity::Baseline));
    CHECK(near(t.position, {10, 20}, 1e-9));
    CHECK(!setTextJustification(t, TextEntity::Fit, TextEntity::Baseline));

    MTextEntity m({0, 0}, 2.5, "RIGA UNO\\PRIGA DUE", 0.0);
    const auto mb = m.box();
    CHECK(setMTextAttachment(m, 9));
    CHECK(near(m.box()[0], mb[0], 1e-9) && near(m.box()[2], mb[2], 1e-9));
    CHECK(!setMTextAttachment(m, 0));

    // Altezza: il punto di inserimento resta.
    TextEntity c({5, 5}, 2.5, "C", 0.0);
    c.hAlign = TextEntity::Center;
    c.alignPoint = {7, 5};
    setTextHeight(c, 5.0);
    CHECK(c.height == 5.0 && near(c.alignPoint, {7, 5}));

    int h = 0, v = 0, a = 0;
    CHECK(parseJustification("md", h, v, a) && h == TextEntity::Right && v == TextEntity::VMiddle && a == 6);
    CHECK(!parseJustification("XX", h, v, a));

    // Unione: dall'alto in basso, stile e altezza del primo, barre rovesciate protette.
    TextEntity t1({0, 10}, 3.0, "PRIMA");
    t1.style = "ISO";
    t1.setLayer(2);
    TextEntity t2({0, 0}, 2.0, "TERZA");
    TextEntity t3({0, 5}, 2.0, "SE\\CONDA {x}");
    const auto merged = mergeTexts({&t2, &t1, &t3});
    CHECK(merged && merged->text == "PRIMA\\PSE\\\\CONDA \\{x\\}\\PTERZA");
    CHECK(merged->height == 3.0 && merged->style == "ISO" && merged->layer() == 2 && merged->attachment == 1);
    CHECK(near(merged->position, t1.box()[3]));
    CHECK(mergeTexts({}) == nullptr);
}

// ------------------------------------------------------------------ campi

void testFieldFormats()
{
    const std::tm d = someDay();
    CHECK(formatFieldDate(d, "dd/MM/yyyy") == "05/03/2026");
    CHECK(formatFieldDate(d, "d MMMM yyyy") == "5 marzo 2026");
    CHECK(formatFieldDate(d, "dddd d MMM yy") == "giovedì 5 mar 26");
    CHECK(formatFieldDate(d, "HH:mm:ss") == "09:07:03");
    CHECK(formatFieldDate(d, "'ore' H") == "ore 9");
    CHECK(formatFieldMeasure(2000000.0, 1e-6, 2) == "2,00");
    CHECK(formatFieldMeasure(12.3456, 1.0, 0) == "12");
    CHECK(formatFieldMeasure(-0.001, 1.0, 2) == "0,00");

    const auto tokens = parseFieldTokens("A %<DATA d/M>% B %<SCONOSCIUTO>% %<AREA 7 1 2>%");
    CHECK(tokens.size() == 2 && tokens[0].name == "DATA" && tokens[0].args == "d/M" && tokens[1].name == "AREA");
    CHECK((fieldReferences("%<AREA 7 1 2>% %<LUNGHEZZA 9>% %<SCALA>%") == std::vector<EntityId>{7, 9}));
    CHECK(remapFieldReferences("x %<AREA 7 0,5 1>% %<LUNGHEZZA 3>%", {{7, 70}}) == "x %<AREA 70 0,5 1>% %<LUNGHEZZA 0>%");
}

void testFieldEvaluation()
{
    Document doc;
    auto square = std::make_unique<PolylineEntity>(
        std::vector<PolyVertex>{{{0, 0}}, {{1000, 0}}, {{1000, 2000}}, {{0, 2000}}}, true);
    const EntityId squareId = doc.add(std::move(square));
    const EntityId lineId = doc.add(std::make_unique<LineEntity>(Vec2{0, 0}, Vec2{3000, 4000}));
    const int layout = doc.addLayout("Tavola 1");
    auto vp = std::make_unique<ViewportEntity>(Vec2{100, 100}, 100, 80);
    vp->setScale(0.01);
    vp->setSpace(layout);
    doc.add(std::move(vp));

    FieldContext ctx;
    ctx.filePath = "C:/progetti/impianto/piano terra.dxf";
    ctx.now = someDay();

    auto text = std::make_unique<TextEntity>(Vec2{100, 100}, 2.5, "Area: ");
    text->setSpace(layout);
    CHECK(appendField(*text, "%<AREA " + std::to_string(squareId) + " 0,000001 2>% m² - %<FOGLIO>% %<SCALA>%", doc, ctx));
    CHECK(text->text == "Area: 2,00 m² - Tavola 1 1:100");
    CHECK(text->fieldTemplate.find("Area: %<AREA") == 0 && text->fieldValue == text->text);
    const EntityId textId = doc.add(std::move(text));

    auto m = std::make_unique<MTextEntity>(Vec2{0, -10}, 2.5, "{\\H2;File: }", 0.0);
    CHECK(appendField(*m, "%<NOMEFILE S>% %<LUNGHEZZA " + std::to_string(lineId) + " 0,001 1>% %<NUMFOGLI>%", doc, ctx));
    CHECK(m->text == "{\\H2;File: }piano terra 5,0 2");   // "Layout1" del disegno nuovo e "Tavola 1"
    const EntityId mId = doc.add(std::move(m));

    auto path = std::make_unique<MTextEntity>(Vec2{0, -20}, 2.5, "", 0.0);
    appendField(*path, "%<PERCORSO>%", doc, ctx);
#ifdef _WIN32
    CHECK(path->text == "C:\\\\progetti\\\\impianto");   // nel testo multilinea le barre rovesciate sono protette
#endif
    doc.add(std::move(path));

    // Aggiornamento: il quadrato cresce, il valore segue; un solo passo da annullare.
    auto bigger = doc.find(squareId)->clone();
    static_cast<PolylineEntity&>(*bigger).vertices[2].point = {1000, 4000};
    static_cast<PolylineEntity&>(*bigger).vertices[3].point = {0, 4000};
    std::vector<std::unique_ptr<Entity>> list;
    list.push_back(std::move(bigger));
    doc.commit(std::move(list), {squareId});
    FieldUpdate r = updateFields(doc, ctx, true);
    CHECK(r.texts == 3 && r.changed == 1 && r.detached == 0);
    CHECK(textOf(doc, textId)->text == "Area: 4,00 m² - Tavola 1 1:100");
    CHECK(doc.undo() && textOf(doc, textId)->text == "Area: 2,00 m² - Tavola 1 1:100");
    CHECK(doc.redo());

    // Oggetto cancellato: ####.
    doc.erase({lineId});
    updateFields(doc, ctx, true);
    CHECK(mtextOf(doc, mId)->text.find("####") != std::string::npos);

    // Testo cambiato a mano: i campi si tolgono, il testo resta quello scritto.
    auto edited = doc.find(textId)->clone();
    static_cast<TextEntity&>(*edited).text = "scritto a mano";
    list.clear();
    list.push_back(std::move(edited));
    doc.commit(std::move(list), {textId});
    r = updateFields(doc, ctx, false);
    CHECK(r.detached == 1);
    CHECK(textOf(doc, textId)->text == "scritto a mano" && textOf(doc, textId)->fieldTemplate.empty());
}

// Salvataggio e lettura: modelli, valori e collegamenti agli oggetti (anche scritti dopo il testo) si ritrovano.
void testFieldsDxf()
{
    Document doc;
    doc.setFilePath("C:/lavori/quadro.dxf");
    const EntityId circleId = doc.add(std::make_unique<CircleEntity>(Vec2{0, 0}, 10.0));
    const EntityId lineId = doc.add(std::make_unique<LineEntity>(Vec2{0, 0}, Vec2{30, 40}));
    const FieldContext ctx = currentFieldContext(doc);
    auto t = std::make_unique<TextEntity>(Vec2{50, 0}, 2.5, "Cerchio ");
    appendField(*t, "%<AREA " + std::to_string(circleId) + " 1 3>% / %<LUNGHEZZA " + std::to_string(lineId) + ">% "
                        + "%<NOMEFILE>% àèé " + std::string(300, 'x'), doc, ctx);
    const std::string expected = t->text;
    const std::string tpl = t->fieldTemplate;
    doc.add(std::move(t));
    doc.reorder({circleId}, Document::DrawOrder::Front);   // il cerchio si scrive dopo il testo
    const int layout = doc.addLayout("Foglio A");
    auto m = std::make_unique<MTextEntity>(Vec2{0, 0}, 2.5, "Tav. ", 0.0);
    m->setSpace(layout);
    appendField(*m, "%<FOGLIO>%", doc, ctx);
    CHECK(m->text == "Tav. Foglio A");
    doc.add(std::move(m));

    const auto path = tempFile("cartesio_testi_campi.dxf");
    std::string error;
    CHECK(writeDxf(doc, path, &error, nullptr, DxfVersion::R2000));
    Document back;
    CHECK(readDxf(path, back).ok);
    const TextEntity* text = nullptr;
    const MTextEntity* sheet = nullptr;
    EntityId newCircle = 0, newLine = 0;
    for (const auto& e : back.entities()) {
        if (e->type() == EntityType::Text)
            text = static_cast<const TextEntity*>(e.get());
        if (e->type() == EntityType::MText)
            sheet = static_cast<const MTextEntity*>(e.get());
        if (e->type() == EntityType::Circle)
            newCircle = e->id();
        if (e->type() == EntityType::Line)
            newLine = e->id();
    }
    CHECK(text && text->text == expected && text->fieldValue == expected);
    CHECK(text && text->fieldTemplate == remapFieldReferences(tpl, {{circleId, newCircle}, {lineId, newLine}}));
    CHECK(sheet && sheet->fieldTemplate == "Tav. %<FOGLIO>%" && sheet->text == "Tav. Foglio A");
    // Riaperto e aggiornato con lo stesso file: niente cambia (i collegamenti puntano agli oggetti giusti).
    back.setFilePath("C:/lavori/quadro.dxf");
    FieldUpdate r = updateFields(back, currentFieldContext(back), false);
    CHECK(r.texts == 2 && r.changed == 0 && r.detached == 0);

    // Disegno senza i nostri dati: nessun campo, niente cambia.
    Document plain;
    plain.add(std::make_unique<TextEntity>(Vec2{0, 0}, 2.5, "%<DATA>% testo normale"));
    plain.add(std::make_unique<MTextEntity>(Vec2{0, 5}, 2.5, "{\\H2;C-3}", 0.0));
    const auto plainPath = tempFile("cartesio_testi_semplice.dxf");
    CHECK(writeDxf(plain, plainPath, &error, nullptr, DxfVersion::R2000));
    Document plainBack;
    CHECK(readDxf(plainPath, plainBack).ok);
    for (const auto& e : plainBack.entities())
        CHECK(!hasFields(*e));
    const auto revision = plainBack.revision();
    r = updateFields(plainBack, currentFieldContext(plainBack), false);
    CHECK(r.texts == 0 && plainBack.revision() == revision);
    {
        std::ifstream in(plainPath);
        const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(content.find("1001\nCARTESIOCAD_CAMPI") == std::string::npos);
    }
    std::filesystem::remove(path);
    std::filesystem::remove(plainPath);
}

// Campo di un altro programma (testo -> dizionario esteso -> ACAD_FIELD -> FIELD con un campo figlio): il testo resta
// com'è, il codice si conserva e sopravvive a un nostro salvataggio.
void testForeignFields()
{
    const auto path = tempFile("cartesio_testi_esterno.dxf");
    {
        std::ofstream out(path);
        out << "0\nSECTION\n2\nENTITIES\n"
               "0\nTEXT\n5\n100\n102\n{ACAD_XDICTIONARY\n360\n200\n102\n}\n8\n0\n10\n0\n20\n0\n30\n0\n40\n2.5\n"
               "1\n05/03/2026\n"
               "0\nENDSEC\n0\nSECTION\n2\nOBJECTS\n"
               "0\nDICTIONARY\n5\n200\n330\n100\n3\nACAD_FIELD\n360\n201\n"
               "0\nDICTIONARY\n5\n201\n330\n200\n3\nTEXT\n360\n202\n"
               "0\nFIELD\n5\n202\n330\n201\n1\n_text\n2\n%<\\_FldIdx 0>%\n90\n1\n360\n203\n97\n0\n"
               "0\nFIELD\n5\n203\n330\n202\n1\nProva\n2\n\\CampoProva Data \\f \"dd/MM/yyyy\"\n90\n0\n97\n0\n"
               "0\nENDSEC\n0\nEOF\n";
    }
    Document doc;
    CHECK(readDxf(path, doc).ok);
    const TextEntity* t = nullptr;
    for (const auto& e : doc.entities())
        if (e->type() == EntityType::Text)
            t = static_cast<const TextEntity*>(e.get());
    CHECK(t && t->text == "05/03/2026" && t->fieldTemplate.empty());
    CHECK(t && t->foreignField == "%<\\CampoProva Data \\f \"dd/MM/yyyy\">%");
    CHECK(updateFields(doc, currentFieldContext(doc), false).texts == 0);

    const auto again = tempFile("cartesio_testi_esterno2.dxf");
    CHECK(writeDxf(doc, again, nullptr, nullptr, DxfVersion::R2000));
    Document back;
    CHECK(readDxf(again, back).ok);
    const TextEntity* t2 = nullptr;
    for (const auto& e : back.entities())
        if (e->type() == EntityType::Text)
            t2 = static_cast<const TextEntity*>(e.get());
    CHECK(t2 && t && t2->foreignField == t->foreignField && t2->text == "05/03/2026");
    std::filesystem::remove(path);
    std::filesystem::remove(again);
}

// ------------------------------------------------------------------ comandi

struct Session {
    Document doc;
    std::vector<EntityId> selection;
    CommandContext ctx{doc, selection};
    CommandManager manager;
    std::string lastMessage;
    Session()
    {
        registerBuiltinCommands(manager);
        ctx.print = [this](const std::string& s) { lastMessage = s; };
        ctx.pickTolerance = 0.5;
    }
};

void testCommands()
{
    {   // NUMERATESTI: ordine per X, solo il numero dentro il testo, due cifre; un Annulla torna indietro di tutto.
        Session s;
        const EntityId a = s.doc.add(std::make_unique<TextEntity>(Vec2{30, 0}, 2.5, "QE C-3"));
        const EntityId b = s.doc.add(std::make_unique<TextEntity>(Vec2{10, 0}, 2.5, "QE C-9"));
        const EntityId c = s.doc.add(std::make_unique<MTextEntity>(Vec2{20, 3}, 2.5, "{\\H2.5;QE C-1}", 0.0));
        s.selection = {a, b, c};
        CHECK(s.manager.execute("NUMTESTI", s.ctx));
        s.manager.value(s.ctx, 1);     // primo numero
        s.manager.value(s.ctx, 1);     // passo
        s.manager.value(s.ctx, 2);     // cifre
        s.manager.keyword(s.ctx, "X");
        s.manager.keyword(s.ctx, "N");
        CHECK(!s.manager.isActive());
        CHECK(textOf(s.doc, b)->text == "QE C-01");
        CHECK(mtextOf(s.doc, c)->text == "{\\H2.5;QE C-02}");
        CHECK(textOf(s.doc, a)->text == "QE C-03");
        CHECK(s.doc.undo());
        CHECK(textOf(s.doc, b)->text == "QE C-9" && textOf(s.doc, a)->text == "QE C-3");
    }
    {   // NUMERATESTI su un attributo dei blocchi, ordine di selezione, testo sostituito con prefisso.
        Session s;
        auto make = [&](Vec2 p) {
            auto ins = std::make_unique<InsertEntity>("MORSETTO", p);
            TextEntity tag(p, 2.5, "?");
            TextEntity desc(p + Vec2{0, -3}, 2.5, "descrizione");
            ins->attributes.push_back({"NUM", tag, 0});
            ins->attributes.push_back({"DESC", desc, 0});
            return s.doc.add(std::move(ins));
        };
        const EntityId first = make({50, 0});
        const EntityId second = make({0, 0});
        s.selection = {first, second};
        s.manager.execute("NUMERATESTI", s.ctx);
        s.manager.text(s.ctx, "num");   // etichetta (maiuscole e minuscole uguali)
        s.manager.value(s.ctx, 5);
        s.manager.value(s.ctx, 5);
        s.manager.value(s.ctx, 0);
        s.manager.keyword(s.ctx, "S");  // ordine di selezione
        s.manager.keyword(s.ctx, "S");  // sostituisci
        s.manager.text(s.ctx, "X");     // prefisso
        s.manager.enter(s.ctx);         // nessun suffisso
        CHECK(!s.manager.isActive());
        const auto* i1 = static_cast<const InsertEntity*>(s.doc.find(first));
        const auto* i2 = static_cast<const InsertEntity*>(s.doc.find(second));
        CHECK(i1->attributes[0].text.text == "X5" && i2->attributes[0].text.text == "X10");
        CHECK(i1->attributes[1].text.text == "descrizione");
    }
    {   // ALLINEATESTI X su un testo di riferimento.
        Session s;
        const EntityId ref = s.doc.add(std::make_unique<TextEntity>(Vec2{100, 0}, 2.5, "RIF"));
        const EntityId a = s.doc.add(std::make_unique<TextEntity>(Vec2{10, 20}, 2.5, "A"));
        const EntityId b = s.doc.add(std::make_unique<MTextEntity>(Vec2{30, 40}, 2.5, "B", 0.0));
        s.selection = {a, b};
        s.manager.execute("ALLINEATESTI", s.ctx);
        s.manager.keyword(s.ctx, "X");
        s.manager.point(s.ctx, {100.5, 0.5});   // sul testo di riferimento
        CHECK(!s.manager.isActive());
        CHECK(near(textOf(s.doc, a)->position, {100, 20}) && near(mtextOf(s.doc, b)->position, {100, 40}));
        CHECK(near(textOf(s.doc, ref)->position, {100, 0}));
        // Distribuisci fra due punti, poi un Annulla.
        s.selection = {a, b};
        s.manager.execute("ALLTESTI", s.ctx);
        s.manager.keyword(s.ctx, "D");
        s.manager.point(s.ctx, {0, 0});
        s.manager.point(s.ctx, {0, 100});
        CHECK(near(textOf(s.doc, a)->position, {0, 0}) && near(mtextOf(s.doc, b)->position, {0, 100}));
        CHECK(s.doc.undo() && near(textOf(s.doc, a)->position, {100, 20}));
    }
    {   // UNISCITESTI.
        Session s;
        const EntityId a = s.doc.add(std::make_unique<TextEntity>(Vec2{0, 0}, 2.5, "SOTTO"));
        const EntityId b = s.doc.add(std::make_unique<TextEntity>(Vec2{0, 5}, 2.5, "SOPRA"));
        s.selection = {a, b};
        s.manager.execute("UNISCITESTI", s.ctx);
        CHECK(!s.manager.isActive() && s.doc.find(a) == nullptr && s.doc.find(b) == nullptr);
        CHECK(s.doc.entities().size() == 1 && s.doc.entities().front()->type() == EntityType::MText);
        CHECK(static_cast<const MTextEntity&>(*s.doc.entities().front()).text == "SOPRA\\PSOTTO");
        CHECK(s.doc.undo() && s.doc.entities().size() == 2);
    }
    {   // ALTEZZATESTI con fattore e GIUSTIFICATESTI.
        Session s;
        const EntityId a = s.doc.add(std::make_unique<TextEntity>(Vec2{0, 0}, 2.0, "A"));
        const EntityId b = s.doc.add(std::make_unique<MTextEntity>(Vec2{0, 5}, 3.0, "B", 0.0));
        s.selection = {a, b};
        s.manager.execute("ALTTESTI", s.ctx);
        s.manager.keyword(s.ctx, "F");
        s.manager.value(s.ctx, 2);
        CHECK(textOf(s.doc, a)->height == 4.0 && mtextOf(s.doc, b)->height == 6.0);
        CHECK(near(textOf(s.doc, a)->position, {0, 0}) && near(mtextOf(s.doc, b)->position, {0, 5}));
        s.selection = {a, b};
        s.manager.execute("ALTEZZATESTI", s.ctx);
        s.manager.value(s.ctx, 1.5);
        CHECK(textOf(s.doc, a)->height == 1.5 && mtextOf(s.doc, b)->height == 1.5);

        const auto boxA = textOf(s.doc, a)->box();
        const auto boxB = mtextOf(s.doc, b)->box();
        s.selection = {a, b};
        s.manager.execute("GIUSTIFICATESTI", s.ctx);
        s.manager.keyword(s.ctx, "MC");
        CHECK(textOf(s.doc, a)->hAlign == TextEntity::Center && textOf(s.doc, a)->vAlign == TextEntity::VMiddle);
        CHECK(mtextOf(s.doc, b)->attachment == 5);
        CHECK(near(textOf(s.doc, a)->box()[0], boxA[0], 1e-9) && near(mtextOf(s.doc, b)->box()[0], boxB[0], 1e-9));
    }
    {   // INSERISCICAMPO: lunghezza di una linea in un testo nuovo, poi la linea cambia e AGGIORNACAMPI.
        Session s;
        const EntityId line = s.doc.add(std::make_unique<LineEntity>(Vec2{0, 0}, Vec2{1000, 0}));
        s.manager.execute("CAMPO", s.ctx);
        s.manager.keyword(s.ctx, "L");
        s.manager.point(s.ctx, {500, 0});
        s.manager.value(s.ctx, 0.001);
        s.manager.value(s.ctx, 1);
        s.manager.point(s.ctx, {0, 50});
        CHECK(!s.manager.isActive());
        const TextEntity* t = nullptr;
        for (const auto& e : s.doc.entities())
            if (e->type() == EntityType::Text)
                t = static_cast<const TextEntity*>(e.get());
        CHECK(t && t->text == "1,0");
        const EntityId textId = t ? t->id() : 0;
        // Data aggiunta allo stesso testo.
        s.manager.execute("INSERISCICAMPO", s.ctx);
        s.manager.keyword(s.ctx, "D");
        s.manager.text(s.ctx, "'anno' yyyy");
        s.manager.point(s.ctx, {0.5, 50.5});
        CHECK(textOf(s.doc, textId)->text.rfind("1,0anno 20", 0) == 0);
        auto longer = s.doc.find(line)->clone();
        static_cast<LineEntity&>(*longer).end = {2500, 0};
        std::vector<std::unique_ptr<Entity>> list;
        list.push_back(std::move(longer));
        s.doc.commit(std::move(list), {line});
        s.manager.execute("AGGCAMPI", s.ctx);
        CHECK(textOf(s.doc, textId)->text.rfind("2,5anno 20", 0) == 0);
        CHECK(s.doc.undo() && textOf(s.doc, textId)->text.rfind("1,0anno", 0) == 0);
    }
}

} // namespace

int main()
{
    testNumbering();
    testTextTools();
    testFieldFormats();
    testFieldEvaluation();
    testFieldsDxf();
    testForeignFields();
    testCommands();
    if (failures == 0)
        std::printf("Prove dei testi: tutto bene.\n");
    return failures == 0 ? 0 : 1;
}
