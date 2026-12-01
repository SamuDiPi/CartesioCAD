#include "app/Icons.h"

#include "app/Theme.h"
#include "core/Vec2.h"

#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>

#include <cmath>

namespace cartesio {

namespace {

using namespace theme;

// Tutte le icone sono disegnate su una tela di 32x32 unità.
QPen stroke(const QColor& c, double w = 2.0)
{
    QPen p(c, w);
    p.setCapStyle(Qt::RoundCap);
    p.setJoinStyle(Qt::RoundJoin);
    return p;
}

void bulb(QPainter& p, bool on)
{
    const QColor glass = on ? kIconYellow : QColor(120, 128, 140);
    p.setPen(stroke(on ? QColor(255, 230, 140) : QColor(150, 158, 170), 1.5));
    p.setBrush(glass);
    p.drawEllipse(QPointF(16, 12), 8, 8);
    p.setBrush(QColor(170, 176, 186));
    p.setPen(Qt::NoPen);
    p.drawRect(QRectF(12, 19, 8, 7));
    p.setPen(stroke(QColor(90, 96, 106), 1.0));
    p.drawLine(QPointF(12, 22), QPointF(20, 22));
    p.drawLine(QPointF(12, 24.5), QPointF(20, 24.5));
    p.setBrush(Qt::NoBrush);
}

void lock(QPainter& p, bool closed)
{
    p.setPen(stroke(kIconStroke, 2.2));
    QPainterPath shackle;
    if (closed) {
        shackle.moveTo(10, 15);
        shackle.lineTo(10, 10);
        shackle.arcTo(QRectF(10, 4, 12, 12), 180, -180);
        shackle.lineTo(22, 15);
    } else {
        shackle.moveTo(10, 15);
        shackle.lineTo(10, 7);
        shackle.arcTo(QRectF(10, 1, 12, 12), 180, -180);
    }
    p.drawPath(shackle);
    p.setPen(stroke(closed ? kIconYellow : QColor(170, 176, 186), 1.2));
    p.setBrush(closed ? kIconYellow : QColor(170, 176, 186));
    p.drawRoundedRect(QRectF(7, 15, 18, 13), 2, 2);
    p.setBrush(Qt::NoBrush);
}

enum class Tint { Command, Neutral };

struct PathIcon {
    const char* path;
    Tint tint;
};

const PathIcon* pathIcon(Icon id)
{
    switch (id) {
#define ICON(name, color, data) \
    case Icon::name: { \
        static const PathIcon icon{data, Tint::color}; \
        return &icon; \
    }
#include "app/IconPaths.inc"
#undef ICON
    default: return nullptr;
    }
}

// Arco di ellisse (senza rotazione) da `from` a `to`, come il comando A dei percorsi SVG.
void arcTo(QPainterPath& path, QPointF from, double rx, double ry, bool large, bool sweep, QPointF to)
{
    rx = std::abs(rx);
    ry = std::abs(ry);
    if (from == to || rx == 0.0 || ry == 0.0) {
        path.lineTo(to);
        return;
    }
    const double dx = (from.x() - to.x()) / 2.0, dy = (from.y() - to.y()) / 2.0;
    const double grow = dx * dx / (rx * rx) + dy * dy / (ry * ry);
    if (grow > 1.0) {   // raggi troppo piccoli per unire i due punti
        rx *= std::sqrt(grow);
        ry *= std::sqrt(grow);
    }
    const double a = rx * rx * dy * dy + ry * ry * dx * dx;
    double k = std::sqrt(std::max(0.0, (rx * rx * ry * ry - a) / a));
    if (large == sweep)
        k = -k;
    const double cx = k * rx * dy / ry, cy = -k * ry * dx / rx;
    const QPointF center(cx + (from.x() + to.x()) / 2.0, cy + (from.y() + to.y()) / 2.0);
    const double start = std::atan2((dy - cy) / ry, (dx - cx) / rx);
    double angle = std::atan2((-dy - cy) / ry, (-dx - cx) / rx) - start;
    if (sweep && angle < 0.0)
        angle += 2.0 * kPi;
    if (!sweep && angle > 0.0)
        angle -= 2.0 * kPi;
    // In Qt gli angoli crescono in senso antiorario, con y verso l'alto.
    path.arcTo(QRectF(center.x() - rx, center.y() - ry, 2 * rx, 2 * ry), -start * 180.0 / kPi, -angle * 180.0 / kPi);
}

// Percorso di IconPaths.inc. Comandi: M L H V A Z; le coordinate in più dopo M valgono come L.
QPainterPath parsePath(const char* text)
{
    QPainterPath path;
    QPointF at, start;
    char command = 0;
    const char* c = text;
    const auto skip = [&c] {
        while (*c == ' ' || *c == ',')
            ++c;
    };
    const auto number = [&c, &skip] {
        skip();
        const char* begin = c;
        if (*c == '-')
            ++c;
        bool dot = false;
        while ((*c >= '0' && *c <= '9') || (*c == '.' && !dot)) {
            dot = dot || *c == '.';
            ++c;
        }
        return QByteArray(begin, c - begin).toDouble();
    };
    for (skip(); *c; skip()) {
        const char* before = c;
        if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z'))
            command = *c++;
        const bool relative = command >= 'a';
        const QPointF origin = relative ? at : QPointF();
        switch (relative ? command - 'a' + 'A' : command) {
        case 'M':
        case 'L': {
            const double x = number(), y = number();
            at = origin + QPointF(x, y);
            if (command == 'M' || command == 'm') {
                path.moveTo(at);
                start = at;
                command = relative ? 'l' : 'L';
            } else {
                path.lineTo(at);
            }
            break;
        }
        case 'H':
            at.setX(origin.x() + number());
            path.lineTo(at);
            break;
        case 'V':
            at.setY(origin.y() + number());
            path.lineTo(at);
            break;
        case 'A': {
            const double rx = number(), ry = number();
            number();   // rotazione: sempre 0
            const bool large = number() != 0.0, sweep = number() != 0.0;
            const double x = number(), y = number();
            const QPointF to = origin + QPointF(x, y);
            arcTo(path, at, rx, ry, large, sweep, to);
            at = to;
            break;
        }
        case 'Z':
            path.closeSubpath();
            at = start;
            break;
        default: return path;
        }
        if (c == before)   // carattere non previsto: ci si ferma invece di girare a vuoto
            return path;
    }
    return path;
}

void draw(QPainter& p, Icon id)
{
    if (const PathIcon* icon = pathIcon(id)) {
        p.scale(32.0 / 24.0, 32.0 / 24.0);
        p.setPen(stroke(icon->tint == Tint::Command ? kIconCommand : kIconNeutral, 1.7));
        p.drawPath(parsePath(icon->path));
        return;
    }
    switch (id) {
    case Icon::AppLogo:
    case Icon::AppMark: {
        const QColor mark = id == Icon::AppMark ? kOnAccent : QColor(Qt::white);
        p.setPen(stroke(mark, 3.2));
        p.drawArc(QRectF(7, 7, 18, 18), 45 * 16, 270 * 16);
        p.setPen(stroke(mark, 1.4));
        p.drawLine(QPointF(16, 3), QPointF(16, 29));
        p.drawLine(QPointF(3, 16), QPointF(29, 16));
        break;
    }
    case Icon::LayerCurrentMark:
        p.setPen(stroke(kIconGreen, 3.6));
        p.drawLine(QPointF(7, 17), QPointF(13, 24));
        p.drawLine(QPointF(13, 24), QPointF(26, 8));
        break;

    case Icon::BulbOn: bulb(p, true); break;
    case Icon::BulbOff: bulb(p, false); break;
    case Icon::Sun:
        p.setPen(stroke(kIconYellow, 2.0));
        p.setBrush(kIconYellow);
        p.drawEllipse(QPointF(16, 16), 6, 6);
        p.setBrush(Qt::NoBrush);
        for (int i = 0; i < 8; ++i) {
            const double a = i * kPi / 4;
            p.drawLine(QPointF(16 + 9 * std::cos(a), 16 + 9 * std::sin(a)),
                       QPointF(16 + 13 * std::cos(a), 16 + 13 * std::sin(a)));
        }
        break;
    case Icon::Snowflake:
        p.setPen(stroke(QColor(140, 200, 255), 2.0));
        for (int i = 0; i < 3; ++i) {
            const double a = i * kPi / 3;
            const QPointF d(12 * std::cos(a), 12 * std::sin(a));
            p.drawLine(QPointF(16, 16) - d, QPointF(16, 16) + d);
        }
        break;
    case Icon::LockOpen: lock(p, false); break;
    case Icon::LockClosed: lock(p, true); break;

    case Icon::Lineweight:
        // Tre linee di spessore crescente.
        p.setPen(stroke(kIconStroke, 1.2));
        p.drawLine(QPointF(5, 8), QPointF(27, 8));
        p.setPen(stroke(kIconStroke, 2.6));
        p.drawLine(QPointF(5, 15), QPointF(27, 15));
        p.setPen(stroke(kIconNeutral, 4.5));
        p.drawLine(QPointF(5, 24), QPointF(27, 24));
        break;
    default: break;   // in IconPaths.inc
    }
}

QIcon build(Icon id)
{
    QIcon result;
    for (int size : {16, 20, 24, 32, 40, 48, 64}) {
        QPixmap pm(size, size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(size / 32.0, size / 32.0);
        draw(p, id);
        p.end();
        result.addPixmap(pm);
    }
    return result;
}

} // namespace

QIcon icon(Icon id)
{
    static QHash<int, QIcon> cache;
    const int key = static_cast<int>(id);
    auto it = cache.find(key);
    if (it == cache.end())
        it = cache.insert(key, build(id));
    return it.value();
}

// Icona fatta da una o due lettere (pulsanti di formattazione: G, C, S, barrato...).
QIcon glyphIcon(const QString& text, bool bold, bool italic, int decoration)
{
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    QFont f(QStringLiteral("Segoe UI"));
    f.setPixelSize(text.size() > 1 ? 17 : 22);
    f.setBold(bold);
    f.setItalic(italic);
    p.setFont(f);
    p.setPen(QColor(222, 226, 232));
    const QRect r(0, 0, 32, 32);
    p.drawText(r, Qt::AlignCenter, text);
    const QRectF box = p.boundingRect(r, Qt::AlignCenter, text);
    p.setPen(QPen(QColor(222, 226, 232), 2.0));
    if (decoration == 1)   // sottolineato
        p.drawLine(QPointF(box.left() + 2, box.bottom() - 3), QPointF(box.right() - 2, box.bottom() - 3));
    if (decoration == 2)   // sopralineato
        p.drawLine(QPointF(box.left() + 2, box.top() + 4), QPointF(box.right() - 2, box.top() + 4));
    if (decoration == 3)   // barrato
        p.drawLine(QPointF(box.left() + 1, box.center().y() + 1), QPointF(box.right() - 1, box.center().y() + 1));
    return QIcon(pm);
}

} // namespace cartesio
