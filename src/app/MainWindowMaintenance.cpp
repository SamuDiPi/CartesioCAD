// Piano di manutenzione dell'impianto elettrico: finestra a passi PIANOMANUTENZIONE e strumenti manutenzione_* del
// connettore per l'assistente IA.
//  - elementi dal disegno: quadri e apparecchi dello schema importato (tavolozza Circuiti), quadri del progetto
//    dell'Impianto, vie cavi e cavi della distinta, voci della legenda dei punti, blocchi del modello;
//  - schede: quelle interne (scritte per CartesioCAD) e quelle della libreria personale
//    (%APPDATA%/CartesioCAD/CartesioCAD/schede-manutenzione.json), copiate nel piano e modificabili;
//  - il piano si salva nel disegno (Document::maintenance, XRECORD CARTESIO_MANUTENZIONE, con annulla) e si scrive in
//    Word (.docx), PDF e CSV.
#include "app/MainWindow.h"

#include "app/CircuitsPanel.h"
#include "app/DrawingWidget.h"
#include "app/FormDialog.h"
#include "app/PlantPanel.h"
#include "core/Entity.h"
#include "core/Maintenance.h"
#include "core/PointLegend.h"
#include "core/Switchboard.h"

#include <QApplication>
#include <QBuffer>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPageLayout>
#include <QPageSize>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTextDocument>
#include <QTimer>

#include <private/qzipwriter_p.h>

#include <algorithm>
#include <map>
#include <memory>

namespace cartesio {

namespace {

namespace mn = cartesio::maintenance;

constexpr int kProposalSeconds = 240;   // cartesio-mcp aspetta al massimo 5 minuti
constexpr int kMaxElements = 2000;
constexpr int kMaxCards = 300;
constexpr int kMaxLines = 60;

QSettings settings() { return QSettings(QStringLiteral("CartesioCAD"), QStringLiteral("CartesioCAD")); }
QString qs(const std::string& s) { return QString::fromStdString(s); }
std::string cut(const QString& s, int max) { return s.trimmed().left(max).toStdString(); }
QString toJson(const QJsonObject& o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
QString todayText() { return QLocale(QLocale::Italian).toString(QDate::currentDate(), QStringLiteral("dd/MM/yyyy")); }

// Codice di una scheda: minuscole, cifre, "-" e "_".
QString cardId(const QString& text)
{
    QString out;
    for (const QChar c : text.trimmed().toLower().normalized(QString::NormalizationForm_D)) {
        if (c.category() == QChar::Mark_NonSpacing)
            continue;
        if ((c >= QLatin1Char('a') && c <= QLatin1Char('z')) || c.isDigit() || c == QLatin1Char('-') || c == QLatin1Char('_'))
            out += c;
        else if (c.isSpace() && !out.endsWith(QLatin1Char('-')))
            out += QLatin1Char('-');
    }
    return out.left(40);
}

// ------------------------------------------------------------------ JSON

QJsonArray linesJson(const std::vector<std::string>& lines)
{
    QJsonArray a;
    for (const std::string& l : lines)
        a.append(qs(l));
    return a;
}

QJsonArray activitiesJson(const std::vector<mn::Activity>& list)
{
    QJsonArray a;
    for (const mn::Activity& x : list)
        a.append(QJsonObject{{QStringLiteral("descrizione"), qs(x.description)},
                             {QStringLiteral("mesi"), x.months},
                             {QStringLiteral("esecutore"), QString::fromLatin1(mn::whoName(x.who))}});
    return a;
}

QJsonObject cardToJson(const mn::Card& c)
{
    return {{QStringLiteral("id"), qs(c.id)},
            {QStringLiteral("nome"), qs(c.name)},
            {QStringLiteral("famiglia"), qs(c.family)},
            {QStringLiteral("descrizione"), qs(c.description)},
            {QStringLiteral("uso"), qs(c.use)},
            {QStringLiteral("prestazioni"), linesJson(c.performance)},
            {QStringLiteral("anomalie"), linesJson(c.anomalies)},
            {QStringLiteral("controlli"), activitiesJson(c.controls)},
            {QStringLiteral("interventi"), activitiesJson(c.interventions)},
            {QStringLiteral("riferimenti"), qs(c.references)},
            {QStringLiteral("parole_chiave"), qs(c.keywords)},
            {QStringLiteral("origine"), qs(c.origin)}};
}

std::vector<std::string> linesFrom(const QJsonValue& v)
{
    std::vector<std::string> out;
    if (v.isString())
        return mn::parseLines(v.toString().left(8000).toStdString());
    for (const QJsonValue& x : v.toArray())
        if (!x.toString().trimmed().isEmpty() && out.size() < kMaxLines)
            out.push_back(cut(x.toString(), 400));
    return out;
}

bool activitiesFrom(const QJsonValue& v, std::vector<mn::Activity>& out, const QString& where, QString* error)
{
    out.clear();
    for (const QJsonValue& x : v.toArray()) {
        const QJsonObject o = x.toObject();
        mn::Activity a;
        a.description = cut(o.value(QStringLiteral("descrizione")).toString(), 400);
        if (a.description.empty()) {
            *error = QObject::tr("%1: ogni attività vuole la descrizione.").arg(where);
            return false;
        }
        const QJsonValue months = o.value(QStringLiteral("mesi"));
        a.months = months.isUndefined() ? 12 : months.toInt(-1);
        if (a.months < 0 || a.months > 240) {
            *error = QObject::tr("%1: mesi da 0 (quando serve) a 240.").arg(where);
            return false;
        }
        const QString who = o.value(QStringLiteral("esecutore")).toString();
        if (!who.isEmpty() && !mn::whoFromName(who.toStdString(), a.who)) {
            *error = QObject::tr("%1: esecutore \"%2\" sconosciuto (utente, manutentore, impresa abilitata, organismo di verifica).")
                         .arg(where, who.left(60));
            return false;
        }
        if (out.size() < kMaxLines)
            out.push_back(std::move(a));
    }
    return true;
}

bool cardFromJson(const QJsonObject& o, mn::Card& c, QString* error)
{
    c = mn::Card{};
    c.id = cardId(o.value(QStringLiteral("id")).toString()).toStdString();
    c.name = cut(o.value(QStringLiteral("nome")).toString(), 200);
    if (c.id.empty() || c.name.empty()) {
        *error = QObject::tr("Ogni scheda vuole id e nome.");
        return false;
    }
    c.family = cut(o.value(QStringLiteral("famiglia")).toString(), 100);
    c.description = cut(o.value(QStringLiteral("descrizione")).toString(), 2000);
    c.use = cut(o.value(QStringLiteral("uso")).toString(), 2000);
    c.performance = linesFrom(o.value(QStringLiteral("prestazioni")));
    c.anomalies = linesFrom(o.value(QStringLiteral("anomalie")));
    c.references = cut(o.value(QStringLiteral("riferimenti")).toString(), 1000);
    c.keywords = cut(o.value(QStringLiteral("parole_chiave")).toString(), 500);
    c.origin = cut(o.value(QStringLiteral("origine")).toString(), 40);
    const QString where = QObject::tr("scheda %1").arg(qs(c.id));
    return activitiesFrom(o.value(QStringLiteral("controlli")), c.controls, where, error)
           && activitiesFrom(o.value(QStringLiteral("interventi")), c.interventions, where, error);
}

QJsonObject planToJson(const mn::Plan& p)
{
    QJsonArray elements, cards;
    for (const mn::Element& e : p.elements) {
        QJsonObject o{{QStringLiteral("id"), qs(e.id)},
                      {QStringLiteral("nome"), qs(e.name)},
                      {QStringLiteral("scheda"), qs(e.card)},
                      {QStringLiteral("quantita"), e.quantity},
                      {QStringLiteral("unita"), qs(e.unit)}};
        if (!e.location.empty())
            o.insert(QStringLiteral("ubicazione"), qs(e.location));
        if (!e.origin.empty())
            o.insert(QStringLiteral("origine"), qs(e.origin));
        if (!e.notes.empty())
            o.insert(QStringLiteral("note"), qs(e.notes));
        elements.append(o);
    }
    for (const mn::Card& c : p.cards)
        cards.append(cardToJson(c));
    return {{QStringLiteral("versione"), 1},
            {QStringLiteral("opera"), qs(p.work)},
            {QStringLiteral("committente"), qs(p.client)},
            {QStringLiteral("luogo"), qs(p.place)},
            {QStringLiteral("redattore"), qs(p.author)},
            {QStringLiteral("data"), qs(p.date)},
            {QStringLiteral("premessa"), qs(p.introduction)},
            {QStringLiteral("elementi"), elements},
            {QStringLiteral("schede"), cards}};
}

bool planFromJson(const QJsonObject& o, mn::Plan& p, QString* error)
{
    p = mn::Plan{};
    p.work = cut(o.value(QStringLiteral("opera")).toString(), 300);
    p.client = cut(o.value(QStringLiteral("committente")).toString(), 200);
    p.place = cut(o.value(QStringLiteral("luogo")).toString(), 200);
    p.author = cut(o.value(QStringLiteral("redattore")).toString(), 200);
    p.date = cut(o.value(QStringLiteral("data")).toString(), 40);
    p.introduction = cut(o.value(QStringLiteral("premessa")).toString(), 8000);
    const QJsonArray elements = o.value(QStringLiteral("elementi")).toArray();
    if (elements.size() > kMaxElements) {
        *error = QObject::tr("Al massimo %1 elementi.").arg(kMaxElements);
        return false;
    }
    for (const QJsonValue& v : elements) {
        const QJsonObject x = v.toObject();
        mn::Element e;
        e.id = cut(x.value(QStringLiteral("id")).toString(), 20);
        e.name = cut(x.value(QStringLiteral("nome")).toString(), 300);
        e.card = cardId(x.value(QStringLiteral("scheda")).toString()).toStdString();
        e.location = cut(x.value(QStringLiteral("ubicazione")).toString(), 200);
        e.quantity = x.value(QStringLiteral("quantita")).toDouble(1.0);
        e.unit = cut(x.value(QStringLiteral("unita")).toString(QStringLiteral("cad")), 20);
        e.origin = cut(x.value(QStringLiteral("origine")).toString(QStringLiteral("manuale")), 40);
        e.notes = cut(x.value(QStringLiteral("note")).toString(), 1000);
        if (e.id.empty() || e.name.empty()) {
            *error = QObject::tr("Ogni elemento vuole id e nome.");
            return false;
        }
        if (!(e.quantity >= 0.0 && e.quantity < 1e9)) {
            *error = QObject::tr("Elemento %1: quantità non valida.").arg(qs(e.id));
            return false;
        }
        p.elements.push_back(std::move(e));
    }
    const QJsonArray cards = o.value(QStringLiteral("schede")).toArray();
    if (cards.size() > kMaxCards) {
        *error = QObject::tr("Al massimo %1 schede.").arg(kMaxCards);
        return false;
    }
    for (const QJsonValue& v : cards) {
        mn::Card c;
        if (!cardFromJson(v.toObject(), c, error))
            return false;
        p.cards.push_back(std::move(c));
    }
    return true;
}

// ------------------------------------------------------------------ libreria delle schede

QString libraryPath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("schede-manutenzione.json"));
}

std::vector<mn::Card> personalCards()
{
    std::vector<mn::Card> out;
    QFile f(libraryPath());
    if (!f.open(QIODevice::ReadOnly) || f.size() > 16LL * 1024 * 1024)
        return out;
    for (const QJsonValue& v : QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("schede")).toArray()) {
        mn::Card c;
        QString ignored;
        if (cardFromJson(v.toObject(), c, &ignored)) {
            c.origin = "personale";
            out.push_back(std::move(c));
        }
    }
    return out;
}

// Schede interne, sostituite o completate da quelle della libreria personale.
std::vector<mn::Card> libraryCards()
{
    std::vector<mn::Card> out = mn::builtinCards();
    for (mn::Card& c : personalCards()) {
        auto it = std::find_if(out.begin(), out.end(), [&c](const mn::Card& x) { return x.id == c.id; });
        if (it != out.end())
            *it = std::move(c);
        else
            out.push_back(std::move(c));
    }
    return out;
}

bool savePersonalCard(mn::Card card)
{
    std::vector<mn::Card> cards = personalCards();
    card.origin = "personale";
    auto it = std::find_if(cards.begin(), cards.end(), [&card](const mn::Card& x) { return x.id == card.id; });
    if (it != cards.end())
        *it = card;
    else
        cards.push_back(card);
    QJsonArray a;
    for (const mn::Card& c : cards)
        a.append(cardToJson(c));
    QDir().mkpath(QFileInfo(libraryPath()).absolutePath());
    QSaveFile f(libraryPath());
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("versione"), 1}, {QStringLiteral("schede"), a}}).toJson());
    return f.commit();
}

// Le schede usate dagli elementi e non ancora nel piano si copiano dalla libreria; quelle non usate si tolgono.
void completeCards(mn::Plan& plan, const std::vector<mn::Card>& library, bool prune)
{
    for (const mn::Element& e : plan.elements)
        if (!e.card.empty() && !plan.card(e.card))
            for (const mn::Card& c : library)
                if (c.id == e.card)
                    plan.cards.push_back(c);
    if (prune)
        plan.cards.erase(std::remove_if(plan.cards.begin(), plan.cards.end(),
                                        [&plan](const mn::Card& c) {
                                            return std::none_of(plan.elements.begin(), plan.elements.end(),
                                                                [&c](const mn::Element& e) { return e.card == c.id; });
                                        }),
                         plan.cards.end());
}

// ------------------------------------------------------------------ elementi dal disegno

const char* deviceLabel(const BoardDevice& d)
{
    switch (d.kind) {
    case BoardDevice::Kind::Modular: return d.residual ? "differenziale" : "magnetotermico";
    case BoardDevice::Kind::Fuse: return "fusibili";
    case BoardDevice::Kind::Spd: return "scaricatore";
    case BoardDevice::Kind::Switch: return "sezionatore";
    case BoardDevice::Kind::MouldedCase:
    case BoardDevice::Kind::AirCircuit: return d.residual ? "differenziale" : "scatolato";
    case BoardDevice::Kind::Meter: return "strumento";
    case BoardDevice::Kind::Supply: return nullptr;
    }
    return nullptr;
}

struct Gathered {
    mn::DrawingFacts facts;
    QStringList notes;
};

Gathered gatherFacts(const Document& doc, PlantPanel* plant, const std::vector<Circuit>& schema, bool plantOfThisDrawing)
{
    Gathered g;
    // Quadri e apparecchi dallo schema unifilare importato.
    if (!schema.empty()) {
        for (const BoardInput& in : boardsFromCircuits(schema)) {
            mn::BoardFacts b{in.board, {}};
            for (const BoardDevice& d : in.devices)
                if (const char* label = deviceLabel(d))
                    ++b.devices[label];
            g.facts.boards.push_back(std::move(b));
        }
        g.notes << QObject::tr("Quadri e apparecchi dallo schema unifilare importato: %1 quadri.").arg(g.facts.boards.size());
    }
    if (plant && plant->hasProject() && plantOfThisDrawing) {
        // Quadri del progetto dell'Impianto (dalle sigle dei circuiti) se lo schema non c'è.
        if (schema.empty()) {
            static const QRegularExpression code(QStringLiteral("^(.+?)\\s+C-?\\d+"));
            QStringList boards;
            for (const plant::Circuit& c : plant->project().circuits) {
                const auto m = code.match(qs(c.code));
                if (m.hasMatch() && !boards.contains(m.captured(1)))
                    boards << m.captured(1);
            }
            for (const QString& b : boards)
                g.facts.boards.push_back({b.toStdString(), {}});
            if (!boards.isEmpty())
                g.notes << QObject::tr("Quadri dalle sigle dei circuiti dell'Impianto (%1): gli apparecchi si contano importando lo schema "
                                       "unifilare nella tavolozza Circuiti.").arg(boards.size());
        }
        QString error;
        const auto bom = plant->bom(QString(), false, &error);
        for (const plant::BomItem& b : bom)
            g.facts.routes.push_back({b.description, b.unit, b.qty});
        if (bom.empty())
            g.notes << QObject::tr("Impianto: %1.").arg(error);
    } else {
        g.notes << QObject::tr("Nessun progetto dell'Impianto aperto per questo disegno: vie cavi e cavi non si contano.");
    }
    // Legenda dei punti.
    for (const LegendMatch& m : interpretLegend(doc, schema))
        if (!m.legend.empty())
            g.facts.legend.push_back({m.letter, m.legend, m.points});
    // Blocchi del modello.
    std::map<std::string, int> blocks;
    for (const auto& e : doc.entities())
        if (e->space() == 0 && e->type() == EntityType::Insert)
            ++blocks[static_cast<const InsertEntity&>(*e).blockName];
    for (const auto& [name, n] : blocks)
        if (!name.empty() && name[0] != '*')
            g.facts.blocks.push_back({name, n});
    return g;
}

QString elementLine(const mn::Element& e, const mn::Plan& plan)
{
    const mn::Card* c = plan.card(e.card);
    QString line = QStringLiteral("%1  %2").arg(qs(e.id), qs(e.name));
    if (!c)
        line += QStringLiteral("  —  ") + QObject::tr("SENZA SCHEDA");
    else if (c->name != e.name)
        line += QStringLiteral("  —  ") + qs(c->name);
    if (!e.location.empty())
        line += QStringLiteral("  ·  ") + qs(e.location);
    if (e.quantity > 0.0)
        line += QStringLiteral("  ·  %1 %2").arg(QLocale().toString(e.quantity, 'g', 10), qs(e.unit));
    return line;
}

QString cardLine(const mn::Card& c, const mn::Plan& plan)
{
    const auto n = std::count_if(plan.elements.begin(), plan.elements.end(), [&c](const mn::Element& e) { return e.card == c.id; });
    const auto count = [](std::size_t k, const QString& one, const QString& many) { return (k == 1 ? one : many).arg(k); };
    return QObject::tr("%1  (%2)  —  %3, %4, %5  ·  %6")
        .arg(qs(c.name), qs(c.family))
        .arg(count(static_cast<std::size_t>(n), QObject::tr("%1 elemento"), QObject::tr("%1 elementi")))
        .arg(count(c.controls.size(), QObject::tr("%1 controllo"), QObject::tr("%1 controlli")))
        .arg(count(c.interventions.size(), QObject::tr("%1 intervento"), QObject::tr("%1 interventi")))
        .arg(c.origin == "CartesioCAD" ? QObject::tr("scheda interna") : c.origin == "personale" ? QObject::tr("libreria personale")
                                                                                                 : QObject::tr("modificata nel piano"));
}

QList<QPair<QString, QVariant>> cardChoices(const std::vector<mn::Card>& library, const mn::Plan& plan)
{
    QList<QPair<QString, QVariant>> out{{QObject::tr("(da scegliere)"), QString()}};
    for (const mn::Card& c : plan.cards)
        out.append({QStringLiteral("%1 (%2)").arg(qs(c.name), qs(c.family)), qs(c.id)});
    for (const mn::Card& c : library)
        if (!plan.card(c.id))
            out.append({QStringLiteral("%1 (%2)").arg(qs(c.name), qs(c.family)), qs(c.id)});
    return out;
}

bool editElement(QWidget* parent, mn::Element& e, const mn::Plan& plan, const std::vector<mn::Card>& library, bool isNew)
{
    QString id = qs(e.id), name = qs(e.name), location = qs(e.location), unit = qs(e.unit), notes = qs(e.notes), problem;
    QVariant card = qs(e.card);
    double qty = e.quantity;
    for (;;) {
        FormDialog d(isNew ? QObject::tr("Nuovo elemento") : QObject::tr("Elemento %1").arg(qs(e.id)), FormDialog::Ok | FormDialog::Cancel, parent);
        if (!problem.isEmpty()) {
            d.group(QObject::tr("Da correggere"));
            d.note(problem);
        }
        d.group(QObject::tr("Elemento"));
        d.text(QObject::tr("Codice:"), id, QObject::tr("es. E12"));
        d.text(QObject::tr("Nome:"), name, QObject::tr("es. Quadro di piano Q1"));
        d.choice(QObject::tr("Scheda:"), cardChoices(library, plan), card, [&card](const QVariant& v) { card = v; });
        d.text(QObject::tr("Ubicazione:"), location, QObject::tr("es. piano terra, locale tecnico"));
        d.number(QObject::tr("Quantità:"), 0.0, 1e8, 2, qty);
        d.text(QObject::tr("Unità:"), unit, QObject::tr("cad, m"));
        d.textArea(QObject::tr("Note:"), notes, [&notes](const QString& v) { notes = v; }, 3);
        d.note(QObject::tr("La scheda dà descrizione, uso, prestazioni, anomalie, controlli e interventi; le schede del piano si "
                           "modificano al passo Schede."));
        d.setSize(640, 520);
        if (d.exec() != QDialog::Accepted)
            return false;
        const QString cleanId = id.trimmed().left(20);
        problem.clear();
        if (cleanId.isEmpty() || name.trimmed().isEmpty())
            problem = QObject::tr("Servono codice e nome.");
        else if (std::any_of(plan.elements.begin(), plan.elements.end(), [&](const mn::Element& x) { return qs(x.id) == cleanId && x.id != e.id; })
                 || (isNew && std::any_of(plan.elements.begin(), plan.elements.end(), [&](const mn::Element& x) { return qs(x.id) == cleanId; })))
            problem = QObject::tr("Il codice %1 c'è già.").arg(cleanId);
        else if (card.toString().isEmpty())
            problem = QObject::tr("Scegli la scheda dell'elemento.");
        if (!problem.isEmpty())
            continue;
        e.id = cleanId.toStdString();
        e.name = cut(name, 300);
        e.card = card.toString().toStdString();
        e.location = cut(location, 200);
        e.quantity = qty;
        e.unit = unit.trimmed().isEmpty() ? std::string("cad") : cut(unit, 20);
        e.notes = cut(notes, 1000);
        if (isNew)
            e.origin = "manuale";
        return true;
    }
}

bool editCard(QWidget* parent, mn::Card& c, bool isNew, bool& savePersonal)
{
    QString id = qs(c.id), name = qs(c.name), family = qs(c.family), description = qs(c.description), use = qs(c.use);
    QString performance = qs(mn::formatLines(c.performance)), anomalies = qs(mn::formatLines(c.anomalies));
    QString controls = qs(mn::formatActivities(c.controls)), interventions = qs(mn::formatActivities(c.interventions));
    QString references = qs(c.references), keywords = qs(c.keywords), problem;
    for (;;) {
        FormDialog d(isNew ? QObject::tr("Nuova scheda") : QObject::tr("Scheda: %1").arg(qs(c.name)), FormDialog::Ok | FormDialog::Cancel, parent);
        d.page(QObject::tr("Scheda"));
        if (!problem.isEmpty()) {
            d.group(QObject::tr("Da correggere"));
            d.note(problem);
        }
        d.group(QObject::tr("Scheda"));
        d.text(QObject::tr("Codice:"), id, QObject::tr("es. quadro-bt"));
        d.text(QObject::tr("Nome:"), name);
        d.text(QObject::tr("Famiglia:"), family, QObject::tr("es. Quadri e protezioni"));
        d.textArea(QObject::tr("Descrizione:"), description, [&description](const QString& v) { description = v; }, 3);
        d.textArea(QObject::tr("Uso corretto:"), use, [&use](const QString& v) { use = v; }, 4);
        d.text(QObject::tr("Riferimenti:"), references, QObject::tr("istruzioni del costruttore, leggi..."));
        d.text(QObject::tr("Parole chiave:"), keywords, QObject::tr("per riconoscere gli elementi, separate da ; (es. quadro; centralino)"));
        d.page(QObject::tr("Prestazioni e anomalie"));
        d.group(QObject::tr("Una per riga"));
        d.textArea(QObject::tr("Prestazioni:"), performance, [&performance](const QString& v) { performance = v; }, 6);
        d.textArea(QObject::tr("Anomalie:"), anomalies, [&anomalies](const QString& v) { anomalies = v; }, 6);
        d.page(QObject::tr("Controlli e interventi"));
        d.group(QObject::tr("Una attività per riga"));
        d.textArea(QObject::tr("Controlli:"), controls, [&controls](const QString& v) { controls = v; }, 6,
                   QObject::tr("descrizione; mesi; esecutore"));
        d.textArea(QObject::tr("Interventi:"), interventions, [&interventions](const QString& v) { interventions = v; }, 6,
                   QObject::tr("descrizione; mesi; esecutore"));
        d.note(QObject::tr("Mesi: 1 ogni mese, 12 ogni anno, 0 quando serve. Esecutore: utente, manutentore, impresa abilitata, "
                           "organismo di verifica. Le frequenze vanno confermate con le istruzioni dei costruttori degli "
                           "apparecchi scelti."));
        d.check(QObject::tr("Salva la scheda anche nella libreria personale (per i prossimi piani)"), savePersonal);
        d.setSize(760, 600);
        if (d.exec() != QDialog::Accepted)
            return false;
        mn::Card out;
        out.id = cardId(id).toStdString();
        out.name = cut(name, 200);
        out.family = cut(family, 100);
        out.description = cut(description, 2000);
        out.use = cut(use, 2000);
        out.performance = mn::parseLines(performance.left(8000).toStdString());
        out.anomalies = mn::parseLines(anomalies.left(8000).toStdString());
        out.references = cut(references, 1000);
        out.keywords = cut(keywords, 500);
        out.origin = "piano";
        std::string why;
        problem.clear();
        if (out.id.empty() || out.name.empty())
            problem = QObject::tr("Servono codice e nome.");
        else if (!mn::parseActivities(controls.toStdString(), out.controls, &why))
            problem = QObject::tr("Controlli, %1.").arg(qs(why));
        else if (!mn::parseActivities(interventions.toStdString(), out.interventions, &why))
            problem = QObject::tr("Interventi, %1.").arg(qs(why));
        else if (out.controls.empty() && out.interventions.empty())
            problem = QObject::tr("Serve almeno un controllo o un intervento.");
        if (!problem.isEmpty())
            continue;
        c = std::move(out);
        return true;
    }
}

QString outputBase(const QString& folder, DrawingWidget* d)
{
    const QString base = d && !d->filePath().isEmpty() ? QFileInfo(d->filePath()).completeBaseName() + QObject::tr(" - piano di manutenzione")
                                                       : QObject::tr("Piano di manutenzione");
    return QDir(folder).filePath(base);
}

QString documentTitle(const mn::Plan& plan)
{
    return QObject::tr("Piano di manutenzione") + (plan.work.empty() ? QString() : QStringLiteral(" - ") + qs(plan.work).left(80));
}

bool saveBytes(const QString& path, const QByteArray& bytes)
{
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit();
}

} // namespace

QString MainWindow::applyMaintenance(const mn::Plan& plan, DrawingWidget* target, const QString& docx, const QString& pdf, const QString& csv)
{
    QStringList problems;
    if (target) {
        const std::string stored = QJsonDocument(planToJson(plan)).toJson(QJsonDocument::Compact).toStdString();
        if (target->document().maintenance() != stored) {
            target->document().setMaintenance(stored);
            target->document().checkpoint();
            target->notifyChanged();
        }
    }
    const std::vector<mn::Block> blocks = mn::buildDocument(plan);
    const QString title = documentTitle(plan);
    if (!docx.isEmpty()) {
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        {
            QZipWriter zip(&buffer);
            zip.setCompressionPolicy(QZipWriter::AlwaysCompress);
            for (const auto& [name, content] : mn::documentDocx(blocks, title.toStdString(), plan.author))
                zip.addFile(qs(name), QByteArray::fromStdString(content));
            zip.close();
        }
        if (!saveBytes(docx, buffer.data()))
            problems << tr("impossibile scrivere %1 (è aperto in un altro programma?)").arg(QDir::toNativeSeparators(docx));
    }
    if (!pdf.isEmpty()) {
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        {
            QPdfWriter writer(&buffer);
            writer.setPageSize(QPageSize(QPageSize::A4));
            // QTextDocument::print aggiunge da sé 2 cm per lato (e il numero di pagina): il foglio resta senza margini.
            writer.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter);
            writer.setTitle(title);
            writer.setCreator(QStringLiteral("CartesioCAD"));
            QTextDocument text;
            text.setHtml(qs(mn::documentHtml(blocks, title.toStdString())));
            text.print(&writer);
        }
        if (buffer.data().isEmpty() || !saveBytes(pdf, buffer.data()))
            problems << tr("impossibile scrivere %1 (è aperto in un altro programma?)").arg(QDir::toNativeSeparators(pdf));
    }
    if (!csv.isEmpty() && !saveBytes(csv, QByteArray::fromStdString(mn::programCsv(plan))))
        problems << tr("impossibile scrivere %1").arg(QDir::toNativeSeparators(csv));
    return problems.join(QStringLiteral("; "));
}

bool MainWindow::handleMaintenanceTool(const QString& tool, const QJsonObject& args, DrawingWidget* d, ClaudeLink::Reply& reply)
{
    if (!tool.startsWith(QLatin1String("manutenzione_")))
        return false;
    const auto fail = [&reply](const QString& why) {
        reply(false, why);
        return true;
    };
    const std::vector<mn::Card> library = libraryCards();

    if (tool == QLatin1String("manutenzione_schede")) {
        const QString id = args.value(QStringLiteral("id")).toString().trimmed();
        const QString words = args.value(QStringLiteral("cerca")).toString().trimmed().left(200);
        QJsonArray list;
        for (const mn::Card& c : library) {
            if (!id.isEmpty() && qs(c.id) != cardId(id))
                continue;
            if (!words.isEmpty()) {
                const auto have = mn::words(c.name + " " + c.family + " " + c.keywords);
                bool all = true;
                for (const std::string& w : mn::words(words.toStdString()))
                    all = all && std::any_of(have.begin(), have.end(), [&w](const std::string& h) { return h.rfind(w, 0) == 0; });
                if (!all)
                    continue;
            }
            list.append(cardToJson(c));
        }
        reply(true, toJson({{QStringLiteral("libreria_personale"), QDir::toNativeSeparators(libraryPath())},
                            {QStringLiteral("schede"), list},
                            {QStringLiteral("nota"), QStringLiteral("origine 'CartesioCAD' = scheda interna scritta per CartesioCAD (punto di "
                                                                    "partenza: frequenze ed esecutori da confermare con le istruzioni dei "
                                                                    "costruttori); 'personale' = libreria dell'utente. Mesi: 0 = quando serve.")}}));
        return true;
    }

    if (tool == QLatin1String("manutenzione_dati")) {
        if (!d)
            return fail(tr("In CartesioCAD non c'è nessun disegno aperto."));
        const Gathered g = gatherFacts(d->document(), plant_, circuits_ ? circuits_->circuits() : std::vector<Circuit>{}, d == current());
        std::vector<std::string> unmatched;
        const auto elements = mn::proposeElements(g.facts, library, &unmatched);
        mn::Plan proposal;
        proposal.elements = elements;
        QJsonArray proposed = planToJson(proposal).value(QStringLiteral("elementi")).toArray();
        QJsonArray missing, cards, notes;
        for (std::size_t i = 0; i < unmatched.size() && i < 200; ++i)
            missing.append(qs(unmatched[i]));
        for (const mn::Card& c : library)
            cards.append(QJsonObject{{QStringLiteral("id"), qs(c.id)},
                                     {QStringLiteral("nome"), qs(c.name)},
                                     {QStringLiteral("famiglia"), qs(c.family)},
                                     {QStringLiteral("origine"), qs(c.origin)}});
        for (const QString& n : g.notes)
            notes.append(n);
        notes.append(QStringLiteral("Gli elementi proposti vanno controllati con l'utente: aggiungere quelli che il disegno non mostra "
                                    "(sorgenti, impianti speciali), togliere i doppioni. Le schede complete si leggono con "
                                    "manutenzione_schede; nel piano si possono modificare o aggiungere (scritte dall'utente o con "
                                    "lui, mai copiate da banche dati o manuali di terzi)."));
        QJsonObject out{{QStringLiteral("disegno"), d->filePath().isEmpty() ? d->displayName() : QDir::toNativeSeparators(d->filePath())},
                        {QStringLiteral("elementi_proposti"), proposed},
                        {QStringLiteral("non_riconosciuti"), missing},
                        {QStringLiteral("schede_disponibili"), cards},
                        {QStringLiteral("note"), notes}};
        out.insert(QStringLiteral("piano_salvato"), d->document().maintenance().empty()
                                                        ? QJsonValue(QJsonValue::Null)
                                                        : QJsonValue(QJsonDocument::fromJson(QByteArray::fromStdString(d->document().maintenance())).object()));
        reply(true, toJson(out));
        return true;
    }

    if (tool != QLatin1String("manutenzione_proponi"))
        return fail(tr("Strumento sconosciuto: %1.").arg(tool));
    if (!d)
        return fail(tr("In CartesioCAD non c'è nessun disegno aperto: il piano si salva nel disegno."));
    if (claudeProposal_)
        return fail(tr("C'è già una proposta in attesa della scelta dell'utente."));
    mn::Plan plan;
    QString error;
    if (!planFromJson(args.value(QStringLiteral("piano")).toObject(), plan, &error))
        return fail(error);
    for (mn::Card& c : plan.cards)
        if (c.origin.empty() || c.origin == "CartesioCAD" || c.origin == "personale") {
            // Una scheda con lo stesso codice di una della libreria ma con testi diversi è stata modificata nel piano.
            const auto it = std::find_if(library.begin(), library.end(), [&c](const mn::Card& x) { return x.id == c.id; });
            mn::Card mine = c, theirs = it == library.end() ? mn::Card{} : *it;
            mine.origin = theirs.origin = std::string();
            c.origin = it != library.end() && toJson(cardToJson(mine)) == toJson(cardToJson(theirs)) ? it->origin : std::string("piano");
        }
    completeCards(plan, library, true);
    if (plan.date.empty())
        plan.date = todayText().toStdString();
    const std::vector<std::string> problems = mn::checkPlan(plan);
    if (!problems.empty()) {
        QStringList list;
        for (const std::string& p : problems)
            list << qs(p);
        return fail(tr("Piano da correggere: %1.").arg(list.join(QStringLiteral("; "))));
    }
    QString folder = QDir::fromNativeSeparators(args.value(QStringLiteral("cartella")).toString().trimmed());
    if (folder.isEmpty() && !d->filePath().isEmpty())
        folder = QFileInfo(d->filePath()).absolutePath();
    if (!folder.isEmpty() && !QFileInfo(folder).isDir())
        return fail(tr("La cartella %1 non c'è.").arg(QDir::toNativeSeparators(folder)));
    QString docx, pdf, csv;
    if (!folder.isEmpty()) {
        const QString base = outputBase(folder, d);
        if (args.value(QStringLiteral("word")).toBool(true))
            docx = base + QStringLiteral(".docx");
        if (args.value(QStringLiteral("pdf")).toBool(true))
            pdf = base + QStringLiteral(".pdf");
        if (args.value(QStringLiteral("csv")).toBool(true))
            csv = base + QStringLiteral(".csv");
    }
    const QString description = args.value(QStringLiteral("descrizione")).toString().left(300);
    const QString title = description.isEmpty() ? tr("Piano di manutenzione proposto dall'assistente IA") : description;
    QPointer<DrawingWidget> target = d;
    int controls = 0, interventions = 0;
    for (const mn::Card& c : plan.cards) {
        controls += static_cast<int>(c.controls.size());
        interventions += static_cast<int>(c.interventions.size());
    }
    const auto apply = [this, plan, target, docx, pdf, csv]() -> QString {
        if (!target)
            return tr("il disegno è stato chiuso");
        return applyMaintenance(plan, target.data(), docx, pdf, csv);
    };
    const auto done = [docx, pdf, csv, plan](const QString& problems) {
        QStringList files;
        for (const QString& f : {docx, pdf, csv})
            if (!f.isEmpty())
                files << QDir::toNativeSeparators(f);
        QString text = tr("L'utente ha applicato la proposta: piano di manutenzione salvato nel disegno (%1 elementi, %2 schede; "
                          "Ctrl+Z annulla)").arg(plan.elements.size()).arg(plan.cards.size());
        text += files.isEmpty() ? tr("; nessun file (disegno non salvato e nessuna cartella)") : tr("; file: %1").arg(files.join(QStringLiteral(", ")));
        if (!problems.isEmpty())
            text += tr(". Problemi: %1").arg(problems);
        return text + QLatin1Char('.');
    };
    if (claudeAutoApprove_) {   // solo negli script di prova (-ASSISTENTEATTIVA AUTO)
        const QString problems2 = apply();
        print(tr("Assistente IA (prova, applicata senza conferma): %1").arg(title));
        reply(true, done(problems2));
        return true;
    }

    QStringList lines;
    for (const mn::Element& e : plan.elements)
        lines << elementLine(e, plan);
    for (const mn::Card& c : plan.cards)
        if (c.origin == "piano")
            lines << tr("scheda scritta o modificata nel piano: %1").arg(qs(c.name));
    auto* dialog = new FormDialog(tr("Piano di manutenzione proposto dall'assistente IA"), FormDialog::Ok | FormDialog::Cancel, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->group(title);
    QStringList files;
    if (!docx.isEmpty())
        files << tr("Word");
    if (!pdf.isEmpty())
        files << tr("PDF");
    if (!csv.isEmpty())
        files << tr("CSV");
    dialog->note(tr("%1 elementi, %2 schede, %3 controlli e %4 interventi. Con OK il piano si salva nel disegno (si riapre con "
                    "PIANOMANUTENZIONE)%5. Frequenze ed esecutori vanno confermati dal redattore. Si annulla con Ctrl+Z.")
                     .arg(plan.elements.size())
                     .arg(plan.cards.size())
                     .arg(controls)
                     .arg(interventions)
                     .arg(files.isEmpty() ? QString() : tr(" e si scrivono %1 in %2").arg(files.join(QStringLiteral(", ")), QDir::toNativeSeparators(folder))));
    dialog->list(lines, 0, [](int) {});
    dialog->setSize(760, 520);
    claudeProposal_ = dialog;
    auto replied = std::make_shared<bool>(false);
    auto shared = std::make_shared<ClaudeLink::Reply>(std::move(reply));
    auto answer = [shared, replied](bool ok, const QString& text) {
        if (!*replied) {
            *replied = true;
            (*shared)(ok, text);
        }
    };
    connect(dialog, &QDialog::accepted, this, [this, apply, answer, done, title] {
        const QString problems2 = apply();
        print(tr("Assistente IA: applicata \"%1\" (Ctrl+Z per annullarla).").arg(title));
        answer(true, done(problems2));
    });
    connect(dialog, &QDialog::rejected, this, [answer] { answer(false, tr("L'utente ha rifiutato la proposta: niente salvato, nessun file.")); });
    QTimer::singleShot(kProposalSeconds * 1000, dialog, [dialog, answer] {
        answer(false, tr("Nessuna risposta dall'utente entro %1 minuti: proposta ritirata.").arg(kProposalSeconds / 60));
        dialog->close();
    });
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
    QApplication::alert(this);
    return true;
}

// ------------------------------------------------------------------ finestra PIANOMANUTENZIONE

void MainWindow::showMaintenance()
{
    DrawingWidget* d = current();
    if (!d) {
        print(tr("PIANOMANUTENZIONE: apri prima un disegno."));
        return;
    }
    QPointer<DrawingWidget> drawing = d;
    std::vector<mn::Card> library = libraryCards();
    const auto fromDrawing = [&](QStringList* notes, std::vector<std::string>* unmatched) {
        if (!drawing)
            return std::vector<mn::Element>{};
        const Gathered g = gatherFacts(drawing->document(), plant_, circuits_ ? circuits_->circuits() : std::vector<Circuit>{},
                                       drawing.data() == current());
        *notes = g.notes;
        return mn::proposeElements(g.facts, library, unmatched);
    };

    mn::Plan plan;
    QString loadNote;
    bool saved = false;
    if (!d->document().maintenance().empty()) {
        QString error;
        saved = planFromJson(QJsonDocument::fromJson(QByteArray::fromStdString(d->document().maintenance())).object(), plan, &error);
        if (!saved)
            loadNote = tr("Il piano salvato nel disegno non si legge (%1): se ne prepara uno nuovo.").arg(error);
    }
    QSettings s = settings();
    if (!saved) {
        plan = mn::Plan{};
        QStringList notes;
        std::vector<std::string> unmatched;
        plan.elements = fromDrawing(&notes, &unmatched);
        plan.work = (d->filePath().isEmpty() ? d->displayName() : QFileInfo(d->filePath()).completeBaseName()).toStdString();
        plan.author = s.value(QStringLiteral("Manutenzione/redattore")).toString().toStdString();
        plan.date = todayText().toStdString();
        completeCards(plan, library, true);
        loadNote += (loadNote.isEmpty() ? QString() : QStringLiteral(" "))
                    + tr("Elementi proposti dal disegno: %1 (%2 voci non riconosciute). %3").arg(plan.elements.size()).arg(unmatched.size()).arg(notes.join(QLatin1Char(' ')));
    }

    QString work = qs(plan.work), client = qs(plan.client), place = qs(plan.place), author = qs(plan.author), date = qs(plan.date);
    QString intro = qs(plan.introduction);
    QString folder = QDir::toNativeSeparators(d->filePath().isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                                                                     : QFileInfo(d->filePath()).absolutePath());
    bool word = s.value(QStringLiteral("Manutenzione/word"), true).toBool();
    bool pdf = s.value(QStringLiteral("Manutenzione/pdf"), true).toBool();
    bool csv = s.value(QStringLiteral("Manutenzione/csv"), false).toBool();
    int selected = plan.elements.empty() ? -1 : 0, selectedCard = plan.cards.empty() ? -1 : 0;

    FormDialog dialog(tr("Piano di manutenzione"), FormDialog::Ok | FormDialog::Cancel, this);

    // 1. Dati generali
    dialog.page(tr("Dati generali"));
    dialog.group(tr("Piano di manutenzione dell'impianto elettrico"));
    dialog.note(loadNote.isEmpty() ? tr("Piano salvato nel disegno: modificalo e riscrivi i documenti.") : loadNote);
    dialog.text(tr("Opera:"), work);
    dialog.text(tr("Committente:"), client);
    dialog.text(tr("Luogo:"), place);
    dialog.text(tr("Redatto da:"), author, tr("nome e qualifica"));
    dialog.text(tr("Data:"), date, tr("GG/MM/AAAA"));
    dialog.textArea(tr("Premessa:"), intro, [&intro](const QString& v) { intro = v; }, 5,
                    tr("vuota = premessa standard (documento del progetto esecutivo, parti del piano, esecutori)"));

    // 2. Elementi
    dialog.page(tr("Elementi"));
    dialog.group(tr("Elementi dell'impianto"));
    int elementsField = -1, elementsNote = -1;
    const auto refreshElements = [&] {
        QStringList lines;
        for (const mn::Element& e : plan.elements)
            lines << elementLine(e, plan);
        selected = plan.elements.empty() ? -1 : std::clamp(selected, 0, static_cast<int>(plan.elements.size()) - 1);
        dialog.setItems(elementsField, lines, selected);
        emit dialog.summaryChanged();
    };
    int cardsField = -1;
    const auto refreshCards = [&] {
        QStringList lines;
        for (const mn::Card& c : plan.cards)
            lines << cardLine(c, plan);
        selectedCard = plan.cards.empty() ? -1 : std::clamp(selectedCard, 0, static_cast<int>(plan.cards.size()) - 1);
        dialog.setItems(cardsField, lines, selectedCard);
        emit dialog.summaryChanged();
    };
    const auto editElementAt = [&](int i) {
        if (i < 0 || static_cast<std::size_t>(i) >= plan.elements.size())
            return;
        mn::Element e = plan.elements[static_cast<std::size_t>(i)];
        if (!editElement(&dialog, e, plan, library, false))
            return;
        plan.elements[static_cast<std::size_t>(i)] = std::move(e);
        completeCards(plan, library, true);
        refreshElements();
    };
    elementsField = dialog.list({}, selected, [&selected](int i) { selected = i; }, editElementAt);
    dialog.buttonsRow({{tr("Nuovo"), [&] {
                            mn::Element e;
                            e.id = mn::nextElementId(plan);
                            if (!editElement(&dialog, e, plan, library, true))
                                return;
                            const int at = selected >= 0 ? selected + 1 : static_cast<int>(plan.elements.size());
                            plan.elements.insert(plan.elements.begin() + at, std::move(e));
                            selected = at;
                            completeCards(plan, library, true);
                            refreshElements();
                        }},
                       {tr("Modifica"), [&] { editElementAt(selected); }},
                       {tr("Elimina"), [&] {
                            if (selected < 0 || static_cast<std::size_t>(selected) >= plan.elements.size())
                                return;
                            plan.elements.erase(plan.elements.begin() + selected);
                            completeCards(plan, library, true);
                            refreshElements();
                        }},
                       {tr("Su"), [&] {
                            if (selected > 0 && static_cast<std::size_t>(selected) < plan.elements.size()) {
                                std::swap(plan.elements[static_cast<std::size_t>(selected)], plan.elements[static_cast<std::size_t>(selected - 1)]);
                                --selected;
                                refreshElements();
                            }
                        }},
                       {tr("Giù"), [&] {
                            if (selected >= 0 && static_cast<std::size_t>(selected + 1) < plan.elements.size()) {
                                std::swap(plan.elements[static_cast<std::size_t>(selected)], plan.elements[static_cast<std::size_t>(selected + 1)]);
                                ++selected;
                                refreshElements();
                            }
                        }}});
    dialog.buttonsRow({{tr("Aggiungi dal disegno"), [&] {
                            QStringList notes;
                            std::vector<std::string> unmatched;
                            int added = 0;
                            for (mn::Element& e : fromDrawing(&notes, &unmatched)) {
                                if (std::any_of(plan.elements.begin(), plan.elements.end(), [&e](const mn::Element& x) { return x.name == e.name; }))
                                    continue;
                                e.id = mn::nextElementId(plan);
                                plan.elements.push_back(std::move(e));
                                ++added;
                            }
                            completeCards(plan, library, true);
                            QString text = tr("Dal disegno: %1 elementi aggiunti in fondo (quelli con lo stesso nome restano come sono).").arg(added);
                            if (!unmatched.empty()) {
                                QStringList some;
                                for (std::size_t i = 0; i < unmatched.size() && i < 12; ++i)
                                    some << qs(unmatched[i]);
                                text += QLatin1Char(' ') + tr("Non riconosciuti: %1%2.").arg(some.join(QStringLiteral(", ")),
                                                                                             unmatched.size() > 12 ? tr("...") : QString());
                            }
                            dialog.setFieldText(elementsNote, text + QLatin1Char(' ') + notes.join(QLatin1Char(' ')));
                            refreshElements();
                        }}});
    elementsNote = dialog.note(tr("Doppio clic per modificare un elemento e la sua scheda. \"Aggiungi dal disegno\" legge di nuovo quadri e "
                                  "apparecchi dello schema importato, vie cavi e cavi dell'Impianto, legenda dei punti e blocchi."));

    // 3. Schede
    dialog.page(tr("Schede"));
    dialog.group(tr("Schede usate nel piano"));
    int cardsNote = -1;
    const auto editCardAt = [&](int i) {
        if (i < 0 || static_cast<std::size_t>(i) >= plan.cards.size())
            return;
        mn::Card c = plan.cards[static_cast<std::size_t>(i)];
        const std::string oldId = c.id;
        bool personal = false;
        if (!editCard(&dialog, c, false, personal))
            return;
        if (c.id != oldId && plan.card(c.id)) {
            dialog.setFieldText(cardsNote, tr("La scheda %1 c'è già: codice non cambiato.").arg(qs(c.id)));
            c.id = oldId;
        }
        for (mn::Element& e : plan.elements)
            if (e.card == oldId)
                e.card = c.id;
        if (personal) {
            if (savePersonalCard(c))
                library = libraryCards();
            else
                print(tr("PIANOMANUTENZIONE: libreria personale non scritta (%1).").arg(QDir::toNativeSeparators(libraryPath())));
        }
        plan.cards[static_cast<std::size_t>(i)] = std::move(c);
        refreshCards();
    };
    cardsField = dialog.list({}, selectedCard, [&selectedCard](int i) { selectedCard = i; }, editCardAt);
    dialog.buttonsRow({{tr("Modifica"), [&] { editCardAt(selectedCard); }},
                       {tr("Nuova scheda per l'elemento scelto"), [&] {
                            if (selected < 0 || static_cast<std::size_t>(selected) >= plan.elements.size()) {
                                dialog.setFieldText(cardsNote, tr("Scegli prima l'elemento al passo Elementi."));
                                return;
                            }
                            mn::Card c;
                            c.id = "scheda-" + std::to_string(plan.cards.size() + 1);
                            bool personal = false;
                            if (!editCard(&dialog, c, true, personal))
                                return;
                            if (plan.card(c.id) || std::any_of(library.begin(), library.end(), [&c](const mn::Card& x) { return x.id == c.id; }))
                                c.id += "-" + std::to_string(plan.cards.size() + 1);
                            if (personal && savePersonalCard(c))
                                library = libraryCards();
                            // La scheda nuova vale per l'elemento scelto al passo Elementi.
                            plan.elements[static_cast<std::size_t>(selected)].card = c.id;
                            const std::string newId = c.id;
                            plan.cards.push_back(std::move(c));
                            completeCards(plan, library, true);
                            for (std::size_t i = 0; i < plan.cards.size(); ++i)
                                if (plan.cards[i].id == newId)
                                    selectedCard = static_cast<int>(i);
                            refreshCards();
                            refreshElements();
                        }},
                       {tr("Ripristina dalla libreria"), [&] {
                            if (selectedCard < 0 || static_cast<std::size_t>(selectedCard) >= plan.cards.size())
                                return;
                            mn::Card& c = plan.cards[static_cast<std::size_t>(selectedCard)];
                            const auto it = std::find_if(library.begin(), library.end(), [&c](const mn::Card& x) { return x.id == c.id; });
                            if (it != library.end()) {
                                c = *it;
                                refreshCards();
                            }
                        }}});
    cardsNote = dialog.note(tr("Le schede interne sono scritte per CartesioCAD e sono un punto di partenza: frequenze ed esecutori vanno confermati "
                   "con le istruzioni dei costruttori degli apparecchi scelti e con le regole che valgono per l'opera. Le modifiche "
                   "restano nel piano; con \"Salva la scheda anche nella libreria personale\" valgono anche per i piani successivi."));

    // 4. Documenti
    dialog.page(tr("Documenti"));
    dialog.group(tr("Riepilogo"));
    const int resultNote = dialog.note(QString());
    const int problemsList = dialog.list({}, -1, [](int) {});
    dialog.group(tr("Cosa scrivere"));
    dialog.check(tr("Word (.docx), modificabile"), word);
    dialog.check(tr("PDF"), pdf);
    dialog.check(tr("Programma dei controlli e degli interventi in CSV (foglio di calcolo)"), csv);
    const int folderField = dialog.path(tr("Cartella:"), folder, FormDialog::Folder);
    dialog.note(tr("Il documento ha manuale d'uso, manuale di manutenzione e programma di manutenzione (prestazioni, controlli, "
                   "interventi). I file si chiamano \"%1\" e sostituiscono quelli di prima. Il piano resta nel disegno e si riapre "
                   "con lo stesso comando; si annulla con Ctrl+Z.")
                    .arg(QFileInfo(outputBase(folder, d)).fileName()));

    const auto refreshResult = [&] {
        int controls = 0, interventions = 0;
        for (const mn::Card& c : plan.cards) {
            controls += static_cast<int>(c.controls.size());
            interventions += static_cast<int>(c.interventions.size());
        }
        dialog.setFieldText(resultNote, tr("%1 elementi, %2 schede, %3 controlli e %4 interventi nel programma.")
                                            .arg(plan.elements.size())
                                            .arg(plan.cards.size())
                                            .arg(controls)
                                            .arg(interventions));
        QStringList lines;
        for (const std::string& p : mn::checkPlan(plan))
            lines << tr("da correggere: %1").arg(qs(p));
        if (lines.isEmpty())
            lines << tr("Nessun problema trovato.");
        dialog.setItems(problemsList, lines, -1);
    };

    connect(&dialog, &FormDialog::currentPageChanged, &dialog, [&] {
        const int page = dialog.currentPage();
        if (page == 1)
            refreshElements();
        if (page == 2)
            refreshCards();
        if (page == 3)
            refreshResult();
    });
    refreshElements();
    refreshCards();

    dialog.setSteps(
        [&] {
            return FormDialog::Summary{{tr("Opera"), work.isEmpty() ? tr("Da scrivere") : work},
                                       {tr("Redatto da"), author.isEmpty() ? tr("Da scrivere") : author},
                                       {tr("Elementi"), QString::number(plan.elements.size())},
                                       {tr("Schede"), QString::number(plan.cards.size())}};
        },
        [&](int page) {
            QMap<int, QString> wrong;
            if (page == 1) {
                const auto problems = mn::checkPlan(plan);
                if (!problems.empty())
                    wrong.insert(elementsField, qs(problems.front()));
            } else if (page == 3) {
                if ((word || pdf || csv) && !QFileInfo(folder.trimmed()).isDir())
                    wrong.insert(folderField, tr("La cartella non c'è."));
            }
            return wrong;
        });
    dialog.setButtonText(FormDialog::Ok, tr("Salva il piano"));
    dialog.setSize(1060, 660);
    if (dialog.exec() != QDialog::Accepted || !drawing)
        return;

    plan.work = cut(work, 300);
    plan.client = cut(client, 200);
    plan.place = cut(place, 200);
    plan.author = cut(author, 200);
    plan.date = cut(date, 40);
    plan.introduction = cut(intro, 8000);
    completeCards(plan, library, true);
    s.setValue(QStringLiteral("Manutenzione/redattore"), author.trimmed());
    s.setValue(QStringLiteral("Manutenzione/word"), word);
    s.setValue(QStringLiteral("Manutenzione/pdf"), pdf);
    s.setValue(QStringLiteral("Manutenzione/csv"), csv);
    const QString base = outputBase(QDir::fromNativeSeparators(folder.trimmed()), drawing.data());
    const QString docxPath = word ? base + QStringLiteral(".docx") : QString();
    const QString pdfPath = pdf ? base + QStringLiteral(".pdf") : QString();
    const QString csvPath = csv ? base + QStringLiteral(".csv") : QString();
    const QString problems = applyMaintenance(plan, drawing.data(), docxPath, pdfPath, csvPath);
    QStringList files;
    for (const QString& f : {docxPath, pdfPath, csvPath})
        if (!f.isEmpty())
            files << QDir::toNativeSeparators(f);
    QString text = tr("Piano di manutenzione salvato nel disegno: %1 elementi, %2 schede").arg(plan.elements.size()).arg(plan.cards.size());
    if (!files.isEmpty())
        text += tr("; file: %1").arg(files.join(QStringLiteral(", ")));
    if (!problems.isEmpty())
        text += tr(". Problemi: %1").arg(problems);
    print(text + QLatin1Char('.'));
}

} // namespace cartesio
