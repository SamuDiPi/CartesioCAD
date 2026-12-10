// Prove degli strumenti per i testi (core/TextTools): numerazione, allineamento, unione, altezza e giustificazione, e i
// comandi dalla riga di comando.
#include "core/Document.h"
#include "core/TextTools.h"
#include "core/commands/CommandManager.h"

#include <cmath>
#include <cstdio>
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
}

} // namespace

int main()
{
    testNumbering();
    testTextTools();
    testCommands();
    if (failures == 0)
        std::printf("Prove dei testi: tutto bene.\n");
    return failures == 0 ? 0 : 1;
}
