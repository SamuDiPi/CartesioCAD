#pragma once

// Dispositivo di disegno che scrive un SVG (core/Svg): la stampa ci disegna sopra con QPainter come sul PDF, così
// l'SVG ha gli stessi oggetti, colori, spessori, retini e ritagli delle finestre. I testi TrueType diventano testi
// SVG con il nome del font (oppure contorni, a scelta); quelli con font SHX sono già tratti.

#include "core/Svg.h"

#include <QPaintDevice>

#include <memory>

namespace cartesio {

class SvgPaintEngine;

class SvgPaintDevice : public QPaintDevice {
public:
    // Foglio in mm; `dotsPerMm` punti del dispositivo per mm (le coordinate dell'SVG).
    SvgPaintDevice(double widthMm, double heightMm, double dotsPerMm, bool textAsPaths);
    ~SvgPaintDevice() override;

    QPaintEngine* paintEngine() const override;
    SvgWriter& writer() { return writer_; }

protected:
    int metric(PaintDeviceMetric metric) const override;

private:
    double widthMm_, heightMm_, dotsPerMm_;
    SvgWriter writer_;
    std::unique_ptr<SvgPaintEngine> engine_;
};

} // namespace cartesio
