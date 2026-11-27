// Strumenti fronte_quadro_* del connettore per l'assistente IA: il fronte quadro dallo schema unifilare.
//  - fronte_quadro_cataloghi: cataloghi in uso, famiglie (marche), voci per tipo, file mancanti, carpenterie;
//  - fronte_quadro_calcola: quadri, apparecchi riconosciuti con il blocco scelto, colonne, sbarre, vani, avvisi
//    (niente disegno, niente file);
//  - fronte_quadro_proponi: la stessa richiesta mostrata all'utente; disegno, distinta e IFC solo con OK.
// I calcoli e i file li fa CartesioCAD (runSwitchboardFront); l'assistente legge solo i risultati.
#include "app/MainWindow.h"

#include "app/FormDialog.h"
#include "core/Switchboard.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>

#include <cmath>
#include <map>
#include <memory>

namespace cartesio {

namespace {

constexpr int kSwitchboardProposalSeconds = 240;   // come le altre proposte: cartesio-mcp aspetta al massimo 5 minuti

QString toJson(const QJsonObject& o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }

double round1(double v) { return std::round(v * 10.0) / 10.0; }

QString mountingName(BoardMounting m)
{
    return m == BoardMounting::Wall ? QStringLiteral("parete") : m == BoardMounting::Box ? QStringLiteral("cassetta")
                                                                                        : QStringLiteral("pavimento");
}

QJsonObject busbarJson(const BusbarSpec& b)
{
    if (b.bars == 0)
        return {{QStringLiteral("configurazione"), QStringLiteral("oltre la tabella: sistema sbarre del costruttore")},
                {QStringLiteral("corrente_A"), round1(b.current)}};
    return {{QStringLiteral("configurazione"), QString::fromStdString(busbarText(b))},
            {QStringLiteral("corrente_A"), round1(b.current)},
            {QStringLiteral("portata_A"), round1(b.rating)},
            {QStringLiteral("portata_tabella_A"), round1(b.tableRating)},
            {QStringLiteral("fattore_temperatura"), std::round(b.factor * 100.0) / 100.0}};
}

QString blockCode(const std::string& block)
{
    QString code = QString::fromStdString(block);
    if (code.startsWith(QLatin1String("FQG_")))
        return code.mid(4);
    if (code.startsWith(QLatin1String("FQ_")))
        return code.mid(3);
    return code;
}

QJsonObject layoutJson(const BoardLayout& L)
{
    QJsonArray devices;
    int generic = 0, nearest = 0;
    for (const BoardDevice& d : L.devices) {
        const bool isGeneric = d.block.rfind("FQG_", 0) == 0;
        const bool isNearest = d.note.find("voce più vicina") != std::string::npos;
        generic += isGeneric ? 1 : 0;
        nearest += isNearest ? 1 : 0;
        QJsonObject o{{QStringLiteral("circuito"), QString::fromStdString(d.circuit)},
                      {QStringLiteral("descrizione"), QString::fromStdString(d.description)},
                      {QStringLiteral("tipo"), QString::fromLatin1(boardDeviceKindName(d.kind))},
                      {QStringLiteral("poli"), d.poles},
                      {QStringLiteral("corrente_A"), round1(d.rated)},
                      {QStringLiteral("differenziale"), d.residual}};
        if (!d.model.empty())
            o.insert(QStringLiteral("modello"), QString::fromStdString(d.model));
        if (d.modules > 0.0)
            o.insert(QStringLiteral("moduli"), round1(d.modules));
        if (d.width > 0.0)
            o.insert(QStringLiteral("ingombro_mm"), QJsonArray{round1(d.width), round1(d.height)});
        o.insert(QStringLiteral("blocco"),
                 QJsonObject{{QStringLiteral("voce"), blockCode(d.block)},
                             {QStringLiteral("famiglia"), isGeneric ? QStringLiteral("generico CartesioCAD")
                                                                    : QString::fromStdString(d.family)},
                             {QStringLiteral("generico"), isGeneric},
                             {QStringLiteral("voce_piu_vicina"), isNearest},
                             {QStringLiteral("riferimento"), QString::fromStdString(d.reference)}});
        if (!d.note.empty())
            o.insert(QStringLiteral("nota"), QString::fromStdString(d.note));
        devices.append(o);
    }
    QJsonArray columns;
    int n = 0;
    for (const BoardColumn& c : L.columns) {
        QJsonObject o{{QStringLiteral("n"), ++n},
                      {QStringLiteral("tipo"), c.kind == BoardColumn::Kind::Busbar ? QStringLiteral("sbarre")
                                               : c.kind == BoardColumn::Kind::Cable ? QStringLiteral("cavi")
                                                                                    : QStringLiteral("apparecchi")},
                      {QStringLiteral("larghezza_mm"), round1(c.width)},
                      {QStringLiteral("carpenteria"), c.enclosureFound ? QString::fromStdString(c.enclosure.id)
                                                                       : QStringLiteral("da scegliere")}};
        if (c.kind == BoardColumn::Kind::Busbar)
            o.insert(QStringLiteral("sbarre"), busbarJson(c.busbar));
        if (c.kind == BoardColumn::Kind::Cable)
            o.insert(QStringLiteral("cavi"), QJsonObject{{QStringLiteral("area_cm2"), round1(c.cableArea / 100.0)},
                                                         {QStringLiteral("riempimento_percento"), round1(c.cableFill * 100.0)},
                                                         {QStringLiteral("cavo_max_mm2"), round1(c.cableSection)}});
        if (c.kind == BoardColumn::Kind::Devices) {
            QJsonArray rows;
            for (const BoardSection& s : c.sections) {
                const char* kind = s.kind == BoardSection::Kind::Air          ? "aperto"
                                   : s.kind == BoardSection::Kind::MouldedCase ? "scatolati"
                                   : s.kind == BoardSection::Kind::Modular     ? "fila DIN"
                                   : s.kind == BoardSection::Kind::Terminals   ? "morsettiera"
                                   : s.kind == BoardSection::Kind::Reserve     ? "riserva"
                                                                               : "sbarre";
                QJsonArray ids;
                for (const int i : s.devices)
                    ids.append(QString::fromStdString(L.devices[static_cast<std::size_t>(i)].circuit));
                QJsonObject row{{QStringLiteral("tipo"), QString::fromLatin1(kind)}, {QStringLiteral("altezza_mm"), round1(s.height)}};
                if (!ids.isEmpty())
                    row.insert(QStringLiteral("apparecchi"), ids);
                rows.append(row);
            }
            o.insert(QStringLiteral("file"), rows);
        }
        columns.append(o);
    }
    QJsonArray warnings;
    for (const std::string& w : L.warnings)
        warnings.append(QString::fromStdString(w));
    const bool floor = L.mounting == BoardMounting::Floor;
    QJsonObject o{{QStringLiteral("quadro"), QString::fromStdString(L.board)},
                  {QStringLiteral("famiglia"), QString::fromStdString(L.family)},
                  {QStringLiteral("montaggio"), mountingName(L.mounting)},
                  {QStringLiteral("carpenteria"),
                   L.enclosureFound ? QJsonObject{{QStringLiteral("codice"), QString::fromStdString(L.enclosure.id)},
                                                  {QStringLiteral("riferimento"), QString::fromStdString(L.enclosure.reference)},
                                                  {QStringLiteral("colonne"), L.enclosureCount}}
                                    : QJsonObject{{QStringLiteral("codice"), QStringLiteral("da scegliere")}}},
                  {QStringLiteral("ingombro_mm"), QJsonObject{{QStringLiteral("larghezza"), round1(L.width)},
                                                              {QStringLiteral("altezza"), round1(floor ? 2100.0 : L.enclosure.height)},
                                                              {QStringLiteral("profondita"), round1(L.depth)}}},
                  {QStringLiteral("ip"), L.ip},
                  {QStringLiteral("forma"), QString::fromStdString(L.form)},
                  {QStringLiteral("corrente_arrivo_A"), round1(L.incomer)},
                  {QStringLiteral("moduli_DIN"), QJsonObject{{QStringLiteral("occupati"), round1(L.modules)},
                                                             {QStringLiteral("disponibili"), round1(L.modulesInstalled)}}},
                  {QStringLiteral("morsetti"), L.terminals},
                  {QStringLiteral("blocchi"), QJsonObject{{QStringLiteral("apparecchi"), devices.size()},
                                                          {QStringLiteral("generici"), generic},
                                                          {QStringLiteral("voce_piu_vicina"), nearest}}},
                  {QStringLiteral("colonne"), columns},
                  {QStringLiteral("apparecchi"), devices},
                  {QStringLiteral("avvisi"), warnings}};
    if (floor && L.incomer > 0.0)
        o.insert(QStringLiteral("sbarre_principali"), busbarJson(L.mainBusbar));
    return o;
}

// Legge l'intero file (cataloghi): vuoto se non c'è.
std::string readAll(const QString& path)
{
    QFile f(path);
    if (path.isEmpty() || !f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll().toStdString();
}

} // namespace

bool MainWindow::handleSwitchboardTool(const QString& tool, const QJsonObject& args, ClaudeLink::Reply& reply)
{
    if (!tool.startsWith(QLatin1String("fronte_quadro_")))
        return false;
    SwitchboardRequest r = savedSwitchboardRequest();

    if (tool == QLatin1String("fronte_quadro_cataloghi")) {
        QJsonObject out;
        const std::string devicesCsv = readAll(r.devices), enclosuresCsv = readAll(r.catalog);
        const QDir devicesDir = QFileInfo(r.devices).dir(), enclosuresDir = QFileInfo(r.catalog).dir();
        QJsonArray families;
        const auto declared = parseDeviceFamilies(devicesCsv);
        for (const DeviceFamily& f : declared) {
            QJsonArray words;
            for (const std::string& w : f.keywords)
                words.append(QString::fromStdString(w));
            families.append(QJsonObject{{QStringLiteral("nome"), QString::fromStdString(f.name)}, {QStringLiteral("parole"), words}});
        }
        std::map<QString, std::map<QString, int>> byFamily;   // famiglia -> tipo -> voci con il file presente
        int missing = 0;
        const auto kindName = [](const DeviceType& t) {
            switch (t.plate) {
            case DeviceType::Plate::Din: return QStringLiteral("piastra-modulare");
            case DeviceType::Plate::Blank: return QStringLiteral("piastra-cieca");
            case DeviceType::Plate::Busbar: return QStringLiteral("sbarre-verticali");
            case DeviceType::Plate::Accessory: return t.residual ? QStringLiteral("rele-differenziale") : QStringLiteral("accessorio");
            case DeviceType::Plate::Terminal: return QStringLiteral("morsettiera");
            default: break;
            }
            QString k = QString::fromLatin1(boardDeviceKindName(t.kind));
            return t.residual ? k + QStringLiteral(" con differenziale") : k;
        };
        for (const DeviceType& t : parseDeviceCatalog(devicesCsv)) {
            if (!t.blockFile.empty() && !QFileInfo::exists(devicesDir.filePath(QString::fromStdString(t.blockFile)))) {
                ++missing;
                continue;
            }
            ++byFamily[t.family.empty() ? QStringLiteral("(senza famiglia)") : QString::fromStdString(t.family)][kindName(t)];
        }
        QJsonObject voices;
        for (const auto& [fam, kinds] : byFamily) {
            QJsonObject k;
            for (const auto& [name, count] : kinds)
                k.insert(name, count);
            voices.insert(fam, k);
        }
        QJsonArray enclosures;
        int enclosuresMissing = 0;
        for (const EnclosureType& e : parseEnclosureCatalog(enclosuresCsv)) {
            const bool present = e.blockFile.empty() || QFileInfo::exists(enclosuresDir.filePath(QString::fromStdString(e.blockFile)));
            enclosuresMissing += present ? 0 : 1;
            enclosures.append(QJsonObject{{QStringLiteral("codice"), QString::fromStdString(e.id)},
                                          {QStringLiteral("montaggio"), mountingName(e.mounting)},
                                          {QStringLiteral("misure_mm"), QJsonArray{round1(e.width), round1(e.height), round1(e.depth)}},
                                          {QStringLiteral("ip"), e.ip},
                                          {QStringLiteral("famiglia"), QString::fromStdString(e.family)},
                                          {QStringLiteral("blocco"), e.blockFile.empty() ? QStringLiteral("generico")
                                                                     : present           ? QStringLiteral("presente")
                                                                                         : QStringLiteral("file assente")}});
        }
        out.insert(QStringLiteral("catalogo_apparecchi"), r.devices.isEmpty() ? QStringLiteral("nessuno") : QDir::toNativeSeparators(r.devices));
        out.insert(QStringLiteral("catalogo_carpenterie"), r.catalog.isEmpty() ? QStringLiteral("nessuno") : QDir::toNativeSeparators(r.catalog));
        out.insert(QStringLiteral("famiglie"), families);
        out.insert(QStringLiteral("marca_scelta"), r.family.isEmpty() ? QStringLiteral("automatica (dallo schema)") : r.family);
        out.insert(QStringLiteral("voci_per_famiglia"), voices);
        out.insert(QStringLiteral("voci_con_file_assente"), missing);
        out.insert(QStringLiteral("carpenterie"), enclosures);
        out.insert(QStringLiteral("carpenterie_con_file_assente"), enclosuresMissing);
        out.insert(QStringLiteral("blocchi_generici"), QStringLiteral("sempre disponibili per ogni tipo (valgono dove il catalogo non ha una voce esatta)"));
        out.insert(QStringLiteral("ultimo_schema"), r.pdf.isEmpty() ? QStringLiteral("nessuno") : QDir::toNativeSeparators(r.pdf));
        reply(true, toJson(out));
        return true;
    }

    if (tool != QLatin1String("fronte_quadro_calcola") && tool != QLatin1String("fronte_quadro_proponi")) {
        reply(false, tr("Strumento sconosciuto: %1.").arg(tool));
        return true;
    }

    // Parametri comuni (assenti = le scelte salvate dell'ultima finestra Fronte quadro).
    QString error;
    const auto fail = [&reply](const QString& why) {
        reply(false, why);
        return true;
    };
    if (args.contains(QStringLiteral("pdf"))) {
        const QString pdf = QDir::fromNativeSeparators(args.value(QStringLiteral("pdf")).toString().trimmed());
        const QFileInfo info(pdf);
        if (!info.isAbsolute() || info.suffix().compare(QLatin1String("pdf"), Qt::CaseInsensitive) != 0)
            return fail(tr("pdf: percorso completo di uno schema unifilare .pdf."));
        if (!info.isFile())
            return fail(tr("Il file %1 non esiste.").arg(QDir::toNativeSeparators(pdf)));
        if (info.size() > 200LL * 1024 * 1024)
            return fail(tr("Il PDF supera 200 MB."));
        r.pdf = info.absoluteFilePath();
    }
    if (r.pdf.isEmpty() || !QFileInfo::exists(r.pdf))
        return fail(tr("Nessuno schema: indicare pdf (percorso completo dello schema unifilare in PDF)."));
    r.boards = args.value(QStringLiteral("quadri")).toString().left(500);
    if (args.contains(QStringLiteral("famiglia"))) {
        r.family = args.value(QStringLiteral("famiglia")).toString().trimmed();
        if (r.family.compare(QLatin1String("automatica"), Qt::CaseInsensitive) == 0)
            r.family.clear();
        if (!r.family.isEmpty()) {
            QStringList names;
            for (const DeviceFamily& f : parseDeviceFamilies(readAll(r.devices)))
                names << QString::fromStdString(f.name);
            if (!names.contains(r.family))
                return fail(tr("famiglia %1 non dichiarata nel catalogo degli apparecchi (famiglie: %2; oppure automatica).")
                                .arg(r.family, names.isEmpty() ? tr("nessuna") : names.join(QStringLiteral(", "))));
        }
    }
    if (args.contains(QStringLiteral("ip"))) {
        const int ip = args.value(QStringLiteral("ip")).toInt(-1);
        if (ip < 0 || ip > 69)
            return fail(tr("ip: 0 (proposto dall'ambiente) oppure un grado da 20 a 69."));
        r.options.ip = ip;
    }
    if (args.contains(QStringLiteral("forma"))) {
        const QString form = args.value(QStringLiteral("forma")).toString().trimmed().toLower();
        if (!QStringList{QString(), QStringLiteral("1"), QStringLiteral("2a"), QStringLiteral("2b"), QStringLiteral("3a"),
                         QStringLiteral("3b"), QStringLiteral("4a"), QStringLiteral("4b")}.contains(form))
            return fail(tr("forma: 1, 2a, 2b, 3a, 3b, 4a, 4b (vuota = proposta dalla corrente)."));
        r.options.form = form.toStdString();
    }
    if (args.contains(QStringLiteral("riserva_percento"))) {
        const double v = args.value(QStringLiteral("riserva_percento")).toDouble(-1.0);
        if (!(v >= 0.0 && v <= 100.0))
            return fail(tr("riserva_percento: da 0 a 100."));
        r.options.reserve = v / 100.0;
    }
    const auto choice = [&args](const char* key, const QStringList& names, int current) {
        const QString v = args.value(QLatin1String(key)).toString();
        const int i = names.indexOf(v);
        return v.isEmpty() ? current : i;
    };
    const int environment = choice("ambiente", {QStringLiteral("locale_tecnico"), QStringLiteral("ordinario"),
                                                QStringLiteral("esterno"), QStringLiteral("lavaggio")},
                                   static_cast<int>(r.options.environment));
    const int mounting = choice("montaggio", {QStringLiteral("automatico"), QStringLiteral("parete"), QStringLiteral("pavimento"),
                                              QStringLiteral("cassetta")},
                                static_cast<int>(r.options.mounting));
    const int risers = choice("risalita", {QStringLiteral("automatica"), QStringLiteral("nessuna"), QStringLiteral("per_colonna"),
                                           QStringLiteral("unica")},
                              static_cast<int>(r.options.risers));
    if (environment < 0 || mounting < 0 || risers < 0)
        return fail(tr("ambiente, montaggio o risalita: valore non ammesso (vedi lo schema dello strumento)."));
    r.options.environment = static_cast<BoardEnvironment>(environment);
    r.options.mounting = static_cast<BoardMounting>(mounting);
    r.options.risers = static_cast<RiserMode>(risers);
    if (args.contains(QStringLiteral("vano_cavi_mm"))) {
        const double w = args.value(QStringLiteral("vano_cavi_mm")).toDouble(-1.0);
        if (!(w == 0.0 || (w >= 150.0 && w <= 1200.0)))
            return fail(tr("vano_cavi_mm: 0 (calcolato dai cavi) oppure da 150 a 1200."));
        r.options.riserWidth = w;
    }
    if (args.contains(QStringLiteral("sbarre_verticali")))
        r.options.busbars = args.value(QStringLiteral("sbarre_verticali")).toBool();
    if (args.contains(QStringLiteral("morsettiera")))
        r.options.terminals = args.value(QStringLiteral("morsettiera")).toBool();

    // Calcolo senza disegno e senza file: i quadri come li vedrebbe l'utente.
    SwitchboardRequest calc = r;
    calc.draw = false;
    calc.ifc.clear();
    calc.csv.clear();
    std::vector<BoardLayout> layouts;
    error = runSwitchboardFront(calc, &layouts);
    if (!error.isEmpty())
        return fail(error);

    if (tool == QLatin1String("fronte_quadro_calcola")) {
        QJsonArray boards;
        for (const BoardLayout& L : layouts)
            boards.append(layoutJson(L));
        reply(true, toJson({{QStringLiteral("schema"), QDir::toNativeSeparators(r.pdf)},
                            {QStringLiteral("quadri"), boards},
                            {QStringLiteral("nota"), QStringLiteral("Ingombri tipici e portate delle sbarre indicative: da confermare sul catalogo "
                                                                    "e sul sistema certificato del costruttore. Nessun disegno e nessun file: "
                                                                    "per disegnare usare fronte_quadro_proponi.")}}));
        return true;
    }

    // fronte_quadro_proponi: la richiesta mostrata all'utente, applicata solo con OK.
    if (claudeProposal_)
        return fail(tr("C'è già una proposta in attesa della scelta dell'utente."));
    const QString where = args.value(QStringLiteral("disegno")).toString(QStringLiteral("nuovo"));
    if (where != QLatin1String("nuovo") && where != QLatin1String("aperto"))
        return fail(tr("disegno: nuovo oppure aperto."));
    r.newDrawing = where == QLatin1String("nuovo") || !current();
    const QFileInfo info(r.pdf);
    const QString base = info.dir().filePath(info.completeBaseName() + tr(" - fronti quadri"));
    r.ifc = args.value(QStringLiteral("ifc")).toBool(true) ? base + QStringLiteral(".ifc") : QString();
    r.csv = args.value(QStringLiteral("distinta")).toBool(true) ? base + QStringLiteral(".csv") : QString();
    r.draw = true;
    const QString description = args.value(QStringLiteral("descrizione")).toString().left(300);
    const QString title = description.isEmpty() ? tr("Fronte quadro proposto dall'assistente IA") : description;
    QStringList lines;
    for (const BoardLayout& L : layouts) {
        int generic = 0, nearest = 0;
        for (const BoardDevice& d : L.devices) {
            generic += d.block.rfind("FQG_", 0) == 0 ? 1 : 0;
            nearest += d.note.find("voce più vicina") != std::string::npos ? 1 : 0;
        }
        lines << tr("%1: %2, %3 x %4 x %5 mm, IP%6, forma %7, %8 apparecchi (%9 con blocco generico, %10 con la voce più vicina)%11")
                     .arg(QString::fromStdString(L.board), L.enclosureFound ? QString::fromStdString(L.enclosure.id) : tr("carpenteria da scegliere"))
                     .arg(L.width, 0, 'f', 0)
                     .arg(L.mounting == BoardMounting::Floor ? 2100.0 : L.enclosure.height, 0, 'f', 0)
                     .arg(L.depth, 0, 'f', 0)
                     .arg(L.ip)
                     .arg(QString::fromStdString(L.form))
                     .arg(L.devices.size())
                     .arg(generic)
                     .arg(nearest)
                     .arg(L.family.empty() ? QString() : tr(", famiglia %1").arg(QString::fromStdString(L.family)));
        for (const std::string& w : L.warnings)
            lines << tr("   avviso: %1").arg(QString::fromStdString(w));
    }
    const auto apply = [this, r]() { return runSwitchboardFront(r); };
    const auto done = [r, layouts](const QString& failure) {
        if (!failure.isEmpty())
            return tr("Non applicata: %1").arg(failure);
        QStringList files;
        if (!r.csv.isEmpty())
            files << QDir::toNativeSeparators(r.csv);
        if (!r.ifc.isEmpty())
            files << QDir::toNativeSeparators(r.ifc);
        return tr("L'utente ha applicato la proposta: %1 quadri disegnati %2 (Ctrl+Z annulla)%3.")
            .arg(layouts.size())
            .arg(r.newDrawing ? tr("in un disegno nuovo") : tr("nel disegno aperto"))
            .arg(files.isEmpty() ? QString() : tr("; file: %1").arg(files.join(QStringLiteral(", "))));
    };
    if (claudeAutoApprove_) {   // solo negli script di prova (-ASSISTENTEATTIVA AUTO)
        const QString failure = apply();
        print(tr("Assistente IA (prova, applicata senza conferma): %1").arg(title));
        reply(failure.isEmpty(), done(failure));
        return true;
    }
    auto* dialog = new FormDialog(tr("Fronte quadro proposto dall'assistente IA"), FormDialog::Ok | FormDialog::Cancel, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->group(title);
    dialog->note(tr("Schema: %1. Con OK si disegnano i fronti %2%3. Ingombri tipici e portate indicative da confermare "
                    "sul catalogo del costruttore; il disegno si annulla con Ctrl+Z.")
                     .arg(QDir::toNativeSeparators(r.pdf), r.newDrawing ? tr("in un disegno nuovo") : tr("nel disegno aperto"),
                          r.csv.isEmpty() && r.ifc.isEmpty() ? QString()
                                                             : tr(" e si scrivono accanto al PDF %1").arg(
                                                                   QStringList{r.csv.isEmpty() ? QString() : tr("la distinta CSV"),
                                                                               r.ifc.isEmpty() ? QString() : tr("il file IFC")}
                                                                       .filter(QRegularExpression(QStringLiteral(".")))
                                                                       .join(tr(" e ")))));
    dialog->list(lines, 0, [](int) {});
    dialog->setSize(680, 460);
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
        const QString failure = apply();
        if (failure.isEmpty())
            print(tr("Assistente IA: applicata \"%1\" (Ctrl+Z per annullarla).").arg(title));
        answer(failure.isEmpty(), done(failure));
    });
    connect(dialog, &QDialog::rejected, this, [answer] { answer(false, tr("L'utente ha rifiutato la proposta: nessun disegno e nessun file.")); });
    QTimer::singleShot(kSwitchboardProposalSeconds * 1000, dialog, [dialog, answer] {
        answer(false, tr("Nessuna risposta dall'utente entro %1 minuti: proposta ritirata, nessun disegno.").arg(kSwitchboardProposalSeconds / 60));
        dialog->close();
    });
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
    QApplication::alert(this);
    return true;
}

} // namespace cartesio
