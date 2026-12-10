// Prove dei disegni da PDF e dell'SVG: archi riconosciuti nelle curve di Bézier, tratti uniti in polilinee, cerchi,
// spline, riempimenti, layer per colore, spessori, testi, scala, inserimento nel disegno, calibrazione; scrittura
// SVG. Con Poppler anche la lettura di PDF scritti qui a mano (e un po' rovinati).
#include "app/PdfGeometry.h"
#include "core/Document.h"
#include "core/Entity.h"
#include "core/PdfImport.h"
#include "core/Svg.h"
#include "core/commands/PlaceCommand.h"

#include <cmath>
#include <cstdio>
#include <random>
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

constexpr double kK = 0.5522847498;   // maniglie della Bézier di un quarto di cerchio

PdfSubpath line(Vec2 a, Vec2 b)
{
    PdfSubpath s;
    s.start = a;
    s.segments.push_back({false, {}, {}, b});
    return s;
}

PdfShape stroked(std::vector<PdfSubpath> subpaths, int rgb = 0, double width = 0.0)
{
    PdfShape s;
    s.subpaths = std::move(subpaths);
    s.stroke = true;
    s.strokeRgb = rgb;
    s.lineWidth = width;
    return s;
}

// Cerchio come lo scrivono i programmi: quattro curve di Bézier, chiuso.
PdfSubpath circle(Vec2 c, double r)
{
    PdfSubpath s;
    s.start = {c.x + r, c.y};
    const double k = kK * r;
    s.segments.push_back({true, {c.x + r, c.y + k}, {c.x + k, c.y + r}, {c.x, c.y + r}});
    s.segments.push_back({true, {c.x - k, c.y + r}, {c.x - r, c.y + k}, {c.x - r, c.y}});
    s.segments.push_back({true, {c.x - r, c.y - k}, {c.x - k, c.y - r}, {c.x, c.y - r}});
    s.segments.push_back({true, {c.x + k, c.y - r}, {c.x + r, c.y - k}, {c.x + r, c.y}});
    s.closed = true;
    return s;
}

template <typename T>
const T* as(const PdfConversion& c, std::size_t i)
{
    return i < c.entities.size() ? dynamic_cast<const T*>(c.entities[i].get()) : nullptr;
}

PdfImportOptions plain()
{
    PdfImportOptions o;
    o.layers = PdfLayers::Single;
    return o;
}

void testBezierArcs()
{
    const auto quarter = bezierAsArc({10, 0}, {10, 10 * kK}, {10 * kK, 10}, {0, 10}, 0.01);
    CHECK(quarter.has_value());
    if (quarter) {
        CHECK(near(quarter->center, {0, 0}, 1e-6));
        CHECK(near(quarter->radius, 10.0, 1e-6));
        CHECK(near(quarter->sweep, kPi / 2, 1e-6));
    }
    // Lo stesso arco percorso all'indietro: orario.
    const auto back = bezierAsArc({0, 10}, {10 * kK, 10}, {10, 10 * kK}, {10, 0}, 0.01);
    CHECK(back && near(back->sweep, -kPi / 2, 1e-6) && near(back->center, {0, 0}, 1e-6));
    // Arco di 60 gradi con le maniglie giuste.
    const double a = kPi / 3, h = 4.0 / 3.0 * std::tan(a / 4) * 5;
    const Vec2 p0{5, 0}, p3{5 * std::cos(a), 5 * std::sin(a)};
    const auto sixty = bezierAsArc(p0, p0 + Vec2{0, h}, p3 + Vec2{std::sin(a), -std::cos(a)} * h, p3, 0.001);
    CHECK(sixty && near(sixty->sweep, a, 1e-6) && near(sixty->radius, 5, 1e-6));
    // Pezzo di un quarto di cerchio tagliato a t = 0,3 (de Casteljau), come i pezzi finali degli archi di Qt:
    // le maniglie non seguono la formula dell'arco, ma è comunque un arco.
    {
        const Vec2 q0{10, 0}, q1{10, 10 * kK}, q2{10 * kK, 10}, q3{0, 10};
        const double t = 0.3;
        const Vec2 a1 = q0 + (q1 - q0) * t, b1 = q1 + (q2 - q1) * t, c1 = q2 + (q3 - q2) * t;
        const Vec2 a2 = a1 + (b1 - a1) * t, b2 = b1 + (c1 - b1) * t;
        const Vec2 end = a2 + (b2 - a2) * t;
        const auto part = bezierAsArc(q0, a1, a2, end, 0.01);
        CHECK(part && near(part->center, {0, 0}, 0.03) && near(part->radius, 10, 0.03)
              && near(part->sweep, angleOf(end), 0.01));
    }
    // Curve che non sono archi.
    CHECK(!bezierAsArc({0, 0}, {5, 10}, {5, -10}, {10, 0}, 0.01));          // a S
    CHECK(!bezierAsArc({0, 0}, {3, 0}, {7, 0}, {10, 0}, 0.01));             // dritta
    CHECK(!bezierAsArc({10, 0}, {10, 3}, {3, 10}, {0, 10}, 0.01));          // maniglie corte: non è un cerchio
    CHECK(!bezierAsArc({0, 0}, {0, 0}, {0, 0}, {0, 0}, 0.01));
    CHECK(!bezierAsArc({0, 0}, {NAN, 1}, {1, 1}, {2, 0}, 0.01));
}

void testScale()
{
    CHECK(near(parsePdfScaleRatio("1:100"), 100));
    CHECK(near(parsePdfScaleRatio("1 : 50"), 50));
    CHECK(near(parsePdfScaleRatio("2:1"), 0.5));
    CHECK(near(parsePdfScaleRatio("200"), 200));
    CHECK(near(parsePdfScaleRatio("1:12,5"), 12.5));
    CHECK(parsePdfScaleRatio("") == 0.0);
    CHECK(parsePdfScaleRatio("abc") == 0.0);
    CHECK(parsePdfScaleRatio("1:0") == 0.0);
    CHECK(parsePdfScaleRatio("-1:100") == 0.0);
    CHECK(parsePdfScaleRatio("1:100x") == 0.0);
    CHECK(near(pdfScaleFactor(100, 1), 100 * 25.4 / 72, 1e-9));   // 1:100 in mm
    CHECK(near(pdfScaleFactor(100, 1000), 0.1 * 25.4 / 72, 1e-12));  // 1:100 in m
    CHECK(pdfScaleFactor(0, 1) == 0.0);
}

void testJoinAndTransform()
{
    // Rettangolo scritto come quattro linee separate, una al contrario: diventa una polilinea chiusa.
    PdfPage page;
    page.width = 200;
    page.height = 100;
    page.shapes.push_back(stroked({line({10, 10}, {60, 10})}));
    page.shapes.push_back(stroked({line({60, 10}, {60, 40})}));
    page.shapes.push_back(stroked({line({10, 40}, {60, 40})}));   // al contrario
    page.shapes.push_back(stroked({line({10, 40}, {10, 10})}));
    PdfImportOptions o = plain();
    o.scale = 2.0;
    o.insertion = {100, 50};
    PdfConversion c = convertPdfPage(page, o);
    CHECK(c.entities.size() == 1);
    const auto* pl = as<PolylineEntity>(c, 0);
    CHECK(pl && pl->closed && pl->vertices.size() == 4);
    if (pl) {
        CHECK(near(pl->vertices[0].point, {120, 70}));   // (10,10)*2 + (100,50)
        CHECK(near(pl->length(), 2 * (100 + 60), 1e-9));
    }
    CHECK(c.stats.polylines == 1 && c.stats.lines == 0);

    // Senza unione: quattro linee.
    o.join = false;
    c = convertPdfPage(page, o);
    CHECK(c.entities.size() == 4 && c.stats.lines == 4);

    // Una linea sola resta una linea; colori diversi non si uniscono.
    PdfPage two;
    two.shapes.push_back(stroked({line({0, 0}, {10, 0})}, 0xFF0000));
    two.shapes.push_back(stroked({line({10, 0}, {10, 10})}, 0x0000FF));
    c = convertPdfPage(two, plain());
    CHECK(c.entities.size() == 2 && c.stats.lines == 2);
    const auto* l = as<LineEntity>(c, 0);
    CHECK(l && near(l->start, {0, 0}) && near(l->end, {10, 0}));

    // Tratti più corti della tolleranza: niente.
    PdfPage tiny;
    tiny.shapes.push_back(stroked({line({5, 5}, {5.001, 5})}));
    c = convertPdfPage(tiny, plain());
    CHECK(c.entities.empty());
}

void testCirclesArcsSplines()
{
    PdfPage page;
    page.shapes.push_back(stroked({circle({50, 50}, 20)}));
    // Mezzo cerchio aperto (due quarti).
    PdfSubpath half;
    half.start = {30, 0};
    half.segments.push_back({true, {30, 10 * kK}, {20 + 10 * kK, 10}, {20, 10}});
    half.segments.push_back({true, {20 - 10 * kK, 10}, {10, 10 * kK}, {10, 0}});
    page.shapes.push_back(stroked({half}, 0x00FF00));
    // Curva libera.
    PdfSubpath s;
    s.start = {0, 100};
    s.segments.push_back({true, {5, 110}, {5, 90}, {10, 100}});
    s.segments.push_back({true, {15, 110}, {15, 90}, {20, 100}});
    page.shapes.push_back(stroked({s}, 0x0000FF));
    // Rettangolo con angoli arrotondati: linee e archi nella stessa polilinea.
    PdfSubpath rr;
    rr.start = {100, 0};
    rr.segments.push_back({false, {}, {}, {140, 0}});
    rr.segments.push_back({true, {140 + 5 * kK, 0}, {145, 5 - 5 * kK}, {145, 5}});
    rr.segments.push_back({false, {}, {}, {145, 30}});
    page.shapes.push_back(stroked({rr}, 0xFF00FF));

    PdfImportOptions o = plain();
    o.scale = 0.5;
    PdfConversion c = convertPdfPage(page, o);
    CHECK(c.entities.size() == 4);
    const auto* ci = as<CircleEntity>(c, 0);
    CHECK(ci && near(ci->center, {25, 25}, 1e-6) && near(ci->radius, 10, 1e-6));
    const auto* arc = as<ArcEntity>(c, 1);
    CHECK(arc && near(arc->center, {10, 0}, 1e-6) && near(arc->radius, 5, 1e-6));
    if (arc) {
        CHECK(near(arc->startAngle, 0, 1e-6));
        CHECK(near(arc->sweep(), kPi, 1e-6));
    }
    const auto* sp = as<SplineEntity>(c, 2);
    CHECK(sp && sp->control.size() == 7 && sp->knots.size() == 11 && sp->degree == 3);
    if (sp) {
        const auto pts = sp->evaluate();
        CHECK(!pts.empty() && near(pts.front(), {0, 50}, 1e-9) && near(pts.back(), {10, 50}, 1e-9));
    }
    const auto* pl = as<PolylineEntity>(c, 3);
    CHECK(pl && !pl->closed && pl->vertices.size() == 4);
    if (pl)
        CHECK(near(pl->vertices[1].bulge, std::tan(kPi / 8), 1e-6));
    CHECK(c.stats.circles == 1 && c.stats.arcs == 1 && c.stats.splines == 1 && c.stats.polylines == 1);

    // Curve come polilinee.
    o.splines = false;
    c = convertPdfPage(page, o);
    CHECK(c.stats.splines == 0 && c.stats.circles == 1 && c.stats.arcs == 1);
    const auto* flat = as<PolylineEntity>(c, 2);
    CHECK(flat && flat->vertices.size() > 3 && near(flat->vertices.back().point, {10, 50}, 1e-9));
}

void testFills()
{
    PdfShape square;
    PdfSubpath s;
    s.start = {0, 0};
    s.segments = {{false, {}, {}, {10, 0}}, {false, {}, {}, {10, 10}}, {false, {}, {}, {0, 10}}};
    s.closed = true;
    square.subpaths = {s};
    square.fill = true;
    square.fillRgb = 0x808080;
    PdfShape white = square;
    white.fillRgb = 0xFFFFFF;
    PdfShape both = square;
    both.stroke = true;
    both.strokeRgb = 0;
    PdfPage page;
    page.shapes = {square, white, both};

    PdfImportOptions o = plain();
    PdfConversion c = convertPdfPage(page, o);   // contorni
    CHECK(c.stats.polylines == 2 && c.stats.hatches == 0 && c.stats.whiteSkipped == 1);
    const auto* outline = as<PolylineEntity>(c, 0);
    CHECK(outline && outline->closed && outline->vertices.size() == 4 && near(outline->area(), 100, 1e-9));

    o.fills = PdfFills::Solid;
    c = convertPdfPage(page, o);
    CHECK(c.stats.hatches == 2 && c.stats.polylines == 1 && c.stats.whiteSkipped == 1);
    const auto* h = as<HatchEntity>(c, 0);
    CHECK(h && h->solid && h->loops.size() == 1 && h->loops[0].size() == 4 && h->trueColor() == 0x808080);

    o.fills = PdfFills::Ignore;
    c = convertPdfPage(page, o);
    CHECK(c.entities.size() == 1 && c.stats.polylines == 1);   // solo il contorno del terzo
}

void testLayersColorsWeights()
{
    PdfPage page;
    page.shapes.push_back(stroked({line({0, 0}, {10, 0})}, 0xFF0000, 1.0 / 25.4 * 72 * 0.5));   // 0,5 mm
    page.shapes.push_back(stroked({line({0, 5}, {10, 5})}, 0x000000));
    page.shapes.push_back(stroked({line({0, 9}, {10, 9})}, 0x101010));   // quasi nero: con il nero
    PdfImportOptions o;
    o.layers = PdfLayers::ByColor;
    o.layerName = "PIANTA";
    PdfConversion c = convertPdfPage(page, o);
    CHECK(c.layers.size() == 2);
    CHECK(c.layers.size() == 2 && c.layers[0].name == "PIANTA-FF0000" && c.layers[0].rgb == 0xFF0000);
    CHECK(c.layers.size() == 2 && c.layers[1].name == "PIANTA-NERO" && c.layers[1].rgb == -1);
    CHECK(c.layerOf.size() == 3 && c.layerOf[0] == 0 && c.layerOf[1] == 1 && c.layerOf[2] == 1);
    CHECK(c.entities[0]->lineweight() == 50 && c.entities[0]->color() == kColorByLayer);
    CHECK(c.entities[1]->lineweight() == kLineweightByLayer);

    o.layers = PdfLayers::Single;
    o.lineweights = false;
    c = convertPdfPage(page, o);
    CHECK(c.layers.size() == 1 && c.layers[0].name == "PIANTA");
    CHECK(c.entities[0]->trueColor() == 0xFF0000 && c.entities[0]->color() == 1);
    CHECK(c.entities[1]->color() == kColorByLayer && c.entities[1]->trueColor() == -1);
    CHECK(c.entities[0]->lineweight() == kLineweightByLayer);

    // Nel disegno: layer creati, un passo di annullamento per tutto.
    Document doc;
    o.layers = PdfLayers::ByColor;
    c = convertPdfPage(page, o);
    const std::size_t before = doc.entities().size();
    const auto ids = addPdfConversion(doc, std::move(c), 0);
    CHECK(ids.size() == 3 && doc.entities().size() == before + 3);
    const int red = doc.findLayer("PIANTA-FF0000");
    CHECK(red > 0 && doc.layers()[static_cast<std::size_t>(red)].trueColor == 0xFF0000);
    if (const Entity* e = doc.find(ids[0]))
        CHECK(e->layer() == red);
    else
        CHECK(false);
    CHECK(doc.undo());
    CHECK(doc.entities().size() == before);
}

void testTexts()
{
    PdfPage page;
    page.texts.push_back({{100, 200}, 10.0, kPi / 2, 0.8, 0x0000FF, "Locale tecnico"});
    page.texts.push_back({{0, 0}, 0.0, 0.0, 1.0, 0, "corpo nullo"});
    page.texts.push_back({{0, 0}, 5.0, NAN, 1.0, 0, "angolo guasto"});
    PdfImportOptions o = plain();
    o.scale = 2;
    PdfConversion c = convertPdfPage(page, o);
    CHECK(c.stats.texts == 1);
    const auto* t = as<TextEntity>(c, 0);
    CHECK(t && t->text == "Locale tecnico" && near(t->position, {200, 400}) && near(t->height, 14, 1e-9)
          && near(t->rotation, kPi / 2, 1e-9) && near(t->widthFactor, 0.8));
    o.texts = false;
    CHECK(convertPdfPage(page, o).entities.empty());
}

// Pagine assurde (numeri non finiti, tracciati vuoti, migliaia di pezzi a caso): niente crolli.
void testGarbage()
{
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> any(-1e6, 1e6);
    const double weird[] = {NAN, INFINITY, -INFINITY, 0.0, 1e308, -1e308, 1e-308};
    for (int round = 0; round < 300; ++round) {
        PdfPage page;
        const int shapes = static_cast<int>(rng() % 20);
        for (int i = 0; i < shapes; ++i) {
            PdfShape s;
            s.stroke = rng() % 2;
            s.fill = rng() % 2;
            s.lineWidth = rng() % 5 == 0 ? weird[rng() % 7] : any(rng);
            s.strokeRgb = static_cast<int>(rng());
            s.fillRgb = static_cast<int>(rng());
            const int subs = static_cast<int>(rng() % 4);
            for (int k = 0; k < subs; ++k) {
                PdfSubpath sp;
                const auto v = [&] { return rng() % 9 == 0 ? weird[rng() % 7] : (rng() % 3 == 0 ? 0.0 : any(rng)); };
                sp.start = {v(), v()};
                sp.closed = rng() % 2;
                const int segs = static_cast<int>(rng() % 8);
                for (int m = 0; m < segs; ++m)
                    sp.segments.push_back({rng() % 2 == 0, {v(), v()}, {v(), v()}, {v(), v()}});
                s.subpaths.push_back(sp);
            }
            page.shapes.push_back(s);
        }
        page.texts.push_back({{any(rng), weird[rng() % 7]}, any(rng), any(rng), any(rng), 0, std::string(rng() % 4, '\xff')});
        PdfImportOptions o;
        o.splines = rng() % 2;
        o.fills = static_cast<PdfFills>(rng() % 3);
        o.tolerance = rng() % 4 == 0 ? weird[rng() % 7] : 0.02;
        o.scale = rng() % 4 == 0 ? weird[rng() % 7] : 1.0;
        PdfConversion c = convertPdfPage(page, o);
        CHECK(c.layerOf.size() == c.entities.size());
        Document doc;
        addPdfConversion(doc, std::move(c), 0);
    }
}

void testPlaceCommand()
{
    Document doc;
    std::vector<EntityId> selection;
    CommandContext ctx(doc, selection);
    const EntityId id = doc.add(std::make_unique<LineEntity>(Vec2{0, 0}, Vec2{10, 0}));
    auto cmd = makePlaceImportedCommand({id}, {0, 0}, true, true);
    CHECK(cmd->start(ctx) == CommandStatus::Continue);
    CHECK(cmd->onPoint(ctx, {0, 0}) == CommandStatus::Continue);
    CHECK(cmd->onPoint(ctx, {10, 0}) == CommandStatus::Continue);
    CHECK(cmd->prompt().find("10.0000") != std::string::npos);
    CHECK(cmd->onValue(ctx, 5000) == CommandStatus::Continue);   // ora chiede il punto di inserimento
    const auto* l = dynamic_cast<const LineEntity*>(doc.find(id));
    CHECK(l && near(l->end, {5000, 0}, 1e-9));
    CHECK(cmd->onPoint(ctx, {100, 200}) == CommandStatus::Finished);
    l = dynamic_cast<const LineEntity*>(doc.find(id));
    CHECK(l && near(l->start, {100, 200}, 1e-9) && near(l->end, {5100, 200}, 1e-9));

    // Invio salta la calibrazione; senza "indica" finisce subito.
    auto skip = makePlaceImportedCommand({id}, {0, 0}, true, false);
    CHECK(skip->start(ctx) == CommandStatus::Continue);
    CHECK(skip->onEnter(ctx) == CommandStatus::Finished);
    auto none = makePlaceImportedCommand({id}, {0, 0}, false, false);
    CHECK(none->start(ctx) == CommandStatus::Finished);
}

void testSvgWriter()
{
    CHECK(svgNumber(1.0) == "1");
    CHECK(svgNumber(-0.0001) == "0");
    CHECK(svgNumber(12.3456) == "12.346");
    CHECK(svgNumber(0.5) == "0.5");
    CHECK(svgNumber(NAN) == "0");
    CHECK(svgNumber(1e9) == "1000000000");
    CHECK(svgEscape("a<b & \"c\"\x01") == "a&lt;b &amp; &quot;c&quot;");
    CHECK(svgColor(0xFF8000) == "#ff8000");

    SvgPath p;
    p.moveTo(0, 0);
    p.lineTo(10.5, 0);
    p.cubicTo(1, 2, 3, 4, 5, 6);
    p.close();
    CHECK(p.data() == "M0 0L10.5 0C1 2 3 4 5 6Z");

    SvgWriter w(420, 297, 10);
    SvgPaint stroke;
    stroke.stroke = true;
    stroke.strokeRgb = 0xFF0000;
    stroke.strokeWidth = 2.5;
    stroke.dashes = {10, 5};
    w.setClip("M0 0L100 0L100 100Z");
    w.path(p, stroke);
    w.setClip("M0 0L100 0L100 100Z");   // stessa zona: nessun gruppo nuovo
    SvgPaint fill;
    fill.fill = true;
    fill.fillRgb = 0x00FF00;
    fill.fillOpacity = 0.5;
    fill.evenOdd = true;
    w.path(p, fill);
    w.setClip({});
    w.path(SvgPath{}, stroke);   // vuoto: niente
    const double m[6] = {1, 0, 0, 1, 10, 20};
    w.text("Quadro <QG>", SvgFont{"'Arial', sans-serif", 35, true, false}, 0, 1.0, m);
    w.image("image/png", "QUJD", 10, 5, m);
    CHECK(w.elements() == 4);
    const std::string svg = w.finish("Prova & co");
    const auto count = [&svg](const std::string& what) {
        std::size_t n = 0;
        for (std::size_t at = svg.find(what); at != std::string::npos; at = svg.find(what, at + 1))
            ++n;
        return n;
    };
    CHECK(svg.find("width=\"420mm\" height=\"297mm\" viewBox=\"0 0 4200 2970\"") != std::string::npos);
    CHECK(count("<g ") == 1 && count("</g>") == 1 && count("<clipPath") == 1);
    CHECK(svg.find("stroke=\"#ff0000\" stroke-width=\"2.5\"") != std::string::npos);
    CHECK(svg.find("stroke-dasharray=\"10 5\"") != std::string::npos);
    CHECK(svg.find("fill-rule=\"evenodd\"") != std::string::npos && svg.find("fill-opacity=\"0.5\"") != std::string::npos);
    CHECK(svg.find(">Quadro &lt;QG&gt;</text>") != std::string::npos && svg.find("font-weight=\"bold\"") != std::string::npos);
    CHECK(svg.find("<title>Prova &amp; co</title>") != std::string::npos);
    CHECK(svg.find("href=\"data:image/png;base64,QUJD\"") != std::string::npos);
    CHECK(svg.rfind("</svg>\n") == svg.size() - 7);
}

// ------------------------------------------------------------------ PDF veri, letti con Poppler

// PDF minimo con un contenuto dato: una pagina A4 e un font standard (Helvetica).
std::string makePdf(const std::string& content, int rotate = 0)
{
    std::vector<std::string> objects = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Rotate " + std::to_string(rotate)
            + " /Resources << /Font << /F1 5 0 R >> >> /Contents 4 0 R >>",
        "<< /Length " + std::to_string(content.size()) + " >>\nstream\n" + content + "\nendstream",
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>",
    };
    std::string out = "%PDF-1.4\n";
    std::vector<std::size_t> offsets;
    for (std::size_t i = 0; i < objects.size(); ++i) {
        offsets.push_back(out.size());
        out += std::to_string(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }
    const std::size_t xref = out.size();
    out += "xref\n0 " + std::to_string(objects.size() + 1) + "\n0000000000 65535 f \n";
    for (std::size_t off : offsets) {
        char line[32];
        std::snprintf(line, sizeof line, "%010zu 00000 n \n", off);
        out += line;
    }
    out += "trailer\n<< /Size " + std::to_string(objects.size() + 1) + " /Root 1 0 R >>\nstartxref\n"
           + std::to_string(xref) + "\n%%EOF\n";
    return out;
}

void testPoppler()
{
    if (!pdfGeometrySupport()) {
        std::printf("(Poppler non incluso: prove di lettura PDF saltate)\n");
        return;
    }
    const auto n = [](double v) { return std::to_string(v); };
    const std::string content =
        "1 0 0 RG 2 w 10 10 m 110 10 l 110 60 l S\n"                    // spezzata rossa, spessore 2 pt
        "0 0 1 RG 0.5 w 10 70 m 110 70 l S 110 70 m 110 120 l S\n"     // due tratti blu che si toccano
        "0 g 0 G 1 w 2 0 0 2 0 0 cm\n"                                  // scala 2 con cm
        "120 50 m 120 " + n(50 - kK * 20) + " " + n(100 + kK * 20) + " 30 100 30 c "     // cerchio in senso orario
        + n(100 - kK * 20) + " 30 80 " + n(50 - kK * 20) + " 80 50 c 80 " + n(50 + kK * 20) + " " + n(100 - kK * 20)
        + " 70 100 70 c " + n(100 + kK * 20) + " 70 120 " + n(50 + kK * 20) + " 120 50 c h S\n"
        "0.5 0.5 0.5 rg 150 10 20 10 re f\n"                             // rettangolo grigio pieno
        "1 1 1 rg 0 0 297 421 re f\n"                                    // sfondo bianco
        "BT /F1 12 Tf 1 0 0 1 20 200 Tm (Quadro) Tj ET\n"
        "BT /F1 6 Tf 0 1 -1 0 250 100 Tm (QE1) Tj ET\n"
        "BT 3 Tr /F1 12 Tf 20 300 Td (invisibile) Tj ET\n";
    const std::string pdf = makePdf(content);
    std::string error;
    CHECK(pdfPageCount(pdf, &error) == 1);
    PdfPage page;
    CHECK(readPdfPage(pdf, 1, page, &error));
    CHECK(near(page.width, 595) && near(page.height, 842));
    CHECK(page.shapes.size() == 6);
    if (page.shapes.size() == 6) {
        const PdfShape& red = page.shapes[0];
        CHECK(red.stroke && !red.fill && red.strokeRgb == 0xFF0000 && near(red.lineWidth, 2));
        CHECK(red.subpaths.size() == 1 && near(red.subpaths[0].start, {10, 10}, 1e-9)
              && red.subpaths[0].segments.size() == 2 && near(red.subpaths[0].segments[1].end, {110, 60}, 1e-9));
        CHECK(near(page.shapes[3].lineWidth, 2));   // 1 pt con la scala 2
        CHECK(page.shapes[4].fill && page.shapes[4].fillRgb == 0x808080);
        CHECK(near(page.shapes[3].subpaths[0].start, {240, 100}, 1e-6));   // dopo cm
    }
    CHECK(page.texts.size() == 2);
    if (page.texts.size() == 2) {
        CHECK(page.texts[0].text == "Quadro" && near(page.texts[0].origin, {40, 400}, 1e-6) && near(page.texts[0].size, 24, 1e-6));
        CHECK(page.texts[1].text == "QE1" && near(page.texts[1].angle, kPi / 2, 1e-6) && near(page.texts[1].size, 12, 1e-6));
    }

    PdfImportOptions o;
    o.layers = PdfLayers::ByColor;
    o.scale = pdfScaleFactor(100, 1);   // 1:100, disegno in mm
    PdfConversion c = convertPdfPage(page, o);
    CHECK(c.stats.polylines == 3 && c.stats.circles == 1 && c.stats.texts == 2 && c.stats.whiteSkipped == 1);
    for (std::size_t i = 0; i < c.entities.size(); ++i)
        if (const auto* ci = dynamic_cast<const CircleEntity*>(c.entities[i].get())) {
            CHECK(near(ci->radius, 40 * o.scale, 1e-3));
            CHECK(near(ci->center, Vec2{200, 100} * o.scale, 1e-3));
        }

    // Pagina ruotata: le coordinate seguono la pagina come si vede.
    PdfPage turned;
    CHECK(readPdfPage(makePdf("10 20 m 60 20 l S", 90), 1, turned, &error));
    CHECK(near(turned.width, 842) && near(turned.height, 595));
    if (!turned.shapes.empty()) {
        const PdfSubpath& sp = turned.shapes[0].subpaths[0];
        CHECK(near(sp.start, {20, 595 - 10}, 1e-6) && near(sp.segments[0].end, {20, 595 - 60}, 1e-6));
    }

    // File sbagliati: risposte, non crolli.
    CHECK(!readPdfPage(pdf, 2, page, &error) && error.find("non esiste") != std::string::npos);
    CHECK(!readPdfPage("non un pdf", 1, page, &error));
    CHECK(pdfPageCount(std::string(), &error) == 0);
    PdfReadLimits tight;
    tight.maxSegments = 3;
    CHECK(readPdfPage(pdf, 1, page, &error, tight) && page.truncated);
    tight = {};
    tight.maxBytes = 100;
    CHECK(!readPdfPage(pdf, 1, page, &error, tight));

    std::mt19937 rng(99);
    for (int round = 0; round < 300; ++round) {
        std::string bad = pdf;
        const int edits = 1 + static_cast<int>(rng() % 6);
        for (int e = 0; e < edits && !bad.empty(); ++e) {
            const std::size_t at = rng() % bad.size();
            switch (rng() % 4) {
            case 0: bad[at] = static_cast<char>(rng() % 256); break;
            case 1: bad.erase(at, rng() % 30); break;
            case 2: bad.insert(at, rng() % 2 ? " 99999999 " : " q q q [ << "); break;
            case 3: bad.resize(at); break;
            }
        }
        PdfPage p;
        if (readPdfPage(bad, 1, p, &error)) {
            PdfConversion conv = convertPdfPage(p, o);
            CHECK(conv.layerOf.size() == conv.entities.size());
        }
    }
}

} // namespace

int main()
{
    testBezierArcs();
    testScale();
    testJoinAndTransform();
    testCirclesArcsSplines();
    testFills();
    testLayersColorsWeights();
    testTexts();
    testGarbage();
    testPlaceCommand();
    testSvgWriter();
    testPoppler();
    if (failures == 0)
        std::printf("PDF e SVG: tutte le prove superate\n");
    return failures == 0 ? 0 : 1;
}
