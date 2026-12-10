#pragma once

// Disegni da PDF: dalla geometria di una pagina (tracciati, colori, spessori e testi, già nelle coordinate della
// pagina in punti tipografici, origine in basso a sinistra) agli oggetti di CartesioCAD. La lettura del file la fa
// app/PdfGeometry con Poppler; qui c'è solo la conversione, senza Qt, provata in tests/pdf_tests.cpp.

#include "core/Entity.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace cartesio {

class Document;

// Tratto di un tracciato: segmento fino a `end`, oppure curva di Bézier cubica con i punti di controllo c1, c2.
struct PdfSegment {
    bool curve = false;
    Vec2 c1;
    Vec2 c2;
    Vec2 end;
};

struct PdfSubpath {
    Vec2 start;
    std::vector<PdfSegment> segments;
    bool closed = false;   // chiuso con l'operatore h (o con re)
};

// Un tracciato disegnato: contorno (stroke), riempimento (fill) o entrambi.
struct PdfShape {
    std::vector<PdfSubpath> subpaths;
    bool stroke = false;
    bool fill = false;
    bool evenOdd = false;
    int strokeRgb = 0;        // 0xRRGGBB
    int fillRgb = 0;
    double lineWidth = 0.0;   // punti; 0 = linea sottilissima
};

// Una riga di testo: origine sulla linea di base, corpo del carattere (em) e direzione.
struct PdfTextRun {
    Vec2 origin;
    double size = 0.0;          // punti
    double angle = 0.0;         // radianti
    double widthFactor = 1.0;   // larghezza dei caratteri (scala orizzontale)
    int rgb = 0;
    std::string text;           // UTF-8
};

struct PdfPage {
    double width = 0.0;    // punti
    double height = 0.0;
    std::vector<PdfShape> shapes;
    std::vector<PdfTextRun> texts;
    std::size_t images = 0;     // immagini trovate (non si importano)
    bool truncated = false;     // la lettura si è fermata a un limite (oggetti o tempo)
    std::string note;           // perché si è fermata
};

enum class PdfLayers { Single, ByColor };
// Riempimenti: ignorati, solo il contorno (come linee), oppure tratteggi pieni.
enum class PdfFills { Ignore, Outline, Solid };

struct PdfImportOptions {
    Vec2 insertion;               // dove va l'angolo in basso a sinistra della pagina
    double scale = 1.0;           // unità di disegno per punto tipografico (1/72 di pollice)
    PdfLayers layers = PdfLayers::ByColor;
    std::string layerName = "PDF";    // il layer unico, o il prefisso dei layer per colore
    bool splines = true;          // curve libere come spline; false = polilinee
    PdfFills fills = PdfFills::Outline;
    bool texts = true;
    bool lineweights = true;      // spessori dal PDF (sulla carta)
    bool join = true;             // tratti consecutivi che si toccano in una polilinea sola
    double tolerance = 0.02;      // punti: estremi più vicini di così coincidono
};

// Unità di disegno per punto tipografico: PDF in scala 1:`ratio` e disegno con unità di `unitMm` millimetri
// (1 = mm, 10 = cm, 1000 = m). Es. 1:100 in mm = 35,28 unità per punto.
double pdfScaleFactor(double ratio, double unitMm);
// Rapporto della scala scritta come "1:100", "100" o "2:1" (es. 100 oppure 0,5); 0 se non valida.
double parsePdfScaleRatio(const std::string& text);

struct PdfImportStats {
    std::size_t lines = 0, polylines = 0, arcs = 0, circles = 0, splines = 0, hatches = 0, texts = 0;
    std::size_t whiteSkipped = 0;   // riempimenti bianchi (sfondi, mascherature) tralasciati
    std::size_t images = 0;
    bool truncated = false;
    std::size_t total() const { return lines + polylines + arcs + circles + splines + hatches + texts; }
};

struct PdfConversion {
    std::vector<std::unique_ptr<Entity>> entities;
    std::vector<std::size_t> layerOf;   // per ogni oggetto, l'indice in `layers`
    struct LayerInfo {
        std::string name;
        int rgb = -1;   // -1 = colore 7 (bianco/nero)
    };
    std::vector<LayerInfo> layers;
    PdfImportStats stats;
};

// Converte la pagina con le opzioni date. Non tocca nessun disegno.
PdfConversion convertPdfPage(const PdfPage& page, const PdfImportOptions& options);
// Aggiunge gli oggetti al disegno nello spazio `space` in un solo passo annullabile, con i layer che mancano.
// Restituisce gli id dei nuovi oggetti.
std::vector<EntityId> addPdfConversion(Document& doc, PdfConversion&& conversion, int space);
// Testo del riepilogo: "152 linee, 30 polilinee, 4 archi...".
std::string pdfImportSummary(const PdfImportStats& stats);

// Arco di cerchio che una curva di Bézier cubica approssima (i programmi scrivono così cerchi e archi): centro,
// raggio e ampiezza con segno (> 0 antiorario). Nessuno se la curva non è un arco entro `tolerance`.
struct BezierArc {
    Vec2 center;
    double radius = 0.0;
    double sweep = 0.0;
};
std::optional<BezierArc> bezierAsArc(Vec2 p0, Vec2 c1, Vec2 c2, Vec2 p3, double tolerance);

} // namespace cartesio
