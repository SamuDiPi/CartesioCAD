#include "app/SvgExport.h"

#include <QBuffer>
#include <QImage>
#include <QPaintEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QTextItem>

#include <climits>
#include <cmath>

namespace cartesio {

namespace {

int rgbOf(const QColor& c) { return static_cast<int>(c.rgb() & 0xFFFFFF); }

// Immagini più grandi di così si riducono prima di finire nell'SVG.
constexpr int kMaxImageSide = 4096;

} // namespace

class SvgPaintEngine final : public QPaintEngine {
public:
    SvgPaintEngine(SvgWriter& writer, bool textAsPaths) : QPaintEngine(AllFeatures), w_(writer), textAsPaths_(textAsPaths) {}

    bool begin(QPaintDevice*) override { return true; }
    bool end() override
    {
        w_.setClip({});
        return true;
    }
    Type type() const override { return QPaintEngine::User; }

    void updateState(const QPaintEngineState& state) override
    {
        const DirtyFlags flags = state.state();
        if (flags & DirtyPen)
            pen_ = state.pen();
        if (flags & DirtyBrush)
            brush_ = state.brush();
        if (flags & DirtyTransform)
            transform_ = state.transform();
        if (flags & DirtyOpacity)
            opacity_ = state.opacity();
        if (flags & (DirtyClipPath | DirtyClipRegion | DirtyClipEnabled))
            updateClip();
    }

    void drawPath(const QPainterPath& path) override
    {
        SvgPaint paint = paintNow(true);
        paint.evenOdd = path.fillRule() == Qt::OddEvenFill;
        w_.path(pathData(path, transform_), paint);
    }

    void drawPolygon(const QPointF* points, int count, PolygonDrawMode mode) override
    {
        if (count < 2)
            return;
        SvgPath d;
        for (int i = 0; i < count; ++i) {
            const QPointF p = transform_.map(points[i]);
            if (i == 0)
                d.moveTo(p.x(), p.y());
            else
                d.lineTo(p.x(), p.y());
        }
        const bool polyline = mode == PolylineMode;
        if (!polyline)
            d.close();
        SvgPaint paint = paintNow(!polyline);
        paint.evenOdd = mode == OddEvenMode;
        w_.path(d, paint);
    }

    void drawPixmap(const QRectF& r, const QPixmap& pm, const QRectF& sr) override
    {
        drawImage(r, pm.toImage(), sr, Qt::AutoColor);
    }

    void drawImage(const QRectF& r, const QImage& image, const QRectF& sr, Qt::ImageConversionFlags) override
    {
        if (image.isNull() || r.isEmpty())
            return;
        QImage part = sr.toAlignedRect() == image.rect() ? image : image.copy(sr.toAlignedRect());
        if (part.width() > kMaxImageSide || part.height() > kMaxImageSide)
            part = part.scaled(kMaxImageSide, kMaxImageSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        if (!part.save(&buffer, "PNG"))
            return;
        const QTransform m = QTransform::fromTranslate(r.x(), r.y()) * transform_;
        const double matrix[6] = {m.m11(), m.m12(), m.m21(), m.m22(), m.dx(), m.dy()};
        const QByteArray base64 = png.toBase64();
        w_.image("image/png", std::string_view(base64.constData(), static_cast<std::size_t>(base64.size())), r.width(),
                 r.height(), matrix);
    }

    void drawTextItem(const QPointF& p, const QTextItem& item) override
    {
        if (textAsPaths_) {
            QPaintEngine::drawTextItem(p, item);   // contorni dei caratteri: tornano qui come tracciati
            return;
        }
        const QString text = item.text();
        if (text.isEmpty())
            return;
        const QFont font = item.font();
        double size = font.pixelSize() > 0 ? font.pixelSize() : 0.0;
        if (size <= 0.0) {
            const QPaintDevice* device = paintDevice();
            const double dpi = device ? device->logicalDpiY() : 72.0;
            size = font.pointSizeF() * dpi / 72.0;
        }
        if (!(size > 0.0))
            return;
        const int stretch = font.stretch() > 0 ? font.stretch() : 100;
        const QTransform m = QTransform::fromScale(stretch / 100.0, 1.0) * QTransform::fromTranslate(p.x(), p.y()) * transform_;
        const double matrix[6] = {m.m11(), m.m12(), m.m21(), m.m22(), m.dx(), m.dy()};
        SvgFont f;
        const QString family = font.family().isEmpty() ? QStringLiteral("Arial") : font.family();
        f.family = (QLatin1Char('\'') + family + QStringLiteral("', sans-serif")).toStdString();
        f.size = size;
        f.bold = font.weight() >= QFont::DemiBold;
        f.italic = font.italic();
        const QByteArray utf8 = text.toUtf8();
        w_.text(std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())), f, rgbOf(pen_.color()),
                pen_.color().alphaF() * opacity_, matrix);
    }

private:
    // Colore, spessore, estremità e tratteggio della penna, colore del riempimento, già nelle unità del foglio.
    SvgPaint paintNow(bool fillable) const
    {
        SvgPaint paint;
        if (pen_.style() != Qt::NoPen && pen_.brush().style() != Qt::NoBrush) {
            paint.stroke = true;
            const QColor c = penColor();
            paint.strokeRgb = rgbOf(c);
            paint.strokeOpacity = c.alphaF() * opacity_;
            const double w = pen_.widthF();
            const bool cosmetic = pen_.isCosmetic() || w <= 0.0;
            const double scale = std::sqrt(std::abs(transform_.determinant()));
            paint.strokeWidth = cosmetic ? (w > 0.0 ? w : 1.0) : w * scale;
            paint.cap = pen_.capStyle() == Qt::FlatCap ? 0 : pen_.capStyle() == Qt::SquareCap ? 2 : 1;
            paint.join = pen_.joinStyle() == Qt::RoundJoin ? 1 : pen_.joinStyle() == Qt::BevelJoin ? 2 : 0;
            if (pen_.style() != Qt::SolidLine) {
                const double unit = std::max(paint.strokeWidth, 1e-3);
                for (double v : pen_.dashPattern())
                    paint.dashes.push_back(v * unit);
            }
        }
        if (fillable && brush_.style() != Qt::NoBrush) {
            paint.fill = true;
            QColor c = brush_.color();
            if (const QGradient* g = brush_.gradient(); g && !g->stops().isEmpty())
                c = g->stops().front().second;
            paint.fillRgb = rgbOf(c);
            paint.fillOpacity = c.alphaF() * opacity_;
        }
        return paint;
    }

    QColor penColor() const
    {
        const QBrush& b = pen_.brush();
        if (const QGradient* g = b.gradient(); g && !g->stops().isEmpty())
            return g->stops().front().second;
        return pen_.color();
    }

    static SvgPath pathData(const QPainterPath& path, const QTransform& t)
    {
        SvgPath d;
        const int n = path.elementCount();
        for (int i = 0; i < n; ++i) {
            const QPainterPath::Element& e = path.elementAt(i);
            const QPointF p = t.map(QPointF(e.x, e.y));
            if (e.type == QPainterPath::MoveToElement) {
                d.moveTo(p.x(), p.y());
            } else if (e.type == QPainterPath::LineToElement) {
                d.lineTo(p.x(), p.y());
            } else if (e.type == QPainterPath::CurveToElement && i + 2 < n) {
                const QPainterPath::Element& e2 = path.elementAt(i + 1);
                const QPainterPath::Element& e3 = path.elementAt(i + 2);
                const QPointF p2 = t.map(QPointF(e2.x, e2.y));
                const QPointF p3 = t.map(QPointF(e3.x, e3.y));
                d.cubicTo(p.x(), p.y(), p2.x(), p2.y(), p3.x(), p3.y());
                i += 2;
            }
        }
        return d;
    }

    void updateClip()
    {
        QPainter* p = painter();
        if (!p || !p->hasClipping()) {
            w_.setClip({});
            return;
        }
        const QPainterPath clip = p->combinedTransform().map(p->clipPath());
        w_.setClip(pathData(clip, QTransform()).data());
    }

    SvgWriter& w_;
    bool textAsPaths_;
    QPen pen_;
    QBrush brush_;
    QTransform transform_;
    double opacity_ = 1.0;
};

SvgPaintDevice::SvgPaintDevice(double widthMm, double heightMm, double dotsPerMm, bool textAsPaths)
    : widthMm_(widthMm), heightMm_(heightMm), dotsPerMm_(dotsPerMm), writer_(widthMm, heightMm, dotsPerMm),
      engine_(std::make_unique<SvgPaintEngine>(writer_, textAsPaths))
{
}

SvgPaintDevice::~SvgPaintDevice() = default;

QPaintEngine* SvgPaintDevice::paintEngine() const { return engine_.get(); }

int SvgPaintDevice::metric(PaintDeviceMetric metric) const
{
    const int dpi = static_cast<int>(std::lround(dotsPerMm_ * 25.4));
    switch (metric) {
    case PdmWidth: return static_cast<int>(std::lround(std::min(widthMm_ * dotsPerMm_, double(INT_MAX / 2))));
    case PdmHeight: return static_cast<int>(std::lround(std::min(heightMm_ * dotsPerMm_, double(INT_MAX / 2))));
    case PdmWidthMM: return static_cast<int>(std::lround(std::min(widthMm_, double(INT_MAX / 2))));
    case PdmHeightMM: return static_cast<int>(std::lround(std::min(heightMm_, double(INT_MAX / 2))));
    case PdmNumColors: return INT_MAX;
    case PdmDepth: return 32;
    case PdmDpiX:
    case PdmDpiY:
    case PdmPhysicalDpiX:
    case PdmPhysicalDpiY: return dpi;
    case PdmDevicePixelRatio: return 1;
    case PdmDevicePixelRatioScaled: return static_cast<int>(devicePixelRatioFScale());
    default: return QPaintDevice::metric(metric);
    }
}

} // namespace cartesio
