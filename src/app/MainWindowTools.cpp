// Strumenti sui file aperti:
//  - BLOCCOSUFILE (core/commands/ToolCommands.cpp) prepara il disegno nuovo, qui lo si scrive in DXF o DWG come il
//    salvataggio normale (il DWG passa da un DXF 2000 temporaneo e dal convertitore);
//  - SALVATUTTO salva i disegni aperti modificati, CHIUDITUTTO li chiude tutti chiedendo per quelli modificati come
//    CHIUDI (negli script: CHIUDITUTTO S|N, la risposta vale per tutti).
#include "app/MainWindow.h"

#include "app/DrawingWidget.h"
#include "app/DwgConverter.h"
#include "app/ExternalRefs.h"
#include "app/QmlUi.h"
#include "core/io/Dxf.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QPointer>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <filesystem>

namespace cartesio {

namespace {

bool isDwgFile(const QString& path) { return path.endsWith(QStringLiteral(".dwg"), Qt::CaseInsensitive); }

// Scrive un disegno che non è aperto in una scheda (DXF nella versione indicata, DWG tramite il convertitore).
bool writeDrawingFile(const Document& doc, const QString& path, DxfVersion version, QString* error)
{
    QTemporaryDir temp;
    QString dxfPath = path;
    if (isDwgFile(path)) {
        if (!DwgConverter::available()) {
            *error = QObject::tr("Il supporto DWG non è disponibile: salvare in DXF o installarlo (Opzioni).");
            return false;
        }
        if (!temp.isValid()) {
            *error = QObject::tr("Impossibile creare una cartella temporanea.");
            return false;
        }
        dxfPath = temp.filePath(QStringLiteral("da_convertire.dxf"));
        version = DxfVersion::R2000ForDwg;
    }
    std::string failure;
    if (!writeDxf(doc, std::filesystem::path(dxfPath.toStdU16String()), &failure, nullptr, version)) {
        *error = QString::fromStdString(failure);
        return false;
    }
    if (isDwgFile(path)) {
        QString conversionError;
        if (!DwgConverter::dxfToDwg(dxfPath, path, &conversionError)) {
            *error = QObject::tr("Conversione in DWG non riuscita.\n%1").arg(conversionError);
            return false;
        }
    }
    return true;
}

} // namespace

QString MainWindow::saveExtractedDrawing(Document& doc, QString path)
{
    DrawingWidget* from = current();
    const QString folder = from && !from->filePath().isEmpty()
                               ? QFileInfo(from->filePath()).absolutePath()
                               : QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    DxfVersion version = DxfVersion::R2000;
    if (path.isEmpty()) {
        if (scriptRunning_)
            return tr("BLOCCOSUFILE: negli script va scritto il nome del file.");
        const QString dxf2000 = tr("Disegno DXF 2000 (*.dxf)");
        const QString dxf12 = tr("Disegno DXF R12 - massima compatibilità (*.dxf)");
        const QString dwg = tr("Disegno DWG (*.dwg)");
        QString filter = dxf2000;
        path = QFileDialog::getSaveFileName(this, tr("Salva blocco o oggetti in un file"), folder,
                                            dxf2000 + QStringLiteral(";;") + dxf12 + QStringLiteral(";;") + dwg, &filter);
        if (path.isEmpty())
            return tr("Nessun file salvato.");
        if (filter == dxf12)
            version = DxfVersion::R12;
        if (!path.endsWith(QStringLiteral(".dxf"), Qt::CaseInsensitive) && !isDwgFile(path))
            path += filter == dwg ? QStringLiteral(".dwg") : QStringLiteral(".dxf");
    } else {
        if (QFileInfo(path).isRelative())
            path = QDir(folder).filePath(path);
        if (!path.endsWith(QStringLiteral(".dxf"), Qt::CaseInsensitive) && !isDwgFile(path))
            path += QStringLiteral(".dxf");
    }
    // Non si scrive sopra un disegno aperto: le sue modifiche andrebbero perse alla prossima salvata.
    for (int i = 1; i < stack_->count(); ++i)
        if (auto* d = qobject_cast<DrawingWidget*>(stack_->widget(i));
            d && !d->filePath().isEmpty() && QFileInfo(d->filePath()) == QFileInfo(path))
            return tr("%1 è aperto in CartesioCAD: scegliere un altro file.").arg(QDir::toNativeSeparators(path));
    // Percorsi relativi di immagini e riferimenti esterni: validi anche dalla cartella nuova.
    rebaseRelativeRefs(doc, QString::fromStdString(doc.filePath()), QFileInfo(path).absoluteFilePath());
    QString error;
    if (!writeDrawingFile(doc, path, version, &error))
        return tr("Salvataggio non riuscito: %1").arg(error);
    const auto count = doc.entities().size();
    return tr("Salvato: %1 (%2 %3).").arg(QDir::toNativeSeparators(path)).arg(count).arg(count == 1 ? tr("oggetto") : tr("oggetti"));
}

void MainWindow::saveAllDrawings()
{
    int saved = 0;
    int unchanged = 0;
    std::vector<QPointer<DrawingWidget>> drawings;
    for (int i = 1; i < stack_->count(); ++i)
        if (auto* d = qobject_cast<DrawingWidget*>(stack_->widget(i)); d && !d->isBlockEditor())
            drawings.emplace_back(d);
    for (const auto& d : drawings) {
        if (!d)
            continue;
        if (!d->isModified()) {
            ++unchanged;
            continue;
        }
        fileTabs_->setCurrentIndex(stack_->indexOf(d));
        if (saveDrawing(d, d->filePath().isEmpty()))
            ++saved;
        else
            print(tr("SALVATUTTO: %1 non salvato.").arg(d->displayName()));
    }
    print((saved == 1 ? tr("SALVATUTTO: 1 disegno salvato, %2 senza modifiche.") : tr("SALVATUTTO: %1 disegni salvati, %2 senza modifiche.").arg(saved)).arg(unchanged));
}

bool MainWindow::closeAllDrawings()
{
    std::vector<QPointer<DrawingWidget>> drawings;
    for (int i = 1; i < stack_->count(); ++i)
        if (auto* d = qobject_cast<DrawingWidget*>(stack_->widget(i)); d && !d->isBlockEditor())
            drawings.emplace_back(d);
    int closed = 0;
    for (const auto& d : drawings) {
        if (!d)
            continue;
        if (!closeDrawingAt(stack_->indexOf(d))) {   // Annulla alla domanda di salvataggio: ci si ferma
            print((closed == 1 ? tr("CHIUDITUTTO interrotto: 1 disegno chiuso.") : tr("CHIUDITUTTO interrotto: %1 disegni chiusi.").arg(closed)));
            return false;
        }
        ++closed;
    }
    print((closed == 1 ? tr("CHIUDITUTTO: 1 disegno chiuso.") : tr("CHIUDITUTTO: %1 disegni chiusi.").arg(closed)));
    return true;
}

// Negli script: niente domande. SALVATUTTO salva i disegni modificati che hanno già un file; CHIUDITUTTO S salva
// prima quelli modificati (con un file), CHIUDITUTTO N li chiude senza salvare.
void MainWindow::saveAllInScript()
{
    int saved = 0;
    for (int i = 1; i < stack_->count(); ++i) {
        auto* d = qobject_cast<DrawingWidget*>(stack_->widget(i));
        if (!d || d->isBlockEditor() || !d->isModified())
            continue;
        if (d->filePath().isEmpty()) {
            print(tr("SALVATUTTO: %1 non ha ancora un file (usare SAVEAS).").arg(d->displayName()));
            continue;
        }
        QString error;
        if (d->saveTo(d->filePath(), &error))
            ++saved;
        else
            print(tr("SALVATUTTO: %1 non salvato: %2").arg(d->displayName(), error));
    }
    print((saved == 1 ? tr("SALVATUTTO: 1 disegno salvato.") : tr("SALVATUTTO: %1 disegni salvati.").arg(saved)));
}

void MainWindow::closeAllInScript(bool saveModified)
{
    int closed = 0;
    for (int i = stack_->count() - 1; i >= 1; --i) {
        auto* d = qobject_cast<DrawingWidget*>(stack_->widget(i));
        if (!d)
            continue;
        if (saveModified && d->isModified() && !d->isBlockEditor() && !d->filePath().isEmpty()) {
            QString error;
            if (!d->saveTo(d->filePath(), &error))
                print(tr("CHIUDITUTTO: %1 non salvato: %2").arg(d->displayName(), error));
        }
        stack_->removeWidget(d);
        fileTabs_->removeTab(i);
        d->deleteLater();
        ++closed;
    }
    onTabChanged(fileTabs_->currentIndex());
    print((closed == 1 ? tr("CHIUDITUTTO: 1 disegno chiuso.") : tr("CHIUDITUTTO: %1 disegni chiusi.").arg(closed)));
}

} // namespace cartesio
