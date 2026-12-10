#include "core/Svg.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace cartesio {

std::string svgNumber(double value)
{
    if (!std::isfinite(value))
        return "0";
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.3f", value);
    std::string s = buffer;
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0')
            s.pop_back();
        if (!s.empty() && s.back() == '.')
            s.pop_back();
    }
    if (s == "-0")
        s = "0";
    return s;
}

std::string svgEscape(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        const auto u = static_cast<unsigned char>(c);
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&apos;"; break;
        default:
            if (u < 0x20 && c != '\t' && c != '\n' && c != '\r')
                break;   // non ammesso nell'XML
            out += c;
        }
    }
    return out;
}

std::string svgColor(int rgb)
{
    char buffer[8];
    std::snprintf(buffer, sizeof buffer, "#%06x", rgb & 0xFFFFFF);
    return buffer;
}

// ------------------------------------------------------------------ tracciato

void SvgPath::point(double x, double y)
{
    data_ += svgNumber(x);
    data_ += ' ';
    data_ += svgNumber(y);
}

void SvgPath::moveTo(double x, double y)
{
    data_ += 'M';
    point(x, y);
}

void SvgPath::lineTo(double x, double y)
{
    data_ += 'L';
    point(x, y);
}

void SvgPath::cubicTo(double x1, double y1, double x2, double y2, double x, double y)
{
    data_ += 'C';
    point(x1, y1);
    data_ += ' ';
    point(x2, y2);
    data_ += ' ';
    point(x, y);
}

void SvgPath::close() { data_ += 'Z'; }

// ------------------------------------------------------------------ documento

SvgWriter::SvgWriter(double widthMm, double heightMm, double unitsPerMm)
    : widthMm_(std::isfinite(widthMm) && widthMm > 0.0 ? widthMm : 1.0),
      heightMm_(std::isfinite(heightMm) && heightMm > 0.0 ? heightMm : 1.0),
      unitsPerMm_(std::isfinite(unitsPerMm) && unitsPerMm > 0.0 ? unitsPerMm : 1.0)
{
}

void SvgWriter::setClip(const std::string& pathData)
{
    int index = -1;
    if (!pathData.empty()) {
        for (std::size_t i = 0; i < clips_.size(); ++i)
            if (clips_[i] == pathData)
                index = static_cast<int>(i);
        if (index < 0) {
            clips_.push_back(pathData);
            index = static_cast<int>(clips_.size()) - 1;
            defs_ += "<clipPath id=\"r" + std::to_string(index) + "\"><path d=\"" + pathData + "\"/></clipPath>\n";
        }
    }
    if (index == currentClip_)
        return;
    if (currentClip_ >= 0)
        body_ += "</g>\n";
    currentClip_ = index;
    if (index >= 0)
        body_ += "<g clip-path=\"url(#r" + std::to_string(index) + ")\">\n";
}

void SvgWriter::path(const SvgPath& path, const SvgPaint& paint)
{
    if (path.empty() || (!paint.stroke && !paint.fill))
        return;
    std::string& b = body_;
    b += "<path d=\"";
    b += path.data();
    b += '"';
    if (paint.fill) {
        b += " fill=\"" + svgColor(paint.fillRgb) + '"';
        if (paint.fillOpacity < 1.0)
            b += " fill-opacity=\"" + svgNumber(std::max(0.0, paint.fillOpacity)) + '"';
        if (paint.evenOdd)
            b += " fill-rule=\"evenodd\"";
    } else {
        b += " fill=\"none\"";
    }
    if (paint.stroke) {
        static const char* caps[] = {"butt", "round", "square"};
        static const char* joins[] = {"miter", "round", "bevel"};
        b += " stroke=\"" + svgColor(paint.strokeRgb) + '"';
        b += " stroke-width=\"" + svgNumber(std::max(0.0, paint.strokeWidth)) + '"';
        if (paint.strokeOpacity < 1.0)
            b += " stroke-opacity=\"" + svgNumber(std::max(0.0, paint.strokeOpacity)) + '"';
        b += " stroke-linecap=\"" + std::string(caps[paint.cap >= 0 && paint.cap <= 2 ? paint.cap : 1]) + '"';
        b += " stroke-linejoin=\"" + std::string(joins[paint.join >= 0 && paint.join <= 2 ? paint.join : 1]) + '"';
        if (!paint.dashes.empty()) {
            b += " stroke-dasharray=\"";
            for (std::size_t i = 0; i < paint.dashes.size(); ++i) {
                if (i > 0)
                    b += ' ';
                b += svgNumber(std::max(0.0, paint.dashes[i]));
            }
            b += '"';
        }
    }
    b += "/>\n";
    ++elements_;
}

namespace {
std::string matrixText(const double m[6])
{
    std::string s = "matrix(";
    for (int i = 0; i < 6; ++i) {
        if (i > 0)
            s += ' ';
        s += svgNumber(m[i]);
    }
    return s + ')';
}

// La matrice con le sole quattro componenti lineari ha bisogno di più decimali: il testo si scala lì dentro.
std::string preciseMatrixText(const double m[6])
{
    std::string s = "matrix(";
    for (int i = 0; i < 6; ++i) {
        if (i > 0)
            s += ' ';
        if (i < 4) {
            char buffer[48];
            std::snprintf(buffer, sizeof buffer, "%.6g", std::isfinite(m[i]) ? m[i] : 0.0);
            s += buffer;
        } else {
            s += svgNumber(m[i]);
        }
    }
    return s + ')';
}
} // namespace

void SvgWriter::text(std::string_view utf8, const SvgFont& font, int rgb, double opacity, const double matrix[6])
{
    if (utf8.empty() || !(font.size > 0.0))
        return;
    std::string& b = body_;
    b += "<text transform=\"" + preciseMatrixText(matrix) + '"';
    b += " font-family=\"" + svgEscape(font.family) + '"';
    b += " font-size=\"" + svgNumber(font.size) + '"';
    if (font.bold)
        b += " font-weight=\"bold\"";
    if (font.italic)
        b += " font-style=\"italic\"";
    b += " fill=\"" + svgColor(rgb) + '"';
    if (opacity < 1.0)
        b += " fill-opacity=\"" + svgNumber(std::max(0.0, opacity)) + '"';
    b += " xml:space=\"preserve\">";
    b += svgEscape(utf8);
    b += "</text>\n";
    ++elements_;
}

void SvgWriter::image(std::string_view mime, std::string_view base64, double w, double h, const double matrix[6])
{
    if (base64.empty() || !(w > 0.0) || !(h > 0.0))
        return;
    body_ += "<image transform=\"" + matrixText(matrix) + "\" width=\"" + svgNumber(w) + "\" height=\"" + svgNumber(h)
             + "\" preserveAspectRatio=\"none\" href=\"data:" + svgEscape(mime) + ";base64,";
    body_ += base64;
    body_ += "\"/>\n";
    ++elements_;
}

std::string SvgWriter::finish(std::string_view title) const
{
    std::string out;
    out.reserve(body_.size() + defs_.size() + 512);
    out += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    out += "<svg xmlns=\"http://www.w3.org/2000/svg\" version=\"1.1\" width=\"" + svgNumber(widthMm_) + "mm\" height=\""
           + svgNumber(heightMm_) + "mm\" viewBox=\"0 0 " + svgNumber(widthMm_ * unitsPerMm_) + ' '
           + svgNumber(heightMm_ * unitsPerMm_) + "\">\n";
    if (!title.empty())
        out += "<title>" + svgEscape(title) + "</title>\n";
    if (!defs_.empty())
        out += "<defs>\n" + defs_ + "</defs>\n";
    out += body_;
    if (currentClip_ >= 0)
        out += "</g>\n";
    out += "</svg>\n";
    return out;
}

} // namespace cartesio
