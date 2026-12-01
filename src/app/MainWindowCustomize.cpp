// Personalizzazione: catalogo dei comandi, ricerca (Ctrl+K), preferiti, accesso rapido, scorciatoie, alias, barra di
// stato, spazi di lavoro, esportazione delle preferenze e finestra PERSONALIZZA.

#include "app/MainWindow.h"

#include "app/AppOptions.h"
#include "app/CommandSearch.h"
#include "app/DrawingWidget.h"
#include "app/FormDialog.h"
#include "app/MainView.h"
#include "app/Ribbon.h"
#include "app/UiCustom.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QJsonDocument>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QSaveFile>
#include <QVBoxLayout>

#include <algorithm>

namespace cartesio {

namespace {

// Una scorciatoia non deve impedire di scrivere nella riga di comando: serve Ctrl o Alt, oppure un tasto funzione.
// Ctrl+Alt è AltGr: sulla tastiera italiana scrive @, # e le parentesi.
bool validShortcut(const QKeySequence& keys)
{
    if (keys.count() != 1)
        return false;
    const QKeyCombination k = keys[0];
    const bool ctrl = k.keyboardModifiers().testFlag(Qt::ControlModifier);
    const bool alt = k.keyboardModifiers().testFlag(Qt::AltModifier);
    if (k.key() >= Qt::Key_F1 && k.key() <= Qt::Key_F24)
        return !(alt && k.key() == Qt::Key_F4);
    return ctrl != alt;
}

QString actionName(const QAction* action)
{
    QString t = action->text();
    return t.replace(QLatin1Char('\n'), QLatin1Char(' ')).remove(QLatin1Char('&'));
}

template <typename T>
bool moveItem(QList<T>& list, int from, int step)
{
    const int to = from + step;
    if (from < 0 || from >= list.size() || to < 0 || to >= list.size())
        return false;
    list.move(from, to);
    return true;
}

} // namespace

// ============================================================ comandi

std::vector<CommandEntry> MainWindow::commandCatalog() const
{
    std::vector<CommandEntry> out;
    QSet<const QAction*> seen;
    QMap<QString, std::size_t> ids;
    const auto add = [&](const QString& where, QAction* a) {
        if (!a || a->isSeparator() || !a->isVisible() || seen.contains(a) || actionName(a).isEmpty())
            return;
        seen.insert(a);
        const QString id = a->objectName();
        if (!id.isEmpty() && ids.contains(id)) {   // lo stesso comando con un altro nome o in un altro gruppo
            out[ids.value(id)].keywords += QLatin1Char(' ') + actionName(a) + QLatin1Char(' ') + where;
            return;
        }
        ids.insert(id, out.size());
        CommandEntry e;
        e.id = actionsById_.contains(id) ? id : QString();
        e.name = actionName(a);
        e.where = where;
        e.command = id.startsWith(QLatin1String("cmd.")) ? id.mid(4) : a->property("command").toString();
        e.action = a;
        e.keywords = a->toolTip().section(QLatin1Char('\n'), 0, 0);
        out.push_back(e);
    };
    for (const auto& [where, action] : ribbon_->actions()) {
        // Un pulsante con il solo menu (senza identificativo) non ha un comando proprio: valgono le sue voci.
        if (!action->menu() || !action->objectName().isEmpty())
            add(where, action);
        if (action->menu())
            for (QAction* sub : action->menu()->actions())
                if (!sub->menu())
                    add(where, sub);
    }
    // Menu dell'applicazione (senza i documenti recenti).
    if (const auto* app = qobject_cast<ActionItem*>(ribbon_->appAction()); app && app->action() && app->action()->menu())
        for (QAction* a : app->action()->menu()->actions()) {
            if (!a->menu())
                add(tr("Menu dell'applicazione"), a);
            else if (a->menu() != recentMenu_)
                for (QAction* sub : a->menu()->actions())
                    add(tr("Menu dell'applicazione"), sub);
        }
    for (QAction* a : statusToggles_)
        add(tr("Barra di stato"), a);
    for (auto it = actionsById_.begin(); it != actionsById_.end(); ++it)
        add(tr("Tastiera"), it.value());
    return out;
}

void MainWindow::showCommandSearch()
{
    CommandSearch dialog(commandCatalog(), this);
    dialog.isFavorite = [](const QString& id) { return uiCustom().favorites.contains(id); };
    dialog.toggleFavorite = [this](const QString& id) { toggleFavorite(id); };
    const QPoint corner = mapToGlobal(QPoint(std::max(0, (width() - dialog.width()) / 2), 46));
    dialog.move(corner);
    dialog.exec();
}

void MainWindow::toggleFavorite(const QString& id)
{
    UiCustom& c = uiCustom();
    if (c.favorites.contains(id))
        c.favorites.removeAll(id);
    else if (c.favorites.size() < UiCustom::kMaxCommands)
        c.favorites << id;
    else
        print(tr("I preferiti sono al massimo %1.").arg(UiCustom::kMaxCommands));
    c.save();
    applyCustomization();
}

// ============================================================ applicazione

void MainWindow::collectActions()
{
    // Il primo con lo stesso identificativo: gli altri pulsanti dello stesso comando non prendono la scorciatoia.
    for (QAction* a : findChildren<QAction*>()) {
        const QString id = a->objectName();
        if (id.isEmpty() || actionsById_.contains(id))
            continue;
        actionsById_.insert(id, a);
        defaultShortcuts_.insert(id, a->shortcut());
    }
}

QList<QAction*> MainWindow::actionsFor(const QStringList& ids) const
{
    QList<QAction*> out;
    for (const QString& id : ids)
        if (QAction* a = actionsById_.value(id))
            out << a;
    return out;
}

// Scorciatoie che valgono con questa personalizzazione: prima quelle scelte, poi le predefinite rimaste libere.
QMap<QString, QKeySequence> MainWindow::effectiveShortcuts(const UiCustom& c) const
{
    QMap<QString, QKeySequence> out;
    QSet<QString> used;
    const auto take = [&](const QString& id, const QKeySequence& keys) {
        const QString text = keys.toString(QKeySequence::PortableText);
        if (text.isEmpty() || used.contains(text))
            return;
        used.insert(text);
        out.insert(id, keys);
    };
    for (auto it = c.shortcuts.begin(); it != c.shortcuts.end(); ++it) {
        const QKeySequence keys = QKeySequence::fromString(it.value(), QKeySequence::PortableText);
        if (actionsById_.contains(it.key()) && validShortcut(keys))
            take(it.key(), keys);
    }
    for (auto it = defaultShortcuts_.begin(); it != defaultShortcuts_.end(); ++it)
        if (!c.shortcuts.contains(it.key()))
            take(it.key(), it.value());
    return out;
}

void MainWindow::applyCustomization()
{
    const UiCustom& c = uiCustom();
    const QMap<QString, QKeySequence> keys = effectiveShortcuts(c);
    for (auto it = actionsById_.begin(); it != actionsById_.end(); ++it)
        if (it.value()->shortcut() != keys.value(it.key()))
            it.value()->setShortcut(QKeySequence());   // prima si liberano, così due scambi non si ostacolano
    for (auto it = keys.begin(); it != keys.end(); ++it)
        if (actionsById_[it.key()]->shortcut() != it.value())
            actionsById_[it.key()]->setShortcut(it.value());

    ribbon_->setQuickActions(actionsFor(c.quick));
    ribbon_->setFavorites(tr("Preferiti"), tr("Comandi preferiti"), actionsFor(c.favorites),
                          tr("Tasto destro su un comando della barra per aggiungerlo qui"));
    ribbon_->setMode(c.ribbonMode);
    QList<QAction*> toggles;
    for (QAction* a : statusToggles_)
        if (!c.hiddenToggles.contains(a->objectName()))
            toggles << a;
    status_->setToggles(toggles);
}

QString MainWindow::resolveAlias(const QString& text) const
{
    const QString word = text.trimmed().toUpper();
    const auto it = uiCustom().aliases.constFind(word);
    return it == uiCustom().aliases.constEnd() ? text : it.value();
}

void MainWindow::showActionMenu(QAction* action, const QPoint& globalPos)
{
    const QString id = action ? action->objectName() : QString();
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (actionsById_.contains(id)) {
        UiCustom& c = uiCustom();
        const auto changed = [this] {
            uiCustom().save();
            applyCustomization();
        };
        menu->addAction(c.favorites.contains(id) ? tr("Togli dai preferiti") : tr("Aggiungi ai preferiti"), this,
                        [this, id] { toggleFavorite(id); });
        if (c.favorites.contains(id) && ribbon_->currentTabTitle() == tr("Preferiti")) {
            const int at = static_cast<int>(c.favorites.indexOf(id));
            menu->addAction(tr("Sposta prima"), this, [id, changed] {
                if (moveItem(uiCustom().favorites, static_cast<int>(uiCustom().favorites.indexOf(id)), -1))
                    changed();
            })->setEnabled(at > 0);
            menu->addAction(tr("Sposta dopo"), this, [id, changed] {
                if (moveItem(uiCustom().favorites, static_cast<int>(uiCustom().favorites.indexOf(id)), 1))
                    changed();
            })->setEnabled(at + 1 < c.favorites.size());
        }
        const bool quick = c.quick.contains(id);
        menu->addAction(quick ? tr("Togli dall'accesso rapido") : tr("Aggiungi all'accesso rapido"), this, [id, quick, changed] {
            if (quick)
                uiCustom().quick.removeAll(id);
            else
                uiCustom().quick << id;
            changed();
        });
        menu->addSeparator();
    }
    menu->addAction(tr("Personalizza..."), this, [this] { showCustomize(); });
    menu->popup(globalPos);
}

// ============================================================ spazi di lavoro

QList<Workspace> MainWindow::builtinWorkspaces() const
{
    const auto panels = [](std::initializer_list<int> on) {
        QList<bool> out(6, false);
        for (int i : on)
            out[i] = true;
        return out;
    };
    return {{tr("Disegno"), tr("Disegno"), panels({MainView::Properties}), 320, 440},
            {tr("Impianti"), tr("Impianto"), panels({MainView::Plant, MainView::Circuits}), 320, 440},
            {tr("Stampa"), tr("Stampa e PDF"), panels({}), 320, 440}};
}

void MainWindow::applyWorkspace(const Workspace& w)
{
    for (int p = 0; p < w.panels.size() && p <= MainView::Guide; ++p)
        if (panelShown(p) != w.panels[p])
            showPanel(p, w.panels[p]);
    if (mainView_) {
        mainView_->setLeftWidth(w.leftWidth);
        mainView_->setRightWidth(w.rightWidth);
    }
    ribbon_->selectTab(w.tab);
    print(tr("Spazio di lavoro: %1.").arg(w.name));
}

Workspace MainWindow::currentWorkspace(const QString& name) const
{
    Workspace w;
    w.name = name.simplified().left(40);
    w.tab = ribbon_->currentTabTitle();
    for (int p = MainView::Properties; p <= MainView::Guide; ++p)
        w.panels << panelShown(p);
    if (mainView_) {
        w.leftWidth = mainView_->leftWidth();
        w.rightWidth = mainView_->rightWidth();
    }
    return w;
}

void MainWindow::fillWorkspaceMenu(QMenu* menu)
{
    menu->clear();
    for (const Workspace& w : builtinWorkspaces() + uiCustom().workspaces)
        menu->addAction(w.name, this, [this, w] { applyWorkspace(w); });
    menu->addSeparator();
    menu->addAction(tr("Salva quello attuale..."), this, [this] { saveWorkspace(this); });
}

bool MainWindow::saveWorkspace(QWidget* parent)
{
    QString name;
    FormDialog ask(tr("Salva lo spazio di lavoro"), FormDialog::Ok | FormDialog::Cancel, parent);
    ask.text(tr("Nome:"), name);
    ask.note(tr("Si salvano i pannelli aperti, la loro larghezza e la scheda della barra. Un nome già usato si sostituisce."));
    ask.setSize(420, 180);
    if (ask.exec() != QDialog::Accepted || name.simplified().isEmpty())
        return false;
    const Workspace w = currentWorkspace(name);
    auto& list = uiCustom().workspaces;
    const auto it = std::find_if(list.begin(), list.end(),
                                 [&w](const Workspace& o) { return o.name.compare(w.name, Qt::CaseInsensitive) == 0; });
    if (it != list.end())
        *it = w;
    else if (list.size() < 20)
        list << w;
    else {
        print(tr("Gli spazi di lavoro sono al massimo 20."));
        return false;
    }
    uiCustom().save();
    return true;
}

// ============================================================ esportazione e importazione

bool MainWindow::exportPreferences(const QString& path, QString* error) const
{
    QSaveFile file(path);
    const QByteArray text = QJsonDocument(uiCustom().toJson()).toJson(QJsonDocument::Indented);
    if (file.open(QIODevice::WriteOnly) && file.write(text) == text.size() && file.commit())
        return true;
    if (error)
        *error = tr("Impossibile scrivere %1.").arg(QDir::toNativeSeparators(path));
    return false;
}

bool MainWindow::importPreferences(const QString& path, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = tr("Impossibile leggere %1.").arg(QDir::toNativeSeparators(path));
        return false;
    }
    UiCustom imported;
    if (!UiCustom::fromJson(file.read(1024 * 1024), imported, error))
        return false;
    // Abbreviazioni solo verso comandi che esistono.
    for (auto it = imported.aliases.begin(); it != imported.aliases.end();)
        it = commandWords_.contains(it.value()) ? std::next(it) : imported.aliases.erase(it);
    uiCustom() = imported;
    uiCustom().save();
    applyCustomization();
    return true;
}

// ============================================================ finestra Personalizza

void MainWindow::showCustomize(int page)
{
    UiCustom c = uiCustom();
    const std::vector<CommandEntry> catalog = commandCatalog();
    const auto nameOf = [this](const QString& id) {
        const QAction* a = actionsById_.value(id);
        return a ? actionName(a) : id;
    };

    FormDialog dialog(tr("Personalizza"), FormDialog::Ok | FormDialog::Cancel | FormDialog::Apply, this);

    // ---------------------------------------------------------------- aspetto
    dialog.page(tr("Aspetto"));
    dialog.group(tr("Tema"));
    dialog.choice(tr("Tema:"), {{tr("Scuro"), 0}, {tr("Chiaro"), 1}, {tr("Come il sistema"), 2}}, c.theme,
                  [&c](const QVariant& v) { c.theme = v.toInt(); });
    dialog.choice(tr("Colore principale:"),
                  {{tr("Corallo"), 0}, {tr("Petrolio"), 1}, {tr("Blu"), 2}, {tr("Verde"), 3}, {tr("Ambra"), 4}}, c.accent,
                  [&c](const QVariant& v) { c.accent = v.toInt(); });
    dialog.choice(tr("Dimensione del testo:"), {{tr("Normale"), 0}, {tr("Grande"), 1}}, c.textSize,
                  [&c](const QVariant& v) { c.textSize = v.toInt(); });
    dialog.note(tr("Tema, colore e dimensione del testo valgono al prossimo avvio. Lo sfondo del disegno si sceglie a parte, "
                   "in Opzioni > Visualizza."));
    dialog.group(tr("Barra dei comandi"));
    dialog.choice(tr("Mostra:"),
                  {{tr("Nomi e icone"), 0}, {tr("Solo icone"), 1}, {tr("Chiusa: si apre cliccando una scheda"), 2}},
                  c.ribbonMode, [&c](const QVariant& v) { c.ribbonMode = v.toInt(); });
    dialog.group(tr("Preferenze su un altro PC"));
    bool imported = false;
    dialog.buttonsRow({{tr("Esporta..."), [&] {
                            QString path = QFileDialog::getSaveFileName(&dialog, tr("Esporta le preferenze"),
                                                                        QStringLiteral("CartesioCAD-preferenze.json"),
                                                                        tr("Preferenze (*.json)"));
                            QString error;
                            if (!path.isEmpty() && !exportPreferences(path, &error))
                                QMessageBox::warning(&dialog, tr("Esporta le preferenze"), error);
                        }},
                       {tr("Importa..."), [&] {
                            const QString path = QFileDialog::getOpenFileName(&dialog, tr("Importa le preferenze"), QString(),
                                                                              tr("Preferenze (*.json)"));
                            if (path.isEmpty()
                                || QMessageBox::question(&dialog, tr("Importa le preferenze"),
                                                         tr("Le preferenze di questa finestra saranno sostituite da quelle del file. "
                                                            "Continuare?"))
                                       != QMessageBox::Yes)
                                return;
                            QString error;
                            if (!importPreferences(path, &error)) {
                                QMessageBox::warning(&dialog, tr("Importa le preferenze"), error);
                                return;
                            }
                            imported = true;
                            dialog.reject();   // si riapre con le preferenze importate
                        }}});
    dialog.note(tr("Il file contiene le scelte già salvate di questa finestra, compresi i nomi dei tuoi spazi di lavoro: se lo "
                   "passi ad altri, non usare nomi di clienti. Non contiene percorsi, file recenti, stampanti o dati dei "
                   "disegni. Prima di esportare le ultime modifiche, premi Applica."));

    // ---------------------------------------------------------------- preferiti e accesso rapido
    dialog.page(tr("Comandi"));
    int which = 0, available = -1, chosen = -1;
    QString filter;
    QStringList shown;
    int availableField = -1, chosenField = -1;
    const auto target = [&]() -> QStringList& { return which == 0 ? c.favorites : c.quick; };
    const auto refresh = [&] {
        if (availableField < 0 || chosenField < 0)   // i campi si stanno ancora creando
            return;
        QStringList names;
        shown.clear();
        for (const CommandEntry& e : filter.trimmed().isEmpty() ? catalog : searchCommands(catalog, filter, 100))
            if (!e.id.isEmpty() && !target().contains(e.id)) {
                shown << e.id;
                names << QStringLiteral("%1   (%2)").arg(e.name, e.where);
            }
        available = std::min<int>(std::max(available, 0), static_cast<int>(shown.size()) - 1);
        dialog.setItems(availableField, names, available);
        names.clear();
        for (const QString& id : target())
            names << nameOf(id);
        chosen = std::min<int>(std::max(chosen, 0), static_cast<int>(names.size()) - 1);
        dialog.setItems(chosenField, names, chosen);
    };
    const auto addChosen = [&] {
        if (available >= 0 && available < shown.size() && target().size() < UiCustom::kMaxCommands) {
            target() << shown[available];
            chosen = static_cast<int>(target().size()) - 1;
            refresh();
        }
    };
    dialog.choice(tr("Elenco:"), {{tr("Scheda Preferiti"), 0}, {tr("Accesso rapido (accanto al logo)"), 1}}, which,
                  [&](const QVariant& v) {
                      which = v.toInt();
                      available = chosen = 0;
                      refresh();
                  });
    dialog.text(tr("Cerca:"), filter,
                [&](const QString& t) {
                    if (t != filter) {
                        filter = t;
                        available = 0;
                        refresh();
                    }
                },
                tr("nome o comando"));
    availableField = dialog.list({}, 0, [&](int i) { available = i; }, [&](int) { addChosen(); });
    dialog.buttonsRow({{tr("Aggiungi"), addChosen}});
    chosenField = dialog.list({}, 0, [&](int i) { chosen = i; });
    const auto shift = [&](int step) {
        if (moveItem(target(), chosen, step)) {
            chosen += step;
            refresh();
        }
    };
    dialog.buttonsRow({{tr("Su"), [&] { shift(-1); }},
                       {tr("Giù"), [&] { shift(1); }},
                       {tr("Togli"), [&] {
                            if (chosen >= 0 && chosen < target().size()) {
                                target().removeAt(chosen);
                                refresh();
                            }
                        }},
                       {tr("Predefiniti"), [&] {
                            target() = which == 0 ? QStringList() : UiCustom::defaultQuick();
                            refresh();
                        }}});
    refresh();

    // ---------------------------------------------------------------- scorciatoie
    dialog.page(tr("Scorciatoie"));
    QString keyFilter;
    QStringList keyIds;
    int keyRow = 0, keyField = -1, keyNote = -1;
    const auto refreshKeys = [&] {
        if (keyField < 0)
            return;
        const auto keys = effectiveShortcuts(c);
        QStringList names;
        keyIds.clear();
        for (const CommandEntry& e : keyFilter.trimmed().isEmpty() ? catalog : searchCommands(catalog, keyFilter, 100))
            if (!e.id.isEmpty()) {
                keyIds << e.id;
                const QString text = keys.value(e.id).toString(QKeySequence::NativeText);
                names << QStringLiteral("%1   %2   (%3)").arg(text.isEmpty() ? QStringLiteral("-") : text, e.name, e.where);
            }
        keyRow = std::min<int>(std::max(keyRow, 0), static_cast<int>(keyIds.size()) - 1);
        dialog.setItems(keyField, names, keyRow);
    };
    const auto changeKeys = [&] {
        if (keyRow < 0 || keyRow >= keyIds.size())
            return;
        const QString id = keyIds[keyRow];
        QDialog ask(&dialog);
        ask.setWindowTitle(tr("Scorciatoia"));
        auto* layout = new QVBoxLayout(&ask);
        layout->addWidget(new QLabel(tr("Premi i tasti per: %1").arg(nameOf(id)), &ask));
        auto* edit = new QKeySequenceEdit(&ask);
        edit->setMaximumSequenceLength(1);
        layout->addWidget(edit);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &ask);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &ask, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &ask, &QDialog::reject);
        edit->setFocus();
        if (ask.exec() != QDialog::Accepted || edit->keySequence().isEmpty())
            return;
        const QKeySequence keys = edit->keySequence();
        if (!validShortcut(keys)) {
            dialog.setFieldText(keyNote, tr("Scegli Ctrl o Alt con un altro tasto, oppure un tasto funzione: gli altri tasti "
                                            "servono per scrivere (anche Ctrl+Alt, che è AltGr)."));
            return;
        }
        const QString other = effectiveShortcuts(c).key(keys);
        if (!other.isEmpty() && other != id) {
            if (QMessageBox::question(&dialog, tr("Scorciatoia"),
                                      tr("%1 è già usata da \"%2\". Assegnarla a \"%3\"?")
                                          .arg(keys.toString(QKeySequence::NativeText), nameOf(other), nameOf(id)))
                != QMessageBox::Yes)
                return;
            c.shortcuts.insert(other, QString());
        }
        c.shortcuts.insert(id, keys.toString(QKeySequence::PortableText));
        dialog.setFieldText(keyNote, tr("%1: %2").arg(nameOf(id), keys.toString(QKeySequence::NativeText)));
        refreshKeys();
    };
    dialog.text(tr("Cerca:"), keyFilter,
                [&](const QString& t) {
                    if (t != keyFilter) {
                        keyFilter = t;
                        keyRow = 0;
                        refreshKeys();
                    }
                },
                tr("nome o comando"));
    keyField = dialog.list({}, 0, [&](int i) { keyRow = i; }, [&](int) { changeKeys(); });
    dialog.buttonsRow({{tr("Cambia..."), changeKeys},
                       {tr("Togli"), [&] {
                            if (keyRow >= 0 && keyRow < keyIds.size()) {
                                c.shortcuts.insert(keyIds[keyRow], QString());
                                refreshKeys();
                            }
                        }},
                       {tr("Predefinita"), [&] {
                            if (keyRow >= 0 && keyRow < keyIds.size()) {
                                c.shortcuts.remove(keyIds[keyRow]);
                                refreshKeys();
                            }
                        }},
                       {tr("Tutte predefinite"), [&] {
                            c.shortcuts.clear();
                            refreshKeys();
                        }}});
    keyNote = dialog.note(tr("Doppio clic su un comando per cambiarne i tasti."));
    refreshKeys();

    // ---------------------------------------------------------------- alias
    dialog.page(tr("Alias"));
    QStringList aliasNames;
    int aliasRow = 0, aliasField = -1, aliasNote = -1;
    QString alias, command;
    const auto refreshAliases = [&] {
        aliasNames = c.aliases.keys();
        QStringList lines;
        for (const QString& a : aliasNames)
            lines << QStringLiteral("%1   =   %2").arg(a, c.aliases.value(a));
        aliasRow = std::min<int>(std::max(aliasRow, 0), static_cast<int>(lines.size()) - 1);
        dialog.setItems(aliasField, lines, aliasRow);
    };
    dialog.text(tr("Abbreviazione:"), alias, tr("per esempio LL"));
    dialog.text(tr("Comando:"), command, tr("per esempio LINE"));
    dialog.buttonsRow({{tr("Aggiungi o sostituisci"), [&] {
                            const QString a = alias.trimmed().toUpper(), w = command.trimmed().toUpper();
                            if (!UiCustom::validAlias(a)) {
                                dialog.setFieldText(aliasNote, tr("Usa solo lettere, cifre e _, con almeno una lettera (al massimo 20)."));
                                return;
                            }
                            if (!UiCustom::validAlias(w) || !commandWords_.contains(w)) {
                                dialog.setFieldText(aliasNote, tr("Il comando \"%1\" non esiste.").arg(w));
                                return;
                            }
                            c.aliases.insert(a, w);
                            dialog.setFieldText(aliasNote,
                                                commandWords_.contains(a) && a != w
                                                    ? tr("Attenzione: %1 era già un comando. Scritto da te, ora avvia %2.").arg(a, w)
                                                    : tr("%1 avvia %2.").arg(a, w));
                            refreshAliases();
                        }}});
    aliasNote = dialog.note(tr("Le abbreviazioni valgono quando scrivi un comando, non negli script: così gli script funzionano "
                               "allo stesso modo su ogni PC."));
    aliasField = dialog.list({}, 0, [&](int i) { aliasRow = i; });
    dialog.buttonsRow({{tr("Togli"), [&] {
                            if (aliasRow >= 0 && aliasRow < aliasNames.size()) {
                                c.aliases.remove(aliasNames[aliasRow]);
                                refreshAliases();
                            }
                        }}});
    refreshAliases();

    // ---------------------------------------------------------------- barra di stato
    dialog.page(tr("Barra di stato"));
    dialog.group(tr("Pulsanti da mostrare"));
    for (QAction* a : statusToggles_) {
        const QString id = a->objectName();
        dialog.check(actionName(a), !c.hiddenToggles.contains(id), [&c, id](bool on) {
            c.hiddenToggles.removeAll(id);
            if (!on)
                c.hiddenToggles << id;
        });
    }
    dialog.note(tr("Nascondere un pulsante non spegne la funzione: si usa ancora con la sua scorciatoia, se ce l'ha, o dalla "
                   "ricerca dei comandi (Ctrl+K)."));

    // ---------------------------------------------------------------- spazi di lavoro
    dialog.page(tr("Spazi di lavoro"));
    int spaceRow = 0, spaceField = -1;
    const auto refreshSpaces = [&] {
        QStringList names;
        for (const Workspace& w : builtinWorkspaces())
            names << w.name;
        for (const Workspace& w : c.workspaces)
            names << w.name;
        spaceRow = std::min<int>(spaceRow, static_cast<int>(names.size()) - 1);
        dialog.setItems(spaceField, names, spaceRow);
    };
    const auto useSpace = [&] {
        const QList<Workspace> all = builtinWorkspaces() + c.workspaces;
        if (spaceRow >= 0 && spaceRow < all.size())
            applyWorkspace(all[spaceRow]);
    };
    spaceField = dialog.list({}, 0, [&](int i) { spaceRow = i; }, [&](int) { useSpace(); });
    dialog.buttonsRow({{tr("Usa"), useSpace},
                       {tr("Salva quello attuale..."), [&] {
                            if (saveWorkspace(&dialog)) {
                                c.workspaces = uiCustom().workspaces;
                                refreshSpaces();
                            }
                        }},
                       {tr("Elimina"), [&] {
                            const int own = spaceRow - static_cast<int>(builtinWorkspaces().size());
                            if (own >= 0 && own < c.workspaces.size()) {
                                c.workspaces.removeAt(own);
                                refreshSpaces();
                            }
                        }}});
    dialog.note(tr("I primi tre sono di CartesioCAD e non si eliminano. Si scelgono anche da Schermo > Interfaccia."));
    refreshSpaces();

    dialog.onApply = [&] {
        const UiCustom before = uiCustom();
        uiCustom() = c;
        uiCustom().save();
        applyCustomization();
        if (before.theme != c.theme || before.accent != c.accent || before.textSize != c.textSize)
            print(tr("Tema, colore e dimensione del testo cambiano al prossimo avvio di CartesioCAD."));
    };
    dialog.setCurrentPage(page);
    dialog.setSize(760, 720);
    dialog.exec();
    if (imported)
        QMetaObject::invokeMethod(this, [this, page] { showCustomize(page); }, Qt::QueuedConnection);
}

} // namespace cartesio
