// Geometria degli strumenti delle quote: spaziatura uniforme, interruzioni dove altri oggetti attraversano
// la quota, simbolo a zig-zag sulla linea di quota, quota della lunghezza di un arco. Funzioni pure, senza Qt.
#pragma once

#include "core/Prim.h"
#include "core/Vec2.h"

#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace cartesio {

class DimensionEntity;
class Entity;

namespace quote {

// Tratti che restano del segmento a-b dopo un taglio largo `gap` centrato in ogni punto che cade sul segmento
// (entro `tolerance`). Senza punti o con gap <= 0: il segmento intero.
std::vector<std::pair<Vec2, Vec2>> cutSegment(Vec2 a, Vec2 b, const std::vector<Vec2>& points, double gap,
                                              double tolerance = 1e-6);

// Pezzi (angolo iniziale, ampiezza antioraria) che restano dell'arco dopo i tagli: la larghezza del taglio è
// misurata lungo l'arco.
std::vector<std::pair<double, double>> cutArc(Vec2 center, double radius, double start, double sweep,
                                              const std::vector<Vec2>& points, double gap,
                                              double tolerance = 1e-6);

// Spaziatura uniforme: `offsets` sono le distanze con segno delle linee di quota da quella di base.
// Restituisce le nuove distanze: dallo stesso lato, nello stesso ordine di vicinanza, a passo `step`
// (la più vicina a step, la successiva a 2*step...). Con step = 0 tutte sulla base (allineate).
// Le quote che stavano sulla base (distanza 0) vanno dal lato positivo.
std::vector<double> evenOffsets(const std::vector<double>& offsets, double step);

// Spaziatura applicata alle quote: le lineari e allineate parallele a `base` spostano la linea di quota (con il
// testo) secondo evenOffsets, con il lato positivo verso la linea di quota della base (via dai punti quotati). Le altre restano come sono e valgono false nel risultato.
std::vector<bool> spaceDimensions(const DimensionEntity& base, const std::vector<DimensionEntity*>& dims, double step);

// Simbolo a zig-zag sulla linea di quota q1-q2, centrato alla frazione t (0..1) della linea e alto h:
// polilinea da q1 a q2 con i due denti a 45 gradi (vuota se la linea è troppo corta per il simbolo).
std::vector<Vec2> jogPolyline(Vec2 q1, Vec2 q2, double t, double h);

// Frazione della linea q1-q2 più vicina al punto p, limitata a [0, 1].
double fractionAlong(Vec2 q1, Vec2 q2, Vec2 p);

// Arco da quotare: centro, raggio, estremi in senso antiorario (da `start` a `end`) e ampiezza.
struct ArcSpan {
    Vec2 center;
    double radius = 0.0;
    double start = 0.0;   // angolo iniziale (radianti)
    double sweep = 0.0;   // ampiezza antioraria > 0
    Vec2 startPoint() const { return center + Vec2::polar(radius, start); }
    Vec2 endPoint() const { return center + Vec2::polar(radius, start + sweep); }
    double length() const { return radius * sweep; }
};

// Arco di un primitivo (arco di un ARC o tratto curvo di una polilinea); nullopt per i segmenti.
std::optional<ArcSpan> arcSpanOf(const Prim& p);

// Arco più vicino al punto p fra i primitivi dati (es. i tratti di una polilinea), purché nessun segmento sia più
// vicino e la distanza non superi maxDistance: nullopt se si è indicato un tratto diritto o nessun arco.
std::optional<ArcSpan> nearestArc(const std::vector<Prim>& prims, Vec2 p,
                                  double maxDistance = std::numeric_limits<double>::infinity());

// Punti dove gli altri oggetti attraversano le linee di estensione e la linea di quota di `dim` (non il testo
// né le frecce). Le altre quote non contano: si interromperebbero a vicenda, e il risultato dipenderebbe
// dall'ordine.
std::vector<Vec2> crossingPoints(const DimensionEntity& dim, const std::vector<const Entity*>& others);

// Ampiezza delle interruzioni proposta per uno stile: una volta e mezza l'altezza del testo.
double defaultBreakSize(double textHeight);

} // namespace quote
} // namespace cartesio
