// Piano di manutenzione dell'impianto elettrico: finestra a passi PIANOMANUTENZIONE e strumenti manutenzione_* del
// connettore per l'assistente IA.
//  - elementi dal disegno: quadri e apparecchi dello schema importato (tavolozza Circuiti), quadri del progetto
//    dell'Impianto, vie cavi e cavi della distinta, voci della legenda dei punti, blocchi del modello;
//  - librerie aperte (data/manutenzione/README.md): quella interna, quelle importate dall'utente in JSON o CSV
//    (%APPDATA%/CartesioCAD/CartesioCAD/librerie-manutenzione, ognuna con fonte, autore e licenza controllata) e la
//    libreria personale (schede-manutenzione.json, schede scritte dall'utente); unità e schede si copiano nel piano e
//    si modificano lì;
//  - il piano si salva nel disegno (Document::maintenance, XRECORD CARTESIO_MANUTENZIONE, con annulla) e si scrive in
//    Word (.docx, una sezione per parte), PDF (piè di pagina e numeri per parte, indici con le pagine) e CSV.
#include "app/MainWindow.h"

#include "app/CircuitsPanel.h"
#include "app/DrawingWidget.h"
#include "app/FormDialog.h"
#include "app/PlantPanel.h"
#include "core/Entity.h"
#include "core/Maintenance.h"
#include "core/PointLegend.h"
#include "core/Switchboard.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QBuffer>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextFragment>
#include <QTimer>

#include <private/qzipwriter_p.h>

#include <algorithm>
#include <map>
#include <memory>

namespace cartesio {

namespace {

namespace mn = cartesio::maintenance;

constexpr int kProposalSeconds = 240;              // cartesio-mcp aspetta al massimo 5 minuti
constexpr qint64 kMaxLibraryBytes = 32LL << 20;    // librerie da file

QSettings settings() { return QSettings(QStringLiteral("CartesioCAD"), QStringLiteral("CartesioCAD")); }
QString qs(const std::string& s) { return QString::fromStdString(s); }
std::string cut(const QString& s, int max) { return s.trimmed().left(max).toStdString(); }
QString toJson(const QJsonObject& o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
QString todayText() { return QLocale(QLocale::Italian).toString(QDate::currentDate(), QStringLiteral("dd/MM/yyyy")); }
// Dal JSON del nucleo a quello di Qt (per le risposte all'assistente).
QJsonValue qjson(const json::Value& v)
{
    const QJsonDocument d = QJsonDocument::fromJson(QByteArray::fromStdString("[" + json::dump(v) + "]"));
    return d.array().isEmpty() ? QJsonValue() : d.array().at(0);
}
std::string fromQjson(const QJsonValue& v)
{
    const QByteArray a = QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact);
    return a.mid(1, a.size() - 2).toStdString();
}

const QStringList& requirementClasses()
{
    static const QStringList list{QObject::tr("Funzionalità d'uso"), QObject::tr("Sicurezza d'uso"), QObject::tr("Protezione elettrica"),
                                  QObject::tr("Protezione antincendio"), QObject::tr("Facilità d'intervento"), QObject::tr("Sicurezza d'intervento"),
                                  QObject::tr("Di stabilità"), QObject::tr("Durabilità tecnologica"), QObject::tr("Controllabilità tecnologica"),
                                  QObject::tr("Di funzionamento"), QObject::tr("Acustici"), QObject::tr("Di salvaguardia dell'ambiente"),
                                  QObject::tr("Utilizzo razionale delle risorse")};
    return list;
}
const QStringList& needClasses()
{
    static const QStringList list{QObject::tr("Sicurezza"), QObject::tr("Funzionalità"), QObject::tr("Fruibilità"), QObject::tr("Benessere"),
                                  QObject::tr("Aspetto"), QObject::tr("Gestione"), QObject::tr("Controllabilità"), QObject::tr("Durabilità"),
                                  QObject::tr("Salvaguardia dell'ambiente")};
    return list;
}
const QStringList& controlTypes()
{
    static const QStringList list{QObject::tr("Ispezione a vista"), QObject::tr("Controllo a vista"), QObject::tr("Controllo"),
                                  QObject::tr("Verifica"), QObject::tr("Ispezione strumentale"), QObject::tr("Misura"), QObject::tr("Prova"),
                                  QObject::tr("Prova strumentale")};
    return list;
}
// Voci di un elenco a discesa: le proposte più il valore attuale se è diverso.
QList<QPair<QString, QVariant>> choicesWith(const QStringList& list, const QString& current)
{
    QList<QPair<QString, QVariant>> out{{QObject::tr("(nessuna)"), QString()}};
    for (const QString& s : list)
        out.append({s, s});
    if (!current.isEmpty() && !list.contains(current))
        out.append({current, current});
    return out;
}
QString joinNames(const std::vector<std::string>& names)
{
    QStringList l;
    for (const std::string& n : names)
        l << qs(n);
    return l.join(QStringLiteral("; "));
}
std::vector<std::string> splitNames(const QString& text)
{
    std::vector<std::string> out;
    for (const QString& s : text.split(QLatin1Char(';')))
        if (!s.trimmed().isEmpty())
            out.push_back(cut(s, 300));
    return out;
}

// ------------------------------------------------------------------ librerie

QString libraryDir()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("librerie-manutenzione"));
}
// Libreria personale: le schede scritte o modificate dall'utente con "Salva anche nella libreria personale".
QString personalPath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("schede-manutenzione.json"));
}

struct LoadedLibrary {
    QString path;
    mn::Library lib;
    QString problem;      // non vuoto = libreria non usata
    bool personal = false;
};

bool readText(const QString& path, std::string& out, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = QObject::tr("impossibile aprire %1").arg(QDir::toNativeSeparators(path));
        return false;
    }
    if (f.size() > kMaxLibraryBytes) {
        *error = QObject::tr("file troppo grande (al massimo %1 MB)").arg(kMaxLibraryBytes >> 20);
        return false;
    }
    out = f.readAll().toStdString();
    return true;
}

LoadedLibrary loadLibrary(const QString& path, bool personal)
{
    LoadedLibrary l;
    l.path = path;
    l.personal = personal;
    std::string text, error;
    QString why;
    if (!readText(path, text, &why)) {
        l.problem = why;
        return l;
    }
    if (!mn::libraryFromJson(text, l.lib, &error)) {
        l.problem = qs(error);
        return l;
    }
    if (personal) {
        // La libreria personale della versione 1 non ha i dati della libreria: sono schede dell'utente.
        if (l.lib.name.empty())
            l.lib.name = QObject::tr("Libreria personale").toStdString();
        if (l.lib.license.empty())
            l.lib.license = "personale";
        if (l.lib.source.empty())
            l.lib.source = "personale";
    }
    if (const std::string p = mn::licenseProblem(l.lib.license); !p.empty())
        l.problem = qs(p);
    return l;
}

std::vector<LoadedLibrary> userLibraries()
{
    std::vector<LoadedLibrary> out;
    const QDir dir(libraryDir());
    for (const QFileInfo& f : dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name))
        out.push_back(loadLibrary(f.absoluteFilePath(), false));
    if (QFileInfo::exists(personalPath()))
        out.push_back(loadLibrary(personalPath(), true));
    return out;
}

// Libreria interna, sostituita o completata da quelle dell'utente (nell'ordine) e dalla personale.
mn::Library combinedLibrary(const std::vector<LoadedLibrary>& user)
{
    std::vector<mn::Library> copies;
    copies.reserve(user.size());
    for (const LoadedLibrary& l : user) {
        if (!l.problem.isEmpty())
            continue;
        mn::Library c = l.lib;
        const std::string origin = l.personal ? std::string("personale") : c.name;
        for (mn::Unit& u : c.units)
            u.origin = origin;
        for (mn::Card& card : c.cards)
            card.origin = origin;
        copies.push_back(std::move(c));
    }
    std::vector<const mn::Library*> all{&mn::builtinLibrary()};
    for (const mn::Library& c : copies)
        all.push_back(&c);
    return mn::mergeLibraries(all);
}

mn::Library currentLibrary() { return combinedLibrary(userLibraries()); }

// Librerie da citare nel documento (nome, autore, fonte, licenza), nello stesso ordine di precedenza di combinedLibrary.
std::vector<std::string> planCredits(const mn::Plan& plan)
{
    const std::vector<LoadedLibrary> user = userLibraries();
    std::vector<const mn::Library*> libraries{&mn::builtinLibrary()};
    const mn::Library* personal = nullptr;
    for (const LoadedLibrary& l : user) {
        if (!l.problem.isEmpty())
            continue;
        libraries.push_back(&l.lib);
        if (l.personal)
            personal = &l.lib;
    }
    return mn::creditLines(plan, libraries, personal);
}

bool writeText(const QString& path, const std::string& text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(QByteArray::fromStdString(text));
    return f.commit();
}

// Salva la scheda (e la sua unità, se le librerie non la hanno) nella libreria personale.
bool savePersonalCard(mn::Card card, const mn::Unit* unit, const mn::Library& library)
{
    LoadedLibrary l = QFileInfo::exists(personalPath()) ? loadLibrary(personalPath(), true) : LoadedLibrary{};
    if (!l.problem.isEmpty() && QFileInfo::exists(personalPath()))
        return false;   // non si sovrascrive una libreria personale che non si legge
    mn::Library& lib = l.lib;
    lib.name = QObject::tr("Libreria personale").toStdString();
    lib.source = "personale";
    lib.license = "personale";
    if (lib.author.empty())
        lib.author = settings().value(QStringLiteral("Manutenzione/redattore")).toString().toStdString();
    card.origin.clear();
    auto it = std::find_if(lib.cards.begin(), lib.cards.end(), [&card](const mn::Card& x) { return x.id == card.id; });
    if (it != lib.cards.end())
        *it = card;
    else
        lib.cards.push_back(card);
    if (unit && !library.unit(unit->id) && !lib.unit(unit->id)) {
        mn::Unit u = *unit;
        u.origin.clear();
        lib.units.push_back(std::move(u));
    }
    return writeText(personalPath(), mn::libraryToJson(lib));
}

QString libraryLine(const mn::Library& lib, const QString& where, const QString& problem)
{
    QString line = QObject::tr("%1  —  fonte: %2, licenza: %3  ·  %4 unità, %5 schede")
                       .arg(qs(lib.name.empty() ? std::string("(senza nome)") : lib.name), qs(lib.source), qs(lib.license))
                       .arg(lib.units.size())
                       .arg(lib.cards.size());
    if (!where.isEmpty())
        line += QStringLiteral("  ·  ") + where;
    if (!problem.isEmpty())
        line += QStringLiteral("  —  ") + QObject::tr("NON USATA: %1").arg(problem);
    return line;
}

// Fonte, autore e licenza di una libreria da importare: si confermano sempre, la licenza si controlla.
bool askLibraryData(QWidget* parent, mn::Library& lib, const QString& file)
{
    QString name = qs(lib.name), source = qs(lib.source), author = qs(lib.author), license = qs(lib.license), notes = qs(lib.notes);
    if (name.isEmpty())
        name = QFileInfo(file).completeBaseName();
    QString problem;
    for (;;) {
        FormDialog d(QObject::tr("Importa una libreria del piano di manutenzione"), FormDialog::Ok | FormDialog::Cancel, parent);
        if (!problem.isEmpty()) {
            d.group(QObject::tr("Da correggere"));
            d.note(problem);
        }
        d.group(QObject::tr("Libreria"));
        d.note(QObject::tr("%1: %2 unità tecnologiche e %3 schede.").arg(QDir::toNativeSeparators(file)).arg(lib.units.size()).arg(lib.cards.size()));
        d.text(QObject::tr("Nome:"), name);
        d.text(QObject::tr("Fonte:"), source, QObject::tr("da dove vengono i dati (es. il mio studio, un archivio pubblico)"));
        d.text(QObject::tr("Autore:"), author);
        d.text(QObject::tr("Licenza:"), license, QObject::tr("personale, CC BY 4.0, ODbL, permesso: ..."));
        d.textArea(QObject::tr("Note:"), notes, [&notes](const QString& v) { notes = v; }, 3);
        d.note(QObject::tr("Si importano solo dati che hai il diritto di usare: schede scritte da te o dal tuo studio (licenza "
                           "\"personale\"), dati pubblicati con una licenza aperta, o dati di cui hai il permesso scritto "
                           "(\"permesso: chi e quando\"). Il contenuto delle banche dati di altri programmi non si importa, "
                           "nemmeno riscritto voce per voce."));
        d.setSize(700, 560);
        if (d.exec() != QDialog::Accepted)
            return false;
        lib.name = cut(name, 200);
        lib.source = cut(source, 200);
        lib.author = cut(author, 200);
        lib.license = cut(license, 200);
        lib.notes = cut(notes, 4000);
        problem.clear();
        if (lib.name.empty())
            problem = QObject::tr("Serve il nome della libreria.");
        else if (lib.source.empty())
            problem = QObject::tr("Serve la fonte dei dati.");
        else if (const std::string p = mn::licenseProblem(lib.license); !p.empty())
            problem = qs(p) + QLatin1Char('.');
        if (problem.isEmpty())
            return true;
    }
}

// Finestra delle librerie: elenco, importazione da JSON o CSV, esportazione, rimozione. true se qualcosa è cambiato.
bool showLibraries(QWidget* parent)
{
    bool changed = false;
    std::vector<LoadedLibrary> user = userLibraries();
    int selected = 0;
    FormDialog d(QObject::tr("Librerie del piano di manutenzione"), FormDialog::Ok, parent);
    d.group(QObject::tr("Librerie"));
    d.note(QObject::tr("Le schede vengono dalla libreria interna di CartesioCAD e da quelle importate qui, in quest'ordine: una "
                       "scheda con lo stesso codice di una precedente la sostituisce. Formato aperto (JSON o CSV) descritto in "
                       "data/manutenzione/README.md: si può partire esportando la libreria interna."));
    int listField = -1, messageField = -1;
    const auto refresh = [&] {
        QStringList lines{libraryLine(mn::builtinLibrary(), QObject::tr("interna"), QString())};
        for (const LoadedLibrary& l : user)
            lines << libraryLine(l.lib, l.personal ? QObject::tr("personale") : QDir::toNativeSeparators(l.path), l.problem);
        selected = std::clamp(selected, 0, static_cast<int>(lines.size()) - 1);
        d.setItems(listField, lines, selected);
    };
    const auto message = [&](const QString& text) { d.setFieldText(messageField, text); };
    const auto importFile = [&](bool csv) {
        const QString file = QFileDialog::getOpenFileName(&d, QObject::tr("Importa una libreria"), QString(),
                                                          csv ? QObject::tr("Foglio di calcolo CSV (*.csv *.txt)")
                                                              : QObject::tr("Libreria JSON (*.json)"));
        if (file.isEmpty())
            return;
        std::string text, error;
        QString why;
        if (!readText(file, text, &why))
            return message(QObject::tr("Non importata: %1.").arg(why));
        mn::Library lib;
        if (!(csv ? mn::libraryFromCsv(text, lib, &error) : mn::libraryFromJson(text, lib, &error)))
            return message(QObject::tr("Non importata: %1.").arg(qs(error)));
        // Le schede possono rimandare alle unità delle altre librerie.
        const mn::Library known = combinedLibrary(user);
        const auto problems = mn::checkLibrary(lib, known.units);
        if (!problems.empty()) {
            QStringList some;
            for (std::size_t i = 0; i < problems.size() && i < 8; ++i)
                some << qs(problems[i]);
            return message(QObject::tr("Non importata, %1 problemi: %2%3.")
                               .arg(problems.size())
                               .arg(some.join(QStringLiteral("; ")), problems.size() > 8 ? QObject::tr("...") : QString()));
        }
        if (!askLibraryData(&d, lib, file))
            return;
        QString base = qs(mn::makeId(lib.name));
        if (base.isEmpty())
            base = QStringLiteral("libreria");
        const QString path = QDir(libraryDir()).filePath(base + QStringLiteral(".json"));
        const bool existed = QFileInfo::exists(path);
        if (!writeText(path, mn::libraryToJson(lib)))
            return message(QObject::tr("Impossibile scrivere %1.").arg(QDir::toNativeSeparators(path)));
        changed = true;
        user = userLibraries();
        selected = 0;
        for (std::size_t i = 0; i < user.size(); ++i)
            if (user[i].path == path)
                selected = static_cast<int>(i) + 1;
        refresh();
        message(QObject::tr("%1 \"%2\": %3 unità e %4 schede.")
                    .arg(existed ? QObject::tr("Aggiornata la libreria") : QObject::tr("Importata la libreria"), qs(lib.name))
                    .arg(lib.units.size())
                    .arg(lib.cards.size()));
    };
    const auto exportFile = [&](bool csv) {
        const mn::Library* lib = selected == 0 ? &mn::builtinLibrary()
                                               : (static_cast<std::size_t>(selected - 1) < user.size() ? &user[static_cast<std::size_t>(selected - 1)].lib : nullptr);
        if (!lib)
            return;
        const QString suggested = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                                      .filePath(qs(mn::makeId(lib->name.empty() ? std::string("libreria") : lib->name)) + (csv ? QStringLiteral(".csv") : QStringLiteral(".json")));
        const QString file = QFileDialog::getSaveFileName(&d, QObject::tr("Esporta la libreria"), suggested,
                                                          csv ? QObject::tr("Foglio di calcolo CSV (*.csv)") : QObject::tr("Libreria JSON (*.json)"));
        if (file.isEmpty())
            return;
        if (!writeText(file, csv ? mn::libraryToCsv(*lib) : mn::libraryToJson(*lib)))
            return message(QObject::tr("Impossibile scrivere %1 (è aperto in un altro programma?).").arg(QDir::toNativeSeparators(file)));
        message(QObject::tr("Esportata in %1.").arg(QDir::toNativeSeparators(file)));
    };
    listField = d.list({}, selected, [&selected](int i) { selected = i; });
    d.buttonsRow({{QObject::tr("Importa JSON..."), [&] { importFile(false); }},
                  {QObject::tr("Importa CSV..."), [&] { importFile(true); }},
                  {QObject::tr("Esporta JSON..."), [&] { exportFile(false); }},
                  {QObject::tr("Esporta CSV..."), [&] { exportFile(true); }},
                  {QObject::tr("Rimuovi"), [&] {
                       if (selected <= 0 || static_cast<std::size_t>(selected - 1) >= user.size())
                           return message(QObject::tr("La libreria interna non si rimuove."));
                       const LoadedLibrary& l = user[static_cast<std::size_t>(selected - 1)];
                       if (QMessageBox::question(&d, QObject::tr("Rimuovi la libreria"),
                                                 QObject::tr("Rimuovere \"%1\"? Il file %2 si cancella; i piani già salvati nei "
                                                             "disegni tengono le loro copie delle schede.")
                                                     .arg(qs(l.lib.name), QDir::toNativeSeparators(l.path)))
                           != QMessageBox::Yes)
                           return;
                       if (!QFile::remove(l.path))
                           return message(QObject::tr("Impossibile cancellare %1.").arg(QDir::toNativeSeparators(l.path)));
                       changed = true;
                       user = userLibraries();
                       --selected;
                       refresh();
                       message(QObject::tr("Libreria rimossa."));
                   }}});
    messageField = d.note(QString());
    refresh();
    d.setSize(980, 560);
    d.exec();
    return changed;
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

// ------------------------------------------------------------------ righe degli elenchi

QString unitName(const mn::Plan& plan, const mn::Library& library, const std::string& id)
{
    if (const mn::Unit* u = plan.unit(id))
        return qs(u->name);
    if (const mn::Unit* u = library.unit(id))
        return qs(u->name);
    return id.empty() ? QObject::tr("senza unità") : qs(id);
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

QString originText(const std::string& origin)
{
    if (origin == "CartesioCAD")
        return QObject::tr("scheda interna");
    if (origin == "personale")
        return QObject::tr("libreria personale");
    if (origin == "piano" || origin.empty())
        return QObject::tr("scritta o modificata nel piano");
    return QObject::tr("libreria %1").arg(qs(origin));
}

QString cardLine(const mn::Card& c, const mn::Plan& plan, const mn::Library& library)
{
    const auto n = std::count_if(plan.elements.begin(), plan.elements.end(), [&c](const mn::Element& e) { return e.card == c.id; });
    const auto count = [](std::size_t k, const QString& one, const QString& many) { return (k == 1 ? one : many).arg(k); };
    return QObject::tr("%1  (%2)  —  %3, %4, %5  ·  %6")
        .arg(qs(c.name), unitName(plan, library, c.unit))
        .arg(count(static_cast<std::size_t>(n), QObject::tr("%1 elemento"), QObject::tr("%1 elementi")))
        .arg(count(c.controls.size(), QObject::tr("%1 controllo"), QObject::tr("%1 controlli")))
        .arg(count(c.interventions.size(), QObject::tr("%1 intervento"), QObject::tr("%1 interventi")))
        .arg(originText(c.origin));
}

QList<QPair<QString, QVariant>> cardChoices(const mn::Library& library, const mn::Plan& plan)
{
    QList<QPair<QString, QVariant>> out{{QObject::tr("(da scegliere)"), QString()}};
    for (const mn::Card& c : plan.cards)
        out.append({QStringLiteral("%1 (%2)").arg(qs(c.name), unitName(plan, library, c.unit)), qs(c.id)});
    for (const mn::Card& c : library.cards)
        if (!plan.card(c.id))
            out.append({QStringLiteral("%1 (%2)").arg(qs(c.name), unitName(plan, library, c.unit)), qs(c.id)});
    return out;
}

bool editElement(QWidget* parent, mn::Element& e, const mn::Plan& plan, const mn::Library& library, bool isNew)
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
        d.note(QObject::tr("La scheda (elemento manutenibile) dà descrizione, uso, requisiti, anomalie, controlli e interventi; "
                           "le schede del piano si modificano al passo Schede. L'elemento compare nella collocazione del manuale d'uso."));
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

// ------------------------------------------------------------------ voci delle schede

bool editRequirement(QWidget* parent, mn::Requirement& r, bool isNew)
{
    QString name = qs(r.name), description = qs(r.description), performance = qs(r.performance), minimum = qs(r.minimum), problem;
    QVariant reqClass = qs(r.reqClass), needClass = qs(r.needClass);
    for (;;) {
        FormDialog d(isNew ? QObject::tr("Nuovo requisito") : QObject::tr("Requisito: %1").arg(qs(r.name)), FormDialog::Ok | FormDialog::Cancel, parent);
        if (!problem.isEmpty()) {
            d.group(QObject::tr("Da correggere"));
            d.note(problem);
        }
        d.group(QObject::tr("Requisito e prestazione"));
        d.text(QObject::tr("Nome:"), name, QObject::tr("es. Protezione contro i contatti indiretti"));
        d.choice(QObject::tr("Classe di requisiti:"), choicesWith(requirementClasses(), reqClass.toString()), reqClass,
                 [&reqClass](const QVariant& v) { reqClass = v; });
        d.choice(QObject::tr("Classe di esigenza:"), choicesWith(needClasses(), needClass.toString()), needClass,
                 [&needClass](const QVariant& v) { needClass = v; });
        d.textArea(QObject::tr("Requisito:"), description, [&description](const QString& v) { description = v; }, 3);
        d.textArea(QObject::tr("Prestazioni:"), performance, [&performance](const QString& v) { performance = v; }, 3,
                   QObject::tr("come si soddisfa e come si verifica"));
        d.textArea(QObject::tr("Livello minimo:"), minimum, [&minimum](const QString& v) { minimum = v; }, 2);
        d.setSize(700, 600);
        if (d.exec() != QDialog::Accepted)
            return false;
        if (name.trimmed().isEmpty()) {
            problem = QObject::tr("Serve il nome.");
            continue;
        }
        r = mn::Requirement{cut(name, 300), cut(reqClass.toString(), 300), cut(needClass.toString(), 300), cut(description, 8000),
                            cut(performance, 8000), cut(minimum, 8000)};
        return true;
    }
}

bool editAnomaly(QWidget* parent, mn::Anomaly& a, bool isNew)
{
    QString name = qs(a.name), description = qs(a.description);
    for (;;) {
        FormDialog d(isNew ? QObject::tr("Nuova anomalia") : QObject::tr("Anomalia: %1").arg(qs(a.name)), FormDialog::Ok | FormDialog::Cancel, parent);
        d.group(QObject::tr("Anomalia riscontrabile"));
        d.text(QObject::tr("Nome:"), name, QObject::tr("es. Surriscaldamento dei morsetti"));
        d.textArea(QObject::tr("Descrizione:"), description, [&description](const QString& v) { description = v; }, 3);
        d.setSize(640, 380);
        if (d.exec() != QDialog::Accepted)
            return false;
        if (name.trimmed().isEmpty())
            continue;
        a = mn::Anomaly{cut(name, 300), cut(description, 8000)};
        return true;
    }
}

// `requirements` e `anomalies`: nomi a cui il controllo può rimandare (della scheda e della sua unità).
bool editActivity(QWidget* parent, mn::Activity& a, bool control, bool isNew, const QStringList& requirements, const QStringList& anomalies)
{
    QString name = qs(a.name), description = qs(a.description), frequency = qs(mn::frequencyText(a.frequency)), trades = qs(a.trades);
    QString linkedReq = joinNames(a.requirements), linkedAn = joinNames(a.anomalies), problem;
    QVariant type = qs(a.type), who = static_cast<int>(a.who);
    const QString what = control ? QObject::tr("controllo") : QObject::tr("intervento");
    for (;;) {
        FormDialog d(isNew ? QObject::tr("Nuovo %1").arg(what) : QStringLiteral("%1: %2").arg(what, qs(a.title())), FormDialog::Ok | FormDialog::Cancel, parent);
        if (!problem.isEmpty()) {
            d.group(QObject::tr("Da correggere"));
            d.note(problem);
        }
        d.group(control ? QObject::tr("Controllo") : QObject::tr("Intervento"));
        d.text(QObject::tr("Nome:"), name, control ? QObject::tr("es. Controllo generale") : QObject::tr("es. Pulizia"));
        d.textArea(QObject::tr("Descrizione:"), description, [&description](const QString& v) { description = v; }, 3);
        if (control)
            d.choice(QObject::tr("Tipologia:"), choicesWith(controlTypes(), type.toString()), type, [&type](const QVariant& v) { type = v; });
        d.text(QObject::tr("Frequenza:"), frequency, QObject::tr("6 mesi, ogni anno, 2 settimane, quando occorre, a guasto"));
        d.choice(QObject::tr("Esecutore:"),
                 {{QObject::tr("utente (manuale d'uso)"), static_cast<int>(mn::Who::User)},
                  {QObject::tr("manutentore"), static_cast<int>(mn::Who::Technician)},
                  {QObject::tr("impresa abilitata"), static_cast<int>(mn::Who::Qualified)},
                  {QObject::tr("organismo di verifica"), static_cast<int>(mn::Who::Verifier)}},
                 who, [&who](const QVariant& v) { who = v; });
        d.text(QObject::tr("Ditte specializzate:"), trades, QObject::tr("es. Elettricista"));
        if (control) {
            d.text(QObject::tr("Requisiti da verificare:"), linkedReq, QObject::tr("nomi separati da ;"));
            d.text(QObject::tr("Anomalie riscontrabili:"), linkedAn, QObject::tr("nomi separati da ;"));
            d.note(QObject::tr("Requisiti: %1. Anomalie: %2.")
                       .arg(requirements.isEmpty() ? QObject::tr("nessuno") : requirements.join(QStringLiteral("; ")),
                            anomalies.isEmpty() ? QObject::tr("nessuna") : anomalies.join(QStringLiteral("; "))));
        }
        d.setSize(720, control ? 680 : 520);
        if (d.exec() != QDialog::Accepted)
            return false;
        mn::Activity out;
        out.name = cut(name, 300);
        out.description = cut(description, 8000);
        out.type = control ? cut(type.toString(), 300) : std::string();
        out.who = static_cast<mn::Who>(std::clamp(who.toInt(), 0, 3));
        out.trades = cut(trades, 300);
        if (control) {
            out.requirements = splitNames(linkedReq);
            out.anomalies = splitNames(linkedAn);
        }
        problem.clear();
        if (out.name.empty() && out.description.empty())
            problem = QObject::tr("Servono il nome o la descrizione.");
        else if (!mn::parseFrequency(frequency.toStdString(), out.frequency))
            problem = QObject::tr("Frequenza \"%1\" non valida: es. 6 mesi, ogni anno, 2 settimane, quando occorre, a guasto.").arg(frequency.trimmed());
        else {
            const auto has = [](const QStringList& list, const std::string& n) { return list.contains(qs(n), Qt::CaseInsensitive); };
            for (const std::string& r : out.requirements)
                if (!has(requirements, r))
                    problem = QObject::tr("Il requisito \"%1\" non c'è nella scheda né nella sua unità.").arg(qs(r));
            for (const std::string& n : out.anomalies)
                if (!has(anomalies, n))
                    problem = QObject::tr("L'anomalia \"%1\" non c'è nella scheda.").arg(qs(n));
        }
        if (!problem.isEmpty())
            continue;
        a = std::move(out);
        return true;
    }
}

// Pagina con l'elenco di una lista di voci, con Nuovo, Modifica, Elimina, Su e Giù.
template <class T>
void listPage(FormDialog& d, const QString& title, const QString& help, std::vector<T>& items,
              std::function<QString(const T&, std::size_t)> line, std::function<bool(T&, bool)> edit)
{
    d.page(title);
    d.group(title);
    struct State {
        int field = -1, selected = -1;
        std::function<void()> refresh;
    };
    auto st = std::make_shared<State>();
    st->selected = items.empty() ? -1 : 0;
    st->refresh = [&d, &items, line, st] {
        QStringList lines;
        for (std::size_t i = 0; i < items.size(); ++i)
            lines << line(items[i], i);
        st->selected = items.empty() ? -1 : std::clamp(st->selected, 0, static_cast<int>(items.size()) - 1);
        d.setItems(st->field, lines, st->selected);
    };
    const auto editAt = [&items, edit, st](int i) {
        if (i < 0 || static_cast<std::size_t>(i) >= items.size())
            return;
        T x = items[static_cast<std::size_t>(i)];
        if (edit(x, false)) {
            items[static_cast<std::size_t>(i)] = std::move(x);
            st->refresh();
        }
    };
    st->field = d.list({}, st->selected, [st](int i) { st->selected = i; }, editAt);
    d.buttonsRow({{QObject::tr("Nuovo"), [&items, edit, st] {
                       T x{};
                       if (!edit(x, true))
                           return;
                       const int at = st->selected >= 0 ? st->selected + 1 : static_cast<int>(items.size());
                       items.insert(items.begin() + at, std::move(x));
                       st->selected = at;
                       st->refresh();
                   }},
                  {QObject::tr("Modifica"), [editAt, st] { editAt(st->selected); }},
                  {QObject::tr("Elimina"), [&items, st] {
                       if (st->selected >= 0 && static_cast<std::size_t>(st->selected) < items.size()) {
                           items.erase(items.begin() + st->selected);
                           st->refresh();
                       }
                   }},
                  {QObject::tr("Su"), [&items, st] {
                       if (st->selected > 0 && static_cast<std::size_t>(st->selected) < items.size()) {
                           std::swap(items[static_cast<std::size_t>(st->selected)], items[static_cast<std::size_t>(st->selected - 1)]);
                           --st->selected;
                           st->refresh();
                       }
                   }},
                  {QObject::tr("Giù"), [&items, st] {
                       if (st->selected >= 0 && static_cast<std::size_t>(st->selected + 1) < items.size()) {
                           std::swap(items[static_cast<std::size_t>(st->selected)], items[static_cast<std::size_t>(st->selected + 1)]);
                           ++st->selected;
                           st->refresh();
                       }
                   }}});
    if (!help.isEmpty())
        d.note(help);
    st->refresh();
}

QString requirementLine(const mn::Requirement& r, std::size_t i)
{
    QString line = QStringLiteral("R%1  %2").arg(i + 1, 2, 10, QLatin1Char('0')).arg(qs(r.name));
    if (!r.reqClass.empty())
        line += QStringLiteral("  ·  ") + qs(r.reqClass);
    return line;
}

QString activityLine(const mn::Activity& a, std::size_t i, bool control)
{
    QString line = QStringLiteral("%1%2  %3  ·  %4  ·  %5")
                       .arg(control ? QLatin1Char('C') : QLatin1Char('I'))
                       .arg(i + 1, 2, 10, QLatin1Char('0'))
                       .arg(qs(a.title()), qs(mn::frequencyText(a.frequency)), QString::fromLatin1(mn::whoName(a.who)));
    if (control && !a.type.empty())
        line += QStringLiteral("  ·  ") + qs(a.type);
    return line;
}

bool editUnit(QWidget* parent, mn::Unit& u)
{
    mn::Unit work = u;
    QString name = qs(work.name), description = qs(work.description), problem;
    for (;;) {
        FormDialog d(QObject::tr("Unità tecnologica: %1").arg(qs(u.name)), FormDialog::Ok | FormDialog::Cancel, parent);
        d.page(QObject::tr("Unità"));
        if (!problem.isEmpty()) {
            d.group(QObject::tr("Da correggere"));
            d.note(problem);
        }
        d.group(QObject::tr("Unità tecnologica"));
        d.note(QObject::tr("Codice: %1. Le modifiche valgono per questo piano.").arg(qs(work.id)));
        d.text(QObject::tr("Nome:"), name);
        d.textArea(QObject::tr("Descrizione:"), description, [&description](const QString& v) { description = v; }, 5);
        listPage<mn::Requirement>(d, QObject::tr("Requisiti dell'unità"),
                                  QObject::tr("Requisiti comuni a tutti gli elementi dell'unità: vanno nel manuale di manutenzione e "
                                              "nel sottoprogramma delle prestazioni."),
                                  work.requirements, requirementLine,
                                  [&d](mn::Requirement& r, bool isNew) { return editRequirement(&d, r, isNew); });
        d.setSize(860, 600);
        if (d.exec() != QDialog::Accepted)
            return false;
        if (name.trimmed().isEmpty()) {
            problem = QObject::tr("Serve il nome.");
            continue;
        }
        work.name = cut(name, 300);
        work.description = cut(description, 8000);
        work.origin = "piano";
        u = std::move(work);
        return true;
    }
}

// Scheda completa: dati, requisiti, anomalie, controlli e interventi. `units`: unità tra cui scegliere.
bool editCard(QWidget* parent, mn::Card& c, const std::vector<mn::Unit>& units, bool isNew, bool& savePersonal)
{
    mn::Card work = c;
    QString id = qs(work.id), name = qs(work.name), description = qs(work.description), use = qs(work.use);
    QString references = qs(work.references), keywords = qs(work.keywords), problem;
    QVariant unit = qs(work.unit);
    QList<QPair<QString, QVariant>> unitChoices{{QObject::tr("(da scegliere)"), QString()}};
    for (const mn::Unit& u : units)
        unitChoices.append({qs(u.name), qs(u.id)});
    const auto unitRequirements = [&units, &unit] {
        QStringList out;
        for (const mn::Unit& u : units)
            if (qs(u.id) == unit.toString())
                for (const mn::Requirement& r : u.requirements)
                    out << qs(r.name);
        return out;
    };
    for (;;) {
        FormDialog d(isNew ? QObject::tr("Nuova scheda") : QObject::tr("Scheda: %1").arg(qs(c.name)), FormDialog::Ok | FormDialog::Cancel, parent);
        d.page(QObject::tr("Scheda"));
        if (!problem.isEmpty()) {
            d.group(QObject::tr("Da correggere"));
            d.note(problem);
        }
        d.group(QObject::tr("Elemento manutenibile"));
        d.text(QObject::tr("Codice:"), id, QObject::tr("es. quadro-bt"));
        d.text(QObject::tr("Nome:"), name);
        d.choice(QObject::tr("Unità tecnologica:"), unitChoices, unit, [&unit](const QVariant& v) { unit = v; });
        d.textArea(QObject::tr("Descrizione:"), description, [&description](const QString& v) { description = v; }, 3);
        d.textArea(QObject::tr("Uso corretto:"), use, [&use](const QString& v) { use = v; }, 4);
        d.text(QObject::tr("Riferimenti:"), references, QObject::tr("istruzioni del costruttore, leggi..."));
        d.text(QObject::tr("Parole chiave:"), keywords, QObject::tr("per riconoscere gli elementi, separate da ; (es. quadro; centralino)"));
        d.check(QObject::tr("Salva la scheda anche nella libreria personale (per i prossimi piani)"), savePersonal);
        listPage<mn::Requirement>(d, QObject::tr("Requisiti"),
                                  QObject::tr("Requisiti e prestazioni dell'elemento (manuale di manutenzione, sottoprogramma delle prestazioni)."),
                                  work.requirements, requirementLine,
                                  [&d](mn::Requirement& r, bool isNew) { return editRequirement(&d, r, isNew); });
        listPage<mn::Anomaly>(d, QObject::tr("Anomalie"), QString(), work.anomalies,
                              [](const mn::Anomaly& a, std::size_t i) { return QStringLiteral("A%1  %2").arg(i + 1, 2, 10, QLatin1Char('0')).arg(qs(a.name)); },
                              [&d](mn::Anomaly& a, bool isNew) { return editAnomaly(&d, a, isNew); });
        listPage<mn::Activity>(d, QObject::tr("Controlli"),
                               QObject::tr("I controlli dell'utente vanno nel manuale d'uso, gli altri nel manuale di manutenzione; tutti nel "
                                           "sottoprogramma dei controlli. Frequenze da confermare con le istruzioni dei costruttori."),
                               work.controls, [](const mn::Activity& a, std::size_t i) { return activityLine(a, i, true); },
                               [&](mn::Activity& a, bool isNew) {
                                   QStringList reqs = unitRequirements(), anomalies;
                                   for (const mn::Requirement& r : work.requirements)
                                       reqs << qs(r.name);
                                   for (const mn::Anomaly& an : work.anomalies)
                                       anomalies << qs(an.name);
                                   return editActivity(&d, a, true, isNew, reqs, anomalies);
                               });
        listPage<mn::Activity>(d, QObject::tr("Interventi"), QString(), work.interventions,
                               [](const mn::Activity& a, std::size_t i) { return activityLine(a, i, false); },
                               [&d](mn::Activity& a, bool isNew) { return editActivity(&d, a, false, isNew, {}, {}); });
        d.setSize(900, 640);
        if (d.exec() != QDialog::Accepted)
            return false;
        work.id = mn::makeId(id.toStdString());
        work.name = cut(name, 300);
        work.unit = unit.toString().toStdString();
        work.description = cut(description, 8000);
        work.use = cut(use, 8000);
        work.references = cut(references, 2000);
        work.keywords = cut(keywords, 2000);
        work.origin = "piano";
        problem.clear();
        if (work.id.empty() || work.name.empty())
            problem = QObject::tr("Servono codice e nome.");
        else if (work.unit.empty())
            problem = QObject::tr("Scegli l'unità tecnologica.");
        else if (work.controls.empty() && work.interventions.empty())
            problem = QObject::tr("Serve almeno un controllo o un intervento.");
        if (!problem.isEmpty())
            continue;
        c = std::move(work);
        return true;
    }
}

// ------------------------------------------------------------------ file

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

// PDF: ogni parte con la sua copertina (senza piè di pagina), le pagine numerate da 1 dopo la copertina e l'indice
// in fondo con i numeri di pagina, presi dalla posizione dei segnalibri nell'impaginazione.
QByteArray pdfBytes(const std::vector<mn::Part>& parts, const QString& title)
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    {
        QPdfWriter writer(&buffer);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter);
        writer.setResolution(300);
        writer.setTitle(title);
        writer.setCreator(QStringLiteral("CartesioCAD"));
        QPainter painter;
        if (!painter.begin(&writer))
            return {};
        const double mm = writer.resolution() / 25.4;
        const QRectF body(20 * mm, 17 * mm, writer.width() - 40 * mm, writer.height() - 17 * mm - 24 * mm);
        QFont footerFont(QStringLiteral("Segoe UI"));
        footerFont.setPointSizeF(7.5);
        footerFont.setItalic(true);
        bool first = true;
        for (const mn::Part& part : parts) {
            QTextDocument doc;
            doc.documentLayout()->setPaintDevice(&writer);
            QFont base(QStringLiteral("Segoe UI"));
            base.setPointSizeF(9.5);
            doc.setDefaultFont(base);
            doc.setDocumentMargin(0);
            doc.setPageSize(body.size());
            doc.setHtml(qs(mn::partHtml(part, nullptr)));
            // Pagine dei segnalibri: l'indice è in fondo, quindi riempirlo non sposta niente prima.
            std::map<std::string, int> pages;
            for (QTextBlock b = doc.begin(); b.isValid(); b = b.next())
                for (auto it = b.begin(); !it.atEnd(); ++it)
                    for (const QString& a : it.fragment().charFormat().anchorNames())
                        pages[a.toStdString()] = static_cast<int>(doc.documentLayout()->blockBoundingRect(b).top() / body.height());
            doc.setHtml(qs(mn::partHtml(part, &pages)));
            const int count = doc.pageCount();
            for (int p = 0; p < count; ++p) {
                if (!first)
                    writer.newPage();
                first = false;
                painter.save();
                painter.translate(body.left(), body.top() - p * body.height());
                QAbstractTextDocumentLayout::PaintContext ctx;
                ctx.clip = QRectF(0, p * body.height(), body.width(), body.height());
                painter.setClipRect(ctx.clip);
                doc.documentLayout()->draw(&painter, ctx);
                painter.restore();
                if (p == 0)
                    continue;   // copertina
                const double y = body.bottom() + 6 * mm;
                painter.setPen(QPen(QColor(0x80, 0x80, 0x80), 0.2 * mm));
                painter.drawLine(QPointF(body.left(), y), QPointF(body.right(), y));
                painter.setPen(Qt::black);
                painter.setFont(footerFont);
                const QRectF line(body.left(), y + 1 * mm, body.width(), 6 * mm);
                painter.drawText(line, Qt::AlignLeft | Qt::AlignTop, qs(part.name));
                painter.drawText(line, Qt::AlignRight | Qt::AlignTop, QObject::tr("Pag. %1").arg(p));
            }
        }
        painter.end();
    }
    return buffer.data();
}

} // namespace

QString MainWindow::applyMaintenance(const mn::Plan& plan, DrawingWidget* target, const QString& docx, const QString& pdf, const QString& csv)
{
    QStringList problems;
    if (target) {
        const std::string stored = mn::planToJson(plan);
        if (target->document().maintenance() != stored) {
            target->document().setMaintenance(stored);
            target->document().checkpoint();
            target->notifyChanged();
        }
    }
    mn::Plan withCredits = plan;
    withCredits.credits = planCredits(plan);
    const std::vector<mn::Part> parts = mn::buildDocument(withCredits);
    const QString title = documentTitle(plan);
    if (!docx.isEmpty()) {
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        {
            QZipWriter zip(&buffer);
            zip.setCompressionPolicy(QZipWriter::AlwaysCompress);
            for (const auto& [name, content] : mn::documentDocx(parts, title.toStdString(), plan.author))
                zip.addFile(qs(name), QByteArray::fromStdString(content));
            zip.close();
        }
        if (!saveBytes(docx, buffer.data()))
            problems << tr("impossibile scrivere %1 (è aperto in un altro programma?)").arg(QDir::toNativeSeparators(docx));
    }
    if (!pdf.isEmpty()) {
        const QByteArray bytes = pdfBytes(parts, title);
        if (bytes.isEmpty() || !saveBytes(pdf, bytes))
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
    const std::vector<LoadedLibrary> user = userLibraries();
    const mn::Library library = combinedLibrary(user);
    const auto librariesJson = [&user] {
        QJsonArray list;
        const auto add = [&list](const mn::Library& l, const QString& where, const QString& problem) {
            QJsonObject o{{QStringLiteral("nome"), qs(l.name)},
                          {QStringLiteral("fonte"), qs(l.source)},
                          {QStringLiteral("autore"), qs(l.author)},
                          {QStringLiteral("licenza"), qs(l.license)},
                          {QStringLiteral("unita"), static_cast<int>(l.units.size())},
                          {QStringLiteral("schede"), static_cast<int>(l.cards.size())},
                          {QStringLiteral("dove"), where}};
            if (!problem.isEmpty())
                o.insert(QStringLiteral("non_usata"), problem);
            list.append(o);
        };
        add(mn::builtinLibrary(), QStringLiteral("interna"), QString());
        for (const LoadedLibrary& l : user)
            add(l.lib, l.personal ? QStringLiteral("personale") : QDir::toNativeSeparators(l.path), l.problem);
        return list;
    };

    if (tool == QLatin1String("manutenzione_librerie")) {
        reply(true, toJson({{QStringLiteral("librerie"), librariesJson()},
                            {QStringLiteral("cartella"), QDir::toNativeSeparators(libraryDir())},
                            {QStringLiteral("nota"), QStringLiteral("Librerie in ordine: le schede con lo stesso id sostituiscono quelle "
                                                                    "precedenti. Formato aperto descritto nella documentazione (data/manutenzione/"
                                                                    "README.md); per importarne una: manutenzione_libreria_proponi.")}}));
        return true;
    }

    if (tool == QLatin1String("manutenzione_schede")) {
        const QString id = args.value(QStringLiteral("id")).toString().trimmed();
        const QString words = args.value(QStringLiteral("cerca")).toString().trimmed().left(200);
        QJsonArray list, units;
        std::vector<std::string> unitIds;
        for (const mn::Card& c : library.cards) {
            if (!id.isEmpty() && c.id != mn::makeId(id.toStdString()))
                continue;
            if (!words.isEmpty()) {
                const mn::Unit* u = library.unit(c.unit);
                const auto have = mn::words(c.name + " " + (u ? u->name : std::string()) + " " + c.keywords);
                bool all = true;
                for (const std::string& w : mn::words(words.toStdString()))
                    all = all && std::any_of(have.begin(), have.end(), [&w](const std::string& h) { return h.rfind(w, 0) == 0; });
                if (!all)
                    continue;
            }
            list.append(qjson(mn::cardToJson(c)));
            if (std::find(unitIds.begin(), unitIds.end(), c.unit) == unitIds.end())
                unitIds.push_back(c.unit);
        }
        for (const std::string& u : unitIds)
            if (const mn::Unit* x = library.unit(u))
                units.append(qjson(mn::unitToJson(*x)));
        reply(true, toJson({{QStringLiteral("unita"), units},
                            {QStringLiteral("schede"), list},
                            {QStringLiteral("nota"), QStringLiteral("origine 'CartesioCAD' = scheda interna scritta per CartesioCAD (punto di "
                                                                    "partenza: frequenze ed esecutori da confermare con le istruzioni dei "
                                                                    "costruttori); 'personale' = libreria personale dell'utente; altri nomi = "
                                                                    "librerie importate. Frequenza: \"6 mesi\", \"ogni anno\", \"quando occorre\", "
                                                                    "\"a guasto\". Esecutore utente = manuale d'uso.")}}));
        return true;
    }

    if (tool == QLatin1String("manutenzione_dati")) {
        if (!d)
            return fail(tr("In CartesioCAD non c'è nessun disegno aperto."));
        const Gathered g = gatherFacts(d->document(), plant_, circuits_ ? circuits_->circuits() : std::vector<Circuit>{}, d == current());
        std::vector<std::string> unmatched;
        mn::Plan proposal;
        proposal.elements = mn::proposeElements(g.facts, library.cards, &unmatched);
        json::Value parsed;
        json::parse(mn::planToJson(proposal), parsed);
        QJsonArray missing, cards, units, notes;
        for (std::size_t i = 0; i < unmatched.size() && i < 200; ++i)
            missing.append(qs(unmatched[i]));
        for (const mn::Unit& u : library.units)
            units.append(QJsonObject{{QStringLiteral("id"), qs(u.id)}, {QStringLiteral("nome"), qs(u.name)}});
        for (const mn::Card& c : library.cards)
            cards.append(QJsonObject{{QStringLiteral("id"), qs(c.id)},
                                     {QStringLiteral("nome"), qs(c.name)},
                                     {QStringLiteral("unita"), qs(c.unit)},
                                     {QStringLiteral("origine"), qs(c.origin)}});
        for (const QString& n : g.notes)
            notes.append(n);
        notes.append(QStringLiteral("Gli elementi proposti vanno controllati con l'utente: aggiungere quelli che il disegno non mostra "
                                    "(sorgenti, impianti speciali), togliere i doppioni. Le schede complete si leggono con "
                                    "manutenzione_schede; nel piano si possono modificare o aggiungere (scritte dall'utente o con "
                                    "lui, mai copiate da banche dati, manuali o norme di terzi)."));
        QJsonObject out{{QStringLiteral("disegno"), d->filePath().isEmpty() ? d->displayName() : QDir::toNativeSeparators(d->filePath())},
                        {QStringLiteral("elementi_proposti"), qjson(parsed["elementi"])},
                        {QStringLiteral("non_riconosciuti"), missing},
                        {QStringLiteral("unita_disponibili"), units},
                        {QStringLiteral("schede_disponibili"), cards},
                        {QStringLiteral("librerie"), librariesJson()},
                        {QStringLiteral("note"), notes}};
        out.insert(QStringLiteral("piano_salvato"), d->document().maintenance().empty()
                                                        ? QJsonValue(QJsonValue::Null)
                                                        : QJsonValue(QJsonDocument::fromJson(QByteArray::fromStdString(d->document().maintenance())).object()));
        reply(true, toJson(out));
        return true;
    }

    if (tool == QLatin1String("manutenzione_libreria_proponi")) {
        if (claudeProposal_)
            return fail(tr("C'è già una proposta in attesa della scelta dell'utente."));
        mn::Library lib;
        std::string error;
        if (!mn::libraryFromJson(fromQjson(args.value(QStringLiteral("libreria"))), lib, &error))
            return fail(tr("Libreria non valida: %1.").arg(qs(error)));
        if (lib.name.empty())
            return fail(tr("Serve il nome della libreria."));
        if (lib.source.empty())
            return fail(tr("Serve la fonte dei dati (es. \"scritte con l'utente\")."));
        if (const std::string p = mn::licenseProblem(lib.license); !p.empty())
            return fail(qs(p) + QLatin1Char('.'));
        const auto problems = mn::checkLibrary(lib, library.units);
        if (!problems.empty()) {
            QStringList list;
            for (const std::string& p : problems)
                list << qs(p);
            return fail(tr("Libreria da correggere: %1.").arg(list.join(QStringLiteral("; "))));
        }
        const QString path = QDir(libraryDir()).filePath(qs(mn::makeId(lib.name)) + QStringLiteral(".json"));
        const bool existed = QFileInfo::exists(path);
        const QString description = args.value(QStringLiteral("descrizione")).toString().left(300);
        const auto apply = [lib, path]() -> QString {
            return writeText(path, mn::libraryToJson(lib)) ? QString() : tr("impossibile scrivere %1").arg(QDir::toNativeSeparators(path));
        };
        const auto done = [lib, path, existed](const QString& problem) {
            if (!problem.isEmpty())
                return tr("L'utente ha accettato ma la libreria non è stata salvata: %1.").arg(problem);
            return tr("L'utente ha accettato: libreria \"%1\" %2 in %3 (%4 unità, %5 schede).")
                .arg(qs(lib.name), existed ? tr("aggiornata") : tr("importata"), QDir::toNativeSeparators(path))
                .arg(lib.units.size())
                .arg(lib.cards.size());
        };
        if (claudeAutoApprove_) {
            reply(true, done(apply()));
            return true;
        }
        auto* dialog = new FormDialog(tr("Libreria del piano di manutenzione proposta dall'assistente IA"), FormDialog::Ok | FormDialog::Cancel, this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->group(description.isEmpty() ? tr("Libreria proposta") : description);
        dialog->note(tr("\"%1\": fonte %2, autore %3, licenza %4. %5 unità tecnologiche e %6 schede. Con OK si salva in %7%8 e vale "
                        "per i prossimi piani; si toglie dalla finestra Librerie.")
                         .arg(qs(lib.name), qs(lib.source), qs(lib.author.empty() ? std::string("-") : lib.author), qs(lib.license))
                         .arg(lib.units.size())
                         .arg(lib.cards.size())
                         .arg(QDir::toNativeSeparators(path), existed ? tr(" (sostituisce quella che c'è)") : QString()));
        QStringList lines;
        for (const mn::Card& c : lib.cards)
            lines << QStringLiteral("%1  (%2)  —  %3 controlli, %4 interventi")
                         .arg(qs(c.name), qs(c.unit))
                         .arg(c.controls.size())
                         .arg(c.interventions.size());
        dialog->list(lines, 0, [](int) {});
        dialog->note(tr("Accetta solo dati che hai il diritto di usare: scritti da te o con te, con una licenza aperta o con un "
                        "permesso scritto."));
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
        connect(dialog, &QDialog::accepted, this, [this, apply, answer, done] {
            const QString problem = apply();
            print(problem.isEmpty() ? tr("Assistente IA: libreria del piano di manutenzione salvata.") : problem);
            answer(problem.isEmpty(), done(problem));
        });
        connect(dialog, &QDialog::rejected, this, [answer] { answer(false, tr("L'utente ha rifiutato la libreria: niente salvato.")); });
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

    if (tool != QLatin1String("manutenzione_proponi"))
        return fail(tr("Strumento sconosciuto: %1.").arg(tool));
    if (!d)
        return fail(tr("In CartesioCAD non c'è nessun disegno aperto: il piano si salva nel disegno."));
    if (claudeProposal_)
        return fail(tr("C'è già una proposta in attesa della scelta dell'utente."));
    mn::Plan plan;
    std::string error;
    if (!mn::planFromJson(fromQjson(args.value(QStringLiteral("piano"))), plan, &error))
        return fail(tr("Piano non valido: %1.").arg(qs(error)));
    for (mn::Card& c : plan.cards) {
        // Una scheda con lo stesso codice di una della libreria ma con testi diversi è stata modificata nel piano.
        const mn::Card* lib = library.card(c.id);
        mn::Card mine = c, theirs = lib ? *lib : mn::Card{};
        mine.origin = theirs.origin = std::string();
        c.origin = lib && json::dump(mn::cardToJson(mine)) == json::dump(mn::cardToJson(theirs)) ? lib->origin : std::string("piano");
    }
    mn::completePlan(plan, library, true);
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
        QString text = tr("L'utente ha applicato la proposta: piano di manutenzione salvato nel disegno (%1 elementi, %2 unità "
                          "tecnologiche, %3 schede; Ctrl+Z annulla)").arg(plan.elements.size()).arg(plan.units.size()).arg(plan.cards.size());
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
    dialog->note(tr("%1 elementi, %2 unità tecnologiche, %3 schede, %4 controlli e %5 interventi. Con OK il piano si salva nel disegno "
                    "(si riapre con PIANOMANUTENZIONE)%6. Frequenze ed esecutori vanno confermati dal redattore. Si annulla con Ctrl+Z.")
                     .arg(plan.elements.size())
                     .arg(plan.units.size())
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
    mn::Library library = currentLibrary();
    const auto fromDrawing = [&](QStringList* notes, std::vector<std::string>* unmatched) {
        if (!drawing)
            return std::vector<mn::Element>{};
        const Gathered g = gatherFacts(drawing->document(), plant_, circuits_ ? circuits_->circuits() : std::vector<Circuit>{},
                                       drawing.data() == current());
        *notes = g.notes;
        return mn::proposeElements(g.facts, library.cards, unmatched);
    };

    mn::Plan plan;
    QString loadNote;
    bool saved = false;
    if (!d->document().maintenance().empty()) {
        std::string error;
        saved = mn::planFromJson(d->document().maintenance(), plan, &error);
        if (!saved)
            loadNote = tr("Il piano salvato nel disegno non si legge (%1): se ne prepara uno nuovo.").arg(qs(error));
    }
    QSettings s = settings();
    if (!saved) {
        plan = mn::Plan{};
        QStringList notes;
        std::vector<std::string> unmatched;
        plan.elements = fromDrawing(&notes, &unmatched);
        plan.work = (d->filePath().isEmpty() ? d->displayName() : QFileInfo(d->filePath()).completeBaseName()).toStdString();
        plan.author = s.value(QStringLiteral("Manutenzione/redattore")).toString().toStdString();
        plan.firm = s.value(QStringLiteral("Manutenzione/studio")).toString().toStdString();
        plan.date = todayText().toStdString();
        mn::completePlan(plan, library, true);
        loadNote += (loadNote.isEmpty() ? QString() : QStringLiteral(" "))
                    + tr("Elementi proposti dal disegno: %1 (%2 voci non riconosciute). %3").arg(plan.elements.size()).arg(unmatched.size()).arg(notes.join(QLatin1Char(' ')));
    }

    QString work = qs(plan.work), client = qs(plan.client), municipality = qs(plan.municipality), province = qs(plan.province);
    QString author = qs(plan.author), firm = qs(plan.firm), date = qs(plan.date), body = qs(plan.body), intro = qs(plan.introduction);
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
    dialog.text(tr("Oggetto:"), work, tr("opera e lavori"));
    dialog.text(tr("Committente:"), client);
    dialog.text(tr("Comune:"), municipality);
    dialog.text(tr("Provincia:"), province);
    dialog.text(tr("Corpo d'opera:"), body, tr("vuoto = Impianti elettrici e speciali"));
    dialog.text(tr("Il tecnico:"), author, tr("nome e qualifica"));
    dialog.text(tr("Studio:"), firm, tr("nome e indirizzo, in copertina"));
    dialog.text(tr("Data:"), date, tr("GG/MM/AAAA"));
    dialog.textArea(tr("Premessa:"), intro, [&intro](const QString& v) { intro = v; }, 4,
                    tr("facoltativa: va all'inizio del manuale d'uso"));

    // 2. Elementi
    dialog.page(tr("Elementi"));
    dialog.group(tr("Elementi dell'opera"));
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
            lines << cardLine(c, plan, library);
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
        mn::completePlan(plan, library, true);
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
                            mn::completePlan(plan, library, true);
                            refreshElements();
                        }},
                       {tr("Modifica"), [&] { editElementAt(selected); }},
                       {tr("Elimina"), [&] {
                            if (selected < 0 || static_cast<std::size_t>(selected) >= plan.elements.size())
                                return;
                            plan.elements.erase(plan.elements.begin() + selected);
                            mn::completePlan(plan, library, true);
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
                            mn::completePlan(plan, library, true);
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
                                  "apparecchi dello schema importato, vie cavi e cavi dell'Impianto, legenda dei punti e blocchi. Gli "
                                  "impianti che il disegno non mostra (sorgenti, impianti speciali) si aggiungono con Nuovo."));

    // 3. Schede
    dialog.page(tr("Schede"));
    dialog.group(tr("Elementi manutenibili del piano"));
    int cardsNote = -1;
    const auto unitChoices = [&] {
        std::vector<mn::Unit> units = plan.units;
        for (const mn::Unit& u : library.units)
            if (!plan.unit(u.id))
                units.push_back(u);
        return units;
    };
    const auto editCardAt = [&](int i) {
        if (i < 0 || static_cast<std::size_t>(i) >= plan.cards.size())
            return;
        mn::Card c = plan.cards[static_cast<std::size_t>(i)];
        const std::string oldId = c.id;
        bool personal = false;
        if (!editCard(&dialog, c, unitChoices(), false, personal))
            return;
        if (c.id != oldId && plan.card(c.id)) {
            dialog.setFieldText(cardsNote, tr("La scheda %1 c'è già: codice non cambiato.").arg(qs(c.id)));
            c.id = oldId;
        }
        for (mn::Element& e : plan.elements)
            if (e.card == oldId)
                e.card = c.id;
        plan.cards[static_cast<std::size_t>(i)] = c;
        mn::completePlan(plan, library, true);
        if (personal) {
            if (savePersonalCard(c, plan.unit(c.unit), library))
                library = currentLibrary();
            else
                print(tr("PIANOMANUTENZIONE: libreria personale non scritta (%1).").arg(QDir::toNativeSeparators(personalPath())));
        }
        refreshCards();
    };
    cardsField = dialog.list({}, selectedCard, [&selectedCard](int i) { selectedCard = i; }, editCardAt);
    dialog.buttonsRow({{tr("Modifica"), [&] { editCardAt(selectedCard); }},
                       {tr("Unità tecnologica"), [&] {
                            if (selectedCard < 0 || static_cast<std::size_t>(selectedCard) >= plan.cards.size())
                                return;
                            mn::Unit* u = plan.unit(plan.cards[static_cast<std::size_t>(selectedCard)].unit);
                            if (!u) {
                                dialog.setFieldText(cardsNote, tr("La scheda non ha un'unità tecnologica: sceglila con Modifica."));
                                return;
                            }
                            mn::Unit copy = *u;
                            if (editUnit(&dialog, copy))
                                *u = std::move(copy);
                            refreshCards();
                        }},
                       {tr("Nuova scheda per l'elemento scelto"), [&] {
                            if (selected < 0 || static_cast<std::size_t>(selected) >= plan.elements.size()) {
                                dialog.setFieldText(cardsNote, tr("Scegli prima l'elemento al passo Elementi."));
                                return;
                            }
                            mn::Card c;
                            c.id = "scheda-" + std::to_string(plan.cards.size() + 1);
                            if (const mn::Card* now = plan.card(plan.elements[static_cast<std::size_t>(selected)].card))
                                c.unit = now->unit;
                            bool personal = false;
                            if (!editCard(&dialog, c, unitChoices(), true, personal))
                                return;
                            if (plan.card(c.id) || library.card(c.id))
                                c.id += "-" + std::to_string(plan.cards.size() + 1);
                            // La scheda nuova vale per l'elemento scelto al passo Elementi.
                            plan.elements[static_cast<std::size_t>(selected)].card = c.id;
                            const std::string newId = c.id;
                            plan.cards.push_back(c);
                            mn::completePlan(plan, library, true);
                            if (personal && savePersonalCard(c, plan.unit(c.unit), library))
                                library = currentLibrary();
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
                            if (const mn::Card* lib = library.card(c.id)) {
                                c = *lib;
                                mn::completePlan(plan, library, true);
                                refreshCards();
                            }
                        }},
                       {tr("Librerie..."), [&] {
                            if (showLibraries(&dialog)) {
                                library = currentLibrary();
                                mn::completePlan(plan, library, true);
                                refreshCards();
                            }
                        }}});
    cardsNote = dialog.note(tr("Le schede interne sono scritte per CartesioCAD e sono un punto di partenza: frequenze ed esecutori vanno confermati "
                               "con le istruzioni dei costruttori degli apparecchi scelti e con le regole che valgono per l'opera. Le modifiche "
                               "restano nel piano; con \"Salva la scheda anche nella libreria personale\" valgono anche per i piani successivi. "
                               "Con Librerie si importano schede da altri archivi (JSON o CSV) con fonte e licenza."));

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
    dialog.note(tr("Il documento ha cinque parti, ognuna con la sua copertina, i numeri di pagina e l'indice: manuale d'uso, manuale di "
                   "manutenzione e programma di manutenzione (sottoprogrammi delle prestazioni, dei controlli e degli interventi). Nel "
                   "file Word i numeri dell'indice si aggiornano all'apertura. I file si chiamano \"%1\" e sostituiscono quelli di "
                   "prima. Il piano resta nel disegno e si riapre con lo stesso comando; si annulla con Ctrl+Z.")
                    .arg(QFileInfo(outputBase(folder, d)).fileName()));

    const auto refreshResult = [&] {
        int controls = 0, interventions = 0;
        for (const mn::Card& c : plan.cards) {
            controls += static_cast<int>(c.controls.size());
            interventions += static_cast<int>(c.interventions.size());
        }
        dialog.setFieldText(resultNote, tr("%1 elementi, %2 unità tecnologiche, %3 schede, %4 controlli e %5 interventi nel programma.")
                                            .arg(plan.elements.size())
                                            .arg(plan.units.size())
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
            return FormDialog::Summary{{tr("Oggetto"), work.isEmpty() ? tr("Da scrivere") : work},
                                       {tr("Il tecnico"), author.isEmpty() ? tr("Da scrivere") : author},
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
    plan.client = cut(client, 300);
    plan.municipality = cut(municipality, 200);
    plan.province = cut(province, 200);
    plan.body = cut(body, 300);
    plan.author = cut(author, 300);
    plan.firm = cut(firm, 300);
    plan.date = cut(date, 40);
    plan.introduction = cut(intro, 8000);
    mn::completePlan(plan, library, true);
    s.setValue(QStringLiteral("Manutenzione/redattore"), author.trimmed());
    s.setValue(QStringLiteral("Manutenzione/studio"), firm.trimmed());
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
