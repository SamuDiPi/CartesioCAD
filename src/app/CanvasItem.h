#pragma once

// Il disegno dentro la scena QML della finestra principale (interfaccia tutta in QML).
//
// CadCanvas (tipo QML "CadCanvas") mostra la vista di un disegno (CadView, che resta la logica: zoom, snap,
// comandi, mirino) con il disegno su GPU (DrawingItem) e sopra un livello disegnato con QPainter (mirino,
// maniglie, anteprime, pulsanti di navigazione). Mouse e rotella arrivano alla CadView come prima. Senza GPU (scene graph
// software) il livello disegna anche il disegno.

#include "app/CadView.h"

#include <QPointer>
#include <QQuickItem>
#include <QQuickPaintedItem>

#include <optional>
#include <vector>

namespace cartesio {

class CadView;
class DrawingItem;
class CadCanvas;

// Una parte del livello sopra il disegno (CadView::OverlayPart). Con una parte sola l'item è grande quanto il suo
// contenuto e si ridipinge solo se il contenuto è cambiato: muovere il mouse non ricarica sulla GPU un'immagine
// grande quanto la vista. Con All (CARTESIO_OVERLAY_FULL=1, come prima) copre tutta la vista e si ridipinge sempre.
class CanvasOverlay : public QQuickPaintedItem {
    Q_OBJECT

public:
    CanvasOverlay(CadCanvas& canvas, CadView::OverlayPart part);
    void paint(QPainter* painter) override;
    // Dalla vista: qualcosa può essere cambiato.
    void refresh();
    // La vista ha cambiato dimensione: si ridisegna comunque.
    void forget() { recorded_.clear(); }

private:
    CadCanvas& canvas_;
    CadView::OverlayPart part_;
    QByteArray recorded_;   // comandi di disegno dell'ultima volta (QPicture), per sapere se è cambiato qualcosa
};

class CadCanvas : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QObject* view READ viewObject WRITE setView NOTIFY viewChanged)

public:
    explicit CadCanvas(QQuickItem* parent = nullptr);
    ~CadCanvas() override;

    QObject* viewObject() const;
    void setView(QObject* view);
    CadView* view() const { return view_; }
    bool software() const { return software_; }

    // Dalla CadView: è cambiato qualcosa da ridisegnare (scena se serve, livello sopra sempre).
    void requestUpdate();

signals:
    void viewChanged();

protected:
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void hoverEnterEvent(QHoverEvent* event) override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void hoverLeaveEvent(QHoverEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    bool event(QEvent* event) override;   // pizzico sul touchpad (gesto nativo)
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void itemChange(ItemChange change, const ItemChangeData& data) override;
    // Fondo della vista sotto il disegno: si vede attorno alla texture spostata durante pan e zoom.
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;

private:
    void rebuild();
    void useSoftware();
    void syncSize();

    QPointer<CadView> view_;
    DrawingItem* drawing_ = nullptr;

public:
    DrawingItem* drawingItem() const { return drawing_; }

private:
    std::vector<CanvasOverlay*> overlays_;   // parti del livello sopra, dal basso in alto
    bool software_ = false;
    CadView::GpuItemsSync gpu_;
    std::optional<QPointF> lastHover_;   // ultimo movimento passato alla vista (senza tasti premuti)
    Qt::KeyboardModifiers lastHoverModifiers_;
    QColor background_;
    DrawingItem* selectionItem_ = nullptr;   // selezione sopra la texture del disegno
};

} // namespace cartesio
