// Menu del tasto destro senza comando attivo: le voci dipendono dall'oggetto sotto il cursore o dalla selezione
// (scelte da core/CursorMenu) e i comandi scelti più spesso per un tipo di oggetto salgono in cima. Si apre solo
// con il tasto destro; frecce, Invio ed Esc sono quelli del menu.
#include "app/MainWindow.h"

#include "app/CadView.h"
#include "app/CommandLine.h"
#include "app/DrawingWidget.h"
#include "app/Icons.h"
#include "core/Document.h"

#include <QMenu>
#include <QSettings>

#include <algorithm>

namespace cartesio {

namespace {

const QString kUsageKey = QStringLiteral("cursorMenu/usage");

QSettings usageStore() { return QSettings(QStringLiteral("CartesioCAD"), QStringLiteral("CartesioCAD")); }

cursormenu::UsageCounts loadUsage()
{
    return cursormenu::UsageCounts::parse(usageStore().value(kUsageKey).toString().toStdString());
}

// Icone delle voci che le hanno già nella barra.
QIcon itemIcon(const std::string& command)
{
    static const std::map<std::string, Icon> icons = {
        {"ERASE", Icon::Erase},       {"MOVE", Icon::Move},           {"COPY", Icon::Copy},
        {"SCALE", Icon::ScaleIcon},   {"ROTATE", Icon::Rotate},       {"GROUP", Icon::GroupIcon},
        {"UNGROUP", Icon::UngroupIcon}, {"SELECTSIMILAR", Icon::SimilarIcon}, {"MATCHPROP", Icon::MatchProp},
        {"COPYCLIP", Icon::Copy},     {"PASTECLIP", Icon::Paste},     {"MIRROR", Icon::Mirror},
        {"EXPLODE", Icon::Explode},   {"OFFSET", Icon::Offset},       {"TRIM", Icon::Trim},
        {"EXTEND", Icon::Extend},     {"FILLET", Icon::Fillet},       {"BREAK", Icon::Break},
        {"JOIN", Icon::Join},         {"PROPERTIES", Icon::Properties}, {"CENTERMARK", Icon::CenterMark},
        {"MLEADERADD", Icon::LeaderAdd}, {"MLEADERREMOVE", Icon::LeaderRemove}, {"MLEADERALIGN", Icon::LeaderAlign},
        {"MLEADERCOLLECT", Icon::LeaderCollect}, {"FIND", Icon::FindText}, {"OPTIONS", Icon::OptionsIcon},
        {"HATCHEDIT", Icon::Hatch},   {"TABLEDIT", Icon::TableIcon},  {"EATTEDIT", Icon::AttributeDef},
    };
    const auto it = icons.find(command);
    return it == icons.end() ? QIcon() : icon(it->second);
}

QKeySequence itemShortcut(const std::string& command)
{
    if (command == "CUTCLIP")
        return QKeySequence::Cut;
    if (command == "COPYCLIP")
        return QKeySequence::Copy;
    if (command == "PASTECLIP")
        return QKeySequence::Paste;
    if (command == "COPYBASE")
        return QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C);
    if (command == "PASTEBLOCK")
        return QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V);
    return {};
}

} // namespace

void MainWindow::resetCursorMenuUsage()
{
    usageStore().remove(kUsageKey);
}

MainWindow::CursorMenuChoice MainWindow::cursorMenuItems(DrawingWidget* drawing, Vec2 point) const
{
    CursorMenuChoice choice;
    const Document& doc = drawing->document();
    CadView* view = drawing->view();
    // La selezione vale per prima; senza selezione l'oggetto sotto il cursore (quello scelto col ciclo, se c'è).
    choice.targets = drawing->selection();
    if (choice.targets.empty()) {
        if (const EntityId hint = view->pickHint(); hint && doc.find(hint))
            choice.targets.push_back(hint);
        else if (const Entity* hit = doc.pick(point, view->pickTolerance()))
            choice.targets.push_back(hit->id());
    }

    cursormenu::MenuContext context;
    std::vector<EntityType> types;
    for (EntityId id : choice.targets)
        if (const Entity* e = doc.find(id))
            types.push_back(e->type());
    context.type = cursormenu::typeKey(types);
    choice.type = context.type;
    if (choice.targets.size() == 1) {
        context.facts.insert("singolo");
        if (const Entity* e = doc.find(choice.targets.front()); e && e->type() == EntityType::Insert) {
            const auto& insert = static_cast<const InsertEntity&>(*e);
            if (!insert.attributes.empty())
                context.facts.insert("attributi");
            if (!insert.blockName.empty() && insert.blockName.front() != '*')
                context.facts.insert("bloccoNominato");
        }
    }
    // Parte di una serie (ARRAY): si può cambiare la serie intera.
    for (const auto& g : doc.groups())
        if (!g.array.empty() && std::any_of(choice.targets.begin(), choice.targets.end(), [&g](EntityId id) {
                return std::find(g.ids.begin(), g.ids.end(), id) != g.ids.end();
            })) {
            context.facts.insert("serie");
            break;
        }
    if (doc.hiddenCount() > 0)
        context.facts.insert("nascosti");
    context.lastCommand = drawing->commands().lastCommand();
    for (const QString& word : recentCommands(20))
        context.history.push_back(word.toStdString());

    const auto exists = [this](const std::string& command) { return commandWords_.contains(QString::fromStdString(command)); };
    choice.items = cursormenu::build(context, loadUsage(), exists);
    return choice;
}

void MainWindow::runCursorMenuItem(DrawingWidget* drawing, const cursormenu::MenuItem& item, const CursorMenuChoice& choice)
{
    // Impara solo dalle scelte fatte su un oggetto (non da Ripeti e dai recenti).
    if (!choice.type.empty() && item.section != "ripeti") {
        cursormenu::UsageCounts usage = loadUsage();
        usage.record(choice.type, item.command);
        usageStore().setValue(kUsageKey, QString::fromStdString(usage.serialize()));
    }
    // Menu aperto su un oggetto non selezionato: il comando lavora su quell'oggetto.
    if (!choice.targets.empty() && drawing->selection().empty())
        drawing->setSelection(choice.targets);

    // Attributi, editor e sincronizzazione di un blocco: direttamente sul blocco, senza chiederlo di nuovo.
    if (choice.targets.size() == 1 && (item.command == "EATTEDIT" || item.command == "BEDIT" || item.command == "ATTSYNC"))
        if (const Entity* e = drawing->document().find(choice.targets.front()); e && e->type() == EntityType::Insert) {
            const QString block = QString::fromStdString(static_cast<const InsertEntity&>(*e).blockName);
            if (item.command == "EATTEDIT") {
                editAttributes(e->id());
            } else if (item.command == "BEDIT") {
                editBlock(drawing, block);
            } else {
                runCommand(QStringLiteral("ATTSYNC"));
                drawing->submit(block);
            }
            return;
        }
    runCommand(QString::fromStdString(item.command));
    for (const std::string& answer : item.answers)
        drawing->submit(QString::fromStdString(answer));
}

// Il menu vero e proprio: separatori fra i gruppi di voci, Appunti e Comandi recenti come sottomenu, l'ordine di
// visualizzazione come prima (primo piano / dietro subito).
void MainWindow::showDrawingMenu(DrawingWidget* drawing, QPoint pos)
{
    const CursorMenuChoice choice = cursorMenuItems(drawing, drawing->view()->menuPoint());
    const bool onObjects = !choice.targets.empty();
    QMenu menu(this);
    QMenu* recent = nullptr;
    QMenu* clip = nullptr;
    std::string lastSection;
    // Le azioni del programma (stato attivo/disattivo e scorciatoie) dove ci sono già.
    const std::map<std::string, QAction*> existing = {
        {"UNDO", undoAct_}, {"REDO", redoAct_}, {"PAN", panAct_}, {"ZOOM", zoomExtentsAct_}};
    const auto choose = [this, drawing, choice](const cursormenu::MenuItem& item) {
        return [this, drawing, choice, item] { runCursorMenuItem(drawing, item, choice); };
    };
    for (const cursormenu::MenuItem& item : choice.items) {
        const bool newSection = item.section != lastSection;
        lastSection = item.section;
        QMenu* target = &menu;
        if (item.section == "recenti") {
            if (!recent)
                recent = menu.addMenu(tr("Comandi recenti"));
            target = recent;
        } else if (item.section == "appunti" && onObjects) {
            if (!clip) {
                menu.addSeparator();
                clip = menu.addMenu(tr("Appunti"));
            }
            target = clip;
        } else if (newSection && !menu.isEmpty()) {
            menu.addSeparator();
        }

        if (const auto it = existing.find(item.command); it != existing.end() && it->second && item.section == "vista") {
            target->addAction(it->second);
            continue;
        }
        const QString label = QString::fromStdString(item.label);
        if (item.command == "DRAWORDER" && onObjects) {
            QMenu* order = target->addMenu(label.endsWith(QLatin1String("...")) ? label.chopped(3) : label);
            const auto reorder = [drawing, targets = choice.targets](Document::DrawOrder where) {
                drawing->document().reorder(targets, where);
                drawing->notifyChanged();
            };
            order->addAction(tr("Porta in primo piano"), this, [reorder] { reorder(Document::DrawOrder::Front); });
            order->addAction(tr("Porta dietro"), this, [reorder] { reorder(Document::DrawOrder::Back); });
            order->addAction(tr("Sopra oggetti..."), this, choose(item));
            continue;
        }
        QAction* action = target->addAction(itemIcon(item.command), label, this, choose(item));
        if (const QKeySequence keys = itemShortcut(item.command); !keys.isEmpty())
            action->setShortcut(keys);
    }

    if (onObjects) {
        menu.addSeparator();
        if (!drawing->selection().empty())
            menu.addAction(tr("Deseleziona tutto"), this, [drawing] { drawing->setSelection({}); });
        menu.addAction(tr("Proprietà rapide"), this, [this, drawing, choice] {
            if (drawing->selection().empty())
                drawing->setSelection(choice.targets);
            quickPropsForced_ = true;
            quickPropsFor_.clear();   // si riposiziona accanto al cursore
            updateQuickProperties();
        });
    }
    menu.exec(pos);
}

} // namespace cartesio
