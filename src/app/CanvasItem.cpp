#include "app/CanvasItem.h"
#include <QMimeData>

#include "app/CadView.h"
#include "app/GpuView.h"

#include <QCursor>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPicture>
#include <QQuickWindow>
#include <QSGRectangleNode>
#include <QSGRendererInterface>

#include <algorithm>
#include <cmath>

namespace cartesio {

// ============================================================ livello sopra

CanvasOverlay::CanvasOverlay(CadCanvas& canvas, CadView::OverlayPart part)
    : QQuickPaintedItem(&canvas), canvas_(canvas), part_(part)
{
    setAntialiasing(true);
    setFillColor(Qt::transparent);
}

void CanvasOverlay::paint(QPainter* painter)
{
    CadView* view = canvas_.view();
    if (!view)
        return;
    if (part_ == CadView::OverlayPart::All) {
        if (canvas_.software())
            view->paintSoftware(*painter);   // senza GPU: tutto il disegno
        else
            view->paintOverlay(*painter);    // con la GPU: solo mirino, maniglie, anteprime...
        return;
    }
    // L'item comincia in (x, y) della vista: si disegna come se fosse grande quanto la vista.
    painter->translate(-x(), -y());
    view->paintOverlayPart(*painter, part_);
}

void CanvasOverlay::refresh()
{
    CadView* view = canvas_.view();
    if (part_ == CadView::OverlayPart::All || !view) {
        update();
        return;
    }
    // Si registra cosa si disegnerebbe (costa poco: niente pixel). Uguale a prima: niente da fare.
    QPicture picture;
    {
        QPainter p(&picture);
        view->paintOverlayPart(p, part_);
    }
    QByteArray data(picture.data(), static_cast<qsizetype>(picture.size()));
    if (data == recorded_ && !recorded_.isEmpty())
        return;
    recorded_ = std::move(data);
    const QRect bounds = picture.boundingRect();
    if (!bounds.isValid() || bounds.isEmpty()) {
        setVisible(false);
        return;
    }
    // Contenuto con un margine (antialias, punte delle linee), dentro la vista, a passi di 32 pixel: muovendo il mouse
    // l'immagine cambia dimensione di rado.
    constexpr int margin = 4, step = 32;
    const QRect area(0, 0, static_cast<int>(std::ceil(canvas_.width())), static_cast<int>(std::ceil(canvas_.height())));
    const QRect r = bounds.adjusted(-margin, -margin, margin, margin) & area;
    if (r.isEmpty()) {
        setVisible(false);
        return;
    }
    const auto down = [](int v) { return v >= 0 ? v / step * step : -((-v + step - 1) / step) * step; };
    const int left = std::max(0, down(r.left())), top = std::max(0, down(r.top()));
    const int right = std::min(area.right() + 1, down(r.right() + step)), bottom = std::min(area.bottom() + 1, down(r.bottom() + step));
    setVisible(true);
    setPosition(QPointF(left, top));
    setSize(QSizeF(right - left, bottom - top));
    update();
}

// ============================================================ canvas

CadCanvas::CadCanvas(QQuickItem* parent) : QQuickItem(parent)
{
    setAcceptedMouseButtons(Qt::AllButtons);
    setAcceptHoverEvents(true);
    setFlag(ItemAcceptsDrops, true);   // simboli dalla tavolozza Blocchi
    setFlag(ItemHasContents, true);   // il fondo (updatePaintNode)
    setClip(true);
    // Livello sopra: tutto in un item (senza GPU, o CARTESIO_OVERLAY_FULL=1) oppure in tre parti, dal basso in alto.
    overlays_ = {new CanvasOverlay(*this, CadView::OverlayPart::All), new CanvasOverlay(*this, CadView::OverlayPart::Grips),
                 new CanvasOverlay(*this, CadView::OverlayPart::Fixed), new CanvasOverlay(*this, CadView::OverlayPart::Live)};
    for (std::size_t i = 0; i < overlays_.size(); ++i)
        overlays_[i]->setZ(1.0 + 0.1 * static_cast<double>(i));
}

CadCanvas::~CadCanvas()
{
    if (view_)
        view_->detachCanvas(this);
}

QObject* CadCanvas::viewObject() const
{
    return view_.data();
}

void CadCanvas::setView(QObject* object)
{
    auto* view = qobject_cast<CadView*>(object);
    if (view == view_)
        return;
    if (view_)
        view_->detachCanvas(this);
    view_ = view;
    if (view_)
        view_->attachCanvas(this);
    rebuild();
    emit viewChanged();
}

void CadCanvas::rebuild()
{
    delete drawing_;
    drawing_ = nullptr;
    delete selectionItem_;
    selectionItem_ = nullptr;
    gpu_ = {};
    if (view_ && !software_ && window()) {
        if (window()->rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
            software_ = true;
        } else {
            const bool layered = !qEnvironmentVariableIsSet("CARTESIO_NOLAYER");
            drawing_ = new DrawingItem(*view_, this, layered ? DrawingItem::Part::Scene : DrawingItem::Part::Full);
            drawing_->setZ(0);
            if (layered) {
                selectionItem_ = new DrawingItem(*view_, this, DrawingItem::Part::Selection);
                selectionItem_->setZ(0.5);
                connect(selectionItem_, &DrawingItem::softwareFallback, this, &CadCanvas::useSoftware, Qt::QueuedConnection);
            }
            // Il disegno va in una texture (layer di Qt Quick) riusata finché non cambia: muovendo il mouse si
            // ridisegnano solo mirino e anteprime, non le decine di migliaia di linee (fotogrammi da 8-18 ms a
            // pochi ms su una pianta grande di prova). 4 campioni come la vista a widget: linee antialias.
            if (QObject* layer = drawing_->property("layer").value<QObject*>()) {
                layer->setProperty("enabled", !qEnvironmentVariableIsSet("CARTESIO_NOLAYER"));
                layer->setProperty("samples", 4);
                layer->setProperty("smooth", true);   // pan e zoom veloci: la texture scalata sfuma invece di fare i quadretti
            }
            connect(drawing_, &DrawingItem::softwareFallback, this, &CadCanvas::useSoftware, Qt::QueuedConnection);
        }
    }
    syncSize();
    requestUpdate();
}

void CadCanvas::useSoftware()
{
    software_ = true;
    rebuild();
}

void CadCanvas::syncSize()
{
    const QSizeF s = size();
    if (view_)
        view_->resize(std::max(1, static_cast<int>(s.width())), std::max(1, static_cast<int>(s.height())));
    if (drawing_)
        drawing_->setViewSize(s, selectionItem_ ? CadView::sceneMargin() : 0.0);
    if (selectionItem_)
        selectionItem_->setSize(s);
    overlays_.front()->setSize(s);
    for (CanvasOverlay* o : overlays_)
        o->forget();
}

void CadCanvas::requestUpdate()
{
    if (!view_)
        return;
    // Il disegno (nella texture) solo se cambiano disegno o vista; la selezione nel suo item. Dentro una finestra
    // di layout attiva la selezione sta nel disegno.
    if (drawing_)
        view_->syncGpuItems(drawing_, selectionItem_, gpu_);
    if (const QColor bg = view_->viewBackground(); bg != background_) {
        background_ = bg;
        update();
    }
    static const bool full = qEnvironmentVariableIsSet("CARTESIO_OVERLAY_FULL");
    const bool parts = !software_ && !full;
    overlays_.front()->setVisible(!parts);
    if (!parts) {
        for (std::size_t i = 1; i < overlays_.size(); ++i)
            overlays_[i]->setVisible(false);
        overlays_.front()->update();
        return;
    }
    for (std::size_t i = 1; i < overlays_.size(); ++i)
        overlays_[i]->refresh();
}

void CadCanvas::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size()) {
        syncSize();
        requestUpdate();
        update();   // il fondo
    }
}

QSGNode* CadCanvas::updatePaintNode(QSGNode* old, UpdatePaintNodeData*)
{
    if (!window() || software_) {
        delete old;
        return nullptr;
    }
    auto* node = static_cast<QSGRectangleNode*>(old);
    if (!node)
        node = window()->createRectangleNode();
    node->setRect(boundingRect());
    node->setColor(background_.isValid() ? background_ : QColor(Qt::black));
    return node;
}

void CadCanvas::itemChange(ItemChange change, const ItemChangeData& data)
{
    QQuickItem::itemChange(change, data);
    if (change == ItemSceneChange && data.window)
        rebuild();
}

// ------------------------------------------------------------ eventi

void CadCanvas::mousePressEvent(QMouseEvent* event)
{
    ++canvasPressCount;
    if (clickLogging())
        logClick(QStringLiteral("tela: premuto %1 in %2,%3").arg(int(event->button())).arg(event->position().x(), 0, 'f', 1).arg(event->position().y(), 0, 'f', 1));
    lastHover_.reset();   // dopo un clic il primo movimento si valuta sempre
    event->accept();
    if (view_)
        view_->mousePressEvent(event);
    event->accept();   // si tiene il mouse fino al rilascio
}

void CadCanvas::mouseMoveEvent(QMouseEvent* event)
{
    if (view_)
        view_->mouseMoveEvent(event);
}

void CadCanvas::mouseReleaseEvent(QMouseEvent* event)
{
    if (clickLogging())
        logClick(QStringLiteral("tela: rilasciato %1 in %2,%3").arg(int(event->button())).arg(event->position().x(), 0, 'f', 1).arg(event->position().y(), 0, 'f', 1));
    if (view_)
        view_->mouseReleaseEvent(event);
}

void CadCanvas::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (view_)
        view_->mouseDoubleClickEvent(event);
    event->accept();
}

void CadCanvas::hoverEnterEvent(QHoverEvent* event)
{
    if (!view_)
        return;
    lastHover_.reset();
    QEnterEvent enter(event->position(), mapToScene(event->position()), mapToGlobal(event->position()));
    view_->enterEvent(&enter);
}

void CadCanvas::hoverMoveEvent(QHoverEvent* event)
{
    if (!view_)
        return;
    // Qt Quick rimanda il movimento nella stessa posizione dopo i fotogrammi (al più ogni 100 ms): per la vista non è
    // cambiato niente (pan, zoom e modifiche aggiornano già il mirino), e ridisegnare chiederebbe solo un altro fotogramma.
    if (lastHover_ && *lastHover_ == event->position() && lastHoverModifiers_ == event->modifiers())
        return;
    lastHover_ = event->position();
    lastHoverModifiers_ = event->modifiers();
    QMouseEvent move(QEvent::MouseMove, event->position(), mapToGlobal(event->position()), Qt::NoButton, Qt::NoButton,
                     event->modifiers());
    move.setTimestamp(event->timestamp());
    view_->mouseMoveEvent(&move);
}

void CadCanvas::hoverLeaveEvent(QHoverEvent*)
{
    if (!view_)
        return;
    lastHover_.reset();
    QEvent leave(QEvent::Leave);
    view_->leaveEvent(&leave);
}

void CadCanvas::dragEnterEvent(QDragEnterEvent* event)
{
    if (view_ && event->mimeData()->hasFormat(CadView::blockMimeType()))
        event->acceptProposedAction();
    else
        event->ignore();
}

void CadCanvas::dragMoveEvent(QDragMoveEvent* event)
{
    if (view_ && event->mimeData()->hasFormat(CadView::blockMimeType())) {
        event->acceptProposedAction();
        QMouseEvent move(QEvent::MouseMove, event->position(), mapToGlobal(event->position()), Qt::NoButton, Qt::NoButton,
                         Qt::NoModifier);
        view_->mouseMoveEvent(&move);   // il mirino segue il simbolo
    } else {
        event->ignore();
    }
}

void CadCanvas::dropEvent(QDropEvent* event)
{
    if (!view_ || !event->mimeData()->hasFormat(CadView::blockMimeType())) {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
    view_->dropBlock(QString::fromUtf8(event->mimeData()->data(CadView::blockMimeType())), event->position());
}

bool CadCanvas::event(QEvent* event)
{
    if (event->type() == QEvent::NativeGesture && view_) {
        auto* gesture = static_cast<QNativeGestureEvent*>(event);
        if (gesture->gestureType() == Qt::ZoomNativeGesture) {
            view_->pinchZoom(gesture->position(), gesture->value());
            event->accept();
            return true;
        }
    }
    return QQuickItem::event(event);
}

void CadCanvas::wheelEvent(QWheelEvent* event)
{
    if (view_)
        view_->wheelEvent(event);
    event->accept();
}

} // namespace cartesio
