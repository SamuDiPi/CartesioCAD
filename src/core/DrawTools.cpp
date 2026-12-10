#include "core/DrawTools.h"

#include "core/Geometry.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>

namespace cartesio {

namespace {

constexpr double kEps = 1e-9;

Vec2 leftNormal(Vec2 v)
{
    const double len = v.length();
    return len > 0.0 ? Vec2{-v.y / len, v.x / len} : Vec2{};
}

// L'arco della primitiva va nel verso antiorario partendo da `a`? (Le polilinee con curvatura negativa lo
// percorrono in senso orario: allora `a` è alla fine dell'ampiezza.)
bool primGoesCcw(const Prim& p)
{
    return distance(p.a, p.pointAt(p.start)) <= distance(p.a, p.pointAt(p.start + p.sweep));
}

double primLength(const Prim& p)
{
    return p.kind == Prim::Kind::Segment ? distance(p.a, p.b) : p.radius * p.sweep;
}

// Punto alla frazione f (0..1) della primitiva, nel suo verso.
Vec2 primPointAtFraction(const Prim& p, double f)
{
    if (p.kind == Prim::Kind::Segment)
        return p.a + (p.b - p.a) * f;
    return p.pointAt(primGoesCcw(p) ? p.start + p.sweep * f : p.start + p.sweep * (1.0 - f));
}

double sizeOf(const BBox& box)
{
    return box.isValid() ? std::max(box.width(), box.height()) : 0.0;
}

// ----------------------------------------------- luoghi dei centri (tangenze)

// Luogo dei centri: retta (punto e versore) o cerchio.
struct Locus {
    bool line = true;
    Vec2 p;
    Vec2 u;
    double r = 0.0;
};

std::vector<Vec2> meet(const Locus& a, const Locus& b)
{
    std::vector<Vec2> out;
    if (a.line && b.line) {
        const double den = cross(a.u, b.u);
        if (std::abs(den) < 1e-12)
            return out;
        const double t = cross(b.p - a.p, b.u) / den;
        out.push_back(a.p + a.u * t);
        return out;
    }
    if (!a.line && b.line)
        return meet(b, a);
    if (a.line) {   // retta e cerchio
        const Vec2 d = a.p - b.p;
        const double bb = d.dot(a.u);
        const double cc = d.dot(d) - b.r * b.r;
        const double disc = bb * bb - cc;
        if (disc < -kEps * std::max(1.0, b.r * b.r))
            return out;
        const double s = std::sqrt(std::max(0.0, disc));
        out.push_back(a.p + a.u * (-bb - s));
        if (s > 0.0)
            out.push_back(a.p + a.u * (-bb + s));
        return out;
    }
    // due cerchi
    const Vec2 d = b.p - a.p;
    const double dist = d.length();
    if (dist < kEps || dist > a.r + b.r + kEps || dist < std::abs(a.r - b.r) - kEps)
        return out;
    const double x = (dist * dist + a.r * a.r - b.r * b.r) / (2.0 * dist);
    const double h = std::sqrt(std::max(0.0, a.r * a.r - x * x));
    const Vec2 ux = d / dist;
    const Vec2 m = a.p + ux * x;
    const Vec2 n{-ux.y, ux.x};
    out.push_back(m + n * h);
    if (h > 0.0)
        out.push_back(m - n * h);
    return out;
}

std::vector<Locus> centerLoci(const Prim& p, double r)
{
    std::vector<Locus> out;
    if (p.kind == Prim::Kind::Segment) {
        const Vec2 d = p.b - p.a;
        const double len = d.length();
        if (len < kEps)
            return out;
        const Vec2 u = d / len;
        const Vec2 n{-u.y, u.x};
        out.push_back({true, p.a + n * r, u, 0.0});
        out.push_back({true, p.a - n * r, u, 0.0});
        return out;
    }
    out.push_back({false, p.center, {}, p.radius + r});
    if (std::abs(p.radius - r) > kEps)
        out.push_back({false, p.center, {}, std::abs(p.radius - r)});
    return out;
}

// Punto di tangenza del cerchio di centro c sul tratto (retta o cerchio intero).
std::optional<Vec2> touchPoint(const Prim& p, Vec2 c)
{
    if (p.kind == Prim::Kind::Segment) {
        const Vec2 d = p.b - p.a;
        const double len2 = d.dot(d);
        if (len2 <= 0.0)
            return std::nullopt;
        return p.a + d * ((c - p.a).dot(d) / len2);
    }
    const Vec2 v = c - p.center;
    const double len = v.length();
    if (len < kEps)
        return std::nullopt;
    return p.center + v * (p.radius / len);
}

// ------------------------------------------------------------- segmenti

struct Seg {
    Vec2 a;
    Vec2 b;
    bool fromKeep = false;   // lato del taglio (non della regione)
};

// Parametri (0..1) in cui il segmento i va spezzato per il segmento j.
void splitParams(const Seg& si, const Seg& sj, double eps, std::vector<double>& ti, std::vector<double>& tj)
{
    const Vec2 r = si.b - si.a;
    const Vec2 s = sj.b - sj.a;
    const double lr = r.length(), ls = s.length();
    if (lr < eps || ls < eps)
        return;
    const Vec2 qp = sj.a - si.a;
    const double den = cross(r, s);
    if (std::abs(den) > 1e-12 * lr * ls) {
        const double t = cross(qp, s) / den;
        const double u = cross(qp, r) / den;
        const double et = eps / lr, eu = eps / ls;
        if (t >= -et && t <= 1.0 + et && u >= -eu && u <= 1.0 + eu) {
            ti.push_back(std::clamp(t, 0.0, 1.0));
            tj.push_back(std::clamp(u, 0.0, 1.0));
        }
        return;
    }
    if (std::abs(cross(qp, r)) > eps * lr)
        return;   // parallele ma non sulla stessa retta
    // Sovrapposte: ognuna si spezza dove inizia e finisce l'altra.
    const auto onI = [&](Vec2 p) { return (p - si.a).dot(r) / (lr * lr); };
    const auto onJ = [&](Vec2 p) { return (p - sj.a).dot(s) / (ls * ls); };
    for (Vec2 p : {sj.a, sj.b})
        if (const double t = onI(p); t > 0.0 && t < 1.0)
            ti.push_back(t);
    for (Vec2 p : {si.a, si.b})
        if (const double t = onJ(p); t > 0.0 && t < 1.0)
            tj.push_back(t);
}

// Saldatura dei vertici vicini (griglia con celle di lato `cell`).
class VertexWelder {
public:
    explicit VertexWelder(double cell) : cell_(cell > 0.0 ? cell : 1e-9) {}

    int index(Vec2 p)
    {
        const auto cx = static_cast<std::int64_t>(std::floor(p.x / cell_));
        const auto cy = static_cast<std::int64_t>(std::floor(p.y / cell_));
        for (std::int64_t dx = -1; dx <= 1; ++dx)
            for (std::int64_t dy = -1; dy <= 1; ++dy) {
                const auto it = cells_.find(key(cx + dx, cy + dy));
                if (it == cells_.end())
                    continue;
                for (int i : it->second)
                    if (distance(points[static_cast<std::size_t>(i)], p) <= cell_)
                        return i;
            }
        points.push_back(p);
        const int i = static_cast<int>(points.size()) - 1;
        cells_[key(cx, cy)].push_back(i);
        return i;
    }

    std::vector<Vec2> points;

private:
    static std::uint64_t key(std::int64_t x, std::int64_t y)
    {
        return (static_cast<std::uint64_t>(x) * 0x9E3779B97F4A7C15ull) ^ static_cast<std::uint64_t>(y);
    }
    double cell_;
    std::unordered_map<std::uint64_t, std::vector<int>> cells_;
};

// Toglie i vertici allineati con i vicini (i lati spezzati dai tagli tornano interi).
Loop simplify(Loop loop, double eps)
{
    bool again = true;
    while (again && loop.size() > 3) {
        again = false;
        for (std::size_t i = 0; i < loop.size() && loop.size() > 3; ++i) {
            const Vec2 prev = loop[(i + loop.size() - 1) % loop.size()];
            const Vec2 cur = loop[i];
            const Vec2 next = loop[(i + 1) % loop.size()];
            const Vec2 d = next - prev;
            const double len = d.length();
            const bool collinear = len < eps || std::abs(cross(d, cur - prev)) <= eps * len;
            const bool between = (cur - prev).dot(next - cur) >= 0.0;
            if (collinear && between) {
                loop.erase(loop.begin() + static_cast<std::ptrdiff_t>(i));
                again = true;
                --i;
            }
        }
    }
    return loop;
}

double loopArea(const Loop& loop)
{
    double a = 0.0;
    for (std::size_t i = 0; i < loop.size(); ++i)
        a += cross(loop[i], loop[(i + 1) % loop.size()]);
    return a / 2.0;
}

std::optional<std::pair<Vec2, Vec2>> endpoints(const Entity& e)
{
    switch (e.type()) {
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(e);
        return std::make_pair(l.start, l.end);
    }
    case EntityType::Arc: {
        const auto& a = static_cast<const ArcEntity&>(e);
        return std::make_pair(a.startPoint(), a.endPoint());
    }
    case EntityType::Polyline: {
        const auto& p = static_cast<const PolylineEntity&>(e);
        if (p.closed || p.vertices.empty())
            return std::nullopt;
        return std::make_pair(p.vertices.front().point, p.vertices.back().point);
    }
    default:
        return std::nullopt;
    }
}

std::string number(double v)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(17);
    out << v;
    return out.str();
}

std::optional<double> parseNumber(const std::string& s)
{
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    double v = 0.0;
    in >> v;
    if (in.fail() || !std::isfinite(v))
        return std::nullopt;
    in >> std::ws;
    if (!in.eof())
        return std::nullopt;
    return v;
}

std::vector<std::string> splitText(const std::string& s, char sep)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    out.push_back(cur);
    return out;
}

std::optional<std::vector<double>> parseNumbers(const std::string& s, std::size_t expected)
{
    std::vector<double> out;
    for (const std::string& part : splitText(s, ',')) {
        const auto v = parseNumber(part);
        if (!v)
            return std::nullopt;
        out.push_back(*v);
    }
    if (out.size() != expected)
        return std::nullopt;
    return out;
}

} // namespace

// ------------------------------------------------------------------ cerchi

std::optional<CircleFit> circleThrough3(Vec2 p1, Vec2 p2, Vec2 p3)
{
    const double d = 2.0 * (p1.x * (p2.y - p3.y) + p2.x * (p3.y - p1.y) + p3.x * (p1.y - p2.y));
    const double scale = std::max({distance(p1, p2), distance(p2, p3), distance(p1, p3)});
    if (scale < kEps || std::abs(d) < 1e-12 * scale * scale)
        return std::nullopt;
    const double s1 = p1.dot(p1), s2 = p2.dot(p2), s3 = p3.dot(p3);
    const Vec2 c{(s1 * (p2.y - p3.y) + s2 * (p3.y - p1.y) + s3 * (p1.y - p2.y)) / d,
                 (s1 * (p3.x - p2.x) + s2 * (p1.x - p3.x) + s3 * (p2.x - p1.x)) / d};
    return CircleFit{c, distance(c, p1)};
}

std::optional<Prim> primNear(const Entity& e, Vec2 p)
{
    std::optional<Prim> best;
    double bestDistance = 0.0;
    for (const Prim& q : e.prims()) {
        const double d = primDistance(q, p);
        if (!best || d < bestDistance) {
            best = q;
            bestDistance = d;
        }
    }
    return best;
}

std::optional<CircleFit> circleTangentTangentRadius(const Prim& a, Vec2 pickA, const Prim& b, Vec2 pickB, double r)
{
    if (!(r > 0.0) || !std::isfinite(r))
        return std::nullopt;
    std::optional<CircleFit> best;
    double bestScore = 0.0;
    for (const Locus& la : centerLoci(a, r))
        for (const Locus& lb : centerLoci(b, r))
            for (Vec2 c : meet(la, lb)) {
                const auto ta = touchPoint(a, c);
                const auto tb = touchPoint(b, c);
                if (!ta || !tb)
                    continue;
                const double score = distance(*ta, pickA) + distance(*tb, pickB);
                if (!best || score < bestScore - kEps) {
                    best = CircleFit{c, r};
                    bestScore = score;
                }
            }
    return best;
}

// ------------------------------------------------------------------- archi

std::unique_ptr<ArcEntity> arcStartCenterEnd(Vec2 start, Vec2 center, Vec2 endDirection)
{
    const double r = distance(start, center);
    if (r < kEps || distance(endDirection, center) < kEps)
        return nullptr;
    const double a0 = angleOf(start - center);
    const double a1 = angleOf(endDirection - center);
    if (std::abs(normalizeAngle(a1 - a0)) < 1e-12)
        return nullptr;
    return std::make_unique<ArcEntity>(center, r, a0, a1);
}

std::unique_ptr<ArcEntity> arcStartCenterAngle(Vec2 start, Vec2 center, double sweep)
{
    const double r = distance(start, center);
    if (r < kEps || std::abs(sweep) < 1e-12 || std::abs(sweep) >= 2.0 * kPi - 1e-12 || !std::isfinite(sweep))
        return nullptr;
    const double a0 = angleOf(start - center);
    if (sweep > 0.0)
        return std::make_unique<ArcEntity>(center, r, a0, a0 + sweep);
    return std::make_unique<ArcEntity>(center, r, a0 + sweep, a0);
}

std::unique_ptr<ArcEntity> arcStartEndRadius(Vec2 start, Vec2 end, double radius)
{
    const double d = distance(start, end);
    const double r = std::abs(radius);
    if (d < kEps || !std::isfinite(radius) || r < d / 2.0 - kEps * std::max(1.0, d))
        return nullptr;
    const double h = std::sqrt(std::max(0.0, r * r - d * d / 4.0));
    const Vec2 mid = (start + end) / 2.0;
    const Vec2 n = leftNormal(end - start);
    // Con il centro a sinistra della corda il giro antiorario da start a end è il più corto.
    const Vec2 c = radius > 0.0 ? mid + n * h : mid - n * h;
    return std::make_unique<ArcEntity>(c, r, angleOf(start - c), angleOf(end - c));
}

std::unique_ptr<ArcEntity> arcTangentFrom(Vec2 start, Vec2 direction, Vec2 end)
{
    const Vec2 n = leftNormal(direction);
    const Vec2 v = end - start;
    const double len = v.length();
    const double den = 2.0 * n.dot(v);
    if (len < kEps || std::abs(den) < 1e-9 * len)
        return nullptr;
    const double t = v.dot(v) / den;   // centro sulla normale: |start + n t - end| = |t|
    const Vec2 c = start + n * t;
    if (t > 0.0)
        return std::make_unique<ArcEntity>(c, t, angleOf(start - c), angleOf(end - c));
    return std::make_unique<ArcEntity>(c, -t, angleOf(end - c), angleOf(start - c));
}

std::optional<std::pair<Vec2, Vec2>> curveEndTangent(const Entity& e)
{
    switch (e.type()) {
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(e);
        const Vec2 d = l.end - l.start;
        if (d.length() < kEps)
            return std::nullopt;
        return std::make_pair(l.end, d / d.length());
    }
    case EntityType::Arc: {
        const auto& a = static_cast<const ArcEntity&>(e);
        return std::make_pair(a.endPoint(), Vec2{-std::sin(a.endAngle), std::cos(a.endAngle)});
    }
    case EntityType::Polyline: {
        const auto& p = static_cast<const PolylineEntity&>(e);
        if (p.closed || p.vertices.size() < 2)
            return std::nullopt;
        const PolyVertex& a = p.vertices[p.vertices.size() - 2];
        const Vec2 chord = p.vertices.back().point - a.point;
        if (chord.length() < kEps)
            return std::nullopt;
        // All'arrivo la direzione è quella della corda ruotata di metà dell'angolo dell'arco.
        return std::make_pair(p.vertices.back().point, Vec2::polar(1.0, angleOf(chord) + 2.0 * std::atan(a.bulge)));
    }
    default:
        return std::nullopt;
    }
}

// ----------------------------------------------------------------- regioni

bool insideLoops(const std::vector<Loop>& loops, Vec2 p)
{
    bool inside = false;
    for (const Loop& poly : loops) {
        const std::size_t n = poly.size();
        for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
            if (((poly[i].y > p.y) != (poly[j].y > p.y))
                && (p.x < (poly[j].x - poly[i].x) * (p.y - poly[i].y) / (poly[j].y - poly[i].y) + poly[i].x))
                inside = !inside;
        }
    }
    return inside;
}

Loop outlinePolygon(const Entity& e)
{
    if (e.type() == EntityType::Polyline) {
        const auto& poly = static_cast<const PolylineEntity&>(e);
        if (!poly.closed || poly.vertices.size() < 2)
            return {};
        // Archi nel verso della polilinea (closedOutline li prende sempre in senso antiorario).
        Loop out;
        const std::size_t n = poly.vertices.size();
        for (std::size_t i = 0; i < n; ++i) {
            const Prim p = Prim::bulge(poly.vertices[i].point, poly.vertices[(i + 1) % n].point, poly.vertices[i].bulge);
            out.push_back(p.a);
            if (p.kind == Prim::Kind::Arc) {
                const int steps = std::max(4, static_cast<int>(std::ceil(p.sweep / degToRad(5.0))));
                for (int k = 1; k < steps; ++k)
                    out.push_back(primPointAtFraction(p, static_cast<double>(k) / steps));
            }
        }
        Loop clean;
        for (Vec2 p : out)
            if (clean.empty() || distance(clean.back(), p) > kEps)
                clean.push_back(p);
        if (clean.size() > 1 && distance(clean.front(), clean.back()) <= kEps)
            clean.pop_back();
        return clean.size() >= 3 ? clean : Loop{};
    }
    return closedOutline(e);
}

std::vector<Edge> loopEdges(const Loop& loop)
{
    std::vector<Edge> out;
    for (std::size_t i = 0; i < loop.size(); ++i)
        out.emplace_back(loop[i], loop[(i + 1) % loop.size()]);
    return out;
}

Edge lineAcross(Vec2 a, Vec2 b, const BBox& box)
{
    const Vec2 d = b - a;
    const double len = d.length();
    if (len < kEps || !box.isValid())
        return {a, b};
    const Vec2 u = d / len;
    const Vec2 c = box.center();
    const Vec2 foot = a + u * (c - a).dot(u);
    const double reach = box.width() + box.height() + len;
    return {foot - u * reach, foot + u * reach};
}

std::optional<RegionClip> clipRegion(const std::vector<Loop>& region, const std::function<bool(Vec2)>& keep,
                                     const std::vector<Edge>& keepEdges)
{
    constexpr std::size_t kMaxSegments = 6000;
    std::vector<Seg> segs;
    BBox box;
    for (const Loop& loop : region)
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const Vec2 a = loop[i], b = loop[(i + 1) % loop.size()];
            box.expand(a);
            if (distance(a, b) > 0.0)
                segs.push_back({a, b, false});
        }
    if (!box.isValid())
        return RegionClip{};
    // Solo i lati del taglio vicini alla regione contano.
    BBox near = box;
    const double scale = std::max(sizeOf(box), 1e-9);
    near.expand(near.min - Vec2{scale, scale});
    near.expand(near.max + Vec2{scale, scale});
    for (const Edge& e : keepEdges) {
        BBox eb;
        eb.expand(e.first);
        eb.expand(e.second);
        if (eb.max.x < near.min.x || eb.min.x > near.max.x || eb.max.y < near.min.y || eb.min.y > near.max.y)
            continue;
        if (distance(e.first, e.second) > 0.0)
            segs.push_back({e.first, e.second, true});
    }
    if (segs.size() > kMaxSegments)
        return std::nullopt;

    const double eps = 1e-9 * scale;
    const std::size_t n = segs.size();
    std::vector<BBox> boxes(n);
    for (std::size_t i = 0; i < n; ++i) {
        boxes[i].expand(segs[i].a);
        boxes[i].expand(segs[i].b);
    }
    std::vector<std::vector<double>> params(n);
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = i + 1; j < n; ++j) {
            if (boxes[i].max.x < boxes[j].min.x - eps || boxes[j].max.x < boxes[i].min.x - eps
                || boxes[i].max.y < boxes[j].min.y - eps || boxes[j].max.y < boxes[i].min.y - eps)
                continue;
            splitParams(segs[i], segs[j], eps, params[i], params[j]);
        }

    const auto inside = [&](Vec2 p) { return insideLoops(region, p) && keep(p); };
    const double h = 1e-6 * scale;   // distanza dei punti di prova ai due lati di ogni pezzo
    VertexWelder welder(eps * 100.0);
    std::set<std::pair<int, int>> edges;
    bool changed = false;
    for (std::size_t i = 0; i < n; ++i) {
        std::vector<double>& t = params[i];
        t.push_back(0.0);
        t.push_back(1.0);
        std::sort(t.begin(), t.end());
        const Vec2 a = segs[i].a, d = segs[i].b - segs[i].a;
        for (std::size_t k = 0; k + 1 < t.size(); ++k) {
            const Vec2 p = a + d * t[k], q = a + d * t[k + 1];
            if (distance(p, q) <= eps * 10.0)
                continue;
            const Vec2 m = (p + q) / 2.0;
            const Vec2 nrm = leftNormal(q - p);
            const bool boundary = inside(m + nrm * h) != inside(m - nrm * h);
            if (!boundary) {
                if (!segs[i].fromKeep)
                    changed = true;   // un lato della regione sparisce
                continue;
            }
            const int u = welder.index(p), v = welder.index(q);
            if (u == v)
                continue;
            const auto key = std::minmax(u, v);
            const bool fresh = edges.insert(key).second;
            if (segs[i].fromKeep && fresh)
                changed = true;   // il taglio diventa contorno (se non coincide con un lato che c'era)
        }
    }
    // Concatenazione dei lati in contorni chiusi (a ogni vertice arriva un numero pari di lati).
    std::vector<std::vector<std::pair<int, int>>> adjacent(welder.points.size());   // (vertice, lato)
    std::vector<std::pair<int, int>> list(edges.begin(), edges.end());
    for (std::size_t k = 0; k < list.size(); ++k) {
        adjacent[static_cast<std::size_t>(list[k].first)].push_back({list[k].second, static_cast<int>(k)});
        adjacent[static_cast<std::size_t>(list[k].second)].push_back({list[k].first, static_cast<int>(k)});
    }
    std::vector<bool> used(list.size(), false);
    RegionClip result;
    result.changed = changed;
    for (std::size_t k = 0; k < list.size(); ++k) {
        if (used[k])
            continue;
        used[k] = true;
        const int start = list[k].first;
        int current = list[k].second;
        Loop loop{welder.points[static_cast<std::size_t>(start)]};
        bool closed = false;
        for (std::size_t guard = 0; guard <= list.size(); ++guard) {
            if (current == start) {
                closed = true;
                break;
            }
            loop.push_back(welder.points[static_cast<std::size_t>(current)]);
            int next = -1;
            for (auto [other, edge] : adjacent[static_cast<std::size_t>(current)])
                if (!used[static_cast<std::size_t>(edge)]) {
                    used[static_cast<std::size_t>(edge)] = true;
                    next = other;
                    break;
                }
            if (next < 0)
                break;
            current = next;
        }
        if (!closed)
            continue;
        loop = simplify(std::move(loop), eps * 10.0);
        if (loop.size() >= 3 && std::abs(loopArea(loop)) > eps * scale)
            result.loops.push_back(std::move(loop));
    }
    return result;
}

HatchClip clipHatch(const HatchEntity& hatch, const std::function<bool(Vec2)>& keep, const std::vector<Edge>& keepEdges)
{
    HatchClip out;
    for (const auto& loop : hatch.loops)
        for (const PolyVertex& v : loop)
            if (std::abs(v.bulge) > 1e-12)
                out.approximated = true;
    const auto region = hatch.tessellatedLoops();
    if (region.empty()) {
        out.error = "il tratteggio non ha contorni";
        return out;
    }
    const auto clipped = clipRegion(region, keep, keepEdges);
    if (!clipped) {
        out.error = "il tratteggio ha troppi lati";
        return out;
    }
    if (!clipped->changed) {
        out.unchanged = true;
        out.approximated = false;
        return out;
    }
    if (clipped->loops.empty()) {
        out.erased = true;
        return out;
    }
    auto copy = std::make_unique<HatchEntity>(hatch);
    copy->loops.clear();
    for (const Loop& loop : clipped->loops) {
        std::vector<PolyVertex> vertices;
        for (Vec2 p : loop)
            vertices.push_back({p, 0.0});
        copy->loops.push_back(std::move(vertices));
    }
    out.hatch = std::move(copy);
    return out;
}

// --------------------------------------------------------------- divisione

std::vector<std::unique_ptr<Entity>> splitAtPoints(const Entity& e, const std::vector<Vec2>& cuts)
{
    std::vector<std::unique_ptr<Entity>> pieces;
    const double tol = 1e-7 * (1.0 + sizeOf(e.bounds()));

    if (e.type() == EntityType::Circle) {
        const auto& c = static_cast<const CircleEntity&>(e);
        std::vector<double> angles;
        for (Vec2 p : cuts)
            angles.push_back(normalizeAngle(angleOf(p - c.center)));
        std::sort(angles.begin(), angles.end());
        std::vector<double> unique;
        for (double a : angles)
            if (unique.empty() || a - unique.back() > 1e-9)
                unique.push_back(a);
        if (unique.size() > 1 && unique.front() + 2.0 * kPi - unique.back() <= 1e-9)
            unique.pop_back();
        if (unique.size() < 2) {
            pieces.push_back(e.clone());
            return pieces;
        }
        for (std::size_t i = 0; i < unique.size(); ++i) {
            auto arc = std::make_unique<ArcEntity>(c.center, c.radius, unique[i], unique[(i + 1) % unique.size()]);
            arc->copyStyleFrom(e);
            arc->setSpace(e.space());
            pieces.push_back(std::move(arc));
        }
        return pieces;
    }
    if (e.type() != EntityType::Line && e.type() != EntityType::Arc && e.type() != EntityType::Polyline) {
        pieces.push_back(e.clone());
        return pieces;
    }

    std::vector<Vec2> rest = cuts;
    pieces.push_back(e.clone());
    // Polilinea chiusa: il primo taglio la apre (resta una polilinea aperta che parte e finisce lì).
    if (e.type() == EntityType::Polyline && static_cast<const PolylineEntity&>(e).closed) {
        if (rest.empty())
            return pieces;
        auto opened = breakEntity(e, rest.front(), rest.front());
        if (!opened || opened->size() != 1)
            return pieces;
        pieces.clear();
        pieces.push_back(std::move(opened->front()));
        rest.erase(rest.begin());
    }
    for (Vec2 c : rest) {
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            const Entity& piece = *pieces[i];
            if (piece.distanceTo(c) > tol)
                continue;
            const auto ends = endpoints(piece);
            if (ends && (distance(ends->first, c) <= tol || distance(ends->second, c) <= tol))
                break;   // taglio su un estremo: niente da spezzare
            auto parts = breakEntity(piece, c, c);
            if (!parts || parts->size() != 2)
                break;
            pieces[i] = std::move((*parts)[0]);
            pieces.insert(pieces.begin() + static_cast<std::ptrdiff_t>(i) + 1, std::move((*parts)[1]));
            break;
        }
    }
    for (auto& p : pieces) {
        p->copyStyleFrom(e);
        p->setSpace(e.space());
    }
    return pieces;
}

Vec2 midPointOf(const Entity& e)
{
    const auto prims = e.prims();
    double total = 0.0;
    for (const Prim& p : prims)
        total += primLength(p);
    if (prims.empty() || total <= 0.0) {
        if (e.type() == EntityType::Point)
            return static_cast<const PointEntity&>(e).position;
        const BBox b = e.bounds();
        return b.isValid() ? b.center() : Vec2{};
    }
    double left = total / 2.0;
    for (const Prim& p : prims) {
        const double len = primLength(p);
        if (left <= len && len > 0.0)
            return primPointAtFraction(p, left / len);
        left -= len;
    }
    return prims.back().b;
}

BoundaryCut cutWithBoundary(const std::vector<const Entity*>& entities, const Entity& boundary, bool removeInside)
{
    BoundaryCut out;
    const Loop polygon = outlinePolygon(boundary);
    if (polygon.empty())
        return out;
    const std::vector<Loop> area{polygon};
    const auto cutSide = [&](Vec2 p) { return insideLoops(area, p) == removeInside; };
    const auto keepSide = [&](Vec2 p) { return !cutSide(p); };
    const std::vector<Edge> edges = loopEdges(polygon);
    BBox bb;
    for (Vec2 p : polygon)
        bb.expand(p);

    for (const Entity* e : entities) {
        if (!e || e->id() == boundary.id())
            continue;
        const BBox eb = e->bounds();
        if (!eb.isValid())
            continue;
        const bool apart = eb.max.x < bb.min.x || eb.min.x > bb.max.x || eb.max.y < bb.min.y || eb.min.y > bb.max.y;
        if (apart) {   // tutto fuori dal contorno
            if (!removeInside) {
                out.removed.push_back(e->id());
                ++out.erased;
            }
            continue;
        }
        switch (e->type()) {
        case EntityType::Hatch: {
            auto clip = clipHatch(static_cast<const HatchEntity&>(*e), keepSide, edges);
            if (!clip.error.empty()) {
                ++out.untouched;
            } else if (clip.erased) {
                out.removed.push_back(e->id());
                ++out.erased;
            } else if (clip.hatch) {
                out.removed.push_back(e->id());
                out.added.push_back(std::move(clip.hatch));
                out.approximated = out.approximated || clip.approximated;
                ++out.trimmed;
            }
            break;
        }
        case EntityType::Line:
        case EntityType::Arc:
        case EntityType::Circle:
        case EntityType::Polyline: {
            const auto cuts = intersections(*e, boundary);
            if (cuts.empty()) {
                if (cutSide(midPointOf(*e))) {
                    out.removed.push_back(e->id());
                    ++out.erased;
                }
                break;
            }
            auto pieces = splitAtPoints(*e, cuts);
            std::vector<std::unique_ptr<Entity>> kept;
            for (auto& p : pieces)
                if (!cutSide(midPointOf(*p)))
                    kept.push_back(std::move(p));
            if (kept.size() == pieces.size() && pieces.size() == 1)
                break;   // nulla da togliere (toccava il contorno in un punto)
            out.removed.push_back(e->id());
            if (kept.empty()) {
                ++out.erased;
                break;
            }
            for (auto& p : kept) {
                p->setId(0);
                out.added.push_back(std::move(p));
            }
            ++out.trimmed;
            break;
        }
        default: {
            // Testi, blocchi, quote...: si cancellano solo se stanno tutti dalla parte da togliere.
            if (!intersections(*e, boundary).empty()) {
                ++out.untouched;
                break;
            }
            const Vec2 corners[] = {eb.min, eb.max, {eb.min.x, eb.max.y}, {eb.max.x, eb.min.y}};
            bool all = true;
            for (Vec2 c : corners)
                all = all && cutSide(c);
            if (all) {
                out.removed.push_back(e->id());
                ++out.erased;
            } else if (!std::all_of(std::begin(corners), std::end(corners), keepSide)) {
                ++out.untouched;
            }
            break;
        }
        }
    }
    return out;
}

// ------------------------------------------------------- percorsi e serie

double PathPiece::length() const
{
    return arc ? radius * std::abs(sweep) : distance(a, b);
}

Vec2 PathPiece::pointAt(double s) const
{
    const double len = length();
    const double f = len > 0.0 ? std::clamp(s / len, 0.0, 1.0) : 0.0;
    if (!arc)
        return a + (b - a) * f;
    return center + Vec2::polar(radius, start + sweep * f);
}

Vec2 PathPiece::tangentAt(double s) const
{
    if (!arc) {
        const Vec2 d = b - a;
        const double len = d.length();
        return len > 0.0 ? d / len : Vec2{1.0, 0.0};
    }
    const double len = length();
    const double f = len > 0.0 ? std::clamp(s / len, 0.0, 1.0) : 0.0;
    const double angle = start + sweep * f;
    const Vec2 t{-std::sin(angle), std::cos(angle)};
    return sweep >= 0.0 ? t : t * -1.0;
}

std::vector<PathPiece> pathOf(const Entity& e)
{
    switch (e.type()) {
    case EntityType::Line:
    case EntityType::Arc:
    case EntityType::Circle:
    case EntityType::Polyline:
    case EntityType::Spline:
    case EntityType::Ellipse:
        break;
    default:
        return {};
    }
    std::vector<PathPiece> out;
    for (const Prim& p : e.prims()) {
        PathPiece piece;
        if (p.kind == Prim::Kind::Segment) {
            if (distance(p.a, p.b) <= 0.0)
                continue;
            piece.a = p.a;
            piece.b = p.b;
        } else {
            piece.arc = true;
            piece.center = p.center;
            piece.radius = p.radius;
            if (primGoesCcw(p)) {
                piece.start = p.start;
                piece.sweep = p.sweep;
            } else {
                piece.start = p.start + p.sweep;
                piece.sweep = -p.sweep;
            }
            piece.a = piece.pointAt(0.0);
            piece.b = piece.pointAt(piece.length());
        }
        out.push_back(piece);
    }
    return out;
}

bool pathIsClosed(const Entity& e)
{
    switch (e.type()) {
    case EntityType::Circle:
        return true;
    case EntityType::Polyline:
        return static_cast<const PolylineEntity&>(e).closed;
    case EntityType::Spline:
        return static_cast<const SplineEntity&>(e).closed;
    case EntityType::Ellipse:
        return static_cast<const EllipseEntity&>(e).isFull();
    default:
        return false;
    }
}

double pathLength(const std::vector<PathPiece>& path)
{
    double total = 0.0;
    for (const PathPiece& p : path)
        total += p.length();
    return total;
}

std::pair<Vec2, Vec2> pathPointAt(const std::vector<PathPiece>& path, double s)
{
    if (path.empty())
        return {{}, {1.0, 0.0}};
    double left = std::max(0.0, s);
    for (const PathPiece& p : path) {
        const double len = p.length();
        if (left <= len)
            return {p.pointAt(left), p.tangentAt(left)};
        left -= len;
    }
    const PathPiece& last = path.back();
    return {last.pointAt(last.length()), last.tangentAt(last.length())};
}

std::vector<Affine> arrayPlacements(const ArraySpec& spec)
{
    std::vector<Affine> out;
    switch (spec.kind) {
    case ArraySpec::Kind::Rectangular: {
        if (spec.rows < 1 || spec.columns < 1 || static_cast<long long>(spec.rows) * spec.columns > kMaxArrayItems)
            return {};
        for (int r = 0; r < spec.rows; ++r)
            for (int c = 0; c < spec.columns; ++c)
                out.push_back(Affine::translation({c * spec.columnGap, r * spec.rowGap}));
        return out;
    }
    case ArraySpec::Kind::Polar: {
        if (spec.count < 2 || spec.count > kMaxArrayItems || std::abs(spec.fillAngle) < 1e-9
            || std::abs(spec.fillAngle) > 360.0 + 1e-9)
            return {};
        // Con 360° gli elementi si distribuiscono su tutto il giro (l'ultimo non coincide col primo).
        const bool full = std::abs(std::abs(spec.fillAngle) - 360.0) < 1e-9;
        const double step = degToRad(spec.fillAngle) / (full ? spec.count : spec.count - 1);
        for (int i = 0; i < spec.count; ++i)
            out.push_back(Affine::rotation(spec.center, step * i));
        return out;
    }
    case ArraySpec::Kind::Path: {
        const double total = pathLength(spec.path);
        if (spec.path.empty() || total <= 0.0)
            return {};
        std::vector<double> stations;
        if (spec.bySpacing) {
            if (!(spec.spacing > 0.0) || total / spec.spacing > kMaxArrayItems)
                return {};
            for (int i = 0; i * spec.spacing <= total * (1.0 + 1e-12); ++i) {
                // Percorso chiuso: l'ultimo elemento non va sopra il primo.
                if (spec.pathClosed && i > 0 && std::abs(i * spec.spacing - total) < 1e-9 * total)
                    break;
                stations.push_back(i * spec.spacing);
            }
        } else {
            if (spec.count < 1 || spec.count > kMaxArrayItems)
                return {};
            const int gaps = spec.pathClosed ? spec.count : std::max(1, spec.count - 1);
            for (int i = 0; i < spec.count; ++i)
                stations.push_back(spec.count == 1 ? 0.0 : total * i / gaps);
        }
        const double startAngle = angleOf(pathPointAt(spec.path, 0.0).second);
        for (double s : stations) {
            const auto [p, t] = pathPointAt(spec.path, s);
            Affine place = Affine::translation(p - spec.base);
            if (spec.align)
                place = Affine::rotation(p, angleOf(t) - startAngle) * place;
            out.push_back(place);
        }
        return out;
    }
    }
    return out;
}

Affine inverseOf(const Affine& t)
{
    const double det = t.determinant();
    if (std::abs(det) < 1e-300)
        return {};
    Affine r;
    // Matrice [m11 m21; m12 m22] (colonne = immagini degli assi).
    r.m11 = t.m22 / det;
    r.m21 = -t.m21 / det;
    r.m12 = -t.m12 / det;
    r.m22 = t.m11 / det;
    r.dx = -(r.m11 * t.dx + r.m21 * t.dy);
    r.dy = -(r.m12 * t.dx + r.m22 * t.dy);
    return r;
}

std::vector<Affine> arrayCopyTransforms(const ArraySpec& spec)
{
    const auto places = arrayPlacements(spec);
    std::vector<Affine> out;
    if (places.empty())
        return out;
    const Affine back = inverseOf(places.front());
    for (std::size_t i = 1; i < places.size(); ++i)
        out.push_back(places[i] * back);
    return out;
}

void moveArraySpec(ArraySpec& spec, Vec2 delta)
{
    spec.anchor = spec.anchor + delta;
    spec.center = spec.center + delta;
    spec.base = spec.base + delta;
    for (PathPiece& p : spec.path) {
        p.a = p.a + delta;
        p.b = p.b + delta;
        p.center = p.center + delta;
    }
}

std::string arraySpecText(const ArraySpec& s)
{
    std::string out = "versione=1";
    const auto put = [&out](const std::string& key, const std::string& value) { out += ";" + key + "=" + value; };
    const auto point = [](Vec2 p) { return number(p.x) + "," + number(p.y); };
    switch (s.kind) {
    case ArraySpec::Kind::Rectangular:
        put("tipo", "R");
        put("righe", std::to_string(s.rows));
        put("colonne", std::to_string(s.columns));
        put("dr", number(s.rowGap));
        put("dc", number(s.columnGap));
        break;
    case ArraySpec::Kind::Polar:
        put("tipo", "P");
        put("n", std::to_string(s.count));
        put("angolo", number(s.fillAngle));
        put("centro", point(s.center));
        break;
    case ArraySpec::Kind::Path: {
        put("tipo", "T");
        put("n", std::to_string(s.count));
        put("passo", number(s.spacing));
        put("modo", s.bySpacing ? "D" : "N");
        put("allinea", s.align ? "1" : "0");
        put("chiuso", s.pathClosed ? "1" : "0");
        put("base", point(s.base));
        std::string path;
        for (const PathPiece& p : s.path) {
            if (!path.empty())
                path += "|";
            if (p.arc)
                path += "A," + point(p.center) + "," + number(p.radius) + "," + number(p.start) + "," + number(p.sweep);
            else
                path += "S," + point(p.a) + "," + point(p.b);
        }
        put("percorso", path);
        break;
    }
    }
    put("sorgenti", std::to_string(s.sources));
    put("ancora", point(s.anchor));
    return out;
}

std::optional<ArraySpec> parseArraySpec(const std::string& text)
{
    if (text.size() > 4'000'000)
        return std::nullopt;
    std::map<std::string, std::string> values;
    for (const std::string& part : splitText(text, ';')) {
        const auto eq = part.find('=');
        if (eq != std::string::npos)
            values[part.substr(0, eq)] = part.substr(eq + 1);
    }
    const auto integer = [&values](const std::string& key, int lo, int hi) -> std::optional<int> {
        const auto v = parseNumber(values[key]);
        if (!v || *v < lo || *v > hi || std::floor(*v) != *v)
            return std::nullopt;
        return static_cast<int>(*v);
    };
    const auto point = [&values](const std::string& key) -> std::optional<Vec2> {
        const auto v = parseNumbers(values[key], 2);
        if (!v)
            return std::nullopt;
        return Vec2{(*v)[0], (*v)[1]};
    };
    ArraySpec s;
    const auto sources = integer("sorgenti", 1, 1'000'000);
    const auto anchor = point("ancora");
    if (!sources || !anchor)
        return std::nullopt;
    s.sources = *sources;
    s.anchor = *anchor;
    const std::string kind = values["tipo"];
    if (kind == "R") {
        const auto rows = integer("righe", 1, kMaxArrayItems), cols = integer("colonne", 1, kMaxArrayItems);
        const auto dr = parseNumber(values["dr"]), dc = parseNumber(values["dc"]);
        if (!rows || !cols || !dr || !dc)
            return std::nullopt;
        s.kind = ArraySpec::Kind::Rectangular;
        s.rows = *rows;
        s.columns = *cols;
        s.rowGap = *dr;
        s.columnGap = *dc;
    } else if (kind == "P") {
        const auto n = integer("n", 2, kMaxArrayItems);
        const auto angle = parseNumber(values["angolo"]);
        const auto center = point("centro");
        if (!n || !angle || !center)
            return std::nullopt;
        s.kind = ArraySpec::Kind::Polar;
        s.count = *n;
        s.fillAngle = *angle;
        s.center = *center;
    } else if (kind == "T") {
        const auto n = integer("n", 1, kMaxArrayItems);
        const auto spacing = parseNumber(values["passo"]);
        const auto base = point("base");
        if (!n || !spacing || !base)
            return std::nullopt;
        s.kind = ArraySpec::Kind::Path;
        s.count = *n;
        s.spacing = *spacing;
        s.bySpacing = values["modo"] == "D";
        s.align = values["allinea"] != "0";
        s.pathClosed = values["chiuso"] == "1";
        s.base = *base;
        for (const std::string& piece : splitText(values["percorso"], '|')) {
            if (piece.size() < 2)
                return std::nullopt;
            PathPiece p;
            if (piece.rfind("S,", 0) == 0) {
                const auto v = parseNumbers(piece.substr(2), 4);
                if (!v)
                    return std::nullopt;
                p.a = {(*v)[0], (*v)[1]};
                p.b = {(*v)[2], (*v)[3]};
            } else if (piece.rfind("A,", 0) == 0) {
                const auto v = parseNumbers(piece.substr(2), 5);
                if (!v || (*v)[2] <= 0.0 || std::abs((*v)[4]) > 2.0 * kPi + 1e-9)
                    return std::nullopt;
                p.arc = true;
                p.center = {(*v)[0], (*v)[1]};
                p.radius = (*v)[2];
                p.start = (*v)[3];
                p.sweep = (*v)[4];
                p.a = p.pointAt(0.0);
                p.b = p.pointAt(p.length());
            } else {
                return std::nullopt;
            }
            s.path.push_back(p);
        }
        if (s.path.empty())
            return std::nullopt;
    } else {
        return std::nullopt;
    }
    return s;
}

std::string arrayDescription(const ArraySpec& s)
{
    switch (s.kind) {
    case ArraySpec::Kind::Rectangular:
        return "Serie rettangolare " + std::to_string(s.rows) + " x " + std::to_string(s.columns);
    case ArraySpec::Kind::Polar:
        return "Serie polare di " + std::to_string(s.count) + " elementi";
    case ArraySpec::Kind::Path:
        return "Serie lungo un percorso";
    }
    return "Serie";
}

} // namespace cartesio
