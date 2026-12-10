// Parte della finestra principale per lo scambio con altri programmi: disegni da PDF (IMPORTAPDF, -IMPORTAPDF) e
// esportazione SVG della vista, delle estensioni o di un layout (ESPORTASVG, -ESPORTASVG).
#include "app/MainWindow.h"

#include "app/CadView.h"
#include "app/DrawingWidget.h"
#include "app/FormDialog.h"
#include "app/PdfGeometry.h"
#include "app/PlotEngine.h"
#include "core/PdfImport.h"
#include "core/commands/PlaceCommand.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QSettings>

namespace cartesio {

namespace {

QSettings store()
{
    return QSettings(QStringLiteral("CartesioCAD"), QStringLiteral("CartesioCAD"));
}

bool yes(const QString& v)
{
    const QString t = v.trimmed().toUpper();
    return t == QLatin1String("SI") || t == QLatin1String("SÌ") || t == QLatin1String("S") || t == QLatin1String("Y")
           || t == QLatin1String("YES") || t == QLatin1String("1") || t == QLatin1String("ON");
}

// Chiave=valore separati da spazi, con le virgolette per i valori che hanno spazi.
QList<QPair<QString, QString>> keyValues(const QString& line)
{
    QList<QPair<QString, QString>> out;
    QString current;
    bool quoted = false;
    const auto flush = [&] {
        const QString token = current.trimmed();
        current.clear();
        if (token.isEmpty())
            return;
        const qsizetype eq = token.indexOf(QLatin1Char('='));
        out.append({(eq < 0 ? token : token.left(eq)).trimmed().toUpper(), eq < 0 ? QString() : token.mid(eq + 1).trimmed()});
    };
    for (const QChar c : line) {
        if (c == QLatin1Char('"'))
            quoted = !quoted;
        else if (c.isSpace() && !quoted)
            flush();
        else
            current += c;
    }
    flush();
    return out;
}

// Millimetri per unità del disegno secondo $INSUNITS (senza unità: millimetri).
double unitMmOf(const Document& doc)
{
    switch (doc.insUnits()) {
    case 1: return 25.4;
    case 2: return 304.8;
    case 5: return 10.0;
    case 6: return 1000.0;
    default: return 1.0;
    }
}

struct PdfRequest {
    QString file;
    int page = 1;
    double ratio = 100.0;    // scala del PDF 1:ratio
    double unitMm = 1.0;     // millimetri per unità del disegno
    PdfImportOptions options;
    bool calibrate = false;
    bool pick = false;
};

void loadRequest(PdfRequest& r)
{
    QSettings s = store();
    s.beginGroup(QStringLiteral("ImportaPdf"));
    r.ratio = s.value(QStringLiteral("scala"), 100.0).toDouble();
    r.options.layers = s.value(QStringLiteral("layerUnico"), false).toBool() ? PdfLayers::Single : PdfLayers::ByColor;
    r.options.layerName = s.value(QStringLiteral("layer"), QStringLiteral("PDF")).toString().toStdString();
    r.options.splines = s.value(QStringLiteral("spline"), true).toBool();
    r.options.fills = static_cast<PdfFills>(std::clamp(s.value(QStringLiteral("riempimenti"), 1).toInt(), 0, 2));
    r.options.texts = s.value(QStringLiteral("testi"), true).toBool();
    r.options.lineweights = s.value(QStringLiteral("spessori"), true).toBool();
    r.calibrate = s.value(QStringLiteral("calibra"), false).toBool();
    r.pick = s.value(QStringLiteral("indica"), true).toBool();
}

void saveRequest(const PdfRequest& r)
{
    QSettings s = store();
    s.beginGroup(QStringLiteral("ImportaPdf"));
    s.setValue(QStringLiteral("scala"), r.ratio);
    s.setValue(QStringLiteral("layerUnico"), r.options.layers == PdfLayers::Single);
    s.setValue(QStringLiteral("layer"), QString::fromStdString(r.options.layerName));
    s.setValue(QStringLiteral("spline"), r.options.splines);
    s.setValue(QStringLiteral("riempimenti"), static_cast<int>(r.options.fills));
    s.setValue(QStringLiteral("testi"), r.options.texts);
    s.setValue(QStringLiteral("spessori"), r.options.lineweights);
    s.setValue(QStringLiteral("calibra"), r.calibrate);
    s.setValue(QStringLiteral("indica"), r.pick);
    s.setValue(QStringLiteral("cartella"), QFileInfo(r.file).path());
}

struct PdfOutcome {
    std::vector<EntityId> ids;
    QStringList messages;
};

// Legge la pagina, la converte e la aggiunge al disegno in un solo passo annullabile.
bool importPdfPage(DrawingWidget& d, PdfRequest r, PdfOutcome& out, QString* error)
{
    const auto fail = [error](const QString& message) {
        if (error)
            *error = message;
        return false;
    };
    const PdfReadLimits limits;
    const QFileInfo info(r.file);
    if (!info.isFile())
        return fail(QObject::tr("Il file %1 non esiste.").arg(QDir::toNativeSeparators(r.file)));
    if (static_cast<std::size_t>(info.size()) > limits.maxBytes)
        return fail(QObject::tr("Il file è troppo grande (oltre %1 MB).").arg(limits.maxBytes / (1024 * 1024)));
    QFile file(r.file);
    if (!file.open(QIODevice::ReadOnly))
        return fail(QObject::tr("Impossibile aprire %1.").arg(QDir::toNativeSeparators(r.file)));
    const QByteArray bytes = file.readAll();
    const std::string data(bytes.constData(), static_cast<std::size_t>(bytes.size()));

    PdfPage page;
    std::string message;
    if (!readPdfPage(data, r.page, page, &message, limits))
        return fail(QString::fromStdString(message));
    r.options.scale = pdfScaleFactor(r.ratio, r.unitMm);
    if (!(r.options.scale > 0.0))
        return fail(QObject::tr("Scala non valida."));
    PdfConversion conversion = convertPdfPage(page, r.options);
    const PdfImportStats stats = conversion.stats;
    if (conversion.entities.empty()) {
        return fail(page.images > 0 ? QObject::tr("La pagina contiene solo immagini (forse è una scansione): niente da "
                                                  "importare come linee.")
                                    : QObject::tr("La pagina non contiene disegni vettoriali."));
    }
    out.ids = addPdfConversion(d.document(), std::move(conversion), -1);
    d.notifyChanged();

    out.messages << QObject::tr("Pagina %1 di %2 importata: %3.")
                        .arg(r.page)
                        .arg(info.fileName(), QString::fromStdString(pdfImportSummary(stats)));
    if (stats.truncated)
        out.messages << QObject::tr("La lettura si è fermata (%1): importata solo una parte della pagina.")
                            .arg(page.note.empty() ? QObject::tr("troppi oggetti") : QString::fromStdString(page.note));
    if (stats.images > 0)
        out.messages << QObject::tr("%1 immagini della pagina non sono state importate.").arg(stats.images);
    if (stats.whiteSkipped > 0)
        out.messages << QObject::tr("%1 riempimenti bianchi (sfondi e mascherature) tralasciati.").arg(stats.whiteSkipped);
    return true;
}

} // namespace

void MainWindow::importPdfDialog()
{
    DrawingWidget* d = current();
    if (!d)
        return;
    if (!pdfGeometrySupport()) {
        QMessageBox::information(this, tr("Disegno da PDF"),
                                 tr("Questa versione di CartesioCAD è compilata senza Poppler: i disegni PDF non si "
                                    "possono importare."));
        return;
    }
    PdfRequest r;
    loadRequest(r);
    r.unitMm = unitMmOf(d->document());
    QString path = store().value(QStringLiteral("ImportaPdf/cartella")).toString();
    QString scale = QStringLiteral("1:%1").arg(r.ratio);
    QString layer = QString::fromStdString(r.options.layerName);
    int pageNumber = 1;
    double x = 0.0, y = 0.0;

    FormDialog dialog(tr("Disegno da PDF"), FormDialog::Ok | FormDialog::Cancel, this);
    dialog.group(tr("File"));
    dialog.path(tr("PDF:"), path, FormDialog::OpenFile, tr("pianta, schema o tavola in PDF"), tr("PDF (*.pdf)"));
    dialog.integer(tr("Pagina:"), 1, 100000, pageNumber);
    dialog.group(tr("Scala"));
    dialog.text(tr("Scala del PDF:"), scale, tr("es. 1:100"));
    dialog.choice(tr("Unità del disegno:"),
                  {{tr("Millimetri"), 1.0}, {tr("Centimetri"), 10.0}, {tr("Metri"), 1000.0}, {tr("Pollici"), 25.4}},
                  r.unitMm, [&r](const QVariant& v) { r.unitMm = v.toDouble(); });
    dialog.check(tr("Poi calibra: indica due punti e scrivi la distanza vera"), r.calibrate);
    dialog.group(tr("Posizione dell'angolo in basso a sinistra della pagina"));
    dialog.check(tr("Indicala nel disegno dopo l'importazione"), r.pick);
    dialog.number(tr("X:"), -1e12, 1e12, 4, x);
    dialog.number(tr("Y:"), -1e12, 1e12, 4, y);
    dialog.group(tr("Oggetti"));
    dialog.choice(tr("Layer:"), {{tr("Un layer per colore"), 0}, {tr("Un solo layer"), 1}},
                  r.options.layers == PdfLayers::Single ? 1 : 0,
                  [&r](const QVariant& v) { r.options.layers = v.toInt() == 1 ? PdfLayers::Single : PdfLayers::ByColor; });
    dialog.text(tr("Nome del layer (o prefisso):"), layer);
    dialog.choice(tr("Curve:"), {{tr("Spline"), true}, {tr("Polilinee"), false}}, r.options.splines,
                  [&r](const QVariant& v) { r.options.splines = v.toBool(); });
    dialog.choice(tr("Aree piene:"),
                  {{tr("Solo il contorno"), 1}, {tr("Tratteggi pieni"), 2}, {tr("Ignora"), 0}},
                  static_cast<int>(r.options.fills),
                  [&r](const QVariant& v) { r.options.fills = static_cast<PdfFills>(v.toInt()); });
    dialog.check(tr("Testi"), r.options.texts);
    dialog.check(tr("Spessori di linea del PDF"), r.options.lineweights);
    dialog.note(tr("Si importano linee, curve, aree e testi della pagina; le immagini no. Archi e cerchi tornano "
                   "archi e cerchi, i tratti che si toccano diventano polilinee."));
    dialog.setSize(560, 720);
    if (dialog.exec() != QDialog::Accepted)
        return;

    r.file = QDir::fromNativeSeparators(path.trimmed());
    r.page = pageNumber;
    r.ratio = parsePdfScaleRatio(scale.toStdString());
    r.options.layerName = layer.trimmed().isEmpty() ? std::string("PDF") : layer.trimmed().toStdString();
    r.options.insertion = {x, y};
    if (r.ratio <= 0.0) {
        QMessageBox::warning(this, tr("Disegno da PDF"), tr("Scala \"%1\" non valida: scrivi ad esempio 1:100.").arg(scale));
        return;
    }
    saveRequest(r);

    PdfOutcome out;
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = importPdfPage(*d, r, out, &error);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::warning(this, tr("Disegno da PDF"), error);
        return;
    }
    for (const QString& m : out.messages)
        print(m);
    d->view()->zoomExtents();
    if (r.calibrate || r.pick)
        d->startCommand(makePlaceImportedCommand(out.ids, r.options.insertion, r.calibrate, r.pick),
                        QStringLiteral("IMPORTAPDF"));
}

bool MainWindow::importPdfFromOptions(DrawingWidget* d, const QString& line, QString* error)
{
    const auto fail = [error](const QString& message) {
        if (error)
            *error = message;
        return false;
    };
    PdfRequest r;
    r.unitMm = unitMmOf(d->document());
    for (const auto& [key, value] : keyValues(line)) {
        const QString v = value.toUpper();
        if (key == QLatin1String("FILE")) {
            r.file = value;
        } else if (key == QLatin1String("PAGINA") || key == QLatin1String("PAGE")) {
            r.page = value.toInt();
        } else if (key == QLatin1String("SCALA") || key == QLatin1String("SCALE")) {
            r.ratio = parsePdfScaleRatio(value.toStdString());
            if (r.ratio <= 0.0)
                return fail(tr("scala \"%1\" non valida (es. 1:100).").arg(value));
        } else if (key == QLatin1String("UNITA") || key == QLatin1String("UNITS")) {
            r.unitMm = v == QLatin1String("CM") ? 10.0 : v == QLatin1String("M") ? 1000.0 : v == QLatin1String("POLLICI") || v == QLatin1String("IN") ? 25.4 : 1.0;
        } else if (key == QLatin1String("FATTORE") || key == QLatin1String("FACTOR")) {
            // Unità di disegno per punto tipografico, diretto (prove e casi particolari).
            const double f = value.toDouble();
            if (!(f > 0.0))
                return fail(tr("FATTORE vuole un numero positivo."));
            r.ratio = f * 72.0 / 25.4;
            r.unitMm = 1.0;
        } else if (key == QLatin1String("PUNTO") || key == QLatin1String("POINT")) {
            const QStringList n = value.split(QLatin1Char(','));
            if (n.size() != 2)
                return fail(tr("PUNTO vuole x,y."));
            r.options.insertion = {n[0].toDouble(), n[1].toDouble()};
        } else if (key == QLatin1String("LAYER")) {
            if (v == QLatin1String("COLORE"))
                r.options.layers = PdfLayers::ByColor;
            else {
                r.options.layers = PdfLayers::Single;
                if (v != QLatin1String("UNICO"))
                    r.options.layerName = value.toStdString();
            }
        } else if (key == QLatin1String("CURVE")) {
            r.options.splines = !v.startsWith(QLatin1String("POL"));
        } else if (key == QLatin1String("RIEMPIMENTI") || key == QLatin1String("FILLS")) {
            r.options.fills = v.startsWith(QLatin1String("PIEN")) || yes(v) ? PdfFills::Solid
                              : v.startsWith(QLatin1String("IGN")) || v == QLatin1String("NO") ? PdfFills::Ignore
                                                                                              : PdfFills::Outline;
        } else if (key == QLatin1String("TESTI") || key == QLatin1String("TEXTS")) {
            r.options.texts = yes(value);
        } else if (key == QLatin1String("SPESSORI") || key == QLatin1String("LINEWEIGHTS")) {
            r.options.lineweights = yes(value);
        } else if (key == QLatin1String("UNISCI") || key == QLatin1String("JOIN")) {
            r.options.join = yes(value);
        } else {
            return fail(tr("opzione \"%1\" sconosciuta.").arg(key));
        }
    }
    if (r.file.isEmpty())
        return fail(tr("manca FILE=disegno.pdf."));
    PdfOutcome out;
    if (!importPdfPage(*d, r, out, error))
        return false;
    for (const QString& m : out.messages)
        print(m);
    return true;
}

// ------------------------------------------------------------------ SVG

namespace {

struct SvgRequest {
    int space = 0;
    PlotType area = PlotType::Extents;
    double paper = 1.0, drawing = 1.0;   // scala carta:disegno (mm per unità × drawing / paper)
    bool textAsPaths = false;
};

// Foglio su misura: l'area scelta alla scala scelta, senza margini. Per i layout il foglio del layout.
std::optional<PlotJob> svgJob(const DrawingWidget& d, const SvgRequest& r, QString* error)
{
    PlotJob job = plotJobFor(d, r.space);
    PlotSettings& s = job.settings;
    s.marginLeft = s.marginBottom = s.marginRight = s.marginTop = 0.0;
    s.plotOrigin = {};
    s.device = kSvgDevice;
    if (r.area == PlotType::Layout && r.space != 0) {
        s.plotType = PlotType::Layout;
        return job;   // il foglio del layout con la sua scala
    }
    s.plotType = r.area == PlotType::Display ? PlotType::Display : PlotType::Extents;
    s.paperUnits = 1;
    s.customPaper = r.paper;
    s.customDrawing = r.drawing;
    s.standardScaleType = 0;
    s.setFlag(kPlotUseStandardScale, false);
    s.setFlag(kPlotCentered, true);
    s.rotation = 0;
    const auto area = plotArea(d, s, r.space, error);
    if (!area)
        return std::nullopt;
    const double k = r.paper / r.drawing;
    const double w = std::max(1.0, area->width() * k), h = std::max(1.0, area->height() * k);
    s.paperWidth = w;
    s.paperHeight = h;
    s.mediaName.clear();
    return job;
}

QString defaultSvgPath(const DrawingWidget& d)
{
    const QString base = d.filePath().isEmpty() ? QDir::homePath() + QStringLiteral("/") + d.displayName() : d.filePath();
    return QFileInfo(base).path() + QStringLiteral("/") + QFileInfo(base).completeBaseName() + QStringLiteral(".svg");
}

} // namespace

void MainWindow::exportSvgDialog()
{
    DrawingWidget* d = current();
    if (!d)
        return;
    SvgRequest r;
    r.space = d->shownSpace();
    int area = r.space != 0 ? 2 : 1;
    QString scale = QStringLiteral("1:1");
    FormDialog dialog(tr("Esporta SVG"), FormDialog::Ok | FormDialog::Cancel, this);
    dialog.group(r.space != 0 ? tr("Layout mostrato") : tr("Modello"));
    QList<QPair<QString, QVariant>> areas = {{tr("Vista attuale"), 0}, {tr("Estensioni del disegno"), 1}};
    if (r.space != 0)
        areas.append({tr("Foglio del layout"), 2});
    dialog.choice(tr("Cosa esportare:"), areas, area, [&area](const QVariant& v) { area = v.toInt(); });
    dialog.text(tr("Scala (foglio : disegno):"), scale, tr("1:1, 1:100..."));
    dialog.choice(tr("Testi:"), {{tr("Testo modificabile (con il nome del font)"), false}, {tr("Contorni dei caratteri"), true}},
                  r.textAsPaths, [&r](const QVariant& v) { r.textAsPaths = v.toBool(); });
    dialog.note(tr("Colori, spessori, tipi di linea e tratteggi come nella stampa, con la tabella stili del disegno. "
                   "Il foglio dell'SVG è largo quanto l'area scelta, alla scala scelta."));
    dialog.setSize(520, 300);
    if (dialog.exec() != QDialog::Accepted)
        return;
    r.area = area == 0 ? PlotType::Display : area == 1 ? PlotType::Extents : PlotType::Layout;
    const double ratio = parsePdfScaleRatio(scale.toStdString());
    if (ratio <= 0.0) {
        QMessageBox::warning(this, tr("Esporta SVG"), tr("Scala \"%1\" non valida: scrivi ad esempio 1:100.").arg(scale));
        return;
    }
    r.paper = 1.0;
    r.drawing = ratio;
    const QString path = QFileDialog::getSaveFileName(this, tr("Esporta SVG"), defaultSvgPath(*d),
                                                      tr("Immagine vettoriale SVG (*.svg)"));
    if (path.isEmpty())
        return;
    d->refreshBlockCounts();   // tabelle del conteggio dei blocchi aggiornate, come per la stampa
    QString error;
    const std::optional<PlotJob> job = svgJob(*d, r, &error);
    if (!job || !plotJobToSvg(*d, path, *job, r.textAsPaths, &error)) {
        QMessageBox::warning(this, tr("Esporta SVG"), error.isEmpty() ? tr("Esportazione non riuscita.") : error);
        return;
    }
    print(tr("SVG salvato: %1").arg(QDir::toNativeSeparators(path)));
}

bool MainWindow::exportSvgFromOptions(DrawingWidget* d, const QString& line, QString* error)
{
    const auto fail = [error](const QString& message) {
        if (error)
            *error = message;
        return false;
    };
    SvgRequest r;
    r.space = d->shownSpace();
    r.area = r.space != 0 ? PlotType::Layout : PlotType::Extents;
    QString file;
    for (const auto& [key, value] : keyValues(line)) {
        const QString v = value.toUpper();
        if (key == QLatin1String("FILE")) {
            file = value;
        } else if (key == QLatin1String("AREA")) {
            if (v == QLatin1String("SCHERMO") || v == QLatin1String("VISTA"))
                r.area = PlotType::Display;
            else if (v == QLatin1String("ESTENSIONI"))
                r.area = PlotType::Extents;
            else if (v == QLatin1String("LAYOUT") || v == QLatin1String("FOGLIO"))
                r.area = PlotType::Layout;
            else
                return fail(tr("area \"%1\" sconosciuta (SCHERMO, ESTENSIONI, LAYOUT).").arg(value));
        } else if (key == QLatin1String("SCALA") || key == QLatin1String("SCALE")) {
            const double ratio = parsePdfScaleRatio(value.toStdString());
            if (ratio <= 0.0)
                return fail(tr("scala \"%1\" non valida (es. 1:100).").arg(value));
            r.paper = 1.0;
            r.drawing = ratio;
        } else if (key == QLatin1String("TESTI") || key == QLatin1String("TEXTS")) {
            r.textAsPaths = v.startsWith(QLatin1String("CONT")) || v == QLatin1String("PATHS");
        } else {
            return fail(tr("opzione \"%1\" sconosciuta.").arg(key));
        }
    }
    if (file.isEmpty())
        return fail(tr("manca FILE=uscita.svg."));
    if (r.space == 0 && r.area == PlotType::Layout)
        r.area = PlotType::Extents;
    d->refreshBlockCounts();
    QString message;
    const auto job = svgJob(*d, r, &message);
    if (!job || !plotJobToSvg(*d, file, *job, r.textAsPaths, &message))
        return fail(message.isEmpty() ? tr("esportazione non riuscita.") : message);
    print(tr("SVG salvato: %1").arg(QDir::toNativeSeparators(file)));
    return true;
}

} // namespace cartesio
