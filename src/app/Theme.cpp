#include "app/Theme.h"

#include "core/Layer.h"

#include <QApplication>
#include <QFont>
#include <QPalette>
#include <QStyleFactory>

namespace cartesio::theme {

QColor aciColor(int index)
{
    switch (index) {
    case 1: return {255, 0, 0};
    case 2: return {255, 255, 0};
    case 3: return {0, 255, 0};
    case 4: return {0, 255, 255};
    case 5: return {0, 0, 255};
    case 6: return {255, 0, 255};
    case 7: return {255, 255, 255};
    case 8: return {128, 128, 128};
    case 9: return {192, 192, 192};
    default: break;
    }
    if (index >= 10 && index <= 249) {
        // 24 tinte ogni 15°, ciascuna con 5 luminosità, piena e attenuata.
        const int hueStep = (index - 10) / 10;
        const int sub = (index - 10) % 10;
        static constexpr double values[] = {1.0, 0.8, 0.6, 0.5, 0.3};
        const double saturation = (sub % 2 == 0) ? 1.0 : 0.5;
        return QColor::fromHsvF(static_cast<float>(hueStep * 15 / 360.0), static_cast<float>(saturation),
                                static_cast<float>(values[sub / 2]));
    }
    if (index >= 250 && index <= 255) {
        static constexpr int grays[] = {51, 91, 132, 173, 214, 255};
        const int g = grays[index - 250];
        return {g, g, g};
    }
    return {255, 255, 255};
}

QString aciName(int index)
{
    switch (index) {
    case kColorByLayer: return QStringLiteral("DaLayer");
    case kColorByBlock: return QStringLiteral("DaBlocco");
    case 1: return QStringLiteral("Rosso");
    case 2: return QStringLiteral("Giallo");
    case 3: return QStringLiteral("Verde");
    case 4: return QStringLiteral("Ciano");
    case 5: return QStringLiteral("Blu");
    case 6: return QStringLiteral("Magenta");
    case 7: return QStringLiteral("Bianco");
    default: return QStringLiteral("Colore %1").arg(index);
    }
}

namespace {

const char* kStyleSheet = R"(
QMainWindow, QDialog { background: #23272c; }
QWidget { color: #f1f3f5; }
QToolTip { background: #1b1e22; color: #f1f3f5; border: 1px solid #68727d; padding: 4px; }

/* --- Barra di accesso rapido e titolo --- */
#QuickAccessBar { background: #17191c; border-bottom: 1px solid #101214; }
#QuickAccessBar QToolButton { padding: 2px; border-radius: 3px; }
#AppButton { background: #ff7a5c; border: none; border-radius: 3px; }
#AppButton:hover { background: #ff967d; }
#AppButton::menu-indicator { image: none; width: 0; }
#TitleLabel { color: #c9d0d8; }

/* --- Barra multifunzione --- */
#Ribbon { background: #23272c; border-bottom: 1px solid #101214; }
#RibbonTabs { background: #17191c; }
QTabBar#RibbonTabBar::tab {
    background: transparent; color: #c9d0d8; padding: 5px 14px; border: none; margin-right: 1px;
}
QTabBar#RibbonTabBar::tab:selected { background: #23272c; color: #ffffff; border-top: 2px solid #ff7a5c; }
QTabBar#RibbonTabBar::tab:hover:!selected { background: #2a2f35; }
#RibbonPage { background: #23272c; }
#RibbonPanel { background: #23272c; border-right: 1px solid #1b1e22; }
#RibbonPanelTitle { background: #23272c; color: #b4bcc6; padding: 2px 6px; font-size: 8pt; }
#RibbonPanel QToolButton { border: 1px solid transparent; border-radius: 2px; padding: 1px 3px; }
#RibbonPanel QToolButton:hover { background: #343a41; border: 1px solid #5d6670; }
#RibbonPanel QToolButton:pressed, #RibbonPanel QToolButton:checked { background: #5a3a32; border: 1px solid #ff7a5c; }
#RibbonPanel QToolButton:disabled { color: #858f9a; }

/* --- Schede dei file --- */
#FileTabsBar { background: #17191c; border-bottom: 1px solid #101214; }
QTabBar#FileTabs::tab {
    background: #2a2f35; color: #c9d0d8; padding: 5px 12px; border: 1px solid #34393f; border-bottom: none;
    margin-right: 2px; min-width: 90px;
}
QTabBar#FileTabs::tab:selected { background: #212830; color: #ffffff; border-top: 2px solid #ff7a5c; }
QTabBar#FileTabs::tab:hover:!selected { background: #343a41; }
#NewTabButton { border: none; padding: 2px 8px; color: #c9d0d8; font-size: 13pt; }
#NewTabButton:hover { background: #343a41; }

/* --- Riga di comando mobile --- */
#CommandHistory { background: rgba(23, 25, 28, 200); border: 1px solid rgba(80, 90, 105, 120);
                  border-bottom: none; padding: 3px 8px; color: #cfd5de; }
#CommandBar { background: rgba(35, 39, 44, 240); border: 1px solid #68727d; }
#CommandBar QLineEdit { background: transparent; border: none; color: #ffffff; selection-background-color: #8a4a3a; }
#CommandBar QToolButton { border: none; padding: 2px; }
#CommandBar QToolButton:hover { background: #343a41; }
#CommandPrompt { color: #ffb4a1; }

/* --- Barra di stato --- */
QStatusBar { background: #17191c; border-top: 1px solid #101214; }
QStatusBar::item { border: none; }
#StatusToggle { border: 1px solid transparent; border-radius: 2px; padding: 2px; }
#StatusToggle:hover { background: #343a41; }
#StatusToggle:checked { background: #5a3a32; border: 1px solid #ff7a5c; }
#ModelTab { background: #212830; border: 1px solid #ff7a5c; padding: 2px 10px; color: #e6e6e6; }
#ModelTab:hover { background: #2a2f35; }
#CoordLabel { color: #c9d0d8; padding: 0 8px; }

/* --- Controlli --- */
QComboBox { background: #1b1e22; border: 1px solid #68727d; border-radius: 2px; padding: 2px 6px; min-height: 18px; }
QComboBox:hover { border: 1px solid #89949f; }
QComboBox QAbstractItemView { background: #1b1e22; border: 1px solid #68727d; selection-background-color: #5a3a32; }
QLineEdit { background: #1b1e22; border: 1px solid #68727d; border-radius: 2px; padding: 2px 4px; }
QLineEdit:focus { border: 1px solid #ff7a5c; }
QLineEdit:read-only { background: #2a2f35; color: #b4bcc6; }
QPushButton { background: #343a41; border: 1px solid #5d6670; border-radius: 2px; padding: 4px 14px; }
QPushButton:hover { background: #454c55; }
QPushButton:pressed { background: #5a3a32; }
QPushButton:default { border: 1px solid #ff7a5c; }

/* --- Menu --- */
QMenuBar { background: #17191c; }
QMenu { background: #23272c; border: 1px solid #68727d; padding: 4px; }
QMenu::item { padding: 5px 28px 5px 24px; }
QMenu::item:selected { background: #5a3a32; }
QMenu::item:disabled { color: #858f9a; }
QMenu::separator { height: 1px; background: #343a41; margin: 4px 8px; }

/* --- Tavolozze --- */
QDockWidget::title { background: #17191c; padding: 5px 8px; text-align: left; border-bottom: 1px solid #101214; }
QTableWidget, QTreeWidget, QListWidget {
    background: #1b1e22; alternate-background-color: #202429; border: 1px solid #101214;
    gridline-color: #343a41; selection-background-color: #5a3a32; selection-color: #ffffff;
}
QHeaderView::section { background: #2a2f35; color: #c9d0d8; border: none; border-right: 1px solid #34393f;
                       border-bottom: 1px solid #34393f; padding: 4px 6px; }
#PaletteSection { background: #2a2f35; color: #ffffff; font-weight: bold; padding: 4px 6px; }
#PaletteLabel { color: #b4bcc6; }

/* --- Pagina iniziale --- */
#StartPage { background: #212830; }
#StartTitle { font-size: 26pt; font-weight: 300; color: #ffffff; }
#StartSubtitle { color: #aeb7c1; font-size: 10pt; }
#StartSection { color: #c9d0d8; font-size: 11pt; font-weight: bold; }
#StartButton { background: #23272c; border: 1px solid #454c55; border-radius: 4px; padding: 12px 18px;
               text-align: left; font-size: 11pt; }
#StartButton:hover { background: #2a2f35; border: 1px solid #ff7a5c; }
#RecentList { background: transparent; border: none; font-size: 10pt; }
#RecentList::item { padding: 8px; border-bottom: 1px solid #23272c; }
#RecentList::item:hover { background: #23272c; }

/* --- Barre di scorrimento --- */
QScrollBar:vertical { background: #1b1e22; width: 12px; }
QScrollBar::handle:vertical { background: #343a41; min-height: 24px; border-radius: 4px; margin: 2px; }
QScrollBar:horizontal { background: #1b1e22; height: 12px; }
QScrollBar::handle:horizontal { background: #343a41; min-width: 24px; border-radius: 4px; margin: 2px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
)";

} // namespace

void apply(QApplication& app)
{
    app.setStyle(QStyleFactory::create("Fusion"));

    QPalette p;
    p.setColor(QPalette::Window, kWindow);
    p.setColor(QPalette::WindowText, kText);
    p.setColor(QPalette::Base, QColor(27, 30, 34));
    p.setColor(QPalette::AlternateBase, QColor(32, 36, 41));
    p.setColor(QPalette::ToolTipBase, QColor(27, 30, 34));
    p.setColor(QPalette::ToolTipText, kText);
    p.setColor(QPalette::Text, kText);
    p.setColor(QPalette::Button, QColor(52, 58, 65));
    p.setColor(QPalette::ButtonText, kText);
    p.setColor(QPalette::Highlight, QColor(90, 58, 50));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::PlaceholderText, kTextMuted);
    p.setColor(QPalette::Disabled, QPalette::Text, QColor(133, 143, 154));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(133, 143, 154));
    p.setColor(QPalette::Disabled, QPalette::WindowText, QColor(133, 143, 154));
    app.setPalette(p);

    QFont font(QStringLiteral("Segoe UI"));
    font.setPointSizeF(9.0);
    app.setFont(font);

    app.setStyleSheet(QString::fromUtf8(kStyleSheet));
}

} // namespace cartesio::theme
