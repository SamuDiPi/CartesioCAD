#include "core/DimensionTools.h"

#include "core/Entity.h"
#include "core/Geometry.h"

#include <algorithm>
#include <cmath>

namespace cartesio::quote {

namespace {

// Unisce gli intervalli tolti [da, a] e restituisce quelli che restano dentro [0, length].
std::vector<std::pair<double, double>> remaining(std::vector<std::pair<double, double>> cuts, double length)
{
    std::sort(cuts.begin(), cuts.end());
    std::vector<std::pair<double, double>> kept;
    double from = 0.0;
    for (const auto& [a, b] : cuts) {
        if (a > from)
            kept.emplace_back(from, std::min(a, length));
        from = std::max(from, b);
        if (from >= length)
            break;
    }
    if (from < length)
        kept.emplace_back(from, length);
    // I pezzi rimasti più corti di un millesimo della lunghezza non si disegnano.
    std::erase_if(kept, [length](const auto& k) { return k.second - k.first <= length * 1e-9; });
    return kept;
}

} // namespace

std::vector<std::pair<Vec2, Vec2>> cutSegment(Vec2 a, Vec2 b, const std::vector<Vec2>& points, double gap,
                                              double tolerance)
{
    const double len = distance(a, b);
    if (points.empty() || !(gap > 0.0) || len <= 0.0)
        return {{a, b}};
    const Vec2 u = (b - a) / len;
    std::vector<std::pair<double, double>> cuts;
    for (Vec2 p : points) {
        const double t = (p - a).dot(u);
        if (std::abs(cross(u, p - a)) > tolerance || t < -tolerance || t > len + tolerance)
            continue;   // il punto non è sul segmento
        cuts.emplace_back(t - gap / 2.0, t + gap / 2.0);
    }
    if (cuts.empty())
        return {{a, b}};
    std::vector<std::pair<Vec2, Vec2>> out;
    for (const auto& [from, to] : remaining(std::move(cuts), len))
        out.emplace_back(a + u * from, a + u * to);
    return out;
}

std::vector<std::pair<double, double>> cutArc(Vec2 center, double radius, double start, double sweep,
                                              const std::vector<Vec2>& points, double gap, double tolerance)
{
    if (points.empty() || !(gap > 0.0) || radius <= 0.0 || sweep <= 0.0)
        return {{start, sweep}};
    const double length = radius * sweep;
    std::vector<std::pair<double, double>> cuts;
    for (Vec2 p : points) {
        if (std::abs(distance(p, center) - radius) > tolerance)
            continue;
        double at = normalizeAngle(angleOf(p - center) - start);
        if (at > sweep + tolerance / radius) {
            if (2.0 * kPi - at <= tolerance / radius)
                at -= 2.0 * kPi;   // appena prima dell'inizio
            else
                continue;
        }
        const double s = at * radius;
        cuts.emplace_back(s - gap / 2.0, s + gap / 2.0);
    }
    if (cuts.empty())
        return {{start, sweep}};
    std::vector<std::pair<double, double>> out;
    for (const auto& [from, to] : remaining(std::move(cuts), length))
        out.emplace_back(start + from / radius, (to - from) / radius);
    return out;
}

std::vector<double> evenOffsets(const std::vector<double>& offsets, double step)
{
    std::vector<std::size_t> above, below;
    for (std::size_t i = 0; i < offsets.size(); ++i)
        (offsets[i] >= 0.0 ? above : below).push_back(i);
    const auto byDistance = [&](std::size_t i, std::size_t j) { return std::abs(offsets[i]) < std::abs(offsets[j]); };
    std::stable_sort(above.begin(), above.end(), byDistance);
    std::stable_sort(below.begin(), below.end(), byDistance);
    std::vector<double> out(offsets.size(), 0.0);
    for (std::size_t k = 0; k < above.size(); ++k)
        out[above[k]] = step * static_cast<double>(k + 1);
    for (std::size_t k = 0; k < below.size(); ++k)
        out[below[k]] = -step * static_cast<double>(k + 1);
    return out;
}

namespace {

bool linearKind(const DimensionEntity& d)
{
    return d.kind == DimensionEntity::Linear || d.kind == DimensionEntity::Aligned;
}

// Direzione della linea di quota (versore).
Vec2 lineDirection(const DimensionEntity& d)
{
    if (d.kind == DimensionEntity::Aligned && distance(d.p1, d.p2) > 0.0)
        return (d.p2 - d.p1) / distance(d.p1, d.p2);
    return Vec2::polar(1.0, d.rotation);
}

} // namespace

std::vector<bool> spaceDimensions(const DimensionEntity& base, const std::vector<DimensionEntity*>& dims, double step)
{
    std::vector<bool> moved(dims.size(), false);
    if (!linearKind(base))
        return moved;
    const Vec2 u = lineDirection(base);
    Vec2 n{-u.y, u.x};
    // Normale verso la linea di quota della base, lontano dai punti quotati: le quote da quella parte vanno avanti.
    if ((base.dimLine - base.p1).dot(n) < 0.0)
        n = n * -1.0;
    const double baseLine = base.dimensionLineEnds().first.dot(n);
    std::vector<std::size_t> which;
    std::vector<double> offsets;
    for (std::size_t i = 0; i < dims.size(); ++i) {
        const DimensionEntity* d = dims[i];
        if (!d || d == &base || !linearKind(*d) || std::abs(cross(u, lineDirection(*d))) > 1e-6)
            continue;
        which.push_back(i);
        offsets.push_back(d->dimensionLineEnds().first.dot(n) - baseLine);
    }
    const auto target = evenOffsets(offsets, step);
    for (std::size_t k = 0; k < which.size(); ++k) {
        DimensionEntity& d = *dims[which[k]];
        const Vec2 shift = n * (target[k] - offsets[k]);
        d.dimLine = d.dimLine + shift;
        d.textPos = d.textPos + shift;   // il testo spostato a mano segue la sua linea
        moved[which[k]] = true;
    }
    return moved;
}

double fractionAlong(Vec2 q1, Vec2 q2, Vec2 p)
{
    const double len2 = (q2 - q1).dot(q2 - q1);
    if (len2 <= 0.0)
        return 0.5;
    return std::clamp((p - q1).dot(q2 - q1) / len2, 0.0, 1.0);
}

std::vector<Vec2> jogPolyline(Vec2 q1, Vec2 q2, double t, double h)
{
    const double len = distance(q1, q2);
    if (!(h > 0.0) || len <= h * 1.05)
        return {};
    const Vec2 u = (q2 - q1) / len;
    const Vec2 n{-u.y, u.x};
    // Il simbolo intero sta sulla linea: il centro non arriva più vicino di h/2 agli estremi.
    const double at = std::clamp(t * len, h / 2.0, len - h / 2.0);
    const Vec2 c = q1 + u * at;
    // Salita a 45 gradi, tratto trasversale, risalita a 45 gradi fino alla linea.
    return {q1, c - u * (h / 2.0), c + n * (h / 2.0), c - n * (h / 2.0), c + u * (h / 2.0), q2};
}

std::optional<ArcSpan> arcSpanOf(const Prim& p)
{
    if (p.kind != Prim::Kind::Arc || p.radius <= 0.0 || p.sweep <= 0.0 || p.sweep >= 2.0 * kPi - 1e-12)
        return std::nullopt;   // segmenti e cerchi interi non hanno estremi da quotare
    return ArcSpan{p.center, p.radius, p.start, p.sweep};
}

std::optional<ArcSpan> nearestArc(const std::vector<Prim>& prims, Vec2 p, double maxDistance)
{
    std::optional<ArcSpan> best;
    double bestDistance = std::numeric_limits<double>::infinity();
    for (const Prim& prim : prims) {
        double d = 0.0;
        if (prim.kind == Prim::Kind::Segment) {
            const Vec2 ab = prim.b - prim.a;
            const double len2 = ab.dot(ab);
            const double t = len2 > 0.0 ? std::clamp((p - prim.a).dot(ab) / len2, 0.0, 1.0) : 0.0;
            d = distance(p, prim.a + ab * t);
        } else if (prim.containsAngle(angleOf(p - prim.center))) {
            d = std::abs(distance(p, prim.center) - prim.radius);
        } else {
            d = std::min(distance(p, prim.pointAt(prim.start)), distance(p, prim.pointAt(prim.start + prim.sweep)));
        }
        if (d < bestDistance) {
            bestDistance = d;
            best = arcSpanOf(prim);   // nullopt se il più vicino è un segmento
        }
    }
    return bestDistance <= maxDistance ? best : std::nullopt;
}

std::vector<Vec2> crossingPoints(const DimensionEntity& dim, const std::vector<const Entity*>& others)
{
    // La quota senza interruzioni e senza il blocco letto dal file: le sue linee come sono calcolate.
    DimensionEntity plain = dim;
    plain.breakPoints.clear();
    plain.block.reset();
    plain.blockName.clear();
    std::vector<std::unique_ptr<Entity>> parts;
    for (auto& part : plain.geometry())
        if (part->type() == EntityType::Line || part->type() == EntityType::Arc)
            parts.push_back(std::move(part));

    std::vector<Vec2> points;
    for (const Entity* other : others) {
        if (!other || other == &dim || (dim.id() != 0 && other->id() == dim.id()))
            continue;
        switch (other->type()) {
        case EntityType::Dimension:
        case EntityType::Text:
        case EntityType::MText:
        case EntityType::Hatch:
        case EntityType::Point:
        case EntityType::Image:
        case EntityType::Viewport:
        case EntityType::Wipeout:
            continue;   // non interrompono la quota
        default:
            break;
        }
        for (const auto& part : parts)
            for (Vec2 x : intersections(*part, *other)) {
                const bool duplicate = std::any_of(points.begin(), points.end(),
                                                   [&](Vec2 y) { return distance(x, y) <= 1e-9 * (1.0 + x.length()); });
                if (!duplicate)
                    points.push_back(x);
            }
    }
    return points;
}

double defaultBreakSize(double textHeight)
{
    return textHeight > 0.0 ? 1.5 * textHeight : 3.75;
}

} // namespace cartesio::quote
