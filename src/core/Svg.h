#pragma once

// Scrittura di un file SVG: tracciati con contorno e riempimento, testi, immagini e zone di ritaglio, in
// coordinate del foglio (asse Y verso il basso). Lo usa l'esportazione SVG (app/SvgExport), che ci disegna sopra
// con lo stesso percorso della stampa. Senza Qt: provata in tests/pdf_tests.cpp.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace cartesio {

// Numero corto per gli attributi: al massimo 3 decimali, senza zeri in coda né notazione esponenziale.
std::string svgNumber(double value);
// Testo con i caratteri speciali dell'XML sostituiti; tolti i caratteri di controllo che l'XML non ammette.
std::string svgEscape(std::string_view text);
// "#rrggbb".
std::string svgColor(int rgb);

// Dati di un tracciato (attributo d).
class SvgPath {
public:
    void moveTo(double x, double y);
    void lineTo(double x, double y);
    void cubicTo(double x1, double y1, double x2, double y2, double x, double y);
    void close();
    bool empty() const { return data_.empty(); }
    const std::string& data() const { return data_; }

private:
    void point(double x, double y);
    std::string data_;
};

struct SvgPaint {
    bool stroke = false;
    int strokeRgb = 0;
    double strokeOpacity = 1.0;
    double strokeWidth = 0.0;
    int cap = 1;    // 0 piatta, 1 tonda, 2 quadrata
    int join = 1;   // 0 a spigolo, 1 tonda, 2 smussata
    std::vector<double> dashes;   // tratto, spazio, ... (vuoto = continua)
    bool fill = false;
    int fillRgb = 0;
    double fillOpacity = 1.0;
    bool evenOdd = false;
};

struct SvgFont {
    std::string family;
    double size = 0.0;
    bool bold = false;
    bool italic = false;
};

class SvgWriter {
public:
    // Foglio di `widthMm` × `heightMm`; le coordinate sono in unità di 1/`unitsPerMm` mm.
    SvgWriter(double widthMm, double heightMm, double unitsPerMm);

    // Ritaglio dei prossimi oggetti (dati di tracciato in coordinate del foglio; vuoto = nessuno).
    void setClip(const std::string& pathData);
    void path(const SvgPath& path, const SvgPaint& paint);
    // Testo con la matrice (a b c d e f) che porta le coordinate del carattere sul foglio.
    void text(std::string_view utf8, const SvgFont& font, int rgb, double opacity, const double matrix[6]);
    // Immagine già codificata in base64 (`mime` es. "image/png"), larga w × h prima della matrice.
    void image(std::string_view mime, std::string_view base64, double w, double h, const double matrix[6]);

    // Il documento completo.
    std::string finish(std::string_view title) const;
    std::size_t elements() const { return elements_; }

private:
    double widthMm_, heightMm_, unitsPerMm_;
    std::string defs_;
    std::string body_;
    std::vector<std::string> clips_;   // dati delle zone di ritaglio già definite
    int currentClip_ = -1;
    std::size_t elements_ = 0;
};

} // namespace cartesio
