// Prove degli strumenti delle quote (core/DimensionTools): tagli di segmenti e archi, spaziatura uniforme, simbolo a
// zig-zag, arco di una polilinea, quota della lunghezza d'arco, interruzioni tenute aggiornate dal documento, salvataggio
// DXF e riapertura. Casi calcolati a mano.
#include "core/DimensionTools.h"
#include "core/Document.h"
#include "core/Entity.h"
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

bool near(double a, double b, double eps = 1e-9) { return std::abs(a - b) <= eps; }
bool near(Vec2 a, Vec2 b, double eps = 1e-9) { return distance(a, b) <= eps; }

int count(const std::vector<std::unique_ptr<Entity>>& parts, EntityType type)
{
    int n = 0;
    for (const auto& p : parts)
        n += p->type() == type ? 1 : 0;
    return n;
}

// Quota orizzontale da (0,0) a (100,0) con la linea di quota a y = lineY.
std::unique_ptr<DimensionEntity> horizontal(double lineY)
{
    auto d = std::make_unique<DimensionEntity>();
    d->kind = DimensionEntity::Linear;
    d->p1 = {0.0, 0.0};
    d->p2 = {100.0, 0.0};
    d->dimLine = {50.0, lineY};
    d->textPos = d->dimLine;
    return d;
}

void testCutSegment()
{
    const auto two = quote::cutSegment({0, 0}, {10, 0}, {{5, 0}}, 2.0);
    CHECK(two.size() == 2);
    CHECK(near(two[0].first, {0, 0}) && near(two[0].second, {4, 0}));
    CHECK(near(two[1].first, {6, 0}) && near(two[1].second, {10, 0}));
    // Punto fuori dal segmento: niente taglio.
    CHECK(quote::cutSegment({0, 0}, {10, 0}, {{5, 1}}, 2.0).size() == 1);
    // All'estremo: il segmento si accorcia di metà taglio.
    const auto end = quote::cutSegment({0, 0}, {10, 0}, {{10, 0}}, 2.0);
    CHECK(end.size() == 1 && near(end[0].second, {9, 0}));
    // Due tagli che si sovrappongono diventano uno.
    const auto merged = quote::cutSegment({0, 0}, {10, 0}, {{4, 0}, {5, 0}}, 2.0);
    CHECK(merged.size() == 2 && near(merged[0].second, {3, 0}) && near(merged[1].first, {6, 0}));
    // Ampiezza zero: segmento intero.
    CHECK(quote::cutSegment({0, 0}, {10, 0}, {{5, 0}}, 0.0).size() == 1);
}

void testCutArc()
{
    // Quarto di cerchio di raggio 10, taglio di 2 a 45 gradi: due pezzi di π/4 - 0,1 radianti.
    const Vec2 at = Vec2::polar(10.0, kPi / 4.0);
    const auto pieces = quote::cutArc({0, 0}, 10.0, 0.0, kPi / 2.0, {at}, 2.0);
    CHECK(pieces.size() == 2);
    CHECK(near(pieces[0].first, 0.0) && near(pieces[0].second, kPi / 4.0 - 0.1));
    CHECK(near(pieces[1].first, kPi / 4.0 + 0.1) && near(pieces[1].second, kPi / 4.0 - 0.1));
    // Punto non sull'arco (dall'altra parte): niente taglio.
    CHECK(quote::cutArc({0, 0}, 10.0, 0.0, kPi / 2.0, {Vec2{-10, 0}}, 2.0).size() == 1);
}

void testEvenOffsets()
{
    const auto out = quote::evenOffsets({5.0, 12.0, -3.0, 20.0}, 4.0);
    CHECK(out.size() == 4);
    CHECK(near(out[0], 4.0) && near(out[1], 8.0) && near(out[2], -4.0) && near(out[3], 12.0));
    // Distanza zero: tutte sulla base.
    for (double v : quote::evenOffsets({3.0, -7.0}, 0.0))
        CHECK(near(v, 0.0));
}

void testSpaceDimensions()
{
    auto base = horizontal(10.0);
    auto a = horizontal(13.0), b = horizontal(30.0), c = horizontal(22.0);
    a->textMoved = true;
    a->textPos = {20.0, 14.0};
    auto vertical = std::make_unique<DimensionEntity>();
    vertical->kind = DimensionEntity::Linear;
    vertical->rotation = kPi / 2.0;
    vertical->p1 = {0, 0};
    vertical->p2 = {0, 50};
    vertical->dimLine = {-10, 25};
    const auto moved = quote::spaceDimensions(*base, {a.get(), b.get(), c.get(), vertical.get()}, 8.0);
    CHECK(moved.size() == 4 && moved[0] && moved[1] && moved[2] && !moved[3]);
    CHECK(near(a->dimensionLineEnds().first.y, 18.0));
    CHECK(near(c->dimensionLineEnds().first.y, 26.0));
    CHECK(near(b->dimensionLineEnds().first.y, 34.0));
    CHECK(near(a->textPos, {20.0, 19.0}));   // il testo segue la linea
    CHECK(near(vertical->dimLine, {-10, 25}));
    // Quota sotto la base (verso i punti quotati) e quota allineata parallela.
    auto under = horizontal(4.0);
    auto aligned = std::make_unique<DimensionEntity>();
    aligned->kind = DimensionEntity::Aligned;
    aligned->p1 = {0, 0};
    aligned->p2 = {100, 0};
    aligned->dimLine = {0, 40};
    quote::spaceDimensions(*base, {under.get(), aligned.get()}, 5.0);
    CHECK(near(under->dimensionLineEnds().first.y, 5.0));
    CHECK(near(aligned->dimensionLineEnds().first.y, 15.0));
}

void testJog()
{
    const auto pts = quote::jogPolyline({0, 0}, {100, 0}, 0.5, 4.0);
    CHECK(pts.size() == 6);
    if (pts.size() == 6) {
        CHECK(near(pts[0], {0, 0}) && near(pts[5], {100, 0}));
        CHECK(near(pts[1], {48, 0}) && near(pts[2], {50, 2}) && near(pts[3], {50, -2}) && near(pts[4], {52, 0}));
    }
    // Vicino all'estremo: il simbolo resta tutto sulla linea.
    const auto edge = quote::jogPolyline({0, 0}, {100, 0}, 0.0, 4.0);
    CHECK(edge.size() == 6 && near(edge[1], {0, 0}) && near(edge[4], {4, 0}));
    CHECK(quote::jogPolyline({0, 0}, {4, 0}, 0.5, 4.0).empty());
    CHECK(near(quote::fractionAlong({0, 0}, {100, 0}, {25, 7}), 0.25));
    CHECK(near(quote::fractionAlong({0, 0}, {100, 0}, {-5, 0}), 0.0));

    // Nella quota: la linea di quota diventa 5 tratti.
    auto d = horizontal(20.0);
    const int straight = count(d->geometry(), EntityType::Line);
    d->jogAt = 0.25;
    CHECK(count(d->geometry(), EntityType::Line) == straight + 4);
    CHECK(near(d->measurement(), 100.0));
}

void testNearestArc()
{
    // Polilinea: tratto diritto (0,0)-(10,0), poi mezzo cerchio sotto da (10,0) a (20,0) (bulge 1).
    PolylineEntity pl({{{0, 0}, 0.0}, {{10, 0}, 1.0}, {{20, 0}, 0.0}});
    const auto prims = pl.prims();
    const auto arc = quote::nearestArc(prims, {15, -5.1}, 1.0);
    CHECK(arc.has_value());
    if (arc) {
        CHECK(near(arc->center, {15, 0}) && near(arc->radius, 5.0) && near(arc->sweep, kPi));
        CHECK(near(arc->length(), 5.0 * kPi));
    }
    CHECK(!quote::nearestArc(prims, {5, 0.1}, 1.0).has_value());   // tratto diritto
    CHECK(!quote::nearestArc(prims, {15, -9}, 1.0).has_value());   // troppo lontano
}

std::unique_ptr<DimensionEntity> arcLength(double dimRadius)
{
    auto d = std::make_unique<DimensionEntity>();
    d->kind = DimensionEntity::ArcLength;
    d->curvePoint = {0, 0};
    d->p1 = {10, 0};
    d->p2 = {0, 10};
    d->dimLine = Vec2::polar(dimRadius, 0.3);
    d->textPos = d->dimLine;
    return d;
}

void testArcLength()
{
    auto d = arcLength(15.0);
    CHECK(near(d->measurement(), 5.0 * kPi));
    CHECK(d->displayText() == "⌒15.71");
    const auto parts = d->geometry();
    CHECK(count(parts, EntityType::Arc) == 1);
    CHECK(count(parts, EntityType::Line) == 2);
    CHECK(count(parts, EntityType::Text) == 1);
    for (const auto& p : parts) {
        if (p->type() == EntityType::Arc) {
            const auto& a = static_cast<const ArcEntity&>(*p);
            CHECK(near(a.radius, 15.0) && near(a.sweep(), kPi / 2.0));
        }
        if (p->type() == EntityType::Line) {   // radiali: dal distacco oltre l'arco quotato al prolungamento
            const auto& l = static_cast<const LineEntity&>(*p);
            CHECK(near(cross(l.start, l.end), 0.0, 1e-9));
            CHECK(near(l.start.length(), 10.0 + d->style.extOffset) && near(l.end.length(), 15.0 + d->style.extExtension));
        }
    }
    // Arco di quota dentro quello quotato: linee di estensione verso il centro.
    auto inside = arcLength(6.0);
    for (const auto& p : inside->geometry())
        if (p->type() == EntityType::Line) {
            const auto& l = static_cast<const LineEntity&>(*p);
            CHECK(near(l.start.length(), 10.0 - inside->style.extOffset) && near(l.end.length(), 6.0 - inside->style.extExtension));
        }
    // Specchiata resta antioraria con la stessa misura.
    auto mirrored = arcLength(15.0);
    Affine flip;
    flip.m11 = -1.0;
    mirrored->transform(flip);
    CHECK(near(mirrored->measurement(), 5.0 * kPi));
    CHECK(near(mirrored->arcSweep(), kPi / 2.0));
    // Arco oltre il mezzo giro.
    auto wide = arcLength(15.0);
    wide->p1 = {0, 10};
    wide->p2 = {10, 0};
    CHECK(near(wide->measurement(), 15.0 * kPi));
}

void testCrossingPoints()
{
    auto d = horizontal(20.0);
    LineEntity across({50, -10}, {50, 40});      // taglia la linea di quota in (50,20)
    LineEntity through({-20, 10}, {120, 10});    // taglia le due linee di estensione a y = 10
    LineEntity away({200, 0}, {200, 50});
    DimensionEntity other = *horizontal(15.0);   // le altre quote non contano
    const auto points = quote::crossingPoints(*d, {&across, &through, &away, &other});
    CHECK(points.size() == 3);
    const int before = count(d->geometry(), EntityType::Line);
    d->breakSize = 2.0;
    d->breakPoints = points;
    CHECK(count(d->geometry(), EntityType::Line) == before + 3);
    // Dopo uno spostamento della quota i punti la seguono.
    d->transform(Affine::translation({5, 5}));
    CHECK(count(d->geometry(), EntityType::Line) == before + 3);
}

void testDocumentKeepsBreaks()
{
    Document doc;
    const EntityId line = doc.add(std::make_unique<LineEntity>(Vec2{50, -10}, Vec2{50, 40}));
    auto dim = horizontal(20.0);
    dim->breakSize = 2.0;
    const EntityId id = doc.add(std::move(dim));
    const auto breaks = [&] { return static_cast<const DimensionEntity*>(doc.find(id))->breakPoints.size(); };
    CHECK(breaks() == 1);
    // Si sposta la linea lontano: la quota perde il taglio nello stesso passo.
    auto moved = doc.find(line)->clone();
    moved->transform(Affine::translation({200, 0}));
    std::vector<std::unique_ptr<Entity>> added;
    added.push_back(std::move(moved));
    doc.commit(std::move(added), {line});
    CHECK(breaks() == 0);
    CHECK(doc.undo());
    CHECK(breaks() == 1);
    // Si sposta la quota: il taglio si ricalcola nel punto nuovo.
    auto shifted = doc.find(id)->clone();
    shifted->transform(Affine::translation({-30, 0}));
    added.clear();
    added.push_back(std::move(shifted));
    doc.commit(std::move(added), {id});
    const auto* d = static_cast<const DimensionEntity*>(doc.find(id));
    CHECK(d->breakPoints.size() == 1);   // la linea di quota va ora da x = -30 a x = 70: ancora tagliata a x = 50
    if (!d->breakPoints.empty())
        CHECK(near(d->breakPoints[0], {50, 20}));
    // Una linea nuova che attraversa una linea di estensione: un taglio in più.
    doc.add(std::make_unique<LineEntity>(Vec2{-100, 5}, Vec2{-50, 5}));   // non tocca
    CHECK(static_cast<const DimensionEntity*>(doc.find(id))->breakPoints.size() == 1);
    doc.add(std::make_unique<LineEntity>(Vec2{-40, 5}, Vec2{-20, 5}));    // attraversa x = -30
    CHECK(static_cast<const DimensionEntity*>(doc.find(id))->breakPoints.size() == 2);
}

void testDxfRoundTrip()
{
    Document doc;
    doc.add(std::make_unique<LineEntity>(Vec2{50, -10}, Vec2{50, 40}));
    auto broken = horizontal(20.0);
    broken->breakSize = 3.0;
    const EntityId brokenId = doc.add(std::move(broken));
    auto jogged = horizontal(-30.0);
    jogged->jogAt = 0.3;
    doc.add(std::move(jogged));
    auto arc = arcLength(15.0);
    arc->textOverride = "<> circa";
    doc.add(std::move(arc));
    CHECK(static_cast<const DimensionEntity*>(doc.find(brokenId))->breakPoints.size() == 1);

    for (DxfVersion version : {DxfVersion::R2000, DxfVersion::R2000ForDwg}) {
        const auto path = std::filesystem::temp_directory_path() / "cartesio_quote_rt.dxf";
        CHECK(writeDxf(doc, path, nullptr, nullptr, version));
        Document back;
        CHECK(readDxf(path, back).ok);
        std::filesystem::remove(path);
        int arcs = 0, breaks = 0, jogs = 0;
        for (const auto& e : back.entities()) {
            if (e->type() != EntityType::Dimension)
                continue;
            const auto& d = static_cast<const DimensionEntity&>(*e);
            if (d.kind == DimensionEntity::ArcLength) {
                ++arcs;
                CHECK(near(d.curvePoint, {0, 0}, 1e-9));
                CHECK(near(d.measurement(), 5.0 * kPi, 1e-9));
                CHECK(d.textOverride == "<> circa");
                CHECK(d.displayText() == "⌒15.71 circa");
            }
            if (d.breakSize > 0.0) {
                ++breaks;
                CHECK(near(d.breakSize, 3.0));
                CHECK(d.breakPoints.size() == 1 && near(d.breakPoints[0], {50, 20}, 1e-9));
            }
            if (d.jogAt) {
                ++jogs;
                CHECK(near(*d.jogAt, 0.3));
            }
        }
        CHECK(arcs == 1 && breaks == 1 && jogs == 1);
    }
}

void testDxfForOthers()
{
    // Per gli altri programmi la lunghezza d'arco è una quota allineata (tipo 1) con il testo già scritto.
    Document doc;
    doc.add(arcLength(15.0));
    const auto path = std::filesystem::temp_directory_path() / "cartesio_quote_others.dxf";
    CHECK(writeDxf(doc, path, nullptr, nullptr, DxfVersion::R2000));
    std::FILE* f = std::fopen(path.string().c_str(), "rb");
    std::string text;
    if (f) {
        char buf[4096];
        std::size_t n = 0;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0)
            text.append(buf, n);
        std::fclose(f);
    }
    std::filesystem::remove(path);
    std::erase(text, '\r');   // su Windows il file ha le righe con CR LF
    const auto dim = text.find("\nDIMENSION\n");
    CHECK(dim != std::string::npos);
    const std::string record = dim == std::string::npos ? std::string() : text.substr(dim, 2000);
    CHECK(record.find("\n 70\n33\n") != std::string::npos || record.find("\n70\n33\n") != std::string::npos);
    CHECK(record.find("15.71") != std::string::npos);
    CHECK(record.find("QUOTA") != std::string::npos);
}

} // namespace

int main()
{
    testCutSegment();
    testCutArc();
    testEvenOffsets();
    testSpaceDimensions();
    testJog();
    testNearestArc();
    testArcLength();
    testCrossingPoints();
    testDocumentKeepsBreaks();
    testDxfRoundTrip();
    testDxfForOthers();
    if (failures == 0)
        std::printf("Quote: tutte le prove superate\n");
    return failures == 0 ? 0 : 1;
}
