#include "app/Theme.h"

#include "app/UiCustom.h"
#include "core/Layer.h"

#include <QApplication>
#include <QFont>
#include <QGuiApplication>
#include <QPalette>
#include <QRegularExpression>
#include <QScreen>
#include <QStyleFactory>
#include <QStyleHints>
#include <QWidget>

#include <algorithm>
#include <iterator>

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

struct Role {
    const char* name;
    const char* dark;
    const char* light;
};

// I contrasti di tutte le combinazioni sono stati misurati: almeno 4,5 per i testi, 3 per bordi e icone.
const Role kRoles[] = {
    {"window", "#23272c", "#f3f4f6"},
    {"bar", "#17191c", "#ffffff"},
    {"border", "#101214", "#c3c9d0"},
    {"border2", "#34393f", "#d3d8de"},
    {"separator", "#343a41", "#d3d8de"},
    {"panelTitle", "#23272c", "#e9ecef"},
    {"raised", "#2a2f35", "#e9ecef"},
    {"row", "#1b1e22", "#ffffff"},
    {"rowAlt", "#202429", "#f5f7f9"},
    {"drawing", "#212830", "#ffffff"},
    {"text", "#f1f3f5", "#1d2229"},
    {"strong", "#ffffff", "#0d1116"},
    {"muted", "#aeb7c1", "#55606b"},
    {"muted2", "#b4bcc6", "#4c5661"},
    {"muted3", "#c9d0d8", "#3a434d"},
    {"disabled", "#858f9a", "#7b858f"},
    {"error", "#ff9fb2", "#b3261e"},
    {"hover", "#343a41", "#e1e5ea"},
    {"buttonHover", "#454c55", "#d3d9df"},
    {"hoverBorder", "#5d6670", "#929ca7"},
    {"hoverBorder2", "#89949f", "#6f7985"},
    {"tabHover", "#2a2f35", "#e9ecef"},
    {"field", "#17191c", "#ffffff"},
    {"fieldBorder", "#68727d", "#7d8792"},
    {"commandBar", "#f023272c", "#f0f8f9fa"},
    {"ok", "#5cc58a", "#1a7040"},
    {"warn", "#e3913a", "#8f4d00"},
    {"bad", "#ff8080", "#b3261e"},
    {"info", "#7ab8ef", "#1d5f9e"},
    {"okBack", "#20382c", "#e0f3e7"},
    {"warnBack", "#5a4a1e", "#fff1cc"},
    {"warnBorder", "#e3b341", "#a87400"},
    {"warnText", "#ffe9a8", "#5a4300"},
    {"badBack", "#3a2528", "#fbe4e2"},
    {"guide", "#ff9a1f", "#c25e00"},
    {"iconNeutral", "#c9d0d8", "#46515c"},
    {"iconStroke", "#d6dce6", "#3a434d"},
    {"iconYellow", "#f5c542", "#b57900"},
    {"iconBlue", "#8cc8ff", "#1f75c4"},
    {"iconGreen", "#5cc46e", "#1f8a3b"},
    {"iconGray", "#aab0ba", "#7b858f"},
};

const char* const kAccentNames[] = {"accent", "accentHover", "accentDown", "accentText", "accentInk", "selection", "checked", "iconCommand"};
constexpr int kAccentColors = static_cast<int>(std::size(kAccentNames));

// Colori principali nell'ordine di UiCustom::accent: per il tema scuro e per quello chiaro.
const char* const kAccents[UiCustom::kAccents][2][kAccentColors] = {
    {{"#ff7a5c", "#ff967d", "#e8654a", "#ffb4a1", "#1d0f0b", "#8a4a3a", "#5a3a32", "#ff8a6e"},   // corallo
     {"#bd3f28", "#a53522", "#8a2b1b", "#a53522", "#ffffff", "#bd3f28", "#f8d9d1", "#b93d27"}},
    {{"#35c2b5", "#5ad6ca", "#22a89c", "#8fe6dd", "#06201e", "#1f6f68", "#244a49", "#4fd0c4"},   // petrolio
     {"#0b756c", "#09625a", "#074f49", "#09625a", "#ffffff", "#0b756c", "#cdebe7", "#0b756c"}},
    {{"#5aa9ff", "#82bfff", "#3f8fe6", "#a9d3ff", "#06182b", "#2b5f96", "#2b4664", "#74b7ff"},   // blu
     {"#1f66b8", "#1a579d", "#154680", "#1a579d", "#ffffff", "#1f66b8", "#d3e5f8", "#1f66b8"}},
    {{"#6ccf7a", "#8cdd97", "#4fb55e", "#abe8b3", "#08200c", "#37733f", "#304c38", "#82d88e"},   // verde
     {"#2a7538", "#23622f", "#1b4e25", "#23622f", "#ffffff", "#2a7538", "#d4ecd8", "#2a7538"}},
    {{"#f0b23e", "#f6c566", "#d69a25", "#f8d48c", "#241803", "#7d5c1e", "#54462a", "#f3be58"},   // ambra
     {"#8a5b00", "#744c00", "#5e3e00", "#744c00", "#ffffff", "#8a5b00", "#f5e4bd", "#8a5b00"}},
};

QVariantMap makePalette()
{
    const UiCustom& custom = uiCustom();
    bool light = custom.theme == UiCustom::Light;
    if (custom.theme == UiCustom::System && QGuiApplication::instance())
        light = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Light;
    QVariantMap out;
    for (const Role& role : kRoles)
        out.insert(QLatin1String(role.name), QLatin1String(light ? role.light : role.dark));
    const auto& accent = kAccents[std::clamp(custom.accent, 0, UiCustom::kAccents - 1)][light ? 1 : 0];
    for (int i = 0; i < kAccentColors; ++i)
        out.insert(QLatin1String(kAccentNames[i]), QLatin1String(accent[i]));
    out.insert(QStringLiteral("dark"), !light);
    out.insert(QStringLiteral("scale"), custom.textSize == 1 ? 1.15 : 1.0);
    return out;
}

QColor named(const char* name)
{
    return QColor(palette().value(QLatin1String(name)).toString());
}

const char* kStyleSheet = R"(
QMainWindow, QDialog { background: @window; }
QWidget { color: @text; }
QToolTip { background: @row; color: @text; border: 1px solid @fieldBorder; padding: 4px; }

/* --- Barra di accesso rapido e titolo --- */
#QuickAccessBar { background: @bar; border-bottom: 1px solid @border; }
#QuickAccessBar QToolButton { padding: 2px; border-radius: 3px; }
#AppButton { background: @accent; border: none; border-radius: 3px; }
#AppButton:hover { background: @accentHover; }
#AppButton::menu-indicator { image: none; width: 0; }
#TitleLabel { color: @muted3; }

/* --- Barra multifunzione --- */
#Ribbon { background: @window; border-bottom: 1px solid @border; }
#RibbonTabs { background: @bar; }
QTabBar#RibbonTabBar::tab {
    background: transparent; color: @muted3; padding: 5px 14px; border: none; margin-right: 1px;
}
QTabBar#RibbonTabBar::tab:selected { background: @window; color: @strong; border-top: 2px solid @accent; }
QTabBar#RibbonTabBar::tab:hover:!selected { background: @raised; }
#RibbonPage { background: @window; }
#RibbonPanel { background: @window; border-right: 1px solid @row; }
#RibbonPanelTitle { background: @window; color: @muted2; padding: 2px 6px; font-size: 8pt; }
#RibbonPanel QToolButton { border: 1px solid transparent; border-radius: 2px; padding: 1px 3px; }
#RibbonPanel QToolButton:hover { background: @hover; border: 1px solid @hoverBorder; }
#RibbonPanel QToolButton:pressed, #RibbonPanel QToolButton:checked { background: @checked; border: 1px solid @accent; }
#RibbonPanel QToolButton:disabled { color: @disabled; }

/* --- Schede dei file --- */
#FileTabsBar { background: @bar; border-bottom: 1px solid @border; }
QTabBar#FileTabs::tab {
    background: @raised; color: @muted3; padding: 5px 12px; border: 1px solid @border2; border-bottom: none;
    margin-right: 2px; min-width: 90px;
}
QTabBar#FileTabs::tab:selected { background: @drawing; color: @strong; border-top: 2px solid @accent; }
QTabBar#FileTabs::tab:hover:!selected { background: @hover; }
#NewTabButton { border: none; padding: 2px 8px; color: @muted3; font-size: 13pt; }
#NewTabButton:hover { background: @hover; }

/* --- Riga di comando mobile --- */
#CommandHistory { background: @bar; border: 1px solid @bar;
                  border-bottom: none; padding: 3px 8px; color: @muted3; }
#CommandBar { background: @bar; border: 1px solid @fieldBorder; }
#CommandBar QLineEdit { background: transparent; border: none; color: @strong; selection-background-color: @checked; }
#CommandBar QToolButton { border: none; padding: 2px; }
#CommandBar QToolButton:hover { background: @hover; }
#CommandPrompt { color: @accentText; }

/* --- Barra di stato --- */
QStatusBar { background: @bar; border-top: 1px solid @border; }
QStatusBar::item { border: none; }
#StatusToggle { border: 1px solid transparent; border-radius: 2px; padding: 2px; }
#StatusToggle:hover { background: @hover; }
#StatusToggle:checked { background: @checked; border: 1px solid @accent; }
#ModelTab { background: @drawing; border: 1px solid @accent; padding: 2px 10px; color: @text; }
#ModelTab:hover { background: @raised; }
#CoordLabel { color: @muted3; padding: 0 8px; }

/* --- Controlli --- */
QComboBox { background: @row; border: 1px solid @fieldBorder; border-radius: 2px; padding: 2px 6px; min-height: 18px; }
QComboBox:hover { border: 1px solid @hoverBorder2; }
QComboBox QAbstractItemView { background: @row; border: 1px solid @fieldBorder; selection-background-color: @checked; }
QLineEdit { background: @row; border: 1px solid @fieldBorder; border-radius: 2px; padding: 2px 4px; }
QLineEdit:focus { border: 1px solid @accent; }
QLineEdit:read-only { background: @raised; color: @muted2; }
QPushButton { background: @hover; border: 1px solid @hoverBorder; border-radius: 2px; padding: 4px 14px; }
QPushButton:hover { background: @buttonHover; }
QPushButton:pressed { background: @checked; }
QPushButton:default { border: 1px solid @accent; }

/* --- Menu --- */
QMenuBar { background: @bar; }
QMenu { background: @window; border: 1px solid @fieldBorder; padding: 4px; }
QMenu::item { padding: 5px 28px 5px 24px; }
QMenu::item:selected { background: @checked; }
QMenu::item:disabled { color: @disabled; }
QMenu::separator { height: 1px; background: @hover; margin: 4px 8px; }

/* --- Tavolozze --- */
QDockWidget::title { background: @bar; padding: 5px 8px; text-align: left; border-bottom: 1px solid @border; }
QTableWidget, QTreeWidget, QListWidget {
    background: @row; alternate-background-color: @rowAlt; border: 1px solid @border;
    gridline-color: @hover; selection-background-color: @checked; selection-color: @strong;
}
QHeaderView::section { background: @raised; color: @muted3; border: none; border-right: 1px solid @border2;
                       border-bottom: 1px solid @border2; padding: 4px 6px; }
#PaletteSection { background: @raised; color: @strong; font-weight: bold; padding: 4px 6px; }
#PaletteLabel { color: @muted2; }

/* --- Pagina iniziale --- */
#StartPage { background: @drawing; }
#StartTitle { font-size: 26pt; font-weight: 300; color: @strong; }
#StartSubtitle { color: @muted; font-size: 10pt; }
#StartSection { color: @muted3; font-size: 11pt; font-weight: bold; }
#StartButton { background: @window; border: 1px solid @buttonHover; border-radius: 4px; padding: 12px 18px;
               text-align: left; font-size: 11pt; }
#StartButton:hover { background: @raised; border: 1px solid @accent; }
#RecentList { background: transparent; border: none; font-size: 10pt; }
#RecentList::item { padding: 8px; border-bottom: 1px solid @window; }
#RecentList::item:hover { background: @window; }

/* --- Barre di scorrimento --- */
QScrollBar:vertical { background: @row; width: 12px; }
QScrollBar::handle:vertical { background: @hover; min-height: 24px; border-radius: 4px; margin: 2px; }
QScrollBar:horizontal { background: @row; height: 12px; }
QScrollBar::handle:horizontal { background: @hover; min-width: 24px; border-radius: 4px; margin: 2px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
)";

} // namespace

const QVariantMap& palette()
{
    static const QVariantMap colors = makePalette();   // il cambio vale al prossimo avvio
    return colors;
}

QSize scaledSize(int width, int height, const QWidget* widget)
{
    const double scale = palette().value(QStringLiteral("scale")).toDouble();
    if (scale <= 1.0)
        return {width, height};
    const QSize size(qRound(width * scale), qRound(height * scale));
    const QScreen* screen = widget ? widget->screen() : nullptr;
    const QSize room = screen ? screen->availableSize() - QSize(40, 60) : size;
    return QSize(std::max(width, std::min(size.width(), room.width())), std::max(height, std::min(size.height(), room.height())));
}

QString styled(const QString& sheet)
{
    static const QRegularExpression token(QStringLiteral("@([A-Za-z0-9]+)"));
    QString out;
    qsizetype from = 0;
    for (auto it = token.globalMatch(sheet); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        out += sheet.mid(from, m.capturedStart() - from) + palette().value(m.captured(1)).toString();
        from = m.capturedEnd();
    }
    return out + sheet.mid(from);
}

void apply(QApplication& app)
{
    kWindow = named("window");
    kPanelDark = named("bar");
    kText = named("text");
    kTextMuted = named("muted");
    kOnAccent = named("accentInk");
    kIconCommand = named("iconCommand");
    kIconNeutral = named("iconNeutral");
    kIconStroke = named("iconStroke");
    kIconYellow = named("iconYellow");
    kIconBlue = named("iconBlue");
    kIconGreen = named("iconGreen");
    kIconGray = named("iconGray");

    app.setStyle(QStyleFactory::create("Fusion"));

    QPalette p;
    p.setColor(QPalette::Window, kWindow);
    p.setColor(QPalette::WindowText, kText);
    p.setColor(QPalette::Base, named("row"));
    p.setColor(QPalette::AlternateBase, named("rowAlt"));
    p.setColor(QPalette::ToolTipBase, named("row"));
    p.setColor(QPalette::ToolTipText, kText);
    p.setColor(QPalette::Text, kText);
    p.setColor(QPalette::Button, named("hover"));
    p.setColor(QPalette::ButtonText, kText);
    p.setColor(QPalette::Highlight, named("checked"));
    p.setColor(QPalette::HighlightedText, named("strong"));
    p.setColor(QPalette::PlaceholderText, kTextMuted);
    for (QPalette::ColorRole role : {QPalette::Text, QPalette::ButtonText, QPalette::WindowText})
        p.setColor(QPalette::Disabled, role, named("disabled"));
    app.setPalette(p);

    QFont font(QStringLiteral("Segoe UI"));
    font.setPointSizeF(9.0 * palette().value(QStringLiteral("scale")).toDouble());
    app.setFont(font);

    app.setStyleSheet(styled(QString::fromUtf8(kStyleSheet)));
}

} // namespace cartesio::theme
