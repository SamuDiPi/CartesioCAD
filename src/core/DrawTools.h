#pragma once

// Costruzioni geometriche dei comandi di disegno e di modifica: cerchi e archi con le varie opzioni, ritaglio di
// regioni (tratteggi) con una retta o un contorno chiuso, divisione degli oggetti nei punti di taglio, ritaglio di
// tutto il disegno con un contorno, percorsi e serie modificabili. Solo calcoli: niente documento, niente Qt.

#include "core/Entity.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace cartesio {

// ------------------------------------------------------------------ cerchi

struct CircleFit {
    Vec2 center;
    double radius = 0.0;
};

// Cerchio per tre punti; nullopt se i punti sono allineati (o coincidenti).
std::optional<CircleFit> circleThrough3(Vec2 a, Vec2 b, Vec2 c);

// Tratto (segmento o arco) dell'oggetto più vicino al punto: serve per le tangenze.
std::optional<Prim> primNear(const Entity& e, Vec2 p);

// Cerchio di raggio r tangente a due tratti: i segmenti valgono come rette intere, gli archi come cerchi interi.
// Fra le soluzioni sceglie quella con i punti di tangenza più vicini ai punti indicati (pickA su a, pickB su b).
std::optional<CircleFit> circleTangentTangentRadius(const Prim& a, Vec2 pickA, const Prim& b, Vec2 pickB, double r);

// ------------------------------------------------------------------- archi

// Dal punto iniziale, in senso antiorario attorno al centro, fino alla direzione del punto `endDirection`.
std::unique_ptr<ArcEntity> arcStartCenterEnd(Vec2 start, Vec2 center, Vec2 endDirection);
// Dal punto iniziale attorno al centro per l'angolo `sweep` (radianti: positivo antiorario, negativo orario).
std::unique_ptr<ArcEntity> arcStartCenterAngle(Vec2 start, Vec2 center, double sweep);
// Dal punto iniziale al finale in senso antiorario con il raggio dato: positivo = arco minore, negativo = maggiore.
std::unique_ptr<ArcEntity> arcStartEndRadius(Vec2 start, Vec2 end, double radius);
// Arco che parte da `start` tangente alla direzione `direction` e arriva in `end` (prosecuzione di una linea o di
// un arco). nullptr se `end` è sulla retta della tangente.
std::unique_ptr<ArcEntity> arcTangentFrom(Vec2 start, Vec2 direction, Vec2 end);
// Ultimo punto di una linea, di un arco (il suo estremo finale, in senso antiorario) o di una polilinea aperta, con la
// direzione di uscita (versore).
std::optional<std::pair<Vec2, Vec2>> curveEndTangent(const Entity& e);

// ----------------------------------------------------------------- regioni

using Loop = std::vector<Vec2>;
using Edge = std::pair<Vec2, Vec2>;

// Regola pari/dispari: il punto è dentro un numero dispari di contorni.
bool insideLoops(const std::vector<Loop>& loops, Vec2 p);
// Contorno chiuso dell'oggetto come poligono, nel suo verso (archi approssimati): polilinee chiuse, cerchi, ellissi
// intere e spline chiuse. Vuoto se l'oggetto non è chiuso.
Loop outlinePolygon(const Entity& e);
// Lati di un contorno chiuso.
std::vector<Edge> loopEdges(const Loop& loop);
// Pezzo della retta per a e b che attraversa tutto il rettangolo (con margine).
Edge lineAcross(Vec2 a, Vec2 b, const BBox& box);

struct RegionClip {
    std::vector<Loop> loops;   // contorni della parte che resta (pari/dispari)
    bool changed = false;      // qualcosa è stato tolto
};
// Parte della regione `region` (contorni pari/dispari) dove `keep` è vero. `keepEdges` sono i lati che separano le
// zone dove `keep` cambia (la retta o il contorno di taglio): servono a spezzare i contorni e a chiudere i pezzi.
// nullopt se la regione è troppo complicata (troppi lati).
std::optional<RegionClip> clipRegion(const std::vector<Loop>& region, const std::function<bool(Vec2)>& keep,
                                     const std::vector<Edge>& keepEdges);

struct HatchClip {
    std::unique_ptr<HatchEntity> hatch;   // il tratteggio ritagliato (stesso id), se ne resta una parte
    bool erased = false;                  // non resta nulla
    bool unchanged = false;               // il taglio non toglie nulla
    bool approximated = false;            // i contorni avevano archi: ora sono spezzate
    std::string error;                    // non si può (vuoto = fatto)
};
// Ritaglia il tratteggio: resta la parte dove `keep` è vero (vedi clipRegion).
HatchClip clipHatch(const HatchEntity& hatch, const std::function<bool(Vec2)>& keep, const std::vector<Edge>& keepEdges);

// --------------------------------------------------------------- divisione

// Spezza linee, archi, cerchi e polilinee nei punti di taglio (che devono stare sull'oggetto). Un cerchio si apre
// solo con almeno due punti. Senza punti utili restituisce una copia intera.
std::vector<std::unique_ptr<Entity>> splitAtPoints(const Entity& e, const std::vector<Vec2>& cuts);
// Punto a metà lunghezza dell'oggetto (per i testi e gli oggetti senza tratti, il centro dell'ingombro).
Vec2 midPointOf(const Entity& e);

// Ritaglio di tutto con un contorno chiuso: linee, archi, cerchi e polilinee che lo attraversano si tagliano, i
// tratteggi si ritagliano, gli oggetti tutti dalla parte da togliere si cancellano. `removeInside`: si toglie la
// parte dentro il contorno (altrimenti quella fuori).
struct BoundaryCut {
    std::vector<std::unique_ptr<Entity>> added;
    std::vector<EntityId> removed;
    int trimmed = 0;       // oggetti tagliati (tratteggi compresi)
    int erased = 0;        // oggetti cancellati
    int untouched = 0;     // oggetti che attraversano il contorno ma non si possono tagliare (testi, blocchi...)
    bool approximated = false;
};
BoundaryCut cutWithBoundary(const std::vector<const Entity*>& entities, const Entity& boundary, bool removeInside);

// ------------------------------------------------------- percorsi e serie

// Tratto di un percorso con il suo verso: segmento da a a b, oppure arco (sweep con segno: > 0 antiorario).
struct PathPiece {
    bool arc = false;
    Vec2 a;
    Vec2 b;
    Vec2 center;
    double radius = 0.0;
    double start = 0.0;
    double sweep = 0.0;

    double length() const;
    Vec2 pointAt(double s) const;     // s = distanza dall'inizio del tratto
    Vec2 tangentAt(double s) const;   // versore nel verso del percorso
};

// Percorso lungo un oggetto: linea, arco, cerchio, polilinea, spline, ellisse. Vuoto se l'oggetto non va bene.
std::vector<PathPiece> pathOf(const Entity& e);
bool pathIsClosed(const Entity& e);
double pathLength(const std::vector<PathPiece>& path);
// Punto e direzione alla distanza s dall'inizio (limitata al percorso).
std::pair<Vec2, Vec2> pathPointAt(const std::vector<PathPiece>& path, double s);

// Serie modificabile: i parametri che bastano a rifare le copie a partire dagli oggetti originali. Si salva nel
// gruppo della serie (Document::Group::array) come testo.
struct ArraySpec {
    enum class Kind { Rectangular, Polar, Path };
    Kind kind = Kind::Rectangular;
    int sources = 0;      // i primi `sources` oggetti del gruppo sono gli originali
    Vec2 anchor;          // punto di riferimento degli originali (se la serie si sposta, si sposta tutto con lei)
    // Rettangolare
    int rows = 1;
    int columns = 1;
    double rowGap = 0.0;
    double columnGap = 0.0;
    // Polare
    int count = 2;
    double fillAngle = 360.0;   // gradi
    Vec2 center;
    // Lungo un percorso: numero di elementi o distanza fissa; gli elementi seguono la direzione se `align`.
    std::vector<PathPiece> path;
    bool pathClosed = false;
    bool bySpacing = false;
    double spacing = 0.0;
    bool align = true;
    Vec2 base;   // punto base degli originali com'erano prima di andare sul percorso
};

// Posizioni degli elementi: una trasformazione per elemento, la prima è quella degli originali. Vuoto se i
// parametri non vanno bene. Al massimo `kMaxArrayItems` elementi.
constexpr int kMaxArrayItems = 10000;
std::vector<Affine> arrayPlacements(const ArraySpec& spec);
// Trasformazioni da applicare agli originali (che sono al primo elemento) per ottenere le copie.
std::vector<Affine> arrayCopyTransforms(const ArraySpec& spec);
// La serie è stata spostata di `delta`: centro, percorso e riferimenti la seguono.
void moveArraySpec(ArraySpec& spec, Vec2 delta);
std::string arraySpecText(const ArraySpec& spec);
std::optional<ArraySpec> parseArraySpec(const std::string& text);
// Descrizione per l'elenco dei gruppi, es. "Serie rettangolare 3 x 4".
std::string arrayDescription(const ArraySpec& spec);
// Inversa di una trasformazione (identità se non è invertibile).
Affine inverseOf(const Affine& t);

} // namespace cartesio
