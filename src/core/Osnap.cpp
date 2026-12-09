#include "core/Osnap.h"

#include "core/Prim.h"

#include <algorithm>
#include <cmath>

namespace cartesio {

int snapBit(SnapKind kind)
{
    switch (kind) {
    case SnapKind::Endpoint: return Osnap::Endpoint;
    case SnapKind::Midpoint: return Osnap::Midpoint;
    case SnapKind::Center: return Osnap::Center;
    case SnapKind::Quadrant: return Osnap::Quadrant;
    case SnapKind::Node: return Osnap::Node;
    case SnapKind::Insertion: return Osnap::Insertion;
    case SnapKind::Intersection: return Osnap::Intersection;
    case SnapKind::Perpendicular: return Osnap::Perpendicular;
    case SnapKind::Tangent: return Osnap::Tangent;
    case SnapKind::Nearest: return Osnap::Nearest;
    }
    return 0;
}

namespace {

// Gli snap geometrici (intersezione, perpendicolare...) lavorano sulle linee vere degli oggetti:
// testi, tratteggi e finestre non hanno linee su cui agganciarsi.
bool hasSnapGeometry(const Entity& e)
{
    switch (e.type()) {
    case EntityType::Text:
    case EntityType::MText:
    case EntityType::Hatch:
    case EntityType::AttDef:
    case EntityType::Viewport:
        return false;
    default:
        return true;
    }
}

Vec2 nearestOnPrim(const Prim& p, Vec2 c)
{
    if (p.kind == Prim::Kind::Segment) {
        const Vec2 d = p.b - p.a;
        const double len2 = d.dot(d);
        if (len2 <= 0.0)
            return p.a;
        const double t = std::clamp((c - p.a).dot(d) / len2, 0.0, 1.0);
        return p.a + d * t;
    }
    if (distance(c, p.center) > 0.0) {
        const double angle = angleOf(c - p.center);
        if (p.containsAngle(angle))
            return p.pointAt(angle);
    }
    return distance(c, p.a) <= distance(c, p.b) ? p.a : p.b;
}

// Piedi delle perpendicolari da `base` (sul tratto, non sul suo prolungamento).
void perpendicularFeet(const Prim& p, Vec2 base, std::vector<Vec2>& out)
{
    if (p.kind == Prim::Kind::Segment) {
        const Vec2 d = p.b - p.a;
        const double len2 = d.dot(d);
        if (len2 <= 0.0)
            return;
        const double t = (base - p.a).dot(d) / len2;
        if (t >= -1e-9 && t <= 1.0 + 1e-9)
            out.push_back(p.a + d * t);
        return;
    }
    if (distance(base, p.center) <= 1e-12)
        return;
    const double angle = angleOf(base - p.center);
    for (double a : {angle, angle + kPi})
        if (p.containsAngle(a))
            out.push_back(p.pointAt(a));
}

// Punti di tangenza da `base` su un arco o un cerchio.
void tangentPoints(const Prim& p, Vec2 base, std::vector<Vec2>& out)
{
    if (p.kind != Prim::Kind::Arc)
        return;
    const double d = distance(base, p.center);
    if (d <= p.radius * (1.0 + 1e-9))
        return;
    const double phi = angleOf(base - p.center);
    const double alpha = std::acos(p.radius / d);
    for (double a : {phi + alpha, phi - alpha})
        if (p.containsAngle(a))
            out.push_back(p.pointAt(a));
}

// Tratti al massimo fra cui cercare intersezioni, perpendicolari e tangenti (i più vicini al cursore).
constexpr std::size_t kMaxSnapPrims = 256;

// Ordine fra snap alla stessa distanza: prima i punti propri dell'oggetto, poi quelli costruiti.
int snapRank(SnapKind kind)
{
    switch (kind) {
    case SnapKind::Endpoint: return 0;
    case SnapKind::Intersection: return 1;
    case SnapKind::Midpoint: return 2;
    case SnapKind::Center: return 3;
    case SnapKind::Node: return 4;
    case SnapKind::Quadrant: return 5;
    case SnapKind::Insertion: return 6;
    case SnapKind::Perpendicular: return 7;
    case SnapKind::Tangent: return 8;
    case SnapKind::Nearest: return 9;
    }
    return 9;
}

} // namespace

std::vector<SnapPoint> findSnaps(const std::vector<const Entity*>& nearby, Vec2 cursor, double radius, int mode,
                                 std::optional<Vec2> base)
{
    struct Found {
        SnapPoint point;
        double d;
    };
    std::vector<Found> found;
    const auto consider = [&](Vec2 p, SnapKind kind) {
        const double d = distance(p, cursor);
        if (d <= radius)
            found.push_back({SnapPoint{p, kind}, d});
    };

    std::vector<SnapPoint> points;
    for (const Entity* e : nearby) {
        points.clear();
        e->snapPointsNear(cursor, radius, points);
        for (const SnapPoint& sp : points)
            if (mode & snapBit(sp.kind))
                consider(sp.position, sp.kind);
    }

    constexpr int geometric = Osnap::Intersection | Osnap::Perpendicular | Osnap::Tangent | Osnap::Nearest;
    if (mode & geometric) {
        // Solo i tratti che passano vicino al cursore.
        struct Near {
            Prim prim;
            std::size_t owner;
        };
        std::vector<Near> prims;
        for (std::size_t i = 0; i < nearby.size(); ++i) {
            if (!hasSnapGeometry(*nearby[i]))
                continue;
            std::vector<Prim> near;
            nearby[i]->primsNear(cursor, radius, near);
            for (const Prim& p : near)
                prims.push_back({p, i});
        }
        // A zoom lontano nell'apertura entrano migliaia di tratti e le coppie da provare crescono col quadrato:
        // si tengono i più vicini al cursore, che sono quelli che contano per lo snap.
        if (prims.size() > kMaxSnapPrims) {
            std::vector<std::pair<double, std::size_t>> byDistance;
            byDistance.reserve(prims.size());
            for (std::size_t i = 0; i < prims.size(); ++i)
                byDistance.emplace_back(distance(nearestOnPrim(prims[i].prim, cursor), cursor), i);
            std::nth_element(byDistance.begin(), byDistance.begin() + kMaxSnapPrims, byDistance.end());
            std::vector<Near> kept;
            kept.reserve(kMaxSnapPrims);
            for (std::size_t i = 0; i < kMaxSnapPrims; ++i)
                kept.push_back(prims[byDistance[i].second]);
            prims = std::move(kept);
        }

        if (mode & Osnap::Intersection) {
            for (std::size_t i = 0; i < prims.size(); ++i)
                for (std::size_t j = i + 1; j < prims.size(); ++j)
                    if (prims[i].owner != prims[j].owner)
                        for (Vec2 p : primIntersections(prims[i].prim, prims[j].prim))
                            consider(p, SnapKind::Intersection);
        }
        if (base) {
            std::vector<Vec2> feet;
            for (const Near& n : prims) {
                feet.clear();
                if (mode & Osnap::Perpendicular) {
                    perpendicularFeet(n.prim, *base, feet);
                    for (Vec2 p : feet)
                        if (distance(p, *base) > 1e-9)
                            consider(p, SnapKind::Perpendicular);
                }
                feet.clear();
                if (mode & Osnap::Tangent) {
                    tangentPoints(n.prim, *base, feet);
                    for (Vec2 p : feet)
                        consider(p, SnapKind::Tangent);
                }
            }
        }
        // Vicino: il punto dell'oggetto più vicino al cursore, solo se non c'è altro.
        if (found.empty() && (mode & Osnap::Nearest)) {
            std::optional<Found> nearest;
            for (const Near& n : prims) {
                const Vec2 p = nearestOnPrim(n.prim, cursor);
                const double d = distance(p, cursor);
                if (d <= radius && (!nearest || d <= nearest->d))
                    nearest = Found{SnapPoint{p, SnapKind::Nearest}, d};
            }
            if (nearest)
                found.push_back(*nearest);
        }
    }

    std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) {
        if (a.d != b.d)
            return a.d < b.d;
        return snapRank(a.point.kind) < snapRank(b.point.kind);
    });
    // Lo stesso punto dato da due oggetti (un vertice comune) conta una volta: dopo l'ordinamento sono vicini.
    std::vector<SnapPoint> result;
    result.reserve(found.size());
    for (const Found& f : found) {
        const Vec2 p = f.point.position;
        if (!result.empty() && result.back().kind == f.point.kind
            && distance(result.back().position, p) <= 1e-9 * (1.0 + std::abs(p.x) + std::abs(p.y)))
            continue;
        result.push_back(f.point);
    }
    return result;
}

std::optional<SnapPoint> chooseSnap(const std::vector<SnapPoint>& candidates, Vec2 cursor, double tie,
                                    const std::optional<SnapPoint>& held, double hold)
{
    if (candidates.empty())
        return std::nullopt;
    // Fra i punti quasi alla stessa distanza del più vicino (entro `tie`) vince il tipo più preciso.
    const double nearest = distance(candidates.front().position, cursor);
    const SnapPoint* best = &candidates.front();
    for (const SnapPoint& c : candidates) {
        if (distance(c.position, cursor) > nearest + tie)
            break;   // sono in ordine di distanza
        if (snapRank(c.kind) < snapRank(best->kind))
            best = &c;
    }
    // Lo snap già mostrato resta finché un altro non è più vicino di `hold`: il marcatore non salta avanti e
    // indietro fra due punti vicini. Vicino segue il cursore e non si tiene.
    if (held && held->kind != SnapKind::Nearest && hold > 0.0)
        for (const SnapPoint& c : candidates)
            if (c.kind == held->kind && distance(c.position, held->position) <= 1e-9 * (1.0 + std::abs(c.position.x) + std::abs(c.position.y))) {
                if (distance(best->position, cursor) >= distance(c.position, cursor) - hold)
                    return c;
                break;
            }
    return *best;
}

std::optional<SnapPoint> findSnap(const std::vector<const Entity*>& nearby, Vec2 cursor, double radius, int mode,
                                  std::optional<Vec2> base)
{
    return chooseSnap(findSnaps(nearby, cursor, radius, mode, base), cursor);
}

} // namespace cartesio
