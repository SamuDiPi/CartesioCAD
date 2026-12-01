#pragma once

#include <QColor>
#include <QSize>
#include <QString>
#include <QVariantMap>

class QApplication;
class QWidget;

namespace cartesio::theme {

// Colori del tema in uso (scuro o chiaro, con il colore principale scelto): li imposta apply() dalla tabella di
// Theme.cpp, la stessa che riceve il QML (palette()). Prima di apply() valgono quelli scuri.
inline const QColor kDrawingBackground{33, 40, 48};
inline QColor kWindow{35, 39, 44};
inline QColor kPanelDark{23, 25, 28};
inline QColor kText{241, 243, 245};
inline QColor kTextMuted{174, 183, 193};
inline QColor kOnAccent{29, 15, 11};   // testo e segni sopra il colore principale
// Nel disegno, che ha il suo sfondo, restano azzurri il menu delle maniglie, la finestra attiva e i campi.
inline const QColor kDrawingAccent{59, 142, 234};
inline QColor kIconCommand{255, 138, 110};
inline QColor kIconNeutral{201, 208, 216};
inline QColor kIconStroke{214, 220, 230};
inline QColor kIconYellow{245, 197, 66};
inline QColor kIconBlue{140, 200, 255};
inline QColor kIconGreen{92, 196, 110};
inline QColor kIconGray{170, 176, 186};

// Colori per nome, "dark" (bool) e "scale" (dimensione del testo): oggetto "themeData" del QML.
const QVariantMap& palette();
// Dimensione di una finestra con la scala dei testi, senza uscire dallo schermo di `widget`.
QSize scaledSize(int width, int height, const QWidget* widget);
// Foglio di stile con i colori al posto di "@nome".
QString styled(const QString& sheet);

// Colori dell'indice colore ACI (1..255). Il 7 è bianco su sfondo scuro.
QColor aciColor(int index);
// Nome del colore: "Rosso", "Giallo", ..., "Colore 34", "DaLayer", "DaBlocco".
QString aciName(int index);

// Applica stile Fusion, colori, foglio di stile e carattere secondo la personalizzazione (UiCustom).
void apply(QApplication& app);

} // namespace cartesio::theme
