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

} // namespace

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
    // Rese per l'archivio personale: osservate nelle lavorazioni finite e scritte a mano.
    struct RateUpdate {
        QString description, unit, origin, task;
        double hours;
    };
    std::vector<RateUpdate> rateUpdates;
    if (updateRates) {
        for (const sc::ObservedRate& r : sc::observedRates(plan))
            rateUpdates.push_back({QString::fromStdString(r.description), QString::fromStdString(r.unit), QStringLiteral("cantiere"),
                                   QString::fromStdString(r.task), r.hoursPerUnit});
        for (const sc::Task& t : plan.tasks)
            for (const sc::WorkItem& it : t.items)
                if (it.source == sc::Source::Manual && it.hoursPerUnit > 0.0)
                    rateUpdates.push_back({QString::fromStdString(it.description), QString::fromStdString(it.unit), QStringLiteral("manuale"),
                                           QString::fromStdString(t.id), it.hoursPerUnit});
    }
    const std::string stored = QJsonDocument(planToJson(plan)).toJson(QJsonDocument::Compact).toStdString();
    const QString description = args.value(QStringLiteral("descrizione")).toString().left(300);
    const QString title = description.isEmpty() ? tr("Cronoprogramma proposto dall'assistente IA") : description;
    QPointer<DrawingWidget> source = d;

    const auto apply = [this, plan, result, stored, newDrawing, source, csv, pdf, rateUpdates]() -> QString {
        DrawingWidget* target = newDrawing || !source ? createDrawing(tr("Cronoprogramma")) : source.data();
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
        if (source && source.data() != target && source->document().schedule() != stored) {
            source->document().setSchedule(stored);
            source->document().checkpoint();
            source->notifyChanged();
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
        if (!rateUpdates.empty()) {
            QJsonObject rates = loadRates();
            for (const auto& u : rateUpdates)
                addRate(rates, u.description, u.unit, u.hours, u.origin, u.task);
            if (!saveRates(rates))
                problems << tr("archivio delle rese non scritto");
        }
        return problems.join(QStringLiteral("; "));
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

} // namespace cartesio
