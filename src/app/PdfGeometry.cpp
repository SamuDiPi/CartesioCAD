#include "app/PdfGeometry.h"

#ifdef CARTESIO_HAS_POPPLER_CORE
#include <CharTypes.h>
#include <Error.h>
#include <ErrorCodes.h>
#include <GfxState.h>
#include <GlobalParams.h>
#include <Object.h>
#include <OutputDev.h>
#include <PDFDoc.h>
#include <Stream.h>
#endif

#include <chrono>
#include <cmath>
#include <memory>
#include <optional>

namespace cartesio {

#ifdef CARTESIO_HAS_POPPLER_CORE

namespace {

// Gli avvisi di Poppler sui file difettosi non interessano chi importa: niente righe sulla console.
void quietErrors(ErrorCategory, Goffset, const char*) {}

void appendUtf8(std::string& out, Unicode c)
{
    if (c == 0 || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF))
        return;
    // Spazi di ogni tipo (tabulazione, spazio unificatore...: alcuni programmi scrivono così lo spazio) = spazio.
    if (c == '\t' || c == 0xA0 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x3000)
        c = ' ';
    if (c < 0x80) {
        if (c >= 0x20)
            out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}

int rgbOf(const GfxRGB& c)
{
    return (colToByte(c.r) << 16) | (colToByte(c.g) << 8) | colToByte(c.b);
}

bool finiteVec(Vec2 p) { return std::isfinite(p.x) && std::isfinite(p.y); }

// Riceve da Poppler ciò che la pagina disegna. Lo spazio del dispositivo ha l'asse Y verso il basso (come per
// tutti i dispositivi di Poppler, anche con le pagine ruotate): le coordinate si riportano con Y verso l'alto.
class GeometryDev final : public OutputDev {
public:
    GeometryDev(PdfPage& page, const PdfReadLimits& limits)
        : page_(page), limits_(limits),
          deadline_(std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<long long>(limits.seconds * 1000.0)))
    {
    }

    bool upsideDown() override { return true; }
    bool useDrawChar() override { return true; }
    bool interpretType3Chars() override { return false; }
    bool needNonText() override { return true; }
    // Motivi a piastrelle e sfumature non si importano: si dicono "fatti" così Poppler non li scompone in migliaia
    // di pezzi.
    bool useTilingPatternFill() override { return true; }
    bool useShadedFills(int) override { return true; }
    bool tilingPatternFill(GfxState*, Gfx*, Catalog*, GfxTilingPattern*, const std::array<double, 6>&, int, int, int,
                           int, double, double) override
    {
        return true;
    }
    bool functionShadedFill(GfxState*, GfxFunctionShading*) override { return true; }
    bool axialShadedFill(GfxState*, GfxAxialShading*, double, double) override { return true; }
    bool radialShadedFill(GfxState*, GfxRadialShading*, double, double) override { return true; }
    bool gouraudTriangleShadedFill(GfxState*, GfxGouraudTriangleShading*) override { return true; }
    bool patchMeshShadedFill(GfxState*, GfxPatchMeshShading*) override { return true; }

    void startPage(int, GfxState* state, XRef*) override
    {
        if (state) {
            page_.width = state->getPageWidth();
            page_.height = state->getPageHeight();
        }
    }

    void stroke(GfxState* state) override { addPath(state, true, false, false); }
    void fill(GfxState* state) override { addPath(state, false, true, false); }
    void eoFill(GfxState* state) override { addPath(state, false, true, true); }

    void drawImageMask(GfxState* state, Object* ref, Stream* str, int width, int height, bool invert, bool interpolate,
                       bool inlineImg) override
    {
        OutputDev::drawImageMask(state, ref, str, width, height, invert, interpolate, inlineImg);
        ++page_.images;
    }
    void drawImage(GfxState* state, Object* ref, Stream* str, int width, int height, GfxImageColorMap* colorMap,
                   bool interpolate, const int* maskColors, bool inlineImg) override
    {
        OutputDev::drawImage(state, ref, str, width, height, colorMap, interpolate, maskColors, inlineImg);
        ++page_.images;
    }
    void drawMaskedImage(GfxState* state, Object* ref, Stream* str, int width, int height, GfxImageColorMap* colorMap,
                         bool interpolate, Stream* maskStr, int maskWidth, int maskHeight, bool maskInvert,
                         bool maskInterpolate) override
    {
        OutputDev::drawMaskedImage(state, ref, str, width, height, colorMap, interpolate, maskStr, maskWidth, maskHeight,
                                   maskInvert, maskInterpolate);
        ++page_.images;
    }
    void drawSoftMaskedImage(GfxState* state, Object* ref, Stream* str, int width, int height,
                             GfxImageColorMap* colorMap, bool interpolate, Stream* maskStr, int maskWidth,
                             int maskHeight, GfxImageColorMap* maskColorMap, bool maskInterpolate) override
    {
        OutputDev::drawSoftMaskedImage(state, ref, str, width, height, colorMap, interpolate, maskStr, maskWidth,
                                       maskHeight, maskColorMap, maskInterpolate);
        ++page_.images;
    }

    void drawChar(GfxState* state, double x, double y, double dx, double dy, double originX, double originY, CharCode,
                  int, const Unicode* u, int uLen) override
    {
        if (!state || stopped())
            return;
        const int render = state->getRender();
        if ((render & 3) == 3)
            return;   // testo invisibile (es. il testo riconosciuto sopra una scansione)
        double m11, m12, m21, m22;
        state->getFontTransMat(&m11, &m12, &m21, &m22);
        const double hs = state->getHorizScaling();
        const Vec2 xVec{m11 * hs, -m12 * hs};
        const Vec2 yVec{m21, -m22};
        const double size = yVec.length();
        if (!(size > 1e-6) || !std::isfinite(size))
            return;
        double px, py, ax, ay;
        state->transform(x - originX, y - originY, &px, &py);
        state->transformDelta(dx, dy, &ax, &ay);
        const Vec2 pos = device(px, py);
        const Vec2 advance{ax, -ay};
        if (!finiteVec(pos) || !finiteVec(advance))
            return;
        const double angle = std::atan2(xVec.y, xVec.x);
        const double width = xVec.length() / size;
        GfxRGB c;
        if ((render & 3) == 1)
            state->getStrokeRGB(&c);
        else
            state->getFillRGB(&c);
        const int rgb = rgbOf(c);

        std::string chars;
        for (int i = 0; u && i < uLen; ++i)
            appendUtf8(chars, u[i]);

        if (run_ && continues(pos, size, angle, width, rgb)) {
            const Vec2 dir = Vec2::polar(1.0, angle);
            const double along = (pos - next_).dot(dir);
            if (along > 0.25 * size && !run_->text.empty() && run_->text.back() != ' ')
                run_->text += ' ';   // parole scritte separatamente, senza lo spazio
            run_->text += chars;
        } else {
            flushText();
            run_ = PdfTextRun{pos, size, angle, width, rgb, chars};
        }
        next_ = pos + advance;
    }

    void endPage() override { flushText(); }

    bool stopped()
    {
        if (stop_)
            return true;
        if (std::chrono::steady_clock::now() > deadline_) {
            stop_ = true;
            page_.truncated = true;
            page_.note = "tempo massimo di lettura superato";
        }
        return stop_;
    }

    void finish() { flushText(); }

private:
    Vec2 device(double x, double y) const { return {x, page_.height - y}; }

    bool continues(Vec2 pos, double size, double angle, double width, int rgb) const
    {
        const PdfTextRun& r = *run_;
        if (rgb != r.rgb || std::abs(size - r.size) > 0.02 * r.size || std::abs(width - r.widthFactor) > 0.02
            || std::abs(std::remainder(angle - r.angle, 2.0 * kPi)) > 0.01)
            return false;
        const Vec2 dir = Vec2::polar(1.0, r.angle);
        const Vec2 d = pos - next_;
        const double along = d.dot(dir), across = cross(dir, d);
        return std::abs(across) < 0.2 * size && along > -0.3 * size && along < 2.0 * size;
    }

    void flushText()
    {
        if (!run_)
            return;
        PdfTextRun r = std::move(*run_);
        run_.reset();
        while (!r.text.empty() && r.text.back() == ' ')
            r.text.pop_back();
        const auto first = r.text.find_first_not_of(' ');
        if (first == std::string::npos)
            return;
        if (first > 0) {
            // Spazi iniziali: l'origine resta quella del primo carattere (spostamento trascurabile).
            r.text.erase(0, first);
        }
        if (page_.texts.size() >= limits_.maxTexts) {
            stop_ = true;
            page_.truncated = true;
            page_.note = "troppi testi";
            return;
        }
        page_.texts.push_back(std::move(r));
    }

    void addPath(GfxState* state, bool stroke, bool fill, bool evenOdd)
    {
        if (!state || stopped())
            return;
        const GfxPath* path = state->getPath();
        if (!path)
            return;
        // Tutto fuori dal ritaglio corrente: non si vede, non si importa.
        double cx0, cy0, cx1, cy1;
        state->getClipBBox(&cx0, &cy0, &cx1, &cy1);

        PdfShape shape;
        BBox box;
        for (int i = 0; i < path->getNumSubpaths(); ++i) {
            const GfxSubpath* sp = path->getSubpath(i);
            const int n = sp->getNumPoints();
            if (n < 2)
                continue;
            const auto at = [&](int k) {
                double tx, ty;
                state->transform(sp->getX(k), sp->getY(k), &tx, &ty);
                box.expand(Vec2{tx, ty});
                return device(tx, ty);
            };
            PdfSubpath out;
            out.start = at(0);
            out.closed = sp->isClosed();
            for (int k = 1; k < n;) {
                PdfSegment s;
                if (sp->getCurve(k) && k + 2 < n) {
                    s.curve = true;
                    s.c1 = at(k);
                    s.c2 = at(k + 1);
                    s.end = at(k + 2);
                    k += 3;
                } else {
                    s.end = at(k);
                    k += 1;
                }
                out.segments.push_back(s);
            }
            segments_ += out.segments.size();
            shape.subpaths.push_back(std::move(out));
        }
        if (shape.subpaths.empty())
            return;
        if (box.isValid() && cx1 >= cx0 && cy1 >= cy0
            && (box.max.x < cx0 || box.min.x > cx1 || box.max.y < cy0 || box.min.y > cy1))
            return;
        if (segments_ > limits_.maxSegments) {
            stop_ = true;
            page_.truncated = true;
            page_.note = "troppi tratti";
            return;
        }
        GfxRGB c;
        if (stroke) {
            state->getStrokeRGB(&c);
            shape.stroke = true;
            shape.strokeRgb = rgbOf(c);
            shape.lineWidth = state->getTransformedLineWidth();
            if (!std::isfinite(shape.lineWidth) || shape.lineWidth < 0.0)
                shape.lineWidth = 0.0;
            // Riempimento e contorno dello stesso tracciato (operatore B): un oggetto solo.
            if (!page_.shapes.empty()) {
                PdfShape& last = page_.shapes.back();
                if (last.fill && !last.stroke && sameGeometry(last, shape)) {
                    last.stroke = true;
                    last.strokeRgb = shape.strokeRgb;
                    last.lineWidth = shape.lineWidth;
                    return;
                }
            }
        } else {
            state->getFillRGB(&c);
            shape.fill = fill;
            shape.fillRgb = rgbOf(c);
            shape.evenOdd = evenOdd;
        }
        page_.shapes.push_back(std::move(shape));
    }

    static bool sameGeometry(const PdfShape& a, const PdfShape& b)
    {
        if (a.subpaths.size() != b.subpaths.size())
            return false;
        for (std::size_t i = 0; i < a.subpaths.size(); ++i) {
            const PdfSubpath& p = a.subpaths[i];
            const PdfSubpath& q = b.subpaths[i];
            if (p.start != q.start || p.closed != q.closed || p.segments.size() != q.segments.size())
                return false;
            for (std::size_t k = 0; k < p.segments.size(); ++k) {
                const PdfSegment& s = p.segments[k];
                const PdfSegment& t = q.segments[k];
                if (s.curve != t.curve || s.end != t.end || (s.curve && (s.c1 != t.c1 || s.c2 != t.c2)))
                    return false;
            }
        }
        return true;
    }

    PdfPage& page_;
    const PdfReadLimits& limits_;
    std::chrono::steady_clock::time_point deadline_;
    bool stop_ = false;
    std::size_t segments_ = 0;
    std::optional<PdfTextRun> run_;
    Vec2 next_;
};

bool abortCheck(void* data) { return static_cast<GeometryDev*>(data)->stopped(); }

std::unique_ptr<PDFDoc> openDocument(const std::string& bytes, std::string* error, const PdfReadLimits& limits)
{
    const auto fail = [error](const char* message) {
        if (error)
            *error = message;
        return nullptr;
    };
    if (bytes.size() > limits.maxBytes)
        return fail("Il file è troppo grande per l'importazione.");
    if (bytes.size() < 8)
        return fail("Il file non è un PDF leggibile.");
    auto stream = std::make_unique<MemStream>(bytes.data(), 0, static_cast<Goffset>(bytes.size()), Object::null());
    auto doc = std::make_unique<PDFDoc>(std::move(stream));
    if (!doc->isOk()) {
        if (doc->getErrorCode() == errEncrypted)
            return fail("Il PDF è protetto da password.");
        return fail("Il file non è un PDF leggibile.");
    }
    const int pages = doc->getNumPages();
    if (pages < 1)
        return fail("Il PDF non ha pagine.");
    if (pages > limits.maxPages)
        return fail("Il PDF ha troppe pagine.");
    return doc;
}

} // namespace

bool pdfGeometrySupport() { return true; }

int pdfPageCount(const std::string& bytes, std::string* error, const PdfReadLimits& limits)
{
    const GlobalParamsIniter params(quietErrors);
    const auto doc = openDocument(bytes, error, limits);
    return doc ? doc->getNumPages() : 0;
}

bool readPdfPage(const std::string& bytes, int page, PdfPage& out, std::string* error, const PdfReadLimits& limits)
{
    const GlobalParamsIniter params(quietErrors);
    out = PdfPage{};
    const auto doc = openDocument(bytes, error, limits);
    if (!doc)
        return false;
    if (page < 1 || page > doc->getNumPages()) {
        if (error)
            *error = "La pagina " + std::to_string(page) + " non esiste (il PDF ne ha "
                     + std::to_string(doc->getNumPages()) + ").";
        return false;
    }
    GeometryDev dev(out, limits);
    // 72 punti per pollice: le coordinate restano in punti tipografici. Riquadro di ritaglio della pagina.
    doc->displayPage(&dev, page, 72.0, 72.0, 0, false, true, false, abortCheck, &dev);
    dev.finish();
    if (out.width <= 0.0 || out.height <= 0.0) {
        if (error)
            *error = "La pagina non ha dimensioni valide.";
        return false;
    }
    return true;
}

#else

bool pdfGeometrySupport() { return false; }

int pdfPageCount(const std::string&, std::string* error, const PdfReadLimits&)
{
    if (error)
        *error = "Questa versione di CartesioCAD è compilata senza Poppler: i disegni PDF non si possono importare.";
    return 0;
}

bool readPdfPage(const std::string&, int, PdfPage&, std::string* error, const PdfReadLimits&)
{
    if (error)
        *error = "Questa versione di CartesioCAD è compilata senza Poppler: i disegni PDF non si possono importare.";
    return false;
}

#endif

} // namespace cartesio
