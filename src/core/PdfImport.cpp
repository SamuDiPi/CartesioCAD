#include "core/PdfImport.h"

#include "core/Document.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <map>

namespace cartesio {

namespace {

// Oltre questo numero di oggetti la conversione si ferma: un disegno così non si userebbe comunque.
constexpr std::size_t kMaxEntities = 2'000'000;
// Rapporto fra altezza delle maiuscole (l'altezza dei testi di CartesioCAD) e corpo del carattere nel PDF.
constexpr double kCapRatio = 0.7;

bool finite(Vec2 p) { return std::isfinite(p.x) && std::isfinite(p.y); }

// Pezzo di un tracciato: segmento, arco di cerchio riconosciuto o curva libera.
struct Piece {
    enum Kind { Line, Arc, Curve } kind = Line;
    Vec2 a, c1, c2, b;
    Vec2 center;
    double radius = 0.0;
    double sweep = 0.0;   // archi: con segno, > 0 antiorario
};

Piece reversed(Piece p)
{
    std::swap(p.a, p.b);
    std::swap(p.c1, p.c2);
    p.sweep = -p.sweep;
    return p;
}

// Colore e spessore: due tratti si uniscono in una polilinea solo se li hanno uguali.
struct Style {
    int rgb = 0;
    int lineweight = kLineweightByLayer;
    bool operator==(const Style&) const = default;
};

struct Run {
    std::deque<Piece> pieces;
    bool closed = false;
    Style style;
    Vec2 start() const { return pieces.front().a; }
    Vec2 end() const { return pieces.back().b; }
};

int red(int rgb) { return (rgb >> 16) & 255; }
int green(int rgb) { return (rgb >> 8) & 255; }
int blue(int rgb) { return rgb & 255; }

bool isWhite(int rgb) { return red(rgb) >= 250 && green(rgb) >= 250 && blue(rgb) >= 250; }

// Nero e grigi molto scuri diventano il colore 7 (nero su fondo chiaro, bianco su fondo scuro): altrimenti a
// schermo con lo sfondo scuro non si vedrebbero.
bool isDark(int rgb) { return 0.299 * red(rgb) + 0.587 * green(rgb) + 0.114 * blue(rgb) < 40.0; }

// Colore ACI più vicino fra i primi nove (il colore vero resta nel colore RGB).
int nearestAci(int rgb)
{
    static const int table[9] = {0xFF0000, 0xFFFF00, 0x00FF00, 0x00FFFF, 0x0000FF, 0xFF00FF, 0xFFFFFF, 0x808080, 0xC0C0C0};
    int best = 7;
    long bestDistance = -1;
    for (int i = 0; i < 9; ++i) {
        const long dr = red(rgb) - red(table[i]), dg = green(rgb) - green(table[i]), db = blue(rgb) - blue(table[i]);
        const long d = dr * dr + dg * dg + db * db;
        if (bestDistance < 0 || d < bestDistance) {
            bestDistance = d;
            best = i + 1;
        }
    }
    return best;
}

std::string hexColor(int rgb)
{
    char buffer[8];
    std::snprintf(buffer, sizeof buffer, "%06X", rgb & 0xFFFFFF);
    return buffer;
}

// Spessore standard più vicino a quello del PDF (punti sulla carta); sottilissimo = DaLayer.
int lineweightFor(double widthPt)
{
    const double mm = widthPt * 25.4 / 72.0;
    if (!(mm >= 0.025))
        return kLineweightByLayer;
    int best = kLineweightByLayer;
    double bestDistance = 1e9;
    for (int lw : standardLineweights()) {
        if (lw == 0)
            continue;
        const double d = std::abs(lw / 100.0 - mm);
        if (d < bestDistance) {
            bestDistance = d;
            best = lw;
        }
    }
    return best;
}

double lineDistance(Vec2 p, Vec2 a, Vec2 b)
{
    const Vec2 ab = b - a;
    const double len = ab.length();
    if (len <= 0.0)
        return distance(p, a);
    return std::abs(cross(ab, p - a)) / len;
}

Vec2 bezierPoint(Vec2 p0, Vec2 c1, Vec2 c2, Vec2 p3, double t)
{
    const double u = 1.0 - t;
    return p0 * (u * u * u) + c1 * (3.0 * u * u * t) + c2 * (3.0 * u * t * t) + p3 * (t * t * t);
}

// Punti della curva (escluso il primo) con errore di corda entro `flat`.
void flattenCurve(const Piece& c, double flat, std::vector<Vec2>& out)
{
    const double d = std::max(lineDistance(c.c1, c.a, c.b), lineDistance(c.c2, c.a, c.b));
    int n = static_cast<int>(std::ceil(std::sqrt(d / std::max(flat, 1e-9))));
    n = std::clamp(n, 1, 64);
    for (int i = 1; i <= n; ++i)
        out.push_back(i == n ? c.b : bezierPoint(c.a, c.c1, c.c2, c.b, static_cast<double>(i) / n));
}

// Il pezzo d'arco `p` sta sul cerchio di `ref`: estremi e punto di mezzo entro la tolleranza. Si guardano i punti e
// non i centri perché quello di un pezzo corto è poco preciso.
bool onCircle(const Piece& p, const Piece& ref, double tol)
{
    if (p.kind != Piece::Arc || ref.kind != Piece::Arc)
        return false;
    const double t = std::max(tol, 2e-3 * ref.radius);
    const auto off = [&](Vec2 q) { return std::abs(distance(q, ref.center) - ref.radius) > t; };
    return !off(p.a) && !off(p.b) && !off(bezierPoint(p.a, p.c1, p.c2, p.b, 0.5));
}

class Converter {
public:
    Converter(const PdfImportOptions& o) : o_(o)
    {
        tol_ = o.tolerance > 0.0 ? o.tolerance : 0.02;
        flat_ = std::max(tol_, 0.05);
        const double s = o.scale > 0.0 && std::isfinite(o.scale) ? o.scale : 1.0;
        toDrawing_ = Affine::translation(o.insertion) * Affine::scaling({0.0, 0.0}, s);
    }

    PdfConversion run(const PdfPage& page)
    {
        out_.stats.images = page.images;
        out_.stats.truncated = page.truncated;
        for (const PdfShape& shape : page.shapes) {
            if (full())
                break;
            addShape(shape);
        }
        flush();
        if (o_.texts)
            for (const PdfTextRun& t : page.texts) {
                if (full())
                    break;
                addText(t);
            }
        return std::move(out_);
    }

private:
    bool full()
    {
        if (out_.entities.size() < kMaxEntities)
            return false;
        out_.stats.truncated = true;
        return true;
    }

    void addShape(const PdfShape& shape)
    {
        const bool whiteFill = shape.fill && isWhite(shape.fillRgb);
        if (shape.fill && o_.fills != PdfFills::Ignore) {
            if (whiteFill)
                ++out_.stats.whiteSkipped;
            else if (o_.fills == PdfFills::Solid)
                addHatch(shape);
            else if (!shape.stroke)
                addOutline(shape.subpaths, Style{shape.fillRgb, kLineweightByLayer}, true);
        }
        if (shape.stroke)
            addOutline(shape.subpaths, Style{shape.strokeRgb, o_.lineweights ? lineweightFor(shape.lineWidth)
                                                                              : kLineweightByLayer},
                       false);
    }

    // Pezzi di un sottotracciato (archi riconosciuti); `closed` dice se torna al punto di partenza.
    std::vector<Piece> piecesOf(const PdfSubpath& sp, bool forceClosed, bool& closed) const
    {
        std::vector<Piece> pieces;
        closed = false;
        if (!finite(sp.start))
            return pieces;
        Vec2 cur = sp.start;
        for (const PdfSegment& s : sp.segments) {
            if (!finite(s.end) || (s.curve && (!finite(s.c1) || !finite(s.c2))))
                continue;
            Piece p;
            p.a = cur;
            p.b = s.end;
            if (!s.curve) {
                if (distance(cur, s.end) <= tol_)
                    continue;
            } else {
                if (distance(cur, s.end) <= tol_ && distance(cur, s.c1) <= tol_ && distance(cur, s.c2) <= tol_)
                    continue;
                p.c1 = s.c1;
                p.c2 = s.c2;
                if (const auto arc = bezierAsArc(cur, s.c1, s.c2, s.end, tol_)) {
                    p.kind = Piece::Arc;
                    p.center = arc->center;
                    p.radius = arc->radius;
                    p.sweep = arc->sweep;
                } else {
                    p.kind = Piece::Curve;
                }
            }
            pieces.push_back(p);
            cur = s.end;
        }
        if (pieces.empty())
            return pieces;
        const bool shut = sp.closed || forceClosed;
        if (shut && distance(cur, sp.start) > tol_) {
            Piece p;
            p.a = cur;
            p.b = sp.start;
            pieces.push_back(p);
        }
        closed = (shut && pieces.size() >= 2) || (pieces.size() >= 2 && distance(pieces.back().b, pieces.front().a) <= tol_);
        if (closed)
            pieces.back().b = pieces.front().a;
        return pieces;
    }

    void addOutline(const std::vector<PdfSubpath>& subpaths, Style style, bool forceClosed)
    {
        for (const PdfSubpath& sp : subpaths) {
            if (full())
                return;
            Run r;
            bool closed = false;
            std::vector<Piece> pieces = piecesOf(sp, forceClosed, closed);
            if (pieces.empty())
                continue;
            r.pieces.assign(pieces.begin(), pieces.end());
            r.closed = closed;
            r.style = style;
            submit(std::move(r));
        }
    }

    bool near(Vec2 a, Vec2 b) const { return distance(a, b) <= tol_; }

    // Unisce il tratto a quello in attesa se si toccano e hanno lo stesso stile, in qualunque verso.
    void submit(Run r)
    {
        if (!o_.join || r.closed) {
            flush();
            produce(r);
            return;
        }
        if (pending_ && pending_->style == r.style) {
            Run& p = *pending_;
            bool joined = true;
            if (near(p.end(), r.start())) {
                for (const Piece& x : r.pieces)
                    p.pieces.push_back(x);
            } else if (near(p.end(), r.end())) {
                for (auto it = r.pieces.rbegin(); it != r.pieces.rend(); ++it)
                    p.pieces.push_back(reversed(*it));
            } else if (near(p.start(), r.end())) {
                for (auto it = r.pieces.rbegin(); it != r.pieces.rend(); ++it)
                    p.pieces.push_front(*it);
            } else if (near(p.start(), r.start())) {
                for (const Piece& x : r.pieces)
                    p.pieces.push_front(reversed(x));
            } else {
                joined = false;
            }
            if (joined) {
                if (p.pieces.size() >= 3 && near(p.start(), p.end())) {
                    p.pieces.back().b = p.pieces.front().a;
                    p.closed = true;
                    flush();
                }
                return;
            }
        }
        flush();
        pending_ = std::move(r);
    }

    void flush()
    {
        if (!pending_)
            return;
        Run r = std::move(*pending_);
        pending_.reset();
        produce(r);
    }

    // ----------------------------------------------------------- oggetti

    std::size_t layerFor(int rgb)
    {
        const bool single = o_.layers == PdfLayers::Single;
        const int key = single ? -2 : (isDark(rgb) ? -1 : (rgb & 0xFFFFFF));
        if (const auto it = layerIndex_.find(key); it != layerIndex_.end())
            return it->second;
        PdfConversion::LayerInfo info;
        info.name = single ? o_.layerName : o_.layerName + "-" + (key == -1 ? std::string("NERO") : hexColor(key));
        info.rgb = single || key == -1 ? -1 : key;
        out_.layers.push_back(info);
        layerIndex_[key] = out_.layers.size() - 1;
        return out_.layers.size() - 1;
    }

    void push(std::unique_ptr<Entity> e, const Style& style)
    {
        if (full())
            return;
        e->transform(toDrawing_);
        if (o_.layers == PdfLayers::Single && !isDark(style.rgb)) {
            e->setColor(nearestAci(style.rgb));
            e->setTrueColor(style.rgb & 0xFFFFFF);
        } else {
            e->setColor(kColorByLayer);
        }
        e->setLineweight(style.lineweight);
        e->setLinetype("ByLayer");
        out_.layerOf.push_back(layerFor(style.rgb));
        out_.entities.push_back(std::move(e));
    }

    template <typename It>
    static const Piece& widest(It begin, It end)
    {
        return *std::max_element(begin, end, [](const Piece& x, const Piece& y) { return std::abs(x.sweep) < std::abs(y.sweep); });
    }

    void produce(const Run& r)
    {
        if (r.pieces.empty())
            return;
        // Cerchio intero: archi tutti dello stesso cerchio che fanno il giro.
        const bool allArcs = std::all_of(r.pieces.begin(), r.pieces.end(), [](const Piece& p) { return p.kind == Piece::Arc; })
                             && std::all_of(r.pieces.begin(), r.pieces.end(), [&](const Piece& p) {
                                    return onCircle(p, widest(r.pieces.begin(), r.pieces.end()), tol_);
                                });
        if (r.closed && allArcs) {
            double total = 0.0;
            for (const Piece& p : r.pieces)
                total += p.sweep;
            if (std::abs(std::abs(total) - 2.0 * kPi) < 0.01) {
                const Piece& ref = widest(r.pieces.begin(), r.pieces.end());
                push(std::make_unique<CircleEntity>(ref.center, ref.radius), r.style);
                ++out_.stats.circles;
                return;
            }
        }
        std::vector<Piece> pieces;
        if (o_.splines) {
            pieces.assign(r.pieces.begin(), r.pieces.end());
        } else {
            // Curve libere spezzate in segmenti.
            for (const Piece& p : r.pieces) {
                if (p.kind != Piece::Curve) {
                    pieces.push_back(p);
                    continue;
                }
                std::vector<Vec2> pts;
                flattenCurve(p, flat_, pts);
                Vec2 from = p.a;
                for (Vec2 q : pts) {
                    Piece s;
                    s.a = from;
                    s.b = q;
                    pieces.push_back(s);
                    from = q;
                }
            }
        }
        // Gruppi consecutivi: curve libere (spline) e tratti dritti o ad arco (polilinea).
        const bool oneGroup = std::all_of(pieces.begin(), pieces.end(), [](const Piece& p) { return p.kind != Piece::Curve; })
                              || std::all_of(pieces.begin(), pieces.end(), [](const Piece& p) { return p.kind == Piece::Curve; });
        std::size_t i = 0;
        while (i < pieces.size()) {
            const bool curve = pieces[i].kind == Piece::Curve;
            std::size_t j = i;
            while (j < pieces.size() && (pieces[j].kind == Piece::Curve) == curve)
                ++j;
            const std::vector<Piece> group(pieces.begin() + static_cast<std::ptrdiff_t>(i),
                                           pieces.begin() + static_cast<std::ptrdiff_t>(j));
            if (curve)
                emitSpline(group, r.style);
            else
                emitLinear(group, r.closed && oneGroup, r.style);
            i = j;
        }
    }

    void emitSpline(const std::vector<Piece>& group, const Style& style)
    {
        auto s = std::make_unique<SplineEntity>();
        s->degree = 3;
        s->control.push_back(group.front().a);
        for (const Piece& p : group) {
            s->control.push_back(p.c1);
            s->control.push_back(p.c2);
            s->control.push_back(p.b);
        }
        const int n = static_cast<int>(group.size());
        for (int k = 0; k < 4; ++k)
            s->knots.push_back(0.0);
        for (int k = 1; k < n; ++k)
            for (int m = 0; m < 3; ++m)
                s->knots.push_back(k);
        for (int k = 0; k < 4; ++k)
            s->knots.push_back(n);
        push(std::move(s), style);
        ++out_.stats.splines;
    }

    void emitLinear(const std::vector<Piece>& group, bool closed, const Style& style)
    {
        if (!closed && group.size() == 1 && group.front().kind == Piece::Line) {
            push(std::make_unique<LineEntity>(group.front().a, group.front().b), style);
            ++out_.stats.lines;
            return;
        }
        // Archi consecutivi dello stesso cerchio e nello stesso verso: un arco solo.
        const bool oneArc = !closed && std::all_of(group.begin(), group.end(), [&](const Piece& p) {
            return p.kind == Piece::Arc && (p.sweep > 0) == (group.front().sweep > 0);
        }) && std::all_of(group.begin(), group.end(), [&](const Piece& p) { return onCircle(p, widest(group.begin(), group.end()), tol_); });
        if (oneArc) {
            double total = 0.0;
            for (const Piece& p : group)
                total += p.sweep;
            if (std::abs(total) < 2.0 * kPi - 0.01) {
                // Centro e raggio del pezzo più ampio (i pezzi corti li hanno meno precisi); gli estremi veri.
                const Piece& ref = widest(group.begin(), group.end());
                const Vec2 from = total > 0 ? group.front().a : group.back().b;
                const Vec2 to = total > 0 ? group.back().b : group.front().a;
                push(std::make_unique<ArcEntity>(ref.center, ref.radius, normalizeAngle(angleOf(from - ref.center)),
                                                 normalizeAngle(angleOf(to - ref.center))),
                     style);
                ++out_.stats.arcs;
                return;
            }
        }
        std::vector<PolyVertex> vertices;
        vertices.reserve(group.size() + 1);
        for (const Piece& p : group)
            vertices.push_back({p.a, p.kind == Piece::Arc ? std::tan(p.sweep / 4.0) : 0.0, 0.0, 0.0});
        if (!closed)
            vertices.push_back({group.back().b, 0.0, 0.0, 0.0});
        push(std::make_unique<PolylineEntity>(std::move(vertices), closed), style);
        ++out_.stats.polylines;
    }

    void addHatch(const PdfShape& shape)
    {
        auto h = std::make_unique<HatchEntity>();
        for (const PdfSubpath& sp : shape.subpaths) {
            bool closed = false;
            const std::vector<Piece> pieces = piecesOf(sp, true, closed);
            if (!closed)
                continue;
            std::vector<PolyVertex> loop;
            for (const Piece& p : pieces) {
                if (p.kind == Piece::Curve) {
                    std::vector<Vec2> pts;
                    flattenCurve(p, flat_, pts);
                    loop.push_back({p.a, 0.0, 0.0, 0.0});
                    for (std::size_t k = 0; k + 1 < pts.size(); ++k)
                        loop.push_back({pts[k], 0.0, 0.0, 0.0});
                } else {
                    loop.push_back({p.a, p.kind == Piece::Arc ? std::tan(p.sweep / 4.0) : 0.0, 0.0, 0.0});
                }
            }
            if (loop.size() >= 2)
                h->loops.push_back(std::move(loop));
        }
        if (h->loops.empty())
            return;
        h->solid = true;
        h->pattern = "SOLID";
        push(std::move(h), Style{shape.fillRgb, kLineweightByLayer});
        ++out_.stats.hatches;
    }

    void addText(const PdfTextRun& t)
    {
        if (t.text.empty() || !finite(t.origin) || !(t.size > 0.0) || !std::isfinite(t.size) || !std::isfinite(t.angle))
            return;
        auto e = std::make_unique<TextEntity>(t.origin, t.size * kCapRatio, t.text, t.angle);
        if (t.widthFactor > 0.05 && t.widthFactor < 20.0)
            e->widthFactor = t.widthFactor;
        push(std::move(e), Style{t.rgb, kLineweightByLayer});
        ++out_.stats.texts;
    }

    const PdfImportOptions& o_;
    double tol_ = 0.02;
    double flat_ = 0.05;
    Affine toDrawing_;
    PdfConversion out_;
    std::optional<Run> pending_;
    std::map<int, std::size_t> layerIndex_;
};

} // namespace

double pdfScaleFactor(double ratio, double unitMm)
{
    if (!(ratio > 0.0) || !(unitMm > 0.0))
        return 0.0;
    return ratio * 25.4 / 72.0 / unitMm;
}

double parsePdfScaleRatio(const std::string& text)
{
    std::string t;
    for (char c : text)
        if (c != ' ')
            t += c == ',' ? '.' : c;
    const auto colon = t.find(':');
    char* end = nullptr;
    if (colon == std::string::npos) {
        const double v = std::strtod(t.c_str(), &end);
        return end && *end == '\0' && v > 0.0 && std::isfinite(v) ? v : 0.0;
    }
    const std::string a = t.substr(0, colon), b = t.substr(colon + 1);
    const double paper = std::strtod(a.c_str(), &end);
    if (a.empty() || *end != '\0')
        return 0.0;
    const double drawing = std::strtod(b.c_str(), &end);
    if (b.empty() || *end != '\0')
        return 0.0;
    if (!(paper > 0.0) || !(drawing > 0.0) || !std::isfinite(paper) || !std::isfinite(drawing))
        return 0.0;
    return drawing / paper;
}

std::optional<BezierArc> bezierAsArc(Vec2 p0, Vec2 c1, Vec2 c2, Vec2 p3, double tolerance)
{
    const double tol = tolerance > 0.0 ? tolerance : 1e-6;
    const Vec2 t0 = c1 - p0, t1 = p3 - c2, chord = p3 - p0;
    const double len = chord.length(), l0 = t0.length(), l1 = t1.length();
    if (!(len > tol) || !(l0 > 1e-9 * len) || !(l1 > 1e-9 * len))
        return std::nullopt;
    // Cerchio che passa meglio (minimi quadrati) per 17 punti della curva. Non si usano le maniglie: i programmi
    // spezzano gli archi in pezzi di Bézier in modi diversi (formula dell'arco, oppure parte di un quarto di
    // cerchio), tutti buoni.
    double sxx = 0, sxy = 0, syy = 0, sx = 0, sy = 0, sz = 0, sxz = 0, syz = 0;
    const int samples = 17;
    for (int i = 0; i < samples; ++i) {
        const Vec2 q = (bezierPoint(p0, c1, c2, p3, static_cast<double>(i) / (samples - 1)) - p0) / len;
        const double z = q.x * q.x + q.y * q.y;
        sxx += q.x * q.x;
        sxy += q.x * q.y;
        syy += q.y * q.y;
        sx += q.x;
        sy += q.y;
        sz += z;
        sxz += q.x * z;
        syz += q.y * z;
    }
    // x² + y² + D x + E y + F = 0: equazioni normali 3 × 3 (regola di Cramer).
    const double n = samples;
    const double m[3][3] = {{sxx, sxy, sx}, {sxy, syy, sy}, {sx, sy, n}};
    const double rhs[3] = {-sxz, -syz, -sz};
    const auto det3 = [](const double k[3][3]) {
        return k[0][0] * (k[1][1] * k[2][2] - k[1][2] * k[2][1]) - k[0][1] * (k[1][0] * k[2][2] - k[1][2] * k[2][0])
               + k[0][2] * (k[1][0] * k[2][1] - k[1][1] * k[2][0]);
    };
    const double det = det3(m);
    if (!(std::abs(det) > 1e-12))
        return std::nullopt;   // dritta
    double sol[3];
    for (int c = 0; c < 3; ++c) {
        double k[3][3];
        for (int r = 0; r < 3; ++r)
            for (int q = 0; q < 3; ++q)
                k[r][q] = q == c ? rhs[r] : m[r][q];
        sol[c] = det3(k) / det;
    }
    const Vec2 fitted = p0 + Vec2{-sol[0] / 2.0, -sol[1] / 2.0} * len;
    // Il centro dove si incontrano le normali agli estremi: esatto per gli archi scritti con la loro formula e quasi
    // per i pezzi tagliati da un quarto di cerchio. Il cerchio dei minimi quadrati solo se quello non va.
    const auto spread = [&](Vec2 c) {
        const double r0 = distance(c, p0);
        double worst = std::abs(distance(c, p3) - r0);
        for (int i = 1; i < samples - 1; ++i)
            worst = std::max(worst, std::abs(distance(c, bezierPoint(p0, c1, c2, p3, static_cast<double>(i) / (samples - 1))) - r0));
        return worst;
    };
    Vec2 center = fitted;
    const Vec2 n0{-t0.y, t0.x}, n3{-t1.y, t1.x};
    const double denom = cross(n0, n3);
    if (std::abs(denom) > 1e-12 * l0 * l1) {
        const Vec2 normals = p0 + n0 * (cross(p3 - p0, n3) / denom);
        if (finite(normals) && spread(normals) <= std::max(tol, 1e-3 * distance(normals, p0)))
            center = normals;
    }
    const double r = distance(center, p0);
    if (!std::isfinite(r) || r <= 0.0)
        return std::nullopt;
    // Le tangenti agli estremi devono essere perpendicolari ai raggi.
    const Vec2 u0 = (p0 - center) / r, u3 = (p3 - center) / r;
    if (std::abs(u0.dot(t0 / l0)) > 0.02 || std::abs(u3.dot(t1 / l1)) > 0.02)
        return std::nullopt;
    // Scarto radiale: l'approssimazione di un quarto di cerchio sbaglia di 2,7 decimillesimi del raggio.
    const double radial = std::max(tol, 1e-3 * r);
    if (std::abs(distance(center, p3) - r) > radial)
        return std::nullopt;
    for (double t : {0.1, 0.25, 0.4, 0.6, 0.75, 0.9})
        if (std::abs(distance(center, bezierPoint(p0, c1, c2, p3, t)) - r) > radial)
            return std::nullopt;
    // Ampiezza con il verso della curva.
    double sweep = std::atan2(cross(u0, u3), u0.dot(u3));
    const bool ccw = cross(t0, chord) > 0.0;
    if (ccw && sweep < 0.0)
        sweep += 2.0 * kPi;
    else if (!ccw && sweep > 0.0)
        sweep -= 2.0 * kPi;
    if (std::abs(sweep) > kPi + 0.05)
        return std::nullopt;
    return BezierArc{center, r, sweep};
}

PdfConversion convertPdfPage(const PdfPage& page, const PdfImportOptions& options)
{
    Converter c(options);
    return c.run(page);
}

std::vector<EntityId> addPdfConversion(Document& doc, PdfConversion&& conversion, int space)
{
    std::vector<int> layerIndex;
    for (const PdfConversion::LayerInfo& info : conversion.layers) {
        Layer layer;
        layer.name = info.name;
        layer.color = info.rgb < 0 ? 7 : nearestAci(info.rgb);
        layer.trueColor = info.rgb < 0 ? -1 : info.rgb;
        layerIndex.push_back(doc.addLayer(layer));
    }
    std::vector<Entity*> added;
    added.reserve(conversion.entities.size());
    for (std::size_t i = 0; i < conversion.entities.size(); ++i) {
        Entity& e = *conversion.entities[i];
        const std::size_t li = i < conversion.layerOf.size() ? conversion.layerOf[i] : 0;
        e.setLayer(li < layerIndex.size() ? layerIndex[li] : 0);
        e.setSpace(space);
        added.push_back(&e);
    }
    // Le entità passano al documento così come sono: dopo commit() hanno il loro id.
    doc.commit(std::move(conversion.entities));
    std::vector<EntityId> ids;
    ids.reserve(added.size());
    for (const Entity* e : added)
        ids.push_back(e->id());
    return ids;
}

std::string pdfImportSummary(const PdfImportStats& s)
{
    std::string out;
    const auto part = [&out](std::size_t n, const char* one, const char* many) {
        if (n == 0)
            return;
        if (!out.empty())
            out += ", ";
        out += std::to_string(n) + " " + (n == 1 ? one : many);
    };
    part(s.lines, "linea", "linee");
    part(s.polylines, "polilinea", "polilinee");
    part(s.arcs, "arco", "archi");
    part(s.circles, "cerchio", "cerchi");
    part(s.splines, "spline", "spline");
    part(s.hatches, "riempimento", "riempimenti");
    part(s.texts, "testo", "testi");
    if (out.empty())
        out = "nessun oggetto";
    return out;
}

} // namespace cartesio
