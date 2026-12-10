// Prove dei comandi di disegno e di modifica (core/DrawTools e i comandi che lo usano): cerchi e archi con le
// opzioni, taglio dei tratteggi, ritaglio di tutto il disegno con un contorno.
#include "core/Document.h"
#include "core/DrawTools.h"
#include "core/Geometry.h"
#include "core/InputParser.h"
#include "core/commands/CommandManager.h"
#include "core/io/Dxf.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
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

bool near(double a, double b, double tol = 1e-6) { return std::abs(a - b) <= tol; }
bool near(Vec2 a, Vec2 b, double tol = 1e-6) { return distance(a, b) <= tol; }

struct Fixture {
    Document doc;
    std::vector<EntityId> selection;
    CommandContext ctx{doc, selection};
    CommandManager commands;
    std::vector<std::string> messages;

    Fixture()
    {
        registerBuiltinCommands(commands);
        ctx.pickTolerance = 0.2;
        ctx.print = [this](const std::string& m) { messages.push_back(m); };
        doc.checkpoint();   // come l'interfaccia: riferimento per l'annullamento di layer e gruppi
    }
    // Dopo ogni comando l'interfaccia chiama checkpoint(): i gruppi cambiati finiscono nello stesso passo.
    void step() { doc.checkpoint(); }
    template <typename T>
    const T* last() const
    {
        return doc.entities().empty() ? nullptr : dynamic_cast<const T*>(doc.entities().back().get());
    }
    std::size_t count(EntityType t) const
    {
        std::size_t n = 0;
        for (const auto& e : doc.entities())
            n += e->type() == t ? 1 : 0;
        return n;
    }
};

std::unique_ptr<PolylineEntity> square(double x0, double y0, double x1, double y1)
{
    return std::make_unique<PolylineEntity>(
        std::vector<PolyVertex>{{{x0, y0}, 0.0}, {{x1, y0}, 0.0}, {{x1, y1}, 0.0}, {{x0, y1}, 0.0}}, true);
}

std::unique_ptr<HatchEntity> squareHatch(double x0, double y0, double x1, double y1)
{
    auto h = std::make_unique<HatchEntity>();
    h->loops.push_back({{{x0, y0}, 0.0}, {{x1, y0}, 0.0}, {{x1, y1}, 0.0}, {{x0, y1}, 0.0}});
    return h;
}

double evenOddArea(const std::vector<Loop>& loops)
{
    // Area per campionamento su griglia fine (basta per controllare i ritagli).
    BBox box;
    for (const Loop& l : loops)
        for (Vec2 p : l)
            box.expand(p);
    if (!box.isValid())
        return 0.0;
    const int n = 400;
    const double dx = box.width() / n, dy = box.height() / n;
    int inside = 0;
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            inside += insideLoops(loops, {box.min.x + (i + 0.5) * dx, box.min.y + (j + 0.5) * dy}) ? 1 : 0;
    return inside * dx * dy;
}

// ------------------------------------------------------------------ geometria

void testCircles()
{
    const auto c = circleThrough3({1, 0}, {0, 1}, {-1, 0});
    CHECK(c && near(c->center, {0, 0}) && near(c->radius, 1.0));
    CHECK(!circleThrough3({0, 0}, {1, 1}, {2, 2}));

    // Due rette perpendicolari: il cerchio dal lato dei punti indicati.
    const Prim x = Prim::segment({0, 0}, {10, 0});
    const Prim y = Prim::segment({0, 0}, {0, 10});
    auto t = circleTangentTangentRadius(x, {3, 0.1}, y, {0.1, 3}, 2.0);
    CHECK(t && near(t->center, {2, 2}) && near(t->radius, 2.0));
    t = circleTangentTangentRadius(x, {-3, 0}, y, {0, -3}, 2.0);   // sui prolungamenti
    CHECK(t && near(t->center, {-2, -2}));
    // Retta e cerchio: un solo cerchio di raggio 1,5 tocca la retta y = 0 e il cerchio di centro (0,5) raggio 2.
    const Prim circle = Prim::arc({0, 5}, 2.0, 0.0, 2.0 * kPi);
    t = circleTangentTangentRadius(x, {0.5, 0}, circle, {0, 3}, 1.5);
    CHECK(t && near(t->center, {0, 1.5}, 1e-4));
    CHECK(!circleTangentTangentRadius(x, {0.5, 0}, circle, {0, 3}, 1.0));   // troppo piccolo
    // Due cerchi esterni.
    const Prim c1 = Prim::arc({0, 0}, 1.0, 0.0, 2.0 * kPi), c2 = Prim::arc({6, 0}, 1.0, 0.0, 2.0 * kPi);
    t = circleTangentTangentRadius(c1, {0.5, 0.8}, c2, {5.5, 0.8}, 3.0);
    CHECK(t && near(distance(t->center, {0, 0}), 4.0) && near(distance(t->center, {6, 0}), 4.0) && t->center.y > 0);
}

void testArcs()
{
    auto a = arcStartCenterEnd({1, 0}, {0, 0}, {0, 5});
    CHECK(a && near(a->radius, 1.0) && near(a->sweep(), kPi / 2));
    a = arcStartCenterAngle({1, 0}, {0, 0}, -kPi / 2);   // orario: da (0,-1) a (1,0) in senso antiorario
    CHECK(a && near(a->startPoint(), {0, -1}) && near(a->endPoint(), {1, 0}));
    a = arcStartEndRadius({1, 0}, {0, 1}, 1.0);
    CHECK(a && near(a->center, {0, 0}) && near(a->sweep(), kPi / 2));
    a = arcStartEndRadius({1, 0}, {0, 1}, -1.0);   // arco maggiore
    CHECK(a && near(a->center, {1, 1}) && near(a->sweep(), 1.5 * kPi));
    CHECK(!arcStartEndRadius({0, 0}, {10, 0}, 2.0));   // raggio minore di metà corda
    a = arcTangentFrom({0, 0}, {1, 0}, {1, 1});
    CHECK(a && near(a->center, {0, 1}) && near(a->radius, 1.0) && near(a->startPoint(), {0, 0}));
    a = arcTangentFrom({0, 0}, {1, 0}, {1, -1});   // gira a destra: arco orario
    CHECK(a && near(a->center, {0, -1}) && near(a->endPoint(), {0, 0}));
    CHECK(!arcTangentFrom({0, 0}, {1, 0}, {5, 0}));

    const LineEntity line({0, 0}, {3, 4});
    const auto end = curveEndTangent(line);
    CHECK(end && near(end->first, {3, 4}) && near(end->second, {0.6, 0.8}));
    const ArcEntity arc({0, 0}, 1.0, 0.0, kPi / 2);
    const auto arcEnd = curveEndTangent(arc);
    CHECK(arcEnd && near(arcEnd->first, {0, 1}) && near(arcEnd->second, {-1, 0}));
}

void testClipRegion()
{
    const auto h = squareHatch(0, 0, 10, 10);
    // Retta verticale x = 4: resta la parte a destra.
    auto clip = clipHatch(*h, [](Vec2 p) { return p.x > 4.0; }, {lineAcross({4, -1}, {4, 1}, h->bounds())});
    CHECK(clip.error.empty() && clip.hatch && !clip.erased && !clip.unchanged);
    if (clip.hatch) {
        CHECK(clip.hatch->loops.size() == 1 && clip.hatch->loops[0].size() == 4);
        CHECK(near(evenOddArea(clip.hatch->tessellatedLoops()), 60.0, 0.5));
        CHECK(clip.hatch->id() == h->id() && clip.hatch->pattern == h->pattern);
    }
    // Il taglio lungo il contorno non toglie nulla; tutto da togliere = tratteggio cancellato.
    clip = clipHatch(*h, [](Vec2 p) { return p.x > 0.0; }, {lineAcross({0, -1}, {0, 1}, h->bounds())});
    CHECK(clip.unchanged);
    clip = clipHatch(*h, [](Vec2 p) { return p.x > 20.0; }, {lineAcross({20, -1}, {20, 1}, h->bounds())});
    CHECK(clip.erased);

    // Tratteggio a U (concavo) tagliato da una retta orizzontale: restano due pezzi.
    HatchEntity u;
    u.loops.push_back({{{0, 0}, 0}, {{10, 0}, 0}, {{10, 10}, 0}, {{7, 10}, 0}, {{7, 3}, 0}, {{3, 3}, 0}, {{3, 10}, 0}, {{0, 10}, 0}});
    clip = clipHatch(u, [](Vec2 p) { return p.y > 5.0; }, {lineAcross({0, 5}, {1, 5}, u.bounds())});
    CHECK(clip.hatch && clip.hatch->loops.size() == 2);
    if (clip.hatch)
        CHECK(near(evenOddArea(clip.hatch->tessellatedLoops()), 30.0, 0.5));

    // Contorno chiuso dentro il tratteggio, si toglie la parte dentro: resta un buco.
    const Loop hole{{3, 3}, {7, 3}, {7, 7}, {3, 7}};
    const std::vector<Loop> area{hole};
    clip = clipHatch(*h, [&area](Vec2 p) { return !insideLoops(area, p); }, loopEdges(hole));
    CHECK(clip.hatch && clip.hatch->loops.size() == 2);
    if (clip.hatch) {
        const auto loops = clip.hatch->tessellatedLoops();
        CHECK(!insideLoops(loops, {5, 5}) && insideLoops(loops, {1, 1}) && insideLoops(loops, {5, 8.5}));
        CHECK(near(evenOddArea(loops), 84.0, 0.5));
    }
    // Tratteggio con un buco tagliato a metà da una retta che passa nel buco.
    HatchEntity ring;
    ring.loops.push_back({{{0, 0}, 0}, {{10, 0}, 0}, {{10, 10}, 0}, {{0, 10}, 0}});
    ring.loops.push_back({{{3, 3}, 0}, {{7, 3}, 0}, {{7, 7}, 0}, {{3, 7}, 0}});
    clip = clipHatch(ring, [](Vec2 p) { return p.x < 5.0; }, {lineAcross({5, 0}, {5, 1}, ring.bounds())});
    CHECK(clip.hatch && clip.hatch->loops.size() == 1);
    if (clip.hatch)
        CHECK(near(evenOddArea(clip.hatch->tessellatedLoops()), 42.0, 0.5));
    // Contorno con un arco: si taglia lo stesso, approssimato.
    HatchEntity round;
    round.loops.push_back({{{0, 0}, 0}, {{10, 0}, 1.0}, {{10, 10}, 0}, {{0, 10}, 0}});
    clip = clipHatch(round, [](Vec2 p) { return p.y < 5.0; }, {lineAcross({0, 5}, {1, 5}, round.bounds())});
    CHECK(clip.hatch && clip.approximated);
}

void testSplitAndBoundary()
{
    const LineEntity line({0, 0}, {10, 0});
    auto pieces = splitAtPoints(line, {{3, 0}, {7, 0}});
    CHECK(pieces.size() == 3);
    const CircleEntity circle({0, 0}, 5);
    pieces = splitAtPoints(circle, {{5, 0}, {-5, 0}});
    CHECK(pieces.size() == 2 && pieces[0]->type() == EntityType::Arc);
    pieces = splitAtPoints(circle, {{5, 0}});
    CHECK(pieces.size() == 1 && pieces[0]->type() == EntityType::Circle);
    const auto sq = square(0, 0, 10, 10);
    pieces = splitAtPoints(*sq, {{5, 0}, {5, 10}});
    CHECK(pieces.size() == 2);
    CHECK(near(midPointOf(line), {5, 0}));

    // Contorno 0..10: linea che lo attraversa, cerchio dentro, linea fuori, testo dentro.
    auto boundary = square(0, 0, 10, 10);
    boundary->setId(100);
    LineEntity crossing({-5, 5}, {15, 5});
    crossing.setId(1);
    CircleEntity inside({5, 5}, 1);
    inside.setId(2);
    LineEntity outside({20, 0}, {30, 0});
    outside.setId(3);
    TextEntity text({4, 2}, 1.0, "A");
    text.setId(4);
    auto hatch = squareHatch(5, -5, 15, 15);   // metà dentro
    hatch->setId(5);
    const std::vector<const Entity*> all{&crossing, &inside, &outside, &text, hatch.get()};
    auto cut = cutWithBoundary(all, *boundary, true);
    CHECK(cut.trimmed == 2 && cut.erased == 2);   // linea e tratteggio tagliati, cerchio e testo cancellati
    CHECK(cut.added.size() == 3);   // due pezzi di linea e il tratteggio
    cut = cutWithBoundary(all, *boundary, false);
    CHECK(cut.trimmed == 2 && cut.erased == 1);   // resta il tratto dentro; la linea fuori sparisce
    bool middle = false;
    for (const auto& e : cut.added)
        if (const auto* l = dynamic_cast<const LineEntity*>(e.get()))
            middle = middle || (near(l->start, {0, 5}) && near(l->end, {10, 5}));
    CHECK(middle);
}

// -------------------------------------------------------------------- comandi

void testCircleCommand()
{
    // Le opzioni con le cifre restano parole anche con i calcoli nella riga di comando.
    for (const char* word : {"2P", "3P", "TTR", "CO"}) {
        const auto in = parseInput(word, std::nullopt);
        CHECK(in && in->kind == ParsedInput::Kind::Word && in->word == word);
    }
    Fixture f;
    f.commands.execute("C", f.ctx);
    f.commands.keyword(f.ctx, "2P");
    f.commands.point(f.ctx, {0, 0});
    f.commands.point(f.ctx, {10, 0});
    const auto* c = f.last<CircleEntity>();
    CHECK(c && near(c->center, {5, 0}) && near(c->radius, 5));

    f.commands.execute("CERCHIO", f.ctx);
    f.commands.keyword(f.ctx, "3P");
    f.commands.point(f.ctx, {1, 0});
    f.commands.point(f.ctx, {0, 1});
    f.commands.point(f.ctx, {-1, 0});
    c = f.last<CircleEntity>();
    CHECK(c && near(c->center, {0, 0}) && near(c->radius, 1));

    f.commands.execute("C", f.ctx);
    f.commands.point(f.ctx, {20, 20});
    f.commands.keyword(f.ctx, "D");
    f.commands.value(f.ctx, 8);
    c = f.last<CircleEntity>();
    CHECK(c && near(c->radius, 4));

    // Ttr fra due linee perpendicolari.
    Fixture g;
    g.doc.add(std::make_unique<LineEntity>(Vec2{0, 0}, Vec2{10, 0}));
    g.doc.add(std::make_unique<LineEntity>(Vec2{0, 0}, Vec2{0, 10}));
    g.commands.execute("C", g.ctx);
    g.commands.keyword(g.ctx, "TTR");
    g.commands.point(g.ctx, {5, 0});
    g.commands.point(g.ctx, {0, 5});
    g.commands.value(g.ctx, 2);
    c = g.last<CircleEntity>();
    CHECK(c && near(c->center, {2, 2}) && near(c->radius, 2) && g.selection.empty() && !g.commands.isActive());
}

void testArcCommand()
{
    Fixture f;
    // Inizio, centro, fine.
    f.commands.execute("A", f.ctx);
    f.commands.point(f.ctx, {1, 0});
    f.commands.keyword(f.ctx, "C");
    f.commands.point(f.ctx, {0, 0});
    f.commands.point(f.ctx, {0, 3});
    const auto* a = f.last<ArcEntity>();
    CHECK(a && near(a->radius, 1) && near(a->sweep(), kPi / 2));
    // Inizio, centro, angolo.
    f.commands.execute("ARCO", f.ctx);
    f.commands.point(f.ctx, {1, 0});
    f.commands.keyword(f.ctx, "C");
    f.commands.point(f.ctx, {0, 0});
    f.commands.keyword(f.ctx, "A");
    f.commands.value(f.ctx, 180);
    a = f.last<ArcEntity>();
    CHECK(a && near(a->sweep(), kPi) && near(a->endPoint(), {-1, 0}));
    // Inizio, fine, raggio.
    f.commands.execute("A", f.ctx);
    f.commands.point(f.ctx, {1, 0});
    f.commands.keyword(f.ctx, "F");
    f.commands.point(f.ctx, {0, 1});
    f.commands.value(f.ctx, 1);
    a = f.last<ArcEntity>();
    CHECK(a && near(a->center, {0, 0}));
    // Centro, inizio, fine.
    f.commands.execute("A", f.ctx);
    f.commands.keyword(f.ctx, "C");
    f.commands.point(f.ctx, {10, 10});
    f.commands.point(f.ctx, {12, 10});
    f.commands.point(f.ctx, {10, 15});
    a = f.last<ArcEntity>();
    CHECK(a && near(a->center, {10, 10}) && near(a->radius, 2) && near(a->sweep(), kPi / 2));
    // Prosecuzione tangente dall'ultima linea (Invio alla prima richiesta).
    f.commands.execute("L", f.ctx);
    f.commands.point(f.ctx, {0, -10});
    f.commands.point(f.ctx, {5, -10});
    f.commands.enter(f.ctx);
    f.commands.execute("A", f.ctx);
    f.commands.enter(f.ctx);
    f.commands.point(f.ctx, {6, -9});
    a = f.last<ArcEntity>();
    CHECK(a && near(a->center, {5, -9}) && near(a->radius, 1));
}

void testTrimHatch()
{
    Fixture f;
    f.ctx.pickTolerance = 0.5;
    const EntityId hatch = f.doc.add(squareHatch(0, 0, 10, 10));
    f.doc.add(std::make_unique<LineEntity>(Vec2{4, -2}, Vec2{4, 12}));
    f.commands.execute("TR", f.ctx);
    f.commands.point(f.ctx, {2, 5});   // dentro il tratteggio, a sinistra della linea
    f.commands.enter(f.ctx);
    const auto* h = dynamic_cast<const HatchEntity*>(f.doc.find(hatch));
    CHECK(h && near(evenOddArea(h->tessellatedLoops()), 60.0, 0.5) && h->bounds().min.x > 3.9);
    f.commands.execute("U", f.ctx);
    h = dynamic_cast<const HatchEntity*>(f.doc.find(hatch));
    CHECK(h && near(evenOddArea(h->tessellatedLoops()), 100.0, 0.5));

    // Con il contorno del tratteggio disegnato (polilinea chiusa uguale) e un cerchio dentro: si buca col cerchio.
    Fixture g;
    g.ctx.pickTolerance = 0.3;
    const EntityId h2 = g.doc.add(squareHatch(0, 0, 10, 10));
    g.doc.add(square(0, 0, 10, 10));
    g.doc.add(std::make_unique<CircleEntity>(Vec2{5, 5}, 2));
    g.commands.execute("TRIM", g.ctx);
    g.commands.point(g.ctx, {5.5, 5});
    g.commands.enter(g.ctx);
    h = dynamic_cast<const HatchEntity*>(g.doc.find(h2));
    CHECK(h && h->loops.size() == 2 && !insideLoops(h->tessellatedLoops(), {5.5, 5}));

    // Solo un arco attraversa il tratteggio: non si taglia, resta com'è e lo dice.
    Fixture k;
    k.ctx.pickTolerance = 0.3;
    const EntityId h3 = k.doc.add(squareHatch(0, 0, 10, 10));
    k.doc.add(std::make_unique<ArcEntity>(Vec2{0, 0}, 5.0, 0.0, kPi / 2));
    k.commands.execute("TRIM", k.ctx);
    k.commands.point(k.ctx, {1, 1});
    k.commands.enter(k.ctx);
    h = dynamic_cast<const HatchEntity*>(k.doc.find(h3));
    CHECK(h && h->loops[0].size() == 4 && !k.messages.empty() && k.messages.back().find("linea dritta") != std::string::npos);
}

void testBoundaryTrimCommand()
{
    Fixture f;
    f.doc.add(square(0, 0, 10, 10));
    f.doc.add(std::make_unique<LineEntity>(Vec2{-5, 5}, Vec2{15, 5}));
    f.doc.add(std::make_unique<CircleEntity>(Vec2{20, 20}, 1));
    f.doc.add(std::make_unique<CircleEntity>(Vec2{5, 5}, 6));   // attraversa il contorno in 8 punti
    const std::size_t before = f.doc.entities().size();
    f.commands.execute("RITAGLIACONTORNO", f.ctx);
    f.commands.point(f.ctx, {10, 3});   // il contorno
    f.commands.keyword(f.ctx, "F");
    CHECK(!f.commands.isActive() && f.selection.empty());
    // Resta: contorno, il tratto di linea dentro, 4 archi del cerchio dentro; sparisce il cerchio lontano.
    CHECK(f.count(EntityType::Line) == 1 && f.count(EntityType::Arc) == 4 && f.count(EntityType::Circle) == 0);
    f.commands.execute("U", f.ctx);   // un solo Annulla
    CHECK(f.doc.entities().size() == before);
    // Dentro, indicando un punto interno.
    f.commands.execute("RITCONT", f.ctx);
    f.commands.point(f.ctx, {0, 3});
    f.commands.point(f.ctx, {5, 2});
    CHECK(f.count(EntityType::Line) == 2 && f.count(EntityType::Circle) == 1 && f.count(EntityType::Arc) == 4);
}

} // namespace

int main()
{
    testCircles();
    testArcs();
    testClipRegion();
    testSplitAndBoundary();
    testCircleCommand();
    testArcCommand();
    testTrimHatch();
    testBoundaryTrimCommand();
    if (failures == 0)
        std::printf("Prove di disegno: tutto bene.\n");
    return failures == 0 ? 0 : 1;
}
