#include "app/Ribbon.h"

#include "app/Theme.h"

#include <QQmlContext>
#include <QPointer>
#include <QMenu>

#include <algorithm>
#include <functional>

namespace cartesio {

QObject* RibbonPanel::item(QAction* action)
{
    return new ActionItem(action, this);
}

void RibbonPanel::addLargeButton(QAction* action)
{
    actionColumns_.push_back({action});
    comboColumns_.emplace_back();
    columns_.append(QVariantMap{{QStringLiteral("kind"), QStringLiteral("large")},
                                {QStringLiteral("action"), QVariant::fromValue(item(action))}});
    emit changed();
}

void RibbonPanel::addSmallColumn(const QList<QAction*>& actions, bool showText)
{
    QVariantList list;
    actionColumns_.emplace_back(actions.begin(), actions.end());
    comboColumns_.emplace_back();
    for (QAction* a : actions)
        list.append(QVariant::fromValue(item(a)));
    columns_.append(QVariantMap{{QStringLiteral("kind"), QStringLiteral("small")},
                                {QStringLiteral("actions"), list},
                                {QStringLiteral("showText"), showText}});
    emit changed();
}

void RibbonPanel::setActions(const QList<QAction*>& actions)
{
    // Il QML può ancora mostrare i pulsanti di prima: si eliminano al prossimo giro.
    for (ActionItem* old : findChildren<ActionItem*>())
        old->deleteLater();
    actionColumns_.clear();
    comboColumns_.clear();
    columns_.clear();
    for (int i = 0; i < actions.size(); i += 2)
        addSmallColumn(actions.mid(i, 2));
    emit changed();
}

void RibbonPanel::addComboColumn(std::initializer_list<ComboModel*> combos, std::vector<std::vector<QAction*>> rows)
{
    QVariantList comboList;
    comboColumns_.emplace_back(combos);
    actionColumns_.emplace_back();
    for (const auto& row : rows)
        actionColumns_.back().insert(actionColumns_.back().end(), row.begin(), row.end());
    for (ComboModel* c : combos) {
        c->setParent(this);
        comboList.append(QVariant::fromValue(static_cast<QObject*>(c)));
    }
    QVariantList rowList;
    for (const auto& row : rows) {
        QVariantList r;
        for (QAction* a : row)
            r.append(QVariant::fromValue(item(a)));
        rowList.append(QVariant(r));
    }
    columns_.append(QVariantMap{{QStringLiteral("kind"), QStringLiteral("combos")},
                                {QStringLiteral("combos"), comboList},
                                {QStringLiteral("rows"), rowList}});
    emit changed();
}

QString RibbonPanel::iconUrl() const
{
    for (const auto& column : actionColumns_)
        for (QAction* a : column)
            if (a && !a->icon().isNull())
                return IconProvider::url(a->icon());
    return {};
}

void RibbonPanel::popup(int globalX, int globalY)
{
    auto* menu = new QMenu;
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const QPoint at(globalX, globalY);
    for (std::size_t c = 0; c < actionColumns_.size(); ++c) {
        if (c > 0 && !menu->isEmpty())
            menu->addSeparator();
        // Elenchi a discesa: una voce che apre l'elenco al posto del menu.
        for (ComboModel* combo : comboColumns_[c]) {
            const QString text = combo->tooltip().isEmpty() ? combo->currentText() : combo->tooltip();
            QAction* open = menu->addAction(text + QStringLiteral(": ") + combo->currentText() + QStringLiteral(" \u25BE"));
            QPointer<ComboModel> guard(combo);
            connect(open, &QAction::triggered, combo, [guard, at] {
                if (guard)
                    guard->popup(at.x(), at.y());
            });
        }
        for (QAction* a : actionColumns_[c])
            if (a && a->isVisible())
                menu->addAction(a);   // con il suo menu (varianti) diventa un sottomenu
    }
    menu->popup(at);
}

Ribbon::Ribbon(QWidget* parent) : QQuickWidget(parent)
{
    setupQuickEngine(this);
    setClearColor(theme::kWindow);
    setFocusPolicy(Qt::NoFocus);
    rootContext()->setContextProperty(QStringLiteral("ribbon"), this);
    if (!qmlRootUi())   // nella scena unica il componente lo carica MainView.qml
        setSource(QUrl(QStringLiteral("qrc:/qml/Ribbon.qml")));
    setFixedHeight(kHeight);
}

void Ribbon::arrange(const QStringList& tabs, const QList<QPair<QString, QStringList>>& panels)
{
    const auto rank = [](const QStringList& order, const QString& name) {
        const int i = order.indexOf(name);
        return i < 0 ? static_cast<int>(order.size()) : i;
    };
    std::stable_sort(tabs_.begin(), tabs_.end(), [&](const Tab& a, const Tab& b) { return rank(tabs, a.title) < rank(tabs, b.title); });
    for (const auto& [tab, order] : panels)
        for (Tab& t : tabs_)
            if (t.title == tab)
                std::stable_sort(t.panels.begin(), t.panels.end(), [&](const RibbonPanel* a, const RibbonPanel* b) {
                    return rank(order, a->title()) < rank(order, b->title());
                });
    emit changed();
}

RibbonPanel* Ribbon::addPanel(const QString& tab, const QString& title)
{
    auto it = std::find_if(tabs_.begin(), tabs_.end(), [&tab](const Tab& t) { return t.title == tab; });
    if (it == tabs_.end()) {
        tabs_.push_back({tab, {}});
        it = tabs_.end() - 1;
    }
    auto* panel = new RibbonPanel(title, this);
    it->panels.append(panel);
    emit changed();
    return panel;
}

void Ribbon::setQuickAccess(QAction* app, const QList<QAction*>& actions)
{
    app_ = new ActionItem(app, this);
    setQuickActions(actions);
}

void Ribbon::setQuickActions(const QList<QAction*>& actions)
{
    const QVariantList old = quick_;
    quick_.clear();
    for (QAction* a : actions)
        quick_.append(QVariant::fromValue(static_cast<QObject*>(new ActionItem(a, this))));
    emit changed();
    for (const QVariant& v : old)
        v.value<QObject*>()->deleteLater();
}

void Ribbon::setSearchAction(QAction* action)
{
    search_ = new ActionItem(action, this);
    emit changed();
}

void Ribbon::setFavorites(const QString& tab, const QString& panel, const QList<QAction*>& actions, const QString& hint)
{
    if (!favorites_) {
        favorites_ = addPanel(tab, panel);
        favorites_->setHint(hint);
    }
    favorites_->setActions(actions);
}

std::vector<std::pair<QString, QAction*>> Ribbon::actions() const
{
    std::vector<std::pair<QString, QAction*>> out;
    for (const Tab& t : tabs_)
        for (RibbonPanel* p : t.panels) {
            if (p == favorites_)
                continue;
            for (const auto& column : p->actionColumns())
                for (QAction* a : column)
                    if (a && (t.shown || a->objectName().startsWith(QLatin1String("cmd."))))
                        out.emplace_back(t.title + QStringLiteral(" > ") + p->title(), a);
        }
    return out;
}

bool Ribbon::contextualShown() const
{
    const QString title = visibleTitle(currentShown_);
    return std::any_of(tabs_.begin(), tabs_.end(), [&title](const Tab& t) { return t.contextual && t.title == title; });
}

void Ribbon::updateHeight()
{
    if (!qmlRootUi())   // nella scena unica l'altezza la decide MainView.qml
        setFixedHeight(expanded() ? kHeight : kHeaderHeight);
    emit modeChanged();
}

void Ribbon::setMode(int mode)
{
    if (mode_ == mode)
        return;
    mode_ = mode;
    opened_ = false;
    updateHeight();
}

void Ribbon::closeFloating()
{
    if (!opened_)
        return;
    opened_ = false;
    updateHeight();
}

void Ribbon::tabClicked(int index)
{
    // Barra chiusa: un altro clic sulla stessa scheda la richiude.
    opened_ = mode_ == 2 && !(opened_ && index == currentShown_);
    lastUserTab_ = visibleTitle(index);
    currentShown_ = index;
    updateHeight();
}

void Ribbon::actionMenu(QObject* item, int globalX, int globalY)
{
    if (const auto* a = qobject_cast<ActionItem*>(item); a && a->action())
        emit actionMenuRequested(a->action(), QPoint(globalX, globalY));
}

void Ribbon::setTitle(const QString& title)
{
    if (title_ != title) {
        title_ = title;
        emit titleChanged();
    }
}

bool Ribbon::setHighlight(const QString& label)
{
    auto norm = [](const QAction* a) {
        QString t = a->text();
        return t.replace(u'\n', u' ').remove(u'&');
    };
    QString found, tab;
    if (!label.isEmpty())
        for (const Tab& t : tabs_) {
            if (!t.shown || !found.isEmpty())
                continue;
            for (RibbonPanel* p : t.panels)
                for (const auto& column : p->actionColumns())
                    for (QAction* a : column) {
                        if (!a || !found.isEmpty())
                            continue;
                        bool match = norm(a) == label;
                        if (!match && a->menu())
                            for (QAction* sub : a->menu()->actions())
                                match = match || norm(sub) == label;
                        if (match) {
                            found = norm(a);
                            tab = t.title;
                        }
                    }
        }
    highlight_ = found;
    if (!tab.isEmpty())
        selectTab(tab);
    emit highlightChanged();
    updateHeight();
    return !found.isEmpty() || label.isEmpty();
}

QStringList Ribbon::describe() const
{
    QStringList out;
    std::function<void(const QString&, QAction*)> add = [&](const QString& where, QAction* a) {
        if (!a)
            return;
        QString text = a->text();
        text.replace(u'\n', u' ').remove(u'&');
        const QString tip = a->toolTip();
        const int c = tip.indexOf(QLatin1String("Comando: "));
        const QString command = c >= 0 ? tip.mid(c + 9).section(u'\n', 0, 0).trimmed() : QString();
        out << QStringLiteral("%1 > %2%3").arg(where, text, command.isEmpty() ? QString() : QStringLiteral(" [%1]").arg(command));
        // Le varianti del menu (il pulsante stesso può esserci di nuovo: una volta sola, e solo un livello).
        if (a->menu() && !where.contains(QLatin1String(" > ") + text))
            for (QAction* sub : a->menu()->actions())
                if (!sub->isSeparator() && sub != a)
                    add(where + QStringLiteral(" > ") + text, sub);
    };
    for (const Tab& t : tabs_)
        for (RibbonPanel* p : t.panels)
            for (const auto& column : p->actionColumns())
                for (QAction* a : column)
                    add(t.title + QStringLiteral(" > ") + p->title(), a);
    return out;
}

QVariantList Ribbon::tabs() const
{
    QVariantList out;
    for (const Tab& t : tabs_) {
        if (!t.shown)
            continue;
        QVariantList panels;
        for (RibbonPanel* p : t.panels)
            panels.append(QVariant::fromValue(static_cast<QObject*>(p)));
        out.append(QVariantMap{{QStringLiteral("title"), t.title},
                               {QStringLiteral("panels"), panels},
                               {QStringLiteral("contextual"), t.contextual}});
    }
    return out;
}

int Ribbon::visibleIndex(const QString& title) const
{
    int index = 0;
    for (const Tab& t : tabs_) {
        if (!t.shown)
            continue;
        if (t.title == title)
            return index;
        ++index;
    }
    return -1;
}

QString Ribbon::visibleTitle(int index) const
{
    for (const Tab& t : tabs_)
        if (t.shown && index-- == 0)
            return t.title;
    return {};
}

void Ribbon::setContextual(const QString& tab)
{
    for (Tab& t : tabs_)
        if (t.title == tab) {
            t.contextual = true;
            t.shown = false;
        }
    emit changed();
}

void Ribbon::showContextual(const QString& tab, bool on, bool select)
{
    for (Tab& t : tabs_)
        if (t.title == tab && t.contextual && t.shown != on) {
            // La scheda scelta resta quella (le posizioni cambiano: si ritrova per nome).
            const QString keep = visibleTitle(currentShown_);
            t.shown = on;
            emit changed();
            int index = select ? (on ? visibleIndex(tab) : visibleIndex(lastUserTab_)) : visibleIndex(keep);
            if (index < 0)
                index = visibleIndex(lastUserTab_);
            selectedTab_ = std::max(0, index);
            currentShown_ = selectedTab_;
            emit selectedTabChanged();
            updateHeight();
        }
}

} // namespace cartesio
