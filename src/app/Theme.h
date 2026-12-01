#pragma once

#include <QColor>
#include <QString>

class QApplication;

namespace cartesio::theme {

// Palette del tema Grafite (la stessa di qml/Theme.qml).
inline const QColor kDrawingBackground{33, 40, 48};
inline const QColor kWindow{35, 39, 44};
inline const QColor kPanel{42, 47, 53};
inline const QColor kPanelDark{27, 30, 34};
inline const QColor kBorder{16, 18, 20};
inline const QColor kText{241, 243, 245};
inline const QColor kTextMuted{174, 183, 193};
inline const QColor kAccent{255, 122, 92};
inline const QColor kOnAccent{29, 15, 11};   // testo e segni sopra il corallo
// Nel disegno restano azzurri il menu delle maniglie, la finestra attiva e i campi: si distinguono dai comandi.
inline const QColor kDrawingAccent{59, 142, 234};
inline const QColor kIconCommand{255, 138, 110};
inline const QColor kIconNeutral{201, 208, 216};
inline const QColor kIconStroke{214, 220, 230};
inline const QColor kIconYellow{245, 197, 66};
inline const QColor kIconBlue{88, 166, 255};
inline const QColor kIconRed{232, 86, 86};
inline const QColor kIconGreen{92, 196, 110};

// Colori dell'indice colore ACI (1..255). Il 7 è bianco su sfondo scuro.
QColor aciColor(int index);
// Nome del colore: "Rosso", "Giallo", ..., "Colore 34", "DaLayer", "DaBlocco".
QString aciName(int index);

// Applica stile Fusion, palette scura, foglio di stile e carattere.
void apply(QApplication& app);

} // namespace cartesio::theme
