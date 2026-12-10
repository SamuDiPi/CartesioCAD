#pragma once

// Geometria di una pagina PDF letta con Poppler (le classi interne della libreria: libpoppler, GPL-2.0-or-later,
// la stessa che usa già poppler-cpp): tracciati con colore e spessore, testi con posizione, corpo e direzione.
// Il PDF fa da interprete Poppler (provato da anni su file malformati); qui si raccoglie solo il risultato, con
// limiti su dimensione del file, numero di oggetti e tempo. Senza Qt: lo usa anche tests/pdf_fuzz.cpp.

#include "core/PdfImport.h"

#include <cstddef>
#include <string>

namespace cartesio {

struct PdfReadLimits {
    std::size_t maxBytes = 256u * 1024u * 1024u;   // file più grandi non si aprono
    std::size_t maxSegments = 4'000'000;           // tratti di tracciato letti, poi ci si ferma
    std::size_t maxTexts = 400'000;                // righe di testo
    int maxPages = 100'000;
    double seconds = 90.0;                         // tempo massimo di lettura della pagina
};

// True se CartesioCAD è stato compilato con le classi interne di Poppler.
bool pdfGeometrySupport();
// Numero di pagine; 0 se il file non si legge (con `error`).
int pdfPageCount(const std::string& fileBytes, std::string* error, const PdfReadLimits& limits = {});
// Legge la pagina `page` (dalla 1). Falso (con `error`) se il file o la pagina non si leggono; se si è fermata a un
// limite restituisce comunque quello che ha letto, con out.truncated.
bool readPdfPage(const std::string& fileBytes, int page, PdfPage& out, std::string* error,
                 const PdfReadLimits& limits = {});

} // namespace cartesio
