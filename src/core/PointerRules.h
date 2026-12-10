#pragma once

// Regole del puntatore nell'area di disegno, in pixel dello schermo: quando un clic diventa un trascinamento e
// quando un trascinamento è una finestra rettangolare invece di un lazo. Senza Qt, così si provano da sole.

#include <algorithm>
#include <cmath>
#include <vector>

namespace cartesio::pointer {

struct Px {
    double x = 0.0, y = 0.0;
};

// Un clic fatto in fretta sposta il mouse di qualche pixel: finché resta entro kClickSlop è un clic.
inline constexpr double kClickSlop = 12.0;
// Oltre kClickSlop è un trascinamento solo se è voluto: tasto tenuto premuto almeno kHoldMs, oppure tratto lungo.
inline constexpr double kLongStroke = 24.0;
inline constexpr long long kHoldMs = 250;

inline bool isDrag(double movedPx, long long heldMs)
{
    return movedPx > kClickSlop && (heldMs >= kHoldMs || movedPx > kLongStroke);
}

// Trascinamento quasi diritto da un punto all'altro: vale come i due angoli di una finestra rettangolare.
// È "diritto" se nessun punto si allontana dalla retta fra il primo e l'ultimo più di 10 pixel o del 15% della
// sua lunghezza, e se il tratto non torna indietro oltre i due estremi.
inline bool strokeIsStraight(const std::vector<Px>& stroke)
{
    if (stroke.size() < 3)
        return true;
    const Px a = stroke.front(), b = stroke.back();
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double length = std::hypot(dx, dy);
    if (length < 1.0)
        return false;   // partito e tornato allo stesso punto: un anello
    const double allowed = std::max(10.0, 0.15 * length);
    for (const Px& p : stroke) {
        const double across = std::abs((p.x - a.x) * dy - (p.y - a.y) * dx) / length;
        const double along = ((p.x - a.x) * dx + (p.y - a.y) * dy) / length;
        if (across > allowed || along < -allowed || along > length + allowed)
            return false;
    }
    return true;
}

// Zoom: scatti di rotellina di un evento. I mouse e i touchpad di Windows mandano l'angolo (120 = uno scatto, i
// touchpad anche frazioni); altri touchpad mandano solo i pixel di scorrimento. Mai più di 8 scatti per evento: un
// gesto brusco non deve far saltare la vista.
inline constexpr double kPixelsPerNotch = 80.0;

inline double wheelSteps(int angleDeltaY, int pixelDeltaY)
{
    const double steps = angleDeltaY != 0 ? angleDeltaY / 120.0 : pixelDeltaY / kPixelsPerNotch;
    return std::clamp(steps, -8.0, 8.0);
}

// Pizzico sul touchpad: il gesto dà la variazione di scala (0,05 = 5% più grande); limitata per evento.
inline double pinchFactor(double delta)
{
    return 1.0 + std::clamp(delta, -0.5, 0.5);
}

} // namespace cartesio::pointer
