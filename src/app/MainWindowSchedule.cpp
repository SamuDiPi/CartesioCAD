// Strumenti cronoprogramma_* del connettore per l'assistente IA: il cronoprogramma dei lavori per il progetto
// esecutivo, il PSC e la direzione lavori.
//  - cronoprogramma_dati: lavorazioni proposte dalle quantità del disegno (distinta dell'Impianto), blocchi contati,
//    rese personali già note, prezzario, cronoprogramma salvato nel disegno;
//  - cronoprogramma_rese: l'archivio personale delle rese (ore di manodopera per unità);
//  - cronoprogramma_prezzario: importazione di un prezzario in CSV e ricerca delle voci;
//  - cronoprogramma_calcola: date, percorso critico, uomini-giorno, avvisi (niente disegno, niente file);
//  - cronoprogramma_proponi: lo stesso calcolo mostrato all'utente; con OK il cronoprogramma si salva nel disegno,
//    il diagramma di Gantt si disegna e si scrivono CSV e PDF.
// Le date le calcola CartesioCAD (core/Schedule): l'assistente non le inventa.
#include "app/MainWindow.h"

#include "app/DrawingWidget.h"
#include "app/FormDialog.h"
#include "app/PlantPanel.h"
#include "app/PlotEngine.h"
#include "core/Entity.h"
#include "core/Schedule.h"

#include <QApplication>
#include <QDateTime>
#include <QRegularExpression>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <tuple>

namespace cartesio {

namespace {

namespace sc = cartesio::schedule;

constexpr int kScheduleProposalSeconds = 240;   // come le altre proposte: cartesio-mcp aspetta al massimo 5 minuti
constexpr int kMaxTasks = 1000;
constexpr int kMaxItems = 200;

QSettings scheduleSettings() { return QSettings(QStringLiteral("CartesioCAD"), QStringLiteral("CartesioCAD")); }

QString toJson(const QJsonObject& o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }

double round2(double v) { return std::round(v * 100.0) / 100.0; }
double round3(double v) { return std::round(v * 1000.0) / 1000.0; }

std::string str(const QJsonObject& o, const char* key, int max = 200)
{
    return o.value(QLatin1String(key)).toString().trimmed().left(max).toStdString();
}

QString date(int d) { return d < -700000 ? QString() : QString::fromStdString(sc::isoDate(d)); }

int today()
{
    const QDate t = QDate::currentDate();
    return sc::dayFromDate(t.year(), t.month(), t.day());
}

// Chiave di una resa: descrizione in minuscolo senza accenti e spazi ripetuti, più l'unità.
QString rateKey(const QString& description, const QString& unit)
{
    QString s = description.normalized(QString::NormalizationForm_D);
    QString out;
    for (const QChar c : s)
        if (c.category() != QChar::Mark_NonSpacing)
            out += c.toLower();
    return out.simplified() + QLatin1Char('|') + unit.trimmed().toLower();
}

// ------------------------------------------------------------------ archivio delle rese personali

QString ratesPath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("rese-cronoprogramma.json"));
}

QJsonObject loadRates()
{
    QFile f(ratesPath());
    if (!f.open(QIODevice::ReadOnly) || f.size() > 32LL * 1024 * 1024)
        return {};
    return QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("rese")).toObject();
}

bool saveRates(const QJsonObject& rates)
{
    QDir().mkpath(QFileInfo(ratesPath()).absolutePath());
    QSaveFile f(ratesPath());
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("versione"), 1}, {QStringLiteral("rese"), rates}}).toJson());
    return f.commit();
}

// Aggiunge una resa all'archivio: media pesata sui campioni (le rese osservate in cantiere valgono più di quelle
// scritte a mano, che restano solo finché non ce n'è una osservata).
void addRate(QJsonObject& rates, const QString& description, const QString& unit, double hoursPerUnit, const QString& origin,
             const QString& task)
{
    if (description.trimmed().isEmpty() || !(hoursPerUnit > 0.0))
        return;
    const QString key = rateKey(description, unit);
    QJsonObject r = rates.value(key).toObject();
    const bool observed = origin == QLatin1String("cantiere");
    const int samples = r.value(QStringLiteral("campioni")).toInt();
    const bool keepOld = r.value(QStringLiteral("origine")).toString() == QLatin1String("cantiere");
    if (!observed && keepOld)
        return;   // una resa scritta a mano non sostituisce quelle osservate
    double value = hoursPerUnit;
    int n = 1;
    if (observed && keepOld && samples > 0) {
        value = (r.value(QStringLiteral("ore_unita")).toDouble() * samples + hoursPerUnit) / (samples + 1);
        n = samples + 1;
    }
    r.insert(QStringLiteral("descrizione"), description.trimmed().left(200));
    r.insert(QStringLiteral("unita"), unit.trimmed().left(20));
    r.insert(QStringLiteral("ore_unita"), round3(value) > 0 ? round3(value) : value);
    r.insert(QStringLiteral("campioni"), n);
    r.insert(QStringLiteral("origine"), observed ? QStringLiteral("cantiere") : QStringLiteral("manuale"));
    r.insert(QStringLiteral("aggiornata"), date(today()));
    if (!task.isEmpty())
        r.insert(QStringLiteral("lavorazione"), task.left(200));
    rates.insert(key, r);
}

// ------------------------------------------------------------------ prezzario

struct PriceCache {
    QString path;
    QDateTime modified;
    double cost = 0.0;
    sc::PriceList list;
};

PriceCache& priceCache()
{
    static PriceCache cache;
    return cache;
}

// Il CSV in UTF-8 (se lo è) altrimenti nella codifica di Windows dell'Europa occidentale.
std::string decodeCsv(const QByteArray& bytes)
{
    QStringDecoder utf8(QStringDecoder::Utf8);
    QString text = utf8(bytes);
    if (utf8.hasError()) {
        QStringDecoder ansi("windows-1252");
        text = ansi.isValid() ? QString(ansi(bytes)) : QString::fromLatin1(bytes);
    }
    return text.toStdString();
}

// Prezzario: quello indicato (salvato per le volte successive) o l'ultimo usato.
const sc::PriceList* loadPriceList(const QString& wanted, double wantedCost, QString* error)
{
    QSettings s = scheduleSettings();
    const QString path = wanted.isEmpty() ? s.value(QStringLiteral("Cronoprogramma/prezzario")).toString() : wanted;
    const double cost = wantedCost > 0.0 ? wantedCost : s.value(QStringLiteral("Cronoprogramma/costoOrario"), 0.0).toDouble();
    if (path.isEmpty()) {
        *error = QObject::tr("Nessun prezzario: indicare file (percorso completo del prezzario in CSV) e costo_orario.");
        return nullptr;
    }
    const QFileInfo info(path);
    if (!info.isAbsolute() || info.suffix().compare(QLatin1String("csv"), Qt::CaseInsensitive) != 0) {
        *error = QObject::tr("file: percorso completo di un prezzario .csv (esportato dal foglio di calcolo).");
        return nullptr;
    }
    if (!info.isFile()) {
        *error = QObject::tr("Il file %1 non esiste.").arg(QDir::toNativeSeparators(path));
        return nullptr;
    }
    if (info.size() > 100LL * 1024 * 1024) {
        *error = QObject::tr("Il prezzario supera 100 MB.");
        return nullptr;
    }
    PriceCache& c = priceCache();
    if (c.path != info.absoluteFilePath() || c.modified != info.lastModified() || c.cost != cost) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            *error = QObject::tr("Impossibile leggere %1.").arg(QDir::toNativeSeparators(path));
            return nullptr;
        }
        c.list = sc::parsePriceListCsv(decodeCsv(f.readAll()), cost);
        c.path = info.absoluteFilePath();
        c.modified = info.lastModified();
        c.cost = cost;
    }
    if (!c.list.error.empty()) {
        *error = QObject::tr("Prezzario %1: %2.").arg(QDir::toNativeSeparators(path), QString::fromStdString(c.list.error));
        c.path.clear();
        return nullptr;
    }
    s.setValue(QStringLiteral("Cronoprogramma/prezzario"), c.path);
    if (cost > 0.0)
        s.setValue(QStringLiteral("Cronoprogramma/costoOrario"), cost);
    return &c.list;
}

// ------------------------------------------------------------------ piano <-> JSON

std::optional<int> jsonDate(const QJsonObject& o, const char* key, QString* error, const QString& where)
{
    const QJsonValue v = o.value(QLatin1String(key));
    if (v.isUndefined() || v.isNull() || v.toString().trimmed().isEmpty())
        return -1;
    const auto d = sc::parseDate(v.toString().toStdString());
    if (!d) {
        *error = QObject::tr("%1: %2 non è una data (AAAA-MM-GG oppure GG/MM/AAAA).").arg(where, QLatin1String(key));
        return std::nullopt;
    }
    return *d;
}

bool planFromJson(const QJsonObject& o, sc::Plan& plan, QString* error)
{
    plan = {};
    plan.title = str(o, "titolo");
    plan.author = str(o, "redatto_da");
    plan.role = str(o, "ruolo", 40);
    const auto start = jsonDate(o, "inizio", error, QObject::tr("piano"));
    const auto status = jsonDate(o, "data_avanzamento", error, QObject::tr("piano"));
    if (!start || !status)
        return false;
    plan.start = *start;
    plan.statusDate = *status;
    if (plan.start < 0) {
        *error = QObject::tr("piano: manca inizio (data di inizio dei lavori, AAAA-MM-GG).");
        return false;
    }
    const QJsonObject c = o.value(QStringLiteral("calendario")).toObject();
    sc::Calendar& cal = plan.calendar;
    cal.saturday = c.value(QStringLiteral("sabato")).toBool(false);
    cal.sunday = c.value(QStringLiteral("domenica")).toBool(false);
    cal.nationalHolidays = c.value(QStringLiteral("festivi_nazionali")).toBool(true);
    cal.hoursPerDay = c.value(QStringLiteral("ore_giorno")).toDouble(8.0);
    if (!(cal.hoursPerDay >= 1.0 && cal.hoursPerDay <= 24.0)) {
        *error = QObject::tr("calendario.ore_giorno: da 1 a 24.");
        return false;
    }
    const QString patron = c.value(QStringLiteral("patrono")).toString().trimmed();
    if (!patron.isEmpty()) {
        const QStringList parts = patron.split(QRegularExpression(QStringLiteral("[/.-]")));
        const int dd = parts.size() == 2 ? parts[0].toInt() : 0, mm = parts.size() == 2 ? parts[1].toInt() : 0;
        if (dd < 1 || dd > 31 || mm < 1 || mm > 12) {
            *error = QObject::tr("calendario.patrono: giorno e mese come GG/MM (es. 07/12).");
            return false;
        }
        cal.patronDay = dd;
        cal.patronMonth = mm;
    }
    const QJsonArray closures = c.value(QStringLiteral("chiusure")).toArray();
    for (int i = 0; i < closures.size() && i < 100; ++i) {
        const QJsonObject k = closures[i].toObject();
        const auto from = jsonDate(k, "dal", error, QObject::tr("calendario.chiusure"));
        const auto to = jsonDate(k, "al", error, QObject::tr("calendario.chiusure"));
        if (!from || !to)
            return false;
        if (*from < 0 || *to < *from || *to - *from > 366) {
            *error = QObject::tr("calendario.chiusure: dal e al (al non prima di dal, al massimo un anno).");
            return false;
        }
        cal.closures.push_back({*from, *to, str(k, "motivo", 80)});
    }
    const QJsonArray weather = c.value(QStringLiteral("maltempo_percento")).toArray();
    if (!weather.isEmpty() && weather.size() != 12) {
        *error = QObject::tr("calendario.maltempo_percento: 12 valori, da gennaio a dicembre.");
        return false;
    }
    for (int m = 0; m < weather.size(); ++m) {
        const double v = weather[m].toDouble(-1.0);
        if (!(v >= 0.0 && v <= 90.0)) {
            *error = QObject::tr("calendario.maltempo_percento: valori da 0 a 90.");
            return false;
        }
        cal.weatherLoss[static_cast<std::size_t>(m)] = v / 100.0;
    }
    for (const QJsonValue v : o.value(QStringLiteral("imprese")).toArray()) {
        const QJsonObject k = v.toObject();
        const int crews = k.value(QStringLiteral("squadre")).toInt(1);
        if (crews < 1 || crews > 50) {
            *error = QObject::tr("imprese.squadre: da 1 a 50.");
            return false;
        }
        if (!str(k, "nome").empty())
            plan.companies.push_back({str(k, "nome"), crews});
    }
    const QJsonArray tasks = o.value(QStringLiteral("lavorazioni")).toArray();
    if (tasks.isEmpty() || tasks.size() > kMaxTasks) {
        *error = QObject::tr("piano: da 1 a %1 lavorazioni.").arg(kMaxTasks);
        return false;
    }
    for (const QJsonValue tv : tasks) {
        const QJsonObject t = tv.toObject();
        sc::Task task;
        task.id = str(t, "id", 20);
        const QString where = QObject::tr("lavorazione %1").arg(QString::fromStdString(task.id));
        if (task.id.empty()) {
            *error = QObject::tr("lavorazioni: ogni lavorazione vuole un id (A1, A2...).");
            return false;
        }
        task.name = str(t, "nome");
        task.phase = str(t, "fase", 80);
        task.company = str(t, "impresa", 80);
        task.area = str(t, "area", 80);
        task.notes = str(t, "note", 1000);
        const auto kind = sc::taskKindFromName(t.value(QStringLiteral("tipo")).toString().toStdString());
        if (!kind) {
            *error = where + QObject::tr(": tipo lavoro, fornitura o traguardo.");
            return false;
        }
        task.kind = *kind;
        task.workers = t.value(QStringLiteral("operai")).toInt(2);
        task.crews = t.value(QStringLiteral("squadre")).toInt(1);
        task.outdoor = t.value(QStringLiteral("all_aperto")).toBool(false);
        task.fixedDays = t.value(QStringLiteral("giorni")).toDouble(0.0);
        if (task.workers < 1 || task.workers > 100 || task.crews < 1 || task.crews > 50) {
            *error = where + QObject::tr(": operai da 1 a 100, squadre da 1 a 50.");
            return false;
        }
        if (!(task.fixedDays >= 0.0 && task.fixedDays <= 3650.0)) {
            *error = where + QObject::tr(": giorni da 0 a 3650.");
            return false;
        }
        const auto fixedSource = sc::sourceFromName(t.value(QStringLiteral("origine_giorni")).toString(QStringLiteral("manuale")).toStdString());
        if (!fixedSource) {
            *error = where + QObject::tr(": origine_giorni cantiere, prezzario, stima o manuale.");
            return false;
        }
        task.fixedSource = *fixedSource == sc::Source::None ? sc::Source::Manual : *fixedSource;
        const QJsonArray items = t.value(QStringLiteral("voci")).toArray();
        if (items.size() > kMaxItems) {
            *error = where + QObject::tr(": al massimo %1 voci.").arg(kMaxItems);
            return false;
        }
        for (const QJsonValue iv : items) {
            const QJsonObject i = iv.toObject();
            sc::WorkItem it;
            it.description = str(i, "descrizione");
            it.quantity = i.value(QStringLiteral("quantita")).toDouble(0.0);
            it.unit = str(i, "unita", 20);
            it.hoursPerUnit = i.value(QStringLiteral("ore_unita")).toDouble(0.0);
            it.reference = str(i, "riferimento", 120);
            const auto src = sc::sourceFromName(i.value(QStringLiteral("origine")).toString().toStdString());
            if (!src) {
                *error = where + QObject::tr(": origine delle voci cantiere, prezzario, stima o manuale.");
                return false;
            }
            it.source = *src;
            if (!(it.quantity >= 0.0 && it.quantity <= 1e7) || !(it.hoursPerUnit >= 0.0 && it.hoursPerUnit <= 1000.0)) {
                *error = where + QObject::tr(": quantita da 0 a 10 000 000, ore_unita da 0 a 1000.");
                return false;
            }
            if (it.hoursPerUnit > 0.0 && it.source == sc::Source::None) {
                *error = where + QObject::tr(": voce \"%1\" con ore_unita ma senza origine (cantiere, prezzario, stima o manuale).")
                                     .arg(QString::fromStdString(it.description));
                return false;
            }
            task.items.push_back(std::move(it));
        }
        const QJsonArray links = t.value(QStringLiteral("dopo")).toArray();
        if (links.size() > 50) {
            *error = where + QObject::tr(": al massimo 50 precedenze.");
            return false;
        }
        for (const QJsonValue lv : links) {
            sc::Link l;
            if (lv.isString()) {
                l.task = lv.toString().trimmed().left(20).toStdString();
            } else {
                const QJsonObject lo = lv.toObject();
                l.task = str(lo, "id", 20);
                const auto type = sc::linkTypeFromName(lo.value(QStringLiteral("tipo")).toString().toStdString());
                if (!type) {
                    *error = where + QObject::tr(": tipo della precedenza FS (fine-inizio), SS (inizio-inizio) o FF (fine-fine).");
                    return false;
                }
                l.type = *type;
                l.lag = lo.value(QStringLiteral("ritardo")).toInt(0);
                if (l.lag < -365 || l.lag > 365) {
                    *error = where + QObject::tr(": ritardo da -365 a 365 giorni lavorativi.");
                    return false;
                }
            }
            task.predecessors.push_back(l);
        }
        const auto notBefore = jsonDate(t, "non_prima", error, where);
        const auto actualStart = jsonDate(t, "inizio_effettivo", error, where);
        const auto actualFinish = jsonDate(t, "fine_effettiva", error, where);
        if (!notBefore || !actualStart || !actualFinish)
            return false;
        task.notBefore = *notBefore;
        task.actualStart = *actualStart;
        task.actualFinish = *actualFinish;
        if (task.actualFinish >= 0 && task.actualStart >= 0 && task.actualFinish < task.actualStart) {
            *error = where + QObject::tr(": fine_effettiva prima di inizio_effettivo.");
            return false;
        }
        const double pct = t.value(QStringLiteral("avanzamento_percento")).toDouble(0.0);
        if (!(pct >= 0.0 && pct <= 100.0)) {
            *error = where + QObject::tr(": avanzamento_percento da 0 a 100.");
            return false;
        }
        task.progress = pct / 100.0;
        plan.tasks.push_back(std::move(task));
    }
    const QJsonObject base = o.value(QStringLiteral("riferimento")).toObject();
    if (!base.isEmpty()) {
        const auto when = jsonDate(base, "data", error, QObject::tr("riferimento"));
        if (!when)
            return false;
        plan.baselineDate = *when;
        const QJsonObject dates = base.value(QStringLiteral("date")).toObject();
        for (auto it = dates.begin(); it != dates.end(); ++it) {
            const QJsonArray pair = it.value().toArray();
            const auto s = sc::parseDate(pair.at(0).toString().toStdString());
            const auto f = sc::parseDate(pair.at(1).toString().toStdString());
            if (s && f)
                plan.baseline[it.key().left(20).toStdString()] = {*s, *f};
        }
    }
    return true;
}

QJsonObject planToJson(const sc::Plan& plan)
{
    QJsonObject cal{{QStringLiteral("sabato"), plan.calendar.saturday},
                    {QStringLiteral("domenica"), plan.calendar.sunday},
                    {QStringLiteral("festivi_nazionali"), plan.calendar.nationalHolidays},
                    {QStringLiteral("ore_giorno"), plan.calendar.hoursPerDay}};
    if (plan.calendar.patronMonth > 0)
        cal.insert(QStringLiteral("patrono"), QStringLiteral("%1/%2").arg(plan.calendar.patronDay, 2, 10, QLatin1Char('0'))
                                                  .arg(plan.calendar.patronMonth, 2, 10, QLatin1Char('0')));
    QJsonArray closures;
    for (const sc::Closure& k : plan.calendar.closures)
        closures.append(QJsonObject{{QStringLiteral("dal"), date(k.from)}, {QStringLiteral("al"), date(k.to)},
                                    {QStringLiteral("motivo"), QString::fromStdString(k.reason)}});
    if (!closures.isEmpty())
        cal.insert(QStringLiteral("chiusure"), closures);
    QJsonArray weather;
    bool anyWeather = false;
    for (const double w : plan.calendar.weatherLoss) {
        weather.append(std::round(w * 1000.0) / 10.0);
        anyWeather = anyWeather || w > 0.0;
    }
    if (anyWeather)
        cal.insert(QStringLiteral("maltempo_percento"), weather);
    QJsonArray companies;
    for (const sc::Company& c : plan.companies)
        companies.append(QJsonObject{{QStringLiteral("nome"), QString::fromStdString(c.name)}, {QStringLiteral("squadre"), c.crews}});
    QJsonArray tasks;
    for (const sc::Task& t : plan.tasks) {
        QJsonObject o{{QStringLiteral("id"), QString::fromStdString(t.id)},
                      {QStringLiteral("nome"), QString::fromStdString(t.name)},
                      {QStringLiteral("tipo"), QString::fromLatin1(sc::taskKindName(t.kind))}};
        const auto put = [&o](const char* key, const std::string& v) {
            if (!v.empty())
                o.insert(QLatin1String(key), QString::fromStdString(v));
        };
        put("fase", t.phase);
        put("impresa", t.company);
        put("area", t.area);
        put("note", t.notes);
        if (t.kind == sc::TaskKind::Work) {
            o.insert(QStringLiteral("operai"), t.workers);
            o.insert(QStringLiteral("squadre"), t.crews);
            if (t.outdoor)
                o.insert(QStringLiteral("all_aperto"), true);
        }
        if (t.fixedDays > 0.0) {
            o.insert(QStringLiteral("giorni"), t.fixedDays);
            o.insert(QStringLiteral("origine_giorni"), QString::fromLatin1(sc::sourceName(t.fixedSource)));
        }
        QJsonArray items;
        for (const sc::WorkItem& it : t.items) {
            QJsonObject i{{QStringLiteral("descrizione"), QString::fromStdString(it.description)},
                          {QStringLiteral("quantita"), it.quantity},
                          {QStringLiteral("unita"), QString::fromStdString(it.unit)},
                          {QStringLiteral("ore_unita"), it.hoursPerUnit}};
            if (it.source != sc::Source::None)
                i.insert(QStringLiteral("origine"), QString::fromLatin1(sc::sourceName(it.source)));
            if (!it.reference.empty())
                i.insert(QStringLiteral("riferimento"), QString::fromStdString(it.reference));
            items.append(i);
        }
        if (!items.isEmpty())
            o.insert(QStringLiteral("voci"), items);
        QJsonArray links;
        for (const sc::Link& l : t.predecessors)
            links.append(QJsonObject{{QStringLiteral("id"), QString::fromStdString(l.task)},
                                     {QStringLiteral("tipo"), QString::fromLatin1(sc::linkTypeName(l.type))},
                                     {QStringLiteral("ritardo"), l.lag}});
        if (!links.isEmpty())
            o.insert(QStringLiteral("dopo"), links);
        if (t.notBefore >= 0)
            o.insert(QStringLiteral("non_prima"), date(t.notBefore));
        if (t.actualStart >= 0)
            o.insert(QStringLiteral("inizio_effettivo"), date(t.actualStart));
        if (t.actualFinish >= 0)
            o.insert(QStringLiteral("fine_effettiva"), date(t.actualFinish));
        if (t.progress > 0.0)
            o.insert(QStringLiteral("avanzamento_percento"), std::round(t.progress * 1000.0) / 10.0);
        tasks.append(o);
    }
    QJsonObject out{{QStringLiteral("titolo"), QString::fromStdString(plan.title)},
                    {QStringLiteral("redatto_da"), QString::fromStdString(plan.author)},
                    {QStringLiteral("ruolo"), QString::fromStdString(plan.role)},
                    {QStringLiteral("inizio"), date(plan.start)},
                    {QStringLiteral("calendario"), cal},
                    {QStringLiteral("imprese"), companies},
                    {QStringLiteral("lavorazioni"), tasks}};
    if (plan.statusDate >= 0)
        out.insert(QStringLiteral("data_avanzamento"), date(plan.statusDate));
    if (!plan.baseline.empty()) {
        QJsonObject dates;
        for (const auto& [id, se] : plan.baseline)
            dates.insert(QString::fromStdString(id), QJsonArray{date(se.first), date(se.second)});
        out.insert(QStringLiteral("riferimento"), QJsonObject{{QStringLiteral("data"), date(plan.baselineDate)}, {QStringLiteral("date"), dates}});
    }
    return out;
}

// Avanzamento della direzione lavori sopra il piano: data e, per lavorazione, date effettive e percentuale.
bool applyProgress(const QJsonObject& progress, sc::Plan& plan, QString* error)
{
    if (progress.isEmpty())
        return true;
    const auto when = jsonDate(progress, "data", error, QObject::tr("avanzamento"));
    if (!when)
        return false;
    if (*when >= 0)
        plan.statusDate = *when;
    for (const QJsonValue v : progress.value(QStringLiteral("lavorazioni")).toArray()) {
        const QJsonObject o = v.toObject();
        const std::string id = str(o, "id", 20);
        auto it = std::find_if(plan.tasks.begin(), plan.tasks.end(), [&id](const sc::Task& t) { return t.id == id; });
        if (it == plan.tasks.end()) {
            *error = QObject::tr("avanzamento: nessuna lavorazione %1 nel piano.").arg(QString::fromStdString(id));
            return false;
        }
        const QString where = QObject::tr("avanzamento %1").arg(QString::fromStdString(id));
        const auto s = jsonDate(o, "inizio_effettivo", error, where);
        const auto f = jsonDate(o, "fine_effettiva", error, where);
        if (!s || !f)
            return false;
        if (*s >= 0)
            it->actualStart = *s;
        if (*f >= 0)
            it->actualFinish = *f;
        if (o.contains(QStringLiteral("avanzamento_percento"))) {
            const double pct = o.value(QStringLiteral("avanzamento_percento")).toDouble(-1.0);
            if (!(pct >= 0.0 && pct <= 100.0)) {
                *error = where + QObject::tr(": avanzamento_percento da 0 a 100.");
                return false;
            }
            it->progress = pct / 100.0;
        }
        if (it->actualFinish >= 0 && it->actualStart >= 0 && it->actualFinish < it->actualStart) {
            *error = where + QObject::tr(": fine_effettiva prima di inizio_effettivo.");
            return false;
        }
    }
    if (plan.statusDate < 0)
        for (const sc::Task& t : plan.tasks)
            if (t.actualStart >= 0 && t.actualFinish < 0) {
                *error = QObject::tr("avanzamento: con lavorazioni in corso serve la data dell'avanzamento.");
                return false;
            }
    return true;
}

QJsonObject resultJson(const sc::Plan& plan, const sc::Result& r)
{
    QJsonArray tasks;
    for (std::size_t i = 0; i < plan.tasks.size() && i < r.tasks.size(); ++i) {
        const sc::Task& t = plan.tasks[i];
        const sc::TaskResult& x = r.tasks[i];
        QJsonObject o{{QStringLiteral("id"), QString::fromStdString(t.id)},
                      {QStringLiteral("nome"), QString::fromStdString(t.name)},
                      {QStringLiteral("inizio"), date(x.start)},
                      {QStringLiteral("fine"), date(x.finish)},
                      {QStringLiteral("giorni_lavorativi"), x.workingDays},
                      {QStringLiteral("margine_giorni"), x.totalFloat},
                      {QStringLiteral("critica"), x.critical},
                      {QStringLiteral("stato"), QString::fromStdString(x.status)}};
        if (t.kind == sc::TaskKind::Work) {
            o.insert(QStringLiteral("giorni_squadra"), round2(x.crewDays));
            o.insert(QStringLiteral("uomini_giorno"), round2(x.manDays));
            o.insert(QStringLiteral("operai"), x.workersOnSite);
            o.insert(QStringLiteral("origine_durata"), x.durationSource == sc::Source::None ? QStringLiteral("non nota")
                                                                                             : QString::fromLatin1(sc::sourceName(x.durationSource)));
        }
        if (x.waitedForCrew > 0)
            o.insert(QStringLiteral("attesa_squadra_giorni"), x.waitedForCrew);
        if (x.baselineFinish >= 0) {
            o.insert(QStringLiteral("fine_riferimento"), date(x.baselineFinish));
            o.insert(QStringLiteral("scostamento_giorni"), x.slip);
        }
        tasks.append(o);
    }
    QJsonArray interferences;
    for (const sc::Interference& f : r.interferences)
        interferences.append(QJsonObject{{QStringLiteral("area"), QString::fromStdString(f.area)},
                                         {QStringLiteral("lavorazioni"), QJsonArray{QString::fromStdString(f.a), QString::fromStdString(f.b)}},
                                         {QStringLiteral("dal"), date(f.from)},
                                         {QStringLiteral("al"), date(f.to)},
                                         {QStringLiteral("giorni_lavorativi"), f.days}});
    QJsonArray warnings, critical;
    for (const std::string& w : r.warnings)
        warnings.append(QString::fromStdString(w));
    for (const sc::TaskResult& x : r.tasks)
        if (x.critical)
            critical.append(QString::fromStdString(x.id));
    QJsonObject sources;
    for (const auto& [name, count] : r.sources)
        sources.insert(QString::fromStdString(name), count);
    return {{QStringLiteral("inizio"), date(r.start)},
            {QStringLiteral("fine"), date(r.finish)},
            {QStringLiteral("giorni_lavorativi"), r.workingDays},
            {QStringLiteral("giorni_naturali_consecutivi"), r.calendarDays},
            {QStringLiteral("uomini_giorno"), round2(r.manDays)},
            {QStringLiteral("picco_operai"), r.peakWorkers},
            {QStringLiteral("giorno_picco"), r.peakDay >= 0 ? date(r.peakDay) : QString()},
            {QStringLiteral("percorso_critico"), critical},
            {QStringLiteral("origine_durate"), sources},
            {QStringLiteral("lavorazioni"), tasks},
            {QStringLiteral("sovrapposizioni_stessa_area"), interferences},
            {QStringLiteral("avvisi"), warnings}};
}

// Lavorazioni proposte dalla distinta dell'Impianto: vie cavi (tubi; canali e passerelle; cavidotti all'aperto) e
// cavi, con le rese dell'archivio personale dove ci sono.
QJsonArray tasksFromBom(const std::vector<plant::BomItem>& bom, const QJsonObject& rates, QStringList* notes)
{
    struct Group {
        QString id, name, phase;
        bool outdoor = false;
        QJsonArray items = {};
    };
    Group tubes{QStringLiteral("A1"), QObject::tr("Posa di tubazioni, cassette e accessori"), QObject::tr("Vie cavi"), false, {}};
    Group ducts{QStringLiteral("A2"), QObject::tr("Posa di canali e passerelle con staffaggi"), QObject::tr("Vie cavi"), false, {}};
    Group buried{QStringLiteral("A3"), QObject::tr("Scavi, posa di cavidotti interrati e rinterri"), QObject::tr("Vie cavi"), true, {}};
    Group cables{QStringLiteral("A4"), QObject::tr("Infilaggio e posa dei cavi"), QObject::tr("Cavi"), false, {}};
    for (const plant::BomItem& b : bom) {
        const QString desc = QString::fromStdString(b.description), unit = QString::fromStdString(b.unit);
        if (b.category == "Cavi" && b.unit != "m") {
            *notes << QObject::tr("%1: %2").arg(desc).arg(b.qty);
            continue;
        }
        QJsonObject item{{QStringLiteral("descrizione"), desc}, {QStringLiteral("quantita"), round2(b.qty)}, {QStringLiteral("unita"), unit}};
        const QJsonObject r = rates.value(rateKey(desc, unit)).toObject();
        if (r.value(QStringLiteral("ore_unita")).toDouble() > 0.0) {
            item.insert(QStringLiteral("ore_unita"), r.value(QStringLiteral("ore_unita")));
            item.insert(QStringLiteral("origine"), r.value(QStringLiteral("origine")).toString(QStringLiteral("cantiere")));
            item.insert(QStringLiteral("riferimento"), QObject::tr("archivio personale (%1 campioni)").arg(r.value(QStringLiteral("campioni")).toInt()));
        }
        Group* g = b.category == "Cavi"                                      ? &cables
                   : b.category == "Tubi" && desc.contains(QLatin1String("cavidotto"), Qt::CaseInsensitive) ? &buried
                   : b.category == "Tubi"                                     ? &tubes
                                                                              : &ducts;
        g->items.append(item);
    }
    QJsonArray out;
    QStringList routes;
    for (Group* g : {&tubes, &ducts, &buried})
        if (!g->items.isEmpty())
            routes << g->id;
    for (Group* g : {&tubes, &ducts, &buried, &cables}) {
        if (g->items.isEmpty())
            continue;
        QJsonObject o{{QStringLiteral("id"), g->id},
                      {QStringLiteral("nome"), g->name},
                      {QStringLiteral("fase"), g->phase},
                      {QStringLiteral("tipo"), QStringLiteral("lavoro")},
                      {QStringLiteral("voci"), g->items}};
        if (g->outdoor)
            o.insert(QStringLiteral("all_aperto"), true);
        if (g == &cables && !routes.isEmpty()) {
            QJsonArray after;
            for (const QString& id : routes)
                after.append(id);
            o.insert(QStringLiteral("dopo"), after);
        }
        out.append(o);
    }
    return out;
}

// Foglio ISO orizzontale più piccolo su cui il diagramma (mm) si legge almeno a metà grandezza.
void ganttSheet(const BBox& box, PlotSettings& s)
{
    const char* names[] = {"A3", "A2", "A1", "A0"};
    const MediaFormat* chosen = nullptr;
    for (const char* n : names) {
        const MediaFormat* m = findMediaByName(n);
        if (!m)
            continue;
        chosen = m;
        const double w = std::max(m->width, m->height) - 20.0, h = std::min(m->width, m->height) - 20.0;
        if (std::min(w / std::max(1.0, box.width()), h / std::max(1.0, box.height())) >= 0.5)
            break;
    }
    if (chosen) {
        setSheet(s, std::max(chosen->width, chosen->height), std::min(chosen->width, chosen->height));
        s.mediaName = canonicalMediaName(*chosen);
    }
}

// Rese per l'archivio personale: osservate nelle lavorazioni finite e scritte a mano.
struct RateUpdate {
    QString description, unit, origin, task;
    double hours;
};

std::vector<RateUpdate> rateUpdatesFor(const sc::Plan& plan)
{
    std::vector<RateUpdate> out;
    for (const sc::ObservedRate& r : sc::observedRates(plan))
        out.push_back({QString::fromStdString(r.description), QString::fromStdString(r.unit), QStringLiteral("cantiere"),
                       QString::fromStdString(r.task), r.hoursPerUnit});
    for (const sc::Task& t : plan.tasks)
        for (const sc::WorkItem& it : t.items)
            if (it.source == sc::Source::Manual && it.hoursPerUnit > 0.0)
                out.push_back({QString::fromStdString(it.description), QString::fromStdString(it.unit), QStringLiteral("manuale"),
                               QString::fromStdString(t.id), it.hoursPerUnit});
    return out;
}

} // namespace

QString MainWindow::applySchedule(const sc::Plan& plan, const sc::Result& result, bool newDrawing, DrawingWidget* source,
                                  const QString& csv, const QString& pdf, bool updateRates, int* ratesSaved)
{
    const std::string stored = QJsonDocument(planToJson(plan)).toJson(QJsonDocument::Compact).toStdString();
    QPointer<DrawingWidget> from = source;
    DrawingWidget* target = newDrawing || !source ? createDrawing(tr("Cronoprogramma")) : source;
    if (!target)
        return tr("disegno non disponibile");
    Document& doc = target->document();
    if (newDrawing || doc.entities().empty())
        doc.setInsUnits(4);   // millimetri
    // Il diagramma di prima (layer CRONO-*) si sostituisce, nello stesso punto.
    std::vector<EntityId> old;
    BBox oldBox, ext;
    for (const auto& e : doc.entities()) {
        const int l = e->layer();
        if (e->space() == 0 && l >= 0 && static_cast<std::size_t>(l) < doc.layers().size()
            && doc.layers()[static_cast<std::size_t>(l)].name.rfind("CRONO-", 0) == 0) {
            old.push_back(e->id());
            oldBox.expand(e->bounds());
        } else if (e->space() == 0) {
            ext.expand(e->bounds());
        }
    }
    const Vec2 origin = oldBox.isValid() ? Vec2{oldBox.min.x, oldBox.max.y}
                        : ext.isValid()  ? Vec2{ext.max.x + std::max(100.0, ext.width() * 0.1), ext.max.y}
                                         : Vec2{0.0, 0.0};
    BBox box;
    auto ents = sc::drawGantt(doc, plan, result, origin, &box);
    doc.setSchedule(stored);
    doc.commit(std::move(ents), old);
    doc.checkpoint();
    target->notifyChanged();
    if (from && from.data() != target && from->document().schedule() != stored) {
        from->document().setSchedule(stored);
        from->document().checkpoint();
        from->notifyChanged();
    }
    if (zoomExtentsAct_)
        zoomExtentsAct_->trigger();
    QStringList problems;
    if (!csv.isEmpty()) {
        QSaveFile f(csv);
        const std::string text = sc::scheduleCsv(plan, result);
        if (!f.open(QIODevice::WriteOnly) || f.write(text.data(), static_cast<qint64>(text.size())) < 0 || !f.commit())
            problems << tr("impossibile scrivere %1").arg(QDir::toNativeSeparators(csv));
    }
    if (!pdf.isEmpty() && box.isValid()) {
        PlotJob job = plotJobFor(*target, 0);
        PlotSettings s = PlotSettings::forModel();
        const double m = 5.0;
        s.plotType = PlotType::Window;
        s.windowMin = box.min - Vec2{m, m};
        s.windowMax = box.max + Vec2{m, m};
        ganttSheet(box, s);
        job.settings = s;
        job.space = 0;
        QString why;
        if (!plotJobsToPdf(*target, pdf, {job}, &why))
            problems << tr("PDF non scritto: %1").arg(why);
    }
    const std::vector<RateUpdate> updates = updateRates ? rateUpdatesFor(plan) : std::vector<RateUpdate>{};
    if (ratesSaved)
        *ratesSaved = static_cast<int>(updates.size());
    if (!updates.empty()) {
        QJsonObject rates = loadRates();
        for (const auto& u : updates)
            addRate(rates, u.description, u.unit, u.hours, u.origin, u.task);
        if (!saveRates(rates))
            problems << tr("archivio delle rese non scritto");
    }
    return problems.join(QStringLiteral("; "));
}

bool MainWindow::handleScheduleTool(const QString& tool, const QJsonObject& args, DrawingWidget* d, ClaudeLink::Reply& reply)
{
    if (!tool.startsWith(QLatin1String("cronoprogramma_")))
        return false;
    const auto fail = [&reply](const QString& why) {
        reply(false, why);
        return true;
    };

    if (tool == QLatin1String("cronoprogramma_rese")) {
        const QJsonObject rates = loadRates();
        const QString words = args.value(QStringLiteral("cerca")).toString().trimmed();
        QJsonArray list;
        for (auto it = rates.begin(); it != rates.end() && list.size() < 500; ++it) {
            const QJsonObject r = it.value().toObject();
            if (!words.isEmpty()) {
                bool all = true;
                for (const QString& w : words.split(QLatin1Char(' '), Qt::SkipEmptyParts))
                    all = all && it.key().contains(rateKey(w, {}).chopped(1));
                if (!all)
                    continue;
            }
            list.append(r);
        }
        reply(true, toJson({{QStringLiteral("archivio"), QDir::toNativeSeparators(ratesPath())},
                            {QStringLiteral("rese"), list},
                            {QStringLiteral("nota"), QStringLiteral("Ore di manodopera per unità. 'cantiere' = osservate nelle lavorazioni "
                                                                    "finite dei cronoprogrammi dell'utente (media dei campioni), 'manuale' = scritte "
                                                                    "dall'utente. L'archivio si aggiorna solo con cronoprogramma_proponi confermato.")}}));
        return true;
    }

    if (tool == QLatin1String("cronoprogramma_prezzario")) {
        QString file = QDir::fromNativeSeparators(args.value(QStringLiteral("file")).toString().trimmed());
        const double cost = args.value(QStringLiteral("costo_orario")).toDouble(0.0);
        if (args.contains(QStringLiteral("costo_orario")) && !(cost >= 5.0 && cost <= 500.0))
            return fail(tr("costo_orario: costo della manodopera in euro all'ora, da 5 a 500."));
        QString error;
        const sc::PriceList* list = loadPriceList(file, cost, &error);
        if (!list)
            return fail(error);
        const QString words = args.value(QStringLiteral("cerca")).toString().trimmed().left(200);
        const int max = std::clamp(args.value(QStringLiteral("massimo")).toInt(40), 1, 200);
        QJsonArray columns, found;
        for (const std::string& c : list->columns)
            columns.append(QString::fromStdString(c));
        if (!words.isEmpty())
            for (const sc::PriceItem* p : sc::searchPriceList(*list, words.toStdString(), static_cast<std::size_t>(max)))
                found.append(QJsonObject{{QStringLiteral("codice"), QString::fromStdString(p->code)},
                                         {QStringLiteral("descrizione"), QString::fromStdString(p->description).left(400)},
                                         {QStringLiteral("unita"), QString::fromStdString(p->unit)},
                                         {QStringLiteral("prezzo"), round2(p->price)},
                                         {QStringLiteral("incidenza_manodopera_pct"), round2(p->laborPct)},
                                         {QStringLiteral("ore_unita"), round3(p->hoursPerUnit) > 0 ? round3(p->hoursPerUnit) : p->hoursPerUnit}});
        QJsonObject out{{QStringLiteral("file"), QDir::toNativeSeparators(priceCache().path)},
                        {QStringLiteral("voci"), static_cast<int>(list->items.size())},
                        {QStringLiteral("colonne_riconosciute"), columns},
                        {QStringLiteral("costo_orario"), priceCache().cost}};
        if (!words.isEmpty())
            out.insert(QStringLiteral("trovate"), found);
        out.insert(QStringLiteral("nota"), QStringLiteral("ore_unita = ore di manodopera per unità (colonna delle ore, oppure prezzo × incidenza "
                                                          "della manodopera / costo orario). Nelle voci del piano usare origine 'prezzario' e "
                                                          "riferimento = codice della voce."));
        reply(true, toJson(out));
        return true;
    }

    if (tool == QLatin1String("cronoprogramma_dati")) {
        if (!d)
            return fail(tr("In CartesioCAD non c'è nessun disegno aperto."));
        const Document& doc = d->document();
        const QJsonObject rates = loadRates();
        QJsonObject out{{QStringLiteral("disegno"), d->filePath().isEmpty() ? d->displayName() : QDir::toNativeSeparators(d->filePath())}};
        QStringList notes;
        if (plant_ && plant_->hasProject() && d == current()) {
            QString error;
            const auto bom = plant_->bom(QString(), false, &error);
            out.insert(QStringLiteral("impianto"), plant_->projectName());
            if (bom.empty())
                notes << tr("Impianto: %1").arg(error);
            out.insert(QStringLiteral("lavorazioni_proposte"), tasksFromBom(bom, rates, &notes));
        } else {
            out.insert(QStringLiteral("impianto"), QStringLiteral("nessuno"));
            notes << tr("Il disegno non ha un progetto dell'impianto aperto (tavolozza Impianto): le quantità delle vie cavi e dei cavi "
                        "non si possono contare; usare i blocchi contati e le quantità dell'utente.");
        }
        // Blocchi dello spazio modello (punti luce, prese, apparecchi...): i più numerosi.
        std::map<std::string, int> blocks;
        for (const auto& e : doc.entities())
            if (e->space() == 0 && e->type() == EntityType::Insert)
                ++blocks[static_cast<const InsertEntity&>(*e).blockName];
        std::vector<std::pair<int, std::string>> sorted;
        for (const auto& [name, n] : blocks)
            if (!name.empty() && name[0] != '*')
                sorted.push_back({n, name});
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
        QJsonArray blockList;
        for (std::size_t i = 0; i < sorted.size() && i < 60; ++i)
            blockList.append(QJsonObject{{QStringLiteral("blocco"), QString::fromStdString(sorted[i].second)}, {QStringLiteral("quantita"), sorted[i].first}});
        out.insert(QStringLiteral("blocchi_nel_modello"), blockList);
        out.insert(QStringLiteral("canaline_canalocad"), static_cast<int>(std::count_if(doc.canaloTrays().begin(), doc.canaloTrays().end(),
                                                                                        [](const auto& t) { return Document::isCanaloTrayId(t.first); })));
        out.insert(QStringLiteral("rese_personali"), loadRates().size());
        QSettings s = scheduleSettings();
        const QString price = s.value(QStringLiteral("Cronoprogramma/prezzario")).toString();
        out.insert(QStringLiteral("prezzario"), price.isEmpty() ? QStringLiteral("nessuno (cronoprogramma_prezzario per importarlo)")
                                                                : QDir::toNativeSeparators(price));
        if (!doc.schedule().empty()) {
            const QJsonObject saved = QJsonDocument::fromJson(QByteArray::fromStdString(doc.schedule())).object();
            out.insert(QStringLiteral("cronoprogramma_salvato"), saved);
        } else {
            out.insert(QStringLiteral("cronoprogramma_salvato"), QJsonValue::Null);
        }
        notes << tr("Le lavorazioni proposte hanno solo le quantità del disegno: le ore per unità vengono dall'archivio personale "
                    "(cronoprogramma_rese), dal prezzario (cronoprogramma_prezzario) o dall'utente; una stima va dichiarata con origine "
                    "'stima'. Vanno aggiunte le lavorazioni che il disegno non conta: allestimento del cantiere, forniture con i tempi di "
                    "consegna (quadri), posa e cablaggio dei quadri, punti di utilizzo, collegamenti, prove e collaudi, traguardi.");
        QJsonArray noteArray;
        for (const QString& n : notes)
            noteArray.append(n);
        out.insert(QStringLiteral("note"), noteArray);
        reply(true, toJson(out));
        return true;
    }

    if (tool != QLatin1String("cronoprogramma_calcola") && tool != QLatin1String("cronoprogramma_proponi")) {
        reply(false, tr("Strumento sconosciuto: %1.").arg(tool));
        return true;
    }

    // Il piano indicato, altrimenti quello salvato nel disegno; poi l'avanzamento.
    sc::Plan plan;
    QString error;
    QJsonObject planJson = args.value(QStringLiteral("piano")).toObject();
    if (planJson.isEmpty()) {
        if (!d || d->document().schedule().empty())
            return fail(tr("Nessun piano: indicare piano, oppure aprire un disegno con un cronoprogramma salvato."));
        planJson = QJsonDocument::fromJson(QByteArray::fromStdString(d->document().schedule())).object();
    }
    if (!planFromJson(planJson, plan, &error) || !applyProgress(args.value(QStringLiteral("avanzamento")).toObject(), plan, &error))
        return fail(error);
    sc::Result result = sc::computePlan(plan);
    if (!result.ok) {
        QStringList errors;
        for (const std::string& e : result.errors)
            errors << QString::fromStdString(e);
        return fail(tr("Piano non valido: %1.").arg(errors.join(QStringLiteral("; "))));
    }
    if (tool == QLatin1String("cronoprogramma_calcola")) {
        QJsonObject out = resultJson(plan, result);
        out.insert(QStringLiteral("nota"), QStringLiteral("Nessun disegno e nessun file: per disegnare il diagramma, salvare il piano nel "
                                                          "disegno e scrivere CSV e PDF usare cronoprogramma_proponi."));
        reply(true, toJson(out));
        return true;
    }

    // cronoprogramma_proponi: mostrato all'utente, applicato solo con OK.
    if (claudeProposal_)
        return fail(tr("C'è già una proposta in attesa della scelta dell'utente."));
    const QString where = args.value(QStringLiteral("disegno")).toString(QStringLiteral("nuovo"));
    if (where != QLatin1String("nuovo") && where != QLatin1String("aperto"))
        return fail(tr("disegno: nuovo oppure aperto."));
    const bool newDrawing = where == QLatin1String("nuovo") || !d;
    const bool baseline = args.value(QStringLiteral("riferimento")).toBool(false);
    const bool updateRates = args.value(QStringLiteral("aggiorna_rese")).toBool(true);
    if (baseline) {
        sc::setBaseline(plan, result, today());
        result = sc::computePlan(plan);
    }
    // File accanto al disegno da cui si parte (se è salvato).
    QString csv, pdf;
    if (d && !d->filePath().isEmpty()) {
        const QFileInfo info(d->filePath());
        const QString base = info.dir().filePath(info.completeBaseName() + tr(" - cronoprogramma"));
        if (args.value(QStringLiteral("csv")).toBool(true))
            csv = base + QStringLiteral(".csv");
        if (args.value(QStringLiteral("pdf")).toBool(true))
            pdf = base + QStringLiteral(".pdf");
    }
    const std::vector<RateUpdate> rateUpdates = updateRates ? rateUpdatesFor(plan) : std::vector<RateUpdate>{};
    const QString description = args.value(QStringLiteral("descrizione")).toString().left(300);
    const QString title = description.isEmpty() ? tr("Cronoprogramma proposto dall'assistente IA") : description;
    QPointer<DrawingWidget> source = d;

    const auto apply = [this, plan, result, newDrawing, source, csv, pdf, updateRates]() -> QString {
        return applySchedule(plan, result, newDrawing, source.data(), csv, pdf, updateRates);
    };
    const auto done = [result, csv, pdf, newDrawing, rateUpdates](const QString& problems) {
        QStringList files;
        if (!csv.isEmpty())
            files << QDir::toNativeSeparators(csv);
        if (!pdf.isEmpty())
            files << QDir::toNativeSeparators(pdf);
        QString text = tr("L'utente ha applicato la proposta: cronoprogramma salvato nel disegno e diagramma disegnato %1 (Ctrl+Z "
                          "annulla); fine dei lavori %2, %3 giorni lavorativi")
                           .arg(newDrawing ? tr("in un disegno nuovo") : tr("nel disegno aperto"),
                                QString::fromStdString(sc::formatDate(result.finish)))
                           .arg(result.workingDays);
        if (!files.isEmpty())
            text += tr("; file: %1").arg(files.join(QStringLiteral(", ")));
        if (!rateUpdates.empty())
            text += tr("; %1 rese salvate nell'archivio personale").arg(rateUpdates.size());
        if (!problems.isEmpty())
            text += tr(". Problemi: %1").arg(problems);
        return text + QLatin1Char('.');
    };
    if (claudeAutoApprove_) {   // solo negli script di prova (-ASSISTENTEATTIVA AUTO)
        const QString problems = apply();
        print(tr("Assistente IA (prova, applicata senza conferma): %1").arg(title));
        reply(true, done(problems));
        return true;
    }

    QStringList lines;
    for (std::size_t i = 0; i < plan.tasks.size(); ++i) {
        const sc::Task& t = plan.tasks[i];
        const sc::TaskResult& r = result.tasks[i];
        if (t.kind == sc::TaskKind::Milestone)
            lines << tr("%1 %2: %3 (traguardo)").arg(QString::fromStdString(t.id), QString::fromStdString(t.name),
                                                     QString::fromStdString(sc::formatDate(r.start)));
        else
            lines << (t.kind == sc::TaskKind::Delivery ? tr("%1 %2: %3 - %4, %5 giorni naturali%6%7") : tr("%1 %2: %3 - %4, %5 gg lav.%6%7"))
                         .arg(QString::fromStdString(t.id), QString::fromStdString(t.name), QString::fromStdString(sc::formatDate(r.start)),
                              QString::fromStdString(sc::formatDate(r.finish)))
                         .arg(t.kind == sc::TaskKind::Delivery ? r.finish - r.start + 1 : r.workingDays)
                         .arg(r.manDays > 0.0 ? tr(", %1 uomini-giorno").arg(QLocale().toString(r.manDays, 'f', 1)) : QString())
                         .arg(r.critical ? tr(", critica") : QString());
    }
    for (const std::string& w : result.warnings)
        lines << tr("avviso: %1").arg(QString::fromStdString(w));
    for (const auto& u : rateUpdates)
        lines << tr("resa per l'archivio personale: %1 = %2 h/%3 (%4)").arg(u.description).arg(QLocale().toString(u.hours, 'f', 3)).arg(u.unit, u.origin);

    auto* dialog = new FormDialog(tr("Cronoprogramma proposto dall'assistente IA"), FormDialog::Ok | FormDialog::Cancel, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->group(title);
    QStringList files;
    if (!csv.isEmpty())
        files << tr("il CSV");
    if (!pdf.isEmpty())
        files << tr("il PDF");
    dialog->note(tr("Inizio %1, fine %2: %3 giorni lavorativi, %4 giorni naturali e consecutivi, %5 uomini-giorno, picco di %6 "
                    "operai. Con OK il cronoprogramma si salva nel disegno e il diagramma si disegna %7%8%9. Durate dalle quantità e "
                    "dalle rese indicate: da verificare a cura del redattore. Si annulla con Ctrl+Z.")
                     .arg(QString::fromStdString(sc::formatDate(result.start)), QString::fromStdString(sc::formatDate(result.finish)))
                     .arg(result.workingDays)
                     .arg(result.calendarDays)
                     .arg(QLocale().toString(result.manDays, 'f', 0))
                     .arg(result.peakWorkers)
                     .arg(newDrawing ? tr("in un disegno nuovo") : tr("nel disegno aperto (sostituisce il diagramma già disegnato)"),
                          files.isEmpty() ? QString() : tr("; si scrivono accanto al disegno %1").arg(files.join(tr(" e "))),
                          baseline ? tr("; le date diventano il riferimento") : QString()));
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
        const QString problems = apply();
        print(tr("Assistente IA: applicata \"%1\" (Ctrl+Z per annullarla).").arg(title));
        answer(true, done(problems));
    });
    connect(dialog, &QDialog::rejected, this, [answer] { answer(false, tr("L'utente ha rifiutato la proposta: nessun disegno e nessun file.")); });
    QTimer::singleShot(kScheduleProposalSeconds * 1000, dialog, [dialog, answer] {
        answer(false, tr("Nessuna risposta dall'utente entro %1 minuti: proposta ritirata, nessun disegno.").arg(kScheduleProposalSeconds / 60));
        dialog->close();
    });
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
    QApplication::alert(this);
    return true;
}

// ------------------------------------------------------------------ finestra CRONOPROGRAMMA

namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }

QString dateText(int d) { return d >= 0 ? qs(sc::formatDate(d)) : QString(); }

// Data scritta dall'utente: vuota = -1; nullopt se non si legge.
std::optional<int> readDate(const QString& text)
{
    const QString t = text.trimmed();
    if (t.isEmpty())
        return -1;
    return sc::parseDate(t.toStdString());
}

// Lavorazioni da un elenco JSON (quello di tasksFromBom), lette come quelle del piano.
std::vector<sc::Task> tasksFromJson(const QJsonArray& tasks)
{
    sc::Plan p;
    QString error;
    if (tasks.isEmpty() || !planFromJson(QJsonObject{{QStringLiteral("inizio"), QStringLiteral("2027-01-04")}, {QStringLiteral("lavorazioni"), tasks}}, p, &error))
        return {};
    return p.tasks;
}

sc::Task makeTask(const char* id, const QString& name, const QString& phase, sc::TaskKind kind, std::vector<std::string> after)
{
    sc::Task t;
    t.id = id;
    t.name = name.toStdString();
    t.phase = phase.toStdString();
    t.kind = kind;
    for (std::string& a : after)
        t.predecessors.push_back({std::move(a), sc::LinkType::FinishStart, 0});
    return t;
}

// Piano di partenza: consegna, cantiere, lavorazioni dal disegno, quadri, prove e fine. Le durate che il disegno non dà
// restano da indicare (il calcolo le segnala come non note).
sc::Plan defaultPlan(const QString& drawingName, const std::vector<sc::Task>& fromDrawing)
{
    sc::Plan plan;
    plan.title = QObject::tr("Cronoprogramma dei lavori - %1").arg(drawingName).toStdString();
    plan.role = "progettista";
    plan.start = plan.calendar.nextWorkingDay(today() + 1);
    const QString site = QObject::tr("Cantiere"), boards = QObject::tr("Quadri"), end = QObject::tr("Chiusura");
    plan.tasks.push_back(makeTask("M0", QObject::tr("Consegna dei lavori"), site, sc::TaskKind::Milestone, {}));
    plan.tasks.push_back(makeTask("C1", QObject::tr("Allestimento del cantiere"), site, sc::TaskKind::Work, {"M0"}));
    std::vector<std::string> beforeTests;
    for (sc::Task t : fromDrawing) {
        if (t.predecessors.empty())
            t.predecessors.push_back({"C1", sc::LinkType::FinishStart, 0});
        beforeTests.push_back(t.id);
        plan.tasks.push_back(std::move(t));
    }
    plan.tasks.push_back(makeTask("Q1", QObject::tr("Fornitura dei quadri elettrici"), boards, sc::TaskKind::Delivery, {"M0"}));
    plan.tasks.push_back(makeTask("Q2", QObject::tr("Posa e collegamento dei quadri"), boards, sc::TaskKind::Work, {"Q1", "C1"}));
    beforeTests.push_back("Q2");
    plan.tasks.push_back(makeTask("P1", QObject::tr("Prove, verifiche e documentazione finale"), end, sc::TaskKind::Work, beforeTests));
    plan.tasks.push_back(makeTask("M1", QObject::tr("Fine dei lavori"), end, sc::TaskKind::Milestone, {"P1"}));
    return plan;
}

QString kindLabel(sc::TaskKind k)
{
    return k == sc::TaskKind::Milestone ? QObject::tr("traguardo") : k == sc::TaskKind::Delivery ? QObject::tr("fornitura") : QObject::tr("lavoro");
}

// Riga dell'elenco delle lavorazioni.
QString taskLine(const sc::Task& t, const sc::TaskResult* r)
{
    QStringList parts{qs(t.id) + QStringLiteral("   ") + qs(t.name)};
    if (t.kind != sc::TaskKind::Work)
        parts << kindLabel(t.kind);
    if (!t.company.empty())
        parts << qs(t.company);
    if (!t.predecessors.empty())
        parts << QObject::tr("dopo %1").arg(qs(sc::formatLinks(t.predecessors)));
    if (r) {
        if (t.kind == sc::TaskKind::Milestone)
            parts << qs(sc::formatDate(r->start));
        else if (t.kind == sc::TaskKind::Delivery)
            parts << (r->finish == r->start ? QObject::tr("%1, 1 giorno naturale").arg(qs(sc::formatDate(r->start)))
                                            : QObject::tr("%1 - %2, %3 giorni naturali")
                                                  .arg(qs(sc::formatDate(r->start)), qs(sc::formatDate(r->finish)))
                                                  .arg(r->finish - r->start + 1));
        else
            parts << QObject::tr("%1 - %2, %3 gg lav. (%4)")
                         .arg(qs(sc::formatDate(r->start)), qs(sc::formatDate(r->finish)))
                         .arg(r->workingDays)
                         .arg(r->durationSource == sc::Source::None ? QObject::tr("durata non nota") : QString::fromLatin1(sc::sourceName(r->durationSource)));
        if (r->critical)
            parts << QObject::tr("critica");
    }
    if (t.progress > 0.0 || t.actualFinish >= 0)
        parts << QObject::tr("fatto %1 %").arg(t.actualFinish >= 0 ? 100 : static_cast<int>(std::round(t.progress * 100.0)));
    return parts.join(QStringLiteral("  ·  "));
}

// Completa le voci senza resa con quelle dell'archivio personale; restituisce quante.
int fillFromRates(std::vector<sc::Task>& tasks, const QJsonObject& rates)
{
    int n = 0;
    for (sc::Task& t : tasks)
        for (sc::WorkItem& it : t.items) {
            if (it.hoursPerUnit > 0.0)
                continue;
            const QJsonObject r = rates.value(rateKey(qs(it.description), qs(it.unit))).toObject();
            const double h = r.value(QStringLiteral("ore_unita")).toDouble();
            if (!(h > 0.0))
                continue;
            it.hoursPerUnit = h;
            it.source = r.value(QStringLiteral("origine")).toString() == QLatin1String("cantiere") ? sc::Source::Site : sc::Source::Manual;
            it.reference = QObject::tr("archivio personale (%1 campioni)").arg(r.value(QStringLiteral("campioni")).toInt()).toStdString();
            ++n;
        }
    return n;
}

bool validTaskId(const QString& id)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_.]{1,20}$"));
    return re.match(id).hasMatch();
}

// Finestra di una lavorazione. Si riapre con gli stessi valori finché c'è un errore.
bool editScheduleTask(QWidget* parent, sc::Task& task, const sc::Plan& plan, int index, const QString& pricePath, double cost)
{
    QString id = qs(task.id), name = qs(task.name), phase = qs(task.phase), area = qs(task.area), notes = qs(task.notes);
    QVariant kind = static_cast<int>(task.kind), company = qs(task.company), fixedSource = QString::fromLatin1(sc::sourceName(task.fixedSource));
    int workers = task.workers, crews = task.crews;
    bool outdoor = task.outdoor;
    double days = task.fixedDays, progress = std::round(task.progress * 1000.0) / 10.0;
    QString items = qs(sc::formatItems(task.items)), links = qs(sc::formatLinks(task.predecessors));
    QString notBefore = dateText(task.notBefore), actualStart = dateText(task.actualStart), actualFinish = dateText(task.actualFinish);
    QString search, problem;
    QList<QPair<QString, QVariant>> companies{{QObject::tr("(nessuna)"), QString()}};
    for (const sc::Company& c : plan.companies)
        companies.append({qs(c.name), qs(c.name)});
    if (!task.company.empty() && std::none_of(plan.companies.begin(), plan.companies.end(), [&task](const sc::Company& c) { return c.name == task.company; }))
        companies.append({qs(task.company), qs(task.company)});
    for (;;) {
        FormDialog d(index < 0 ? QObject::tr("Nuova lavorazione") : QObject::tr("Lavorazione %1").arg(qs(task.id)), FormDialog::Ok | FormDialog::Cancel, parent);
        if (!problem.isEmpty()) {
            d.group(QObject::tr("Da correggere"));
            d.note(problem);
        }
        d.page(QObject::tr("Lavorazione"));
        d.group(QObject::tr("Lavorazione"));
        d.text(QObject::tr("Codice:"), id, QObject::tr("es. A5"));
        d.text(QObject::tr("Descrizione:"), name);
        d.choice(QObject::tr("Tipo:"),
                 {{QObject::tr("Lavoro (durata dalle voci o dai giorni)"), static_cast<int>(sc::TaskKind::Work)},
                  {QObject::tr("Fornitura (tempo di consegna in giorni naturali)"), static_cast<int>(sc::TaskKind::Delivery)},
                  {QObject::tr("Traguardo (un giorno, nessuna durata)"), static_cast<int>(sc::TaskKind::Milestone)}},
                 kind, [&kind](const QVariant& v) { kind = v; });
        d.text(QObject::tr("Fase:"), phase, QObject::tr("es. Vie cavi"));
        d.choice(QObject::tr("Impresa:"), companies, company, [&company](const QVariant& v) { company = v; });
        d.text(QObject::tr("Area:"), area, QObject::tr("stessa area = sovrapposizione segnalata per il PSC"));
        d.text(QObject::tr("Dopo:"), links, QObject::tr("es. A1, A2 SS+3, Q1 FF-1"));
        d.note(QObject::tr("Precedenze separate da virgola: codice, poi FS (fine-inizio, normale), SS (inizio-inizio) o FF "
                           "(fine-fine), poi il ritardo in giorni lavorativi (+3, -2)."));
        d.text(QObject::tr("Non prima del:"), notBefore, QObject::tr("GG/MM/AAAA, facoltativa"));
        d.group(QObject::tr("Squadra e durata"));
        d.integer(QObject::tr("Operai per squadra:"), 1, 100, workers);
        d.integer(QObject::tr("Squadre:"), 1, 50, crews);
        d.check(QObject::tr("All'aperto (risente del maltempo)"), outdoor);
        d.number(QObject::tr("Giorni (al posto delle voci):"), 0.0, 3650.0, 1, days);
        d.choice(QObject::tr("Origine dei giorni:"),
                 {{QObject::tr("cantiere (osservati)"), QStringLiteral("cantiere")}, {QObject::tr("prezzario"), QStringLiteral("prezzario")},
                  {QObject::tr("manuale"), QStringLiteral("manuale")}, {QObject::tr("stima (da confermare)"), QStringLiteral("stima")}},
                 fixedSource, [&fixedSource](const QVariant& v) { fixedSource = v; });

        d.page(QObject::tr("Voci e rese"));
        d.group(QObject::tr("Voci (una per riga)"));
        const int itemsField = d.textArea(QObject::tr("Voci:"), items, [&items](const QString& v) { items = v; }, 9,
                                          QObject::tr("descrizione; quantità; unità; ore per unità; origine; riferimento"));
        d.note(QObject::tr("Durata = quantità × ore per unità ÷ (operai × ore al giorno × squadre). Origine: cantiere, prezzario, "
                           "stima o manuale. Le voci senza ore per unità non contano: si completano dall'archivio personale, dal "
                           "prezzario o a mano."));
        d.group(QObject::tr("Cerca nel prezzario"));
        d.text(QObject::tr("Parole:"), search, QObject::tr("es. tubo rigido 25"));
        std::vector<sc::PriceItem> found;
        const int foundNote = d.note(QString());
        const int foundList = d.list({}, -1, [](int) {}, [&](int i) {
            if (i < 0 || static_cast<std::size_t>(i) >= found.size())
                return;
            const sc::PriceItem& p = found[static_cast<std::size_t>(i)];
            std::vector<sc::WorkItem> one(1);
            one[0].description = p.description.substr(0, 200);
            one[0].unit = p.unit;
            one[0].hoursPerUnit = p.hoursPerUnit;
            one[0].source = sc::Source::PriceList;
            one[0].reference = p.code;
            items += (items.trimmed().isEmpty() ? QString() : QStringLiteral("\n")) + qs(sc::formatItems(one));
            d.setFieldValue(itemsField, items);
            d.setFieldText(foundNote, QObject::tr("Aggiunta la voce %1 con quantità 0: scrivi la quantità.").arg(qs(p.code)));
        });
        d.buttonsRow({{QObject::tr("Cerca"), [&] {
                           QString error;
                           const sc::PriceList* list = loadPriceList(pricePath, cost, &error);
                           found.clear();
                           QStringList lines;
                           if (list && !search.trimmed().isEmpty())
                               for (const sc::PriceItem* p : sc::searchPriceList(*list, search.trimmed().toStdString(), 40)) {
                                   found.push_back(*p);
                                   lines << QObject::tr("%1  %2  [%3]  %4 h/%3")
                                                .arg(qs(p->code), qs(p->description).left(120), qs(p->unit), QLocale().toString(p->hoursPerUnit, 'f', 3));
                               }
                           d.setItems(foundList, lines, -1);
                           d.setFieldText(foundNote, !list ? error
                                                           : lines.isEmpty() ? QObject::tr("Nessuna voce trovata.")
                                                                             : QObject::tr("Doppio clic su una voce per aggiungerla."));
                       }}});

        d.page(QObject::tr("Avanzamento"));
        d.group(QObject::tr("Avanzamento (direzione lavori)"));
        d.text(QObject::tr("Inizio effettivo:"), actualStart, QObject::tr("GG/MM/AAAA"));
        d.text(QObject::tr("Fine effettiva:"), actualFinish, QObject::tr("GG/MM/AAAA"));
        d.number(QObject::tr("Avanzamento:"), 0.0, 100.0, 0, progress, QStringLiteral(" %"));
        d.note(QObject::tr("Con la fine effettiva la lavorazione è finita: le sue ore diventano rese osservate in cantiere per "
                           "l'archivio personale."));
        d.group(QObject::tr("Note"));
        d.textArea(QObject::tr("Note:"), notes, [&notes](const QString& v) { notes = v; }, 3);
        d.setSize(820, 600);
        if (d.exec() != QDialog::Accepted)
            return false;

        // Controlli.
        QStringList wrong;
        id = id.trimmed();
        if (!validTaskId(id))
            wrong << QObject::tr("Codice: da 1 a 20 lettere, cifre, punto o trattino basso (es. A5).");
        for (std::size_t i = 0; i < plan.tasks.size(); ++i)
            if (static_cast<int>(i) != index && qs(plan.tasks[i].id) == id)
                wrong << QObject::tr("Il codice %1 c'è già.").arg(id);
        if (name.trimmed().isEmpty())
            wrong << QObject::tr("Scrivi la descrizione.");
        std::string why;
        const auto parsedItems = sc::parseItems(items.toStdString(), &why);
        if (!parsedItems)
            wrong << QObject::tr("Voci, %1.").arg(qs(why));
        const auto parsedLinks = sc::parseLinks(links.toStdString(), &why);
        if (!parsedLinks)
            wrong << QObject::tr("Dopo: %1.").arg(qs(why));
        else
            for (const sc::Link& l : *parsedLinks)
                if (qs(l.task) == id)
                    wrong << QObject::tr("Dopo: la lavorazione non può venire dopo se stessa.");
        const auto nb = readDate(notBefore), as = readDate(actualStart), af = readDate(actualFinish);
        if (!nb)
            wrong << QObject::tr("Non prima del: data GG/MM/AAAA.");
        if (!as || !af)
            wrong << QObject::tr("Avanzamento: date GG/MM/AAAA.");
        else if (*as >= 0 && *af >= 0 && *af < *as)
            wrong << QObject::tr("Avanzamento: la fine effettiva è prima dell'inizio.");
        else if (*af >= 0 && *as < 0)
            wrong << QObject::tr("Avanzamento: con la fine effettiva serve anche l'inizio effettivo.");
        if (!wrong.isEmpty()) {
            problem = wrong.join(QLatin1Char(' '));
            continue;
        }
        task.id = id.toStdString();
        task.name = name.trimmed().left(200).toStdString();
        task.kind = static_cast<sc::TaskKind>(kind.toInt());
        task.phase = phase.trimmed().left(80).toStdString();
        task.company = company.toString().toStdString();
        task.area = area.trimmed().left(80).toStdString();
        task.notes = notes.trimmed().left(1000).toStdString();
        task.workers = workers;
        task.crews = crews;
        task.outdoor = outdoor;
        task.fixedDays = days;
        task.fixedSource = sc::sourceFromName(fixedSource.toString().toStdString()).value_or(sc::Source::Manual);
        task.items = *parsedItems;
        task.predecessors = *parsedLinks;
        task.notBefore = *nb;
        task.actualStart = *as;
        task.actualFinish = *af;
        task.progress = *af >= 0 ? 1.0 : progress / 100.0;
        return true;
    }
}

} // namespace

void MainWindow::showSchedule()
{
    DrawingWidget* d = current();
    if (!d) {
        print(tr("CRONOPROGRAMMA: apri prima un disegno."));
        return;
    }
    QPointer<DrawingWidget> drawing = d;
    const QString drawingName = d->filePath().isEmpty() ? d->displayName() : QFileInfo(d->filePath()).completeBaseName();
    const auto drawingTasks = [this, drawing](QString* why) {
        if (!plant_ || !plant_->hasProject() || drawing.data() != current()) {
            *why = tr("Il disegno non ha un progetto dell'impianto aperto (tavolozza Impianto): le quantità delle vie cavi e dei cavi "
                      "non si possono contare.");
            return std::vector<sc::Task>{};
        }
        QString error;
        QStringList notes;
        const auto bom = plant_->bom(QString(), false, &error);
        if (bom.empty()) {
            *why = tr("Impianto: %1").arg(error);
            return std::vector<sc::Task>{};
        }
        return tasksFromJson(tasksFromBom(bom, loadRates(), &notes));
    };

    sc::Plan plan;
    QString loadNote;
    bool saved = false;
    if (!d->document().schedule().empty()) {
        QString error;
        saved = planFromJson(QJsonDocument::fromJson(QByteArray::fromStdString(d->document().schedule())).object(), plan, &error);
        if (!saved)
            loadNote = tr("Il cronoprogramma salvato nel disegno non si legge (%1): se ne prepara uno nuovo.").arg(error);
    }
    if (!saved) {
        QString why;
        std::vector<sc::Task> fromDrawing = drawingTasks(&why);
        fillFromRates(fromDrawing, loadRates());
        plan = defaultPlan(drawingName, fromDrawing);
        loadNote += (loadNote.isEmpty() ? QString() : QStringLiteral(" "))
                    + (fromDrawing.empty() ? why + QLatin1Char(' ') + tr("Le lavorazioni sono da completare a mano.")
                                           : tr("Lavorazioni proposte dalle quantità del disegno: completa le rese e aggiungi quelle che il disegno non conta."));
    }

    // Campi della finestra.
    QSettings s = scheduleSettings();
    QString title = qs(plan.title), author = qs(plan.author), start = dateText(plan.start);
    if (author.isEmpty())
        author = s.value(QStringLiteral("Cronoprogramma/redattore")).toString();
    QVariant role = plan.role.empty() ? QStringLiteral("progettista") : qs(plan.role);
    QList<QPair<QString, QVariant>> roles{{tr("Progettista (progetto esecutivo)"), QStringLiteral("progettista")},
                                         {tr("Coordinatore per la sicurezza (PSC)"), QStringLiteral("csp")},
                                         {tr("Direzione lavori"), QStringLiteral("dl")},
                                         {tr("Impresa"), QStringLiteral("impresa")}};
    if (std::none_of(roles.begin(), roles.end(), [&role](const auto& r) { return r.second == role; }))
        roles.append({role.toString(), role});
    bool saturday = plan.calendar.saturday, sunday = plan.calendar.sunday, holidays = plan.calendar.nationalHolidays;
    double hours = plan.calendar.hoursPerDay;
    QString patron = plan.calendar.patronMonth > 0 ? QStringLiteral("%1/%2").arg(plan.calendar.patronDay, 2, 10, QLatin1Char('0'))
                                                         .arg(plan.calendar.patronMonth, 2, 10, QLatin1Char('0'))
                                                   : QString();
    QStringList closureLines;
    for (const sc::Closure& c : plan.calendar.closures)
        closureLines << QStringLiteral("%1; %2; %3").arg(dateText(c.from), dateText(c.to), qs(c.reason));
    QString closures = closureLines.join(QLatin1Char('\n'));
    QStringList weatherValues;
    bool anyWeather = false;
    for (const double w : plan.calendar.weatherLoss) {
        weatherValues << QLocale().toString(std::round(w * 1000.0) / 10.0);
        anyWeather = anyWeather || w > 0.0;
    }
    QString weather = anyWeather ? weatherValues.join(QLatin1Char(' ')) : QString();
    QStringList companyLines;
    for (const sc::Company& c : plan.companies)
        companyLines << QStringLiteral("%1; %2").arg(qs(c.name)).arg(c.crews);
    QString companies = companyLines.join(QLatin1Char('\n'));
    QString pricePath = QDir::toNativeSeparators(s.value(QStringLiteral("Cronoprogramma/prezzario")).toString());
    double cost = s.value(QStringLiteral("Cronoprogramma/costoOrario"), 30.0).toDouble();
    QString linksText, progressText, statusDate = dateText(plan.statusDate);
    bool baseline = false;
    bool newDrawing = s.value(QStringLiteral("Cronoprogramma/nuovoDisegno"), false).toBool();
    bool csv = s.value(QStringLiteral("Cronoprogramma/csv"), true).toBool();
    bool pdf = s.value(QStringLiteral("Cronoprogramma/pdf"), true).toBool();
    bool rates = s.value(QStringLiteral("Cronoprogramma/rese"), true).toBool();
    int selected = plan.tasks.empty() ? -1 : 0;
    bool tasksChanged = true;   // i testi di precedenze e avanzamento vanno rifatti dal piano

    const auto compute = [&plan] { return sc::computePlan(plan); };
    const auto fillTexts = [&] {
        QStringList l, p;
        for (const sc::Task& t : plan.tasks) {
            if (!t.predecessors.empty())
                l << qs(t.id) + QStringLiteral(": ") + qs(sc::formatLinks(t.predecessors));
            if (t.actualStart >= 0 || t.actualFinish >= 0 || t.progress > 0.0)
                p << QStringLiteral("%1; %2; %3; %4").arg(qs(t.id), dateText(t.actualStart), dateText(t.actualFinish))
                         .arg(t.actualFinish >= 0 ? 100 : static_cast<int>(std::round(t.progress * 100.0)));
        }
        linksText = l.join(QLatin1Char('\n'));
        progressText = p.join(QLatin1Char('\n'));
    };
    fillTexts();

    FormDialog dialog(tr("Cronoprogramma dei lavori"), FormDialog::Ok | FormDialog::Cancel, this);

    // 1. Dati e calendario
    dialog.page(tr("Dati e calendario"));
    dialog.group(tr("Cronoprogramma"));
    if (!loadNote.isEmpty())
        dialog.note(loadNote);
    else
        dialog.note(tr("Cronoprogramma salvato nel disegno: modificalo o segna l'avanzamento dei lavori."));
    dialog.text(tr("Titolo:"), title);
    dialog.text(tr("Redatto da:"), author, tr("nome e qualifica"));
    dialog.choice(tr("Per:"), roles, role, [&role](const QVariant& v) { role = v; });
    const int startField = dialog.text(tr("Inizio dei lavori:"), start, tr("GG/MM/AAAA"));
    dialog.group(tr("Calendario"));
    dialog.check(tr("Si lavora il sabato"), saturday);
    dialog.check(tr("Si lavora la domenica"), sunday);
    dialog.check(tr("Festività nazionali chiuse"), holidays);
    dialog.number(tr("Ore lavorative al giorno:"), 1.0, 24.0, 1, hours, QStringLiteral(" h"));
    const int patronField = dialog.text(tr("Santo patrono:"), patron, tr("GG/MM, facoltativo"));
    const int closuresField = dialog.textArea(tr("Chiusure:"), closures, [&closures](const QString& v) { closures = v; }, 3,
                                              tr("dal; al; motivo (es. 09/08/2027; 20/08/2027; ferie estive)"));
    const int weatherField = dialog.text(tr("Maltempo (% giorni persi):"), weather, tr("12 valori da gennaio a dicembre, es. 20 15 10 ..."));
    dialog.note(tr("Il maltempo allunga solo le lavorazioni all'aperto. I valori vanno presi dalle statistiche locali."));

    // 2. Imprese e rese
    dialog.page(tr("Imprese e rese"));
    dialog.group(tr("Imprese"));
    const int companiesField = dialog.textArea(tr("Imprese:"), companies, [&companies](const QString& v) { companies = v; }, 4,
                                               tr("nome; squadre disponibili (una per riga)"));
    dialog.note(tr("Le lavorazioni della stessa impresa si mettono in fila quando le squadre non bastano. Senza imprese le "
                   "squadre non hanno limiti."));
    dialog.group(tr("Rese"));
    const int priceField = dialog.path(tr("Prezzario (CSV):"), pricePath, FormDialog::OpenFile, tr("facoltativo"), tr("CSV (*.csv)"));
    const int costField = dialog.number(tr("Costo orario della manodopera:"), 5.0, 500.0, 2, cost, QStringLiteral(" €/h"));
    dialog.note(tr("Dal prezzario le ore per unità: colonna delle ore, oppure prezzo × incidenza della manodopera ÷ costo orario. "
                   "Le voci si cercano nella finestra di ogni lavorazione."));
    const int ratesNote = dialog.note(tr("Archivio personale: %1 rese (si arricchisce con le lavorazioni finite).").arg(loadRates().size()));

    // 3. Lavorazioni
    dialog.page(tr("Lavorazioni"));
    dialog.group(tr("Lavorazioni"));
    int listField = -1, tasksNote = -1;
    const auto refreshList = [&] {
        const sc::Result r = compute();
        QStringList lines;
        for (std::size_t i = 0; i < plan.tasks.size(); ++i)
            lines << taskLine(plan.tasks[i], r.ok && i < r.tasks.size() ? &r.tasks[i] : nullptr);
        selected = plan.tasks.empty() ? -1 : std::clamp(selected, 0, static_cast<int>(plan.tasks.size()) - 1);
        dialog.setItems(listField, lines, selected);
        emit dialog.summaryChanged();
    };
    const auto editAt = [&](int i) {
        if (i < 0 || static_cast<std::size_t>(i) >= plan.tasks.size())
            return;
        sc::Task t = plan.tasks[static_cast<std::size_t>(i)];
        const std::string oldId = t.id;
        if (!editScheduleTask(&dialog, t, plan, i, pricePath, cost))
            return;
        if (t.id != oldId)   // il codice nuovo anche nelle precedenze delle altre
            for (sc::Task& other : plan.tasks)
                for (sc::Link& l : other.predecessors)
                    if (l.task == oldId)
                        l.task = t.id;
        plan.tasks[static_cast<std::size_t>(i)] = std::move(t);
        tasksChanged = true;
        refreshList();
    };
    listField = dialog.list({}, selected, [&selected](int i) { selected = i; }, editAt);
    dialog.buttonsRow({{tr("Nuova"), [&] {
                            sc::Task t;
                            int n = static_cast<int>(plan.tasks.size()) + 1;
                            const auto taken = [&plan](const std::string& id) {
                                return std::any_of(plan.tasks.begin(), plan.tasks.end(), [&id](const sc::Task& x) { return x.id == id; });
                            };
                            while (taken("L" + std::to_string(n)))
                                ++n;
                            t.id = "L" + std::to_string(n);
                            if (selected >= 0 && static_cast<std::size_t>(selected) < plan.tasks.size())
                                t.predecessors.push_back({plan.tasks[static_cast<std::size_t>(selected)].id, sc::LinkType::FinishStart, 0});
                            if (!editScheduleTask(&dialog, t, plan, -1, pricePath, cost))
                                return;
                            const int at = selected >= 0 ? selected + 1 : static_cast<int>(plan.tasks.size());
                            plan.tasks.insert(plan.tasks.begin() + at, std::move(t));
                            selected = at;
                            tasksChanged = true;
                            refreshList();
                        }},
                       {tr("Modifica"), [&] { editAt(selected); }},
                       {tr("Elimina"), [&] {
                            if (selected < 0 || static_cast<std::size_t>(selected) >= plan.tasks.size())
                                return;
                            const std::string gone = plan.tasks[static_cast<std::size_t>(selected)].id;
                            plan.tasks.erase(plan.tasks.begin() + selected);
                            for (sc::Task& t : plan.tasks)
                                t.predecessors.erase(std::remove_if(t.predecessors.begin(), t.predecessors.end(),
                                                                    [&gone](const sc::Link& l) { return l.task == gone; }),
                                                     t.predecessors.end());
                            tasksChanged = true;
                            refreshList();
                        }},
                       {tr("Su"), [&] {
                            if (selected > 0 && static_cast<std::size_t>(selected) < plan.tasks.size()) {
                                std::swap(plan.tasks[static_cast<std::size_t>(selected)], plan.tasks[static_cast<std::size_t>(selected - 1)]);
                                --selected;
                                refreshList();
                            }
                        }},
                       {tr("Giù"), [&] {
                            if (selected >= 0 && static_cast<std::size_t>(selected + 1) < plan.tasks.size()) {
                                std::swap(plan.tasks[static_cast<std::size_t>(selected)], plan.tasks[static_cast<std::size_t>(selected + 1)]);
                                ++selected;
                                refreshList();
                            }
                        }}});
    dialog.buttonsRow({{tr("Quantità dal disegno"), [&] {
                            QString why;
                            std::vector<sc::Task> fresh = drawingTasks(&why);
                            if (fresh.empty()) {
                                dialog.setFieldText(tasksNote, why);
                                return;
                            }
                            fillFromRates(fresh, loadRates());
                            int updated = 0, added = 0;
                            for (sc::Task& f : fresh) {
                                auto it = std::find_if(plan.tasks.begin(), plan.tasks.end(), [&f](const sc::Task& t) { return t.id == f.id; });
                                if (it != plan.tasks.end()) {
                                    // Stesse voci: si tengono le rese già scritte, cambiano le quantità.
                                    for (sc::WorkItem& item : f.items)
                                        for (const sc::WorkItem& before : it->items)
                                            if (before.description == item.description && before.unit == item.unit && before.hoursPerUnit > 0.0) {
                                                item.hoursPerUnit = before.hoursPerUnit;
                                                item.source = before.source;
                                                item.reference = before.reference;
                                            }
                                    it->items = std::move(f.items);
                                    ++updated;
                                } else {
                                    if (f.predecessors.empty() && std::any_of(plan.tasks.begin(), plan.tasks.end(), [](const sc::Task& t) { return t.id == "C1"; }))
                                        f.predecessors.push_back({"C1", sc::LinkType::FinishStart, 0});
                                    plan.tasks.push_back(std::move(f));
                                    ++added;
                                }
                            }
                            tasksChanged = true;
                            dialog.setFieldText(tasksNote, tr("Dal disegno: %1 lavorazioni aggiornate, %2 aggiunte in fondo.").arg(updated).arg(added));
                            refreshList();
                        }},
                       {tr("Rese dall'archivio"), [&] {
                            const int n = fillFromRates(plan.tasks, loadRates());
                            dialog.setFieldText(tasksNote, tr("%1 voci completate con le rese dell'archivio personale.").arg(n));
                            refreshList();
                        }}});
    tasksNote = dialog.note(tr("Doppio clic per modificare una lavorazione: voci con le rese, impresa, squadra, precedenze e "
                               "avanzamento. \"Quantità dal disegno\" aggiorna le vie cavi e i cavi dall'Impianto."));

    // 4. Precedenze e avanzamento
    dialog.page(tr("Precedenze"));
    dialog.group(tr("Precedenze"));
    const int linksField = dialog.textArea(tr("Precedenze:"), linksText, [&linksText](const QString& v) { linksText = v; }, 8,
                                           tr("codice: dopo quali (es. A4: A1, A2 SS+3)"));
    dialog.note(tr("Una riga per lavorazione. FS fine-inizio (normale), SS inizio-inizio, FF fine-fine; il ritardo in giorni "
                   "lavorativi (+3, -2). Le lavorazioni senza riga non aspettano nessuno."));
    dialog.group(tr("Avanzamento (direzione lavori)"));
    const int statusField = dialog.text(tr("Data dell'avanzamento:"), statusDate, tr("GG/MM/AAAA"));
    const int progressField = dialog.textArea(tr("Avanzamento:"), progressText, [&progressText](const QString& v) { progressText = v; }, 5,
                                              tr("codice; inizio effettivo; fine effettiva; % (es. A1; 11/01/2027; 22/01/2027; 100)"));
    dialog.check(tr("Le date calcolate diventano il riferimento (per misurare gli scostamenti)"), baseline);
    dialog.note(plan.baseline.empty() ? tr("Non c'è ancora un riferimento: di solito si fissa con il piano approvato.")
                                      : tr("Riferimento del %1: il diagramma mostra le date di riferimento sotto le barre.").arg(dateText(plan.baselineDate)));

    // 5. Riepilogo
    dialog.page(tr("Riepilogo"));
    dialog.group(tr("Risultato"));
    const int resultNote = dialog.note(QString());
    const int resultList = dialog.list({}, -1, [](int) {});
    dialog.group(tr("Cosa produrre"));
    dialog.check(tr("Diagramma in un nuovo disegno (altrimenti accanto al disegno aperto)"), newDrawing);
    dialog.check(tr("Tabella CSV"), csv);
    dialog.check(tr("PDF del diagramma"), pdf);
    dialog.check(tr("Salva le rese nell'archivio personale (lavorazioni finite e rese scritte a mano)"), rates);
    dialog.note(d->filePath().isEmpty() ? tr("Il disegno non è ancora salvato: CSV e PDF non si scrivono. Salvalo e riapri il cronoprogramma.")
                                        : tr("CSV e PDF si scrivono accanto al disegno (\"%1 - cronoprogramma\") e sostituiscono quelli di prima.")
                                              .arg(QFileInfo(d->filePath()).completeBaseName()));
    dialog.note(tr("Durate dalle quantità e dalle rese indicate: le verifica il redattore. Il cronoprogramma resta nel disegno e "
                   "si riapre con lo stesso comando; si annulla con Ctrl+Z."));

    const auto syncTexts = [&] {
        if (!tasksChanged)
            return;
        fillTexts();
        dialog.setFieldValue(linksField, linksText);
        dialog.setFieldValue(progressField, progressText);
        tasksChanged = false;
    };

    // Dai campi al piano, scheda per scheda.
    const auto readPage = [&](int page, QMap<int, QString>* wrong) {
        if (page == 0) {
            plan.title = title.trimmed().left(200).toStdString();
            plan.author = author.trimmed().left(200).toStdString();
            plan.role = role.toString().toStdString();
            const auto st = readDate(start);
            if (!st || *st < 0)
                wrong->insert(startField, tr("Data GG/MM/AAAA."));
            else
                plan.start = *st;
            plan.calendar.saturday = saturday;
            plan.calendar.sunday = sunday;
            plan.calendar.nationalHolidays = holidays;
            plan.calendar.hoursPerDay = hours;
            plan.calendar.patronDay = plan.calendar.patronMonth = 0;
            if (!patron.trimmed().isEmpty()) {
                const QStringList parts = patron.trimmed().split(QRegularExpression(QStringLiteral("[/.-]")));
                const int dd = parts.size() == 2 ? parts[0].toInt() : 0, mm = parts.size() == 2 ? parts[1].toInt() : 0;
                if (dd < 1 || dd > 31 || mm < 1 || mm > 12)
                    wrong->insert(patronField, tr("Giorno e mese come GG/MM (es. 07/12)."));
                else {
                    plan.calendar.patronDay = dd;
                    plan.calendar.patronMonth = mm;
                }
            }
            plan.calendar.closures.clear();
            for (const QString& line : closures.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                const QStringList f = line.split(QLatin1Char(';'));
                const auto from = f.size() >= 2 ? readDate(f[0]) : std::nullopt, to = f.size() >= 2 ? readDate(f[1]) : std::nullopt;
                if (line.trimmed().isEmpty())
                    continue;
                if (!from || !to || *from < 0 || *to < *from || *to - *from > 366 || plan.calendar.closures.size() >= 100) {
                    wrong->insert(closuresField, tr("Riga \"%1\": dal; al; motivo (al non prima di dal, al massimo un anno).").arg(line.trimmed()));
                    break;
                }
                plan.calendar.closures.push_back({*from, *to, f.mid(2).join(QLatin1Char(';')).trimmed().left(80).toStdString()});
            }
            plan.calendar.weatherLoss.fill(0.0);
            const QStringList w = weather.split(QRegularExpression(QStringLiteral("[\\s;]+")), Qt::SkipEmptyParts);
            if (!w.isEmpty()) {
                bool good = w.size() == 12;
                for (int m = 0; good && m < 12; ++m) {
                    bool ok = false;
                    double v = QLocale().toDouble(w[m], &ok);
                    if (!ok)
                        v = w[m].toDouble(&ok);
                    good = ok && v >= 0.0 && v <= 90.0;
                    if (good)
                        plan.calendar.weatherLoss[static_cast<std::size_t>(m)] = v / 100.0;
                }
                if (!good)
                    wrong->insert(weatherField, tr("12 valori da 0 a 90, da gennaio a dicembre."));
            }
        } else if (page == 1) {
            plan.companies.clear();
            for (const QString& line : companies.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                const QStringList f = line.split(QLatin1Char(';'));
                const QString name = f[0].trimmed().left(80);
                bool ok = true;
                const int n = f.size() > 1 && !f[1].trimmed().isEmpty() ? f[1].trimmed().toInt(&ok) : 1;
                if (name.isEmpty())
                    continue;
                if (!ok || n < 1 || n > 50) {
                    wrong->insert(companiesField, tr("Riga \"%1\": nome; squadre (da 1 a 50).").arg(line.trimmed()));
                    break;
                }
                plan.companies.push_back({name.toStdString(), n});
            }
            if (!pricePath.trimmed().isEmpty() && !QFileInfo(pricePath.trimmed()).isFile())
                wrong->insert(priceField, tr("Il file non c'è: controlla il percorso."));
            if (!(cost >= 5.0 && cost <= 500.0))
                wrong->insert(costField, tr("Da 5 a 500 €/h."));
        } else if (page == 2) {
            if (plan.tasks.empty())
                wrong->insert(listField, tr("Serve almeno una lavorazione."));
        } else if (page == 3) {
            syncTexts();   // dopo modifiche nella scheda Lavorazioni i testi ripartono dal piano
            // Precedenze: le lavorazioni senza riga restano senza.
            std::map<std::string, std::vector<sc::Link>> links;
            for (const QString& line : linksText.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                if (line.trimmed().isEmpty())
                    continue;
                const int colon = line.indexOf(QLatin1Char(':'));
                const std::string id = line.left(colon).trimmed().toStdString();
                std::string why;
                const auto parsed = colon > 0 ? sc::parseLinks(line.mid(colon + 1).toStdString(), &why) : std::nullopt;
                if (colon <= 0 || !parsed) {
                    wrong->insert(linksField, tr("Riga \"%1\": %2").arg(line.trimmed(), colon <= 0 ? tr("codice: precedenze") : qs(why)));
                    break;
                }
                if (std::none_of(plan.tasks.begin(), plan.tasks.end(), [&id](const sc::Task& t) { return t.id == id; })) {
                    wrong->insert(linksField, tr("Riga \"%1\": nessuna lavorazione %2.").arg(line.trimmed(), qs(id)));
                    break;
                }
                links[id] = *parsed;
            }
            if (!wrong->contains(linksField))
                for (sc::Task& t : plan.tasks)
                    t.predecessors = links.count(t.id) ? links[t.id] : std::vector<sc::Link>{};
            const auto status = readDate(statusDate);
            if (!status)
                wrong->insert(statusField, tr("Data GG/MM/AAAA."));
            else
                plan.statusDate = *status;
            std::map<std::string, std::tuple<int, int, double>> progress;
            for (const QString& line : progressText.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                if (line.trimmed().isEmpty())
                    continue;
                const QStringList f = line.split(QLatin1Char(';'));
                const std::string id = f[0].trimmed().toStdString();
                const auto as = f.size() > 1 ? readDate(f[1]) : std::optional<int>(-1);
                const auto af = f.size() > 2 ? readDate(f[2]) : std::optional<int>(-1);
                bool ok = true;
                double pct = f.size() > 3 && !f[3].trimmed().isEmpty() ? QLocale().toDouble(f[3].trimmed(), &ok) : 0.0;
                if (!ok)
                    pct = f[3].trimmed().toDouble(&ok);
                const bool known = std::any_of(plan.tasks.begin(), plan.tasks.end(), [&id](const sc::Task& t) { return t.id == id; });
                if (!known || !as || !af || !ok || pct < 0.0 || pct > 100.0 || (*as >= 0 && *af >= 0 && *af < *as) || (*af >= 0 && *as < 0)) {
                    wrong->insert(progressField, tr("Riga \"%1\": codice; inizio effettivo; fine effettiva; % (date GG/MM/AAAA, fine non "
                                                    "prima dell'inizio).").arg(line.trimmed()));
                    break;
                }
                progress[id] = {*as, *af, *af >= 0 ? 100.0 : pct};
            }
            if (!wrong->contains(progressField))
                for (sc::Task& t : plan.tasks) {
                    const auto it = progress.find(t.id);
                    t.actualStart = it == progress.end() ? -1 : std::get<0>(it->second);
                    t.actualFinish = it == progress.end() ? -1 : std::get<1>(it->second);
                    t.progress = it == progress.end() ? 0.0 : std::get<2>(it->second) / 100.0;
                }
            if (wrong->isEmpty()) {
                if (plan.statusDate < 0 && std::any_of(plan.tasks.begin(), plan.tasks.end(), [](const sc::Task& t) { return t.actualStart >= 0; }))
                    wrong->insert(statusField, tr("Con l'avanzamento serve la data."));
                const sc::Result r = compute();
                if (!r.ok) {
                    QStringList errors;
                    for (const std::string& e : r.errors)
                        errors << qs(e);
                    wrong->insert(linksField, errors.join(QStringLiteral("; ")));
                }
            }
        }
    };

    const auto refreshResult = [&] {
        const sc::Result r = compute();
        if (!r.ok) {
            QStringList errors;
            for (const std::string& e : r.errors)
                errors << qs(e);
            dialog.setFieldText(resultNote, tr("Il piano non si calcola: %1.").arg(errors.join(QStringLiteral("; "))));
            dialog.setItems(resultList, {}, -1);
            return;
        }
        dialog.setFieldText(resultNote, tr("Inizio %1, fine %2: %3 giorni lavorativi, %4 giorni naturali e consecutivi, %5 uomini-giorno, "
                                           "picco di %6 operai.")
                                            .arg(qs(sc::formatDate(r.start)), qs(sc::formatDate(r.finish)))
                                            .arg(r.workingDays)
                                            .arg(r.calendarDays)
                                            .arg(QLocale().toString(r.manDays, 'f', 0))
                                            .arg(r.peakWorkers));
        QStringList lines;
        for (const std::string& w : r.warnings)
            lines << tr("avviso: %1").arg(qs(w));
        for (std::size_t i = 0; i < plan.tasks.size() && i < r.tasks.size(); ++i)
            lines << taskLine(plan.tasks[i], &r.tasks[i]);
        dialog.setItems(resultList, lines, -1);
    };

    int lastPage = 0;
    connect(&dialog, &FormDialog::currentPageChanged, &dialog, [&] {
        const int page = dialog.currentPage();
        if (lastPage == 3 && page != 3) {   // indietro senza controlli: si tiene quello che si legge
            QMap<int, QString> ignored;
            readPage(3, &ignored);
        }
        if (page == 2)
            refreshList();
        if (page == 3)
            syncTexts();
        if (page == 4)
            refreshResult();
        if (page == 1)
            dialog.setFieldText(ratesNote, tr("Archivio personale: %1 rese (si arricchisce con le lavorazioni finite).").arg(loadRates().size()));
        lastPage = page;
    });
    refreshList();
    tasksChanged = false;

    dialog.setSteps(
        [&] {
            const sc::Result r = compute();
            FormDialog::Summary out{{tr("Titolo"), title.isEmpty() ? tr("Da scrivere") : title},
                                    {tr("Redatto da"), author.isEmpty() ? tr("Da scrivere") : author},
                                    {tr("Inizio"), start.isEmpty() ? tr("Da scegliere") : start},
                                    {tr("Imprese"), plan.companies.empty() ? tr("Nessun limite di squadre") : QString::number(plan.companies.size())},
                                    {tr("Lavorazioni"), QString::number(plan.tasks.size())}};
            if (r.ok) {
                out.append({tr("Fine prevista"), qs(sc::formatDate(r.finish))});
                out.append({tr("Giorni lavorativi"), QString::number(r.workingDays)});
                out.append({tr("Uomini-giorno"), QLocale().toString(r.manDays, 'f', 0)});
                out.append({tr("Avvisi"), QString::number(r.warnings.size())});
            } else {
                out.append({tr("Calcolo"), tr("Da completare")});
            }
            return out;
        },
        [&](int page) {
            QMap<int, QString> wrong;
            readPage(page, &wrong);
            return wrong;
        });
    dialog.setButtonText(FormDialog::Ok, tr("Disegna il cronoprogramma"));
    dialog.setSize(1100, 680);
    if (dialog.exec() != QDialog::Accepted || !drawing)
        return;
    for (int page = 0; page < 4; ++page) {   // OK li ha già controllati: qui si rileggono in ordine
        QMap<int, QString> ignored;
        readPage(page, &ignored);
    }

    s.setValue(QStringLiteral("Cronoprogramma/redattore"), author.trimmed());
    if (!pricePath.trimmed().isEmpty())
        s.setValue(QStringLiteral("Cronoprogramma/prezzario"), QDir::fromNativeSeparators(pricePath.trimmed()));
    s.setValue(QStringLiteral("Cronoprogramma/costoOrario"), cost);
    s.setValue(QStringLiteral("Cronoprogramma/nuovoDisegno"), newDrawing);
    s.setValue(QStringLiteral("Cronoprogramma/csv"), csv);
    s.setValue(QStringLiteral("Cronoprogramma/pdf"), pdf);
    s.setValue(QStringLiteral("Cronoprogramma/rese"), rates);

    sc::Result result = compute();
    if (!result.ok)
        return;
    if (baseline) {
        sc::setBaseline(plan, result, today());
        result = compute();
    }
    QString csvPath, pdfPath;
    if (!drawing->filePath().isEmpty()) {
        const QFileInfo info(drawing->filePath());
        const QString base = info.dir().filePath(info.completeBaseName() + tr(" - cronoprogramma"));
        if (csv)
            csvPath = base + QStringLiteral(".csv");
        if (pdf)
            pdfPath = base + QStringLiteral(".pdf");
    }
    int ratesSaved = 0;
    const QString problems = applySchedule(plan, result, newDrawing, drawing.data(), csvPath, pdfPath, rates, &ratesSaved);
    QString text = tr("Cronoprogramma: fine dei lavori %1, %2 giorni lavorativi, %3 uomini-giorno")
                       .arg(qs(sc::formatDate(result.finish)))
                       .arg(result.workingDays)
                       .arg(QLocale().toString(result.manDays, 'f', 0));
    QStringList files;
    if (!csvPath.isEmpty())
        files << QDir::toNativeSeparators(csvPath);
    if (!pdfPath.isEmpty())
        files << QDir::toNativeSeparators(pdfPath);
    if (!files.isEmpty())
        text += tr("; file: %1").arg(files.join(QStringLiteral(", ")));
    if (ratesSaved > 0)
        text += tr("; %1 rese nell'archivio personale").arg(ratesSaved);
    if (!result.warnings.empty())
        text += tr("; %1 avvisi (nel riepilogo e nel CSV)").arg(result.warnings.size());
    if (!problems.isEmpty())
        text += tr(". Problemi: %1").arg(problems);
    print(text + QLatin1Char('.'));
}

} // namespace cartesio
