#include "app/Updater.h"
#include "app/ClaudeLink.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSet>
#include <QSslSocket>
#include <QStandardPaths>
#include <QUrl>
#include <private/qzipreader_p.h>

#include <openssl/evp.h>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#endif

#include <memory>

namespace cartesio {

namespace {

// Chiave pubblica Ed25519 delle versioni di CartesioCAD (la privata è solo dell'autore, fuori dal repository).
constexpr unsigned char kPublicKey[32] = {
    0x02, 0xc7, 0x2b, 0x4d, 0x90, 0x40, 0x2c, 0xfa, 0x13, 0x7f, 0x6a, 0x08, 0xc9, 0x20, 0x26, 0xa0,
    0x29, 0xf5, 0xbd, 0xb7, 0x03, 0xee, 0x2a, 0x4b, 0x0c, 0x09, 0xb5, 0xf5, 0xea, 0xa0, 0x73, 0x6a};

const char* const kReleasesUrl = "https://api.github.com/repos/SamuDiPi/CartesioCAD/releases?per_page=20";
constexpr qint64 kApiLimit = 4 * 1024 * 1024;
constexpr qint64 kManifestLimit = 64 * 1024;
constexpr qint64 kArchiveLimit = 1024LL * 1024 * 1024;
constexpr qint64 kUnpackedLimit = 3LL * 1024 * 1024 * 1024;

const char* const kPrevious = "versione-precedente";
const char* const kStaging = ".aggiornamento-nuovo";
const char* const kDiscarded = ".aggiornamento-scartato";
const char* const kReplacedList = "FILE-SOSTITUITI.txt";
const char* const kAddedList = "FILE-AGGIUNTI.txt";
const char* const kRemovedList = "FILE-TOLTI.txt";
const char* const kPreviousVersion = "VERSIONE.txt";
// Nella cartella del programma: i file della versione installata dall'ultimo aggiornamento.
const char* const kProgramList = "FILE-DEL-PROGRAMMA.txt";
// Cartella dei font dell'utente accanto al programma: mai toccata.
const char* const kUserFonts = "fonts";

// Solo HTTPS e solo GitHub (anche dopo i reindirizzamenti dei download).
bool trustedUrl(const QUrl& url)
{
    if (url.scheme() != QLatin1String("https"))
        return false;
    const QString host = url.host().toLower();
    return host == QLatin1String("github.com") || host == QLatin1String("api.github.com")
           || host.endsWith(QLatin1String(".github.com")) || host.endsWith(QLatin1String(".githubusercontent.com"));
}

QString manifestName(const Version& v) { return QStringLiteral("CartesioCAD-%1-aggiornamento.json").arg(QString::fromStdString(v.text())); }
QString archiveName(const Version& v) { return QStringLiteral("CartesioCAD-%1-win64.zip").arg(QString::fromStdString(v.text())); }

// Percorso relativo sicuro dentro la cartella del programma ("" se non va bene).
QString safeRelative(QString path)
{
    path.replace(u'\\', u'/');
    if (path.isEmpty() || path.startsWith(u'/') || path.contains(u':'))
        return {};
    for (const QString& part : path.split(u'/', Qt::SkipEmptyParts))
        if (part == QLatin1String("..") || part == QLatin1String("."))
            return {};
    return path;
}

bool writeList(const QString& file, const QStringList& items)
{
    QSaveFile out(file);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    out.write(items.join(u'\n').toUtf8());
    return out.commit();
}

QStringList readList(const QString& file)
{
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    QStringList out;
    for (const QString& line : QString::fromUtf8(in.readAll()).split(u'\n', Qt::SkipEmptyParts)) {
        const QString rel = safeRelative(line.trimmed());
        if (!rel.isEmpty())
            out << rel;
    }
    return out;
}

bool moveFile(const QString& from, const QString& to)
{
    QDir().mkpath(QFileInfo(to).absolutePath());
    if (QFileInfo::exists(to) && !QFile::remove(to))
        return false;
    return QFile::rename(from, to);
}

// Cartelle vuote rimaste dopo aver tolto `rel`, risalendo fino alla cartella del programma (esclusa).
void removeEmptyParents(const QDir& app, const QString& rel)
{
    for (QString dir = QFileInfo(rel).path(); dir != QLatin1String(".") && !dir.isEmpty(); dir = QFileInfo(dir).path())
        if (!app.rmdir(dir))   // si ferma alla prima cartella non vuota
            break;
}

// File della versione installata che la nuova non ha più (per esempio le DLL di una libreria che ha cambiato
// nome): se restassero, la cartella si riempirebbe di file vecchi a ogni aggiornamento. Con l'elenco scritto
// dall'ultimo aggiornamento sono esattamente quelli; senza (programma scompattato a mano o messo dall'installatore)
// si prendono solo i file che di sicuro sono del programma: DLL ed eseguibili accanto a CartesioCAD.exe e i file
// nelle cartelle che anche la nuova versione riempie. La cartella "fonts" e gli altri file dell'utente restano.
QStringList obsoleteFiles(const QDir& app, const QStringList& files)
{
    QSet<QString> fresh, freshDirs;   // in minuscolo: su Windows i nomi non distinguono maiuscole e minuscole
    for (const QString& rel : files) {
        fresh.insert(rel.toLower());
        freshDirs.insert(QFileInfo(rel).path().toLower());
    }
    const QStringList reserved{QString::fromLatin1(kPrevious), QString::fromLatin1(kStaging),
                               QString::fromLatin1(kDiscarded), QString::fromLatin1(kUserFonts)};
    const auto ours = [&](const QString& rel) {
        const QString first = rel.section(u'/', 0, 0);
        for (const QString& r : reserved)
            if (first.compare(r, Qt::CaseInsensitive) == 0)
                return false;
        return !fresh.contains(rel.toLower()) && rel.compare(QLatin1String(kProgramList), Qt::CaseInsensitive) != 0
               && QFileInfo(app.filePath(rel)).isFile();
    };

    QStringList found;
    const QStringList listed = readList(app.filePath(QString::fromLatin1(kProgramList)));
    if (!listed.isEmpty()) {
        for (const QString& rel : listed)
            if (ours(rel))
                found << rel;
        return found;
    }
    QDirIterator it(app.absolutePath(), QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString rel = app.relativeFilePath(it.next());
        const QString dir = QFileInfo(rel).path().toLower();
        const QString suffix = QFileInfo(rel).suffix().toLower();
        const bool program = dir == QLatin1String(".") ? suffix == QLatin1String("dll") || suffix == QLatin1String("exe")
                                                       : freshDirs.contains(dir);
        if (program && ours(rel))
            found << rel;
    }
    return found;
}

} // namespace

Updater::Updater(QObject* parent) : QObject(parent)
{
    // TLS di Windows (Schannel): aggiornato da Windows Update.
    if (QSslSocket::availableBackends().contains(QStringLiteral("schannel")))
        QSslSocket::setActiveBackend(QStringLiteral("schannel"));
    net_ = new QNetworkAccessManager(this);
    net_->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    net_->setTransferTimeout(60000);
}

Version Updater::currentVersion()
{
    return Version::parse(QCoreApplication::applicationVersion().toStdString()).value_or(Version{});
}

bool Updater::verifySignature(const QByteArray& data, const QByteArray& signature)
{
    if (signature.size() != 64)
        return false;
    EVP_PKEY* key = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr, kPublicKey, sizeof kPublicKey);
    if (!key)
        return false;
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    const bool ok = ctx && EVP_DigestVerifyInit(ctx, nullptr, nullptr, nullptr, key) == 1
                    && EVP_DigestVerify(ctx, reinterpret_cast<const unsigned char*>(signature.constData()),
                                        static_cast<size_t>(signature.size()),
                                        reinterpret_cast<const unsigned char*>(data.constData()),
                                        static_cast<size_t>(data.size()))
                           == 1;
    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(key);
    return ok;
}

std::optional<UpdateManifest> Updater::parseManifest(const QByteArray& json, QString* error)
{
    const auto fail = [error](const QString& why) {
        if (error)
            *error = why;
        return std::nullopt;
    };
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (!doc.isObject())
        return fail(QObject::tr("manifesto non leggibile"));
    const QJsonObject o = doc.object();
    if (o.value(QStringLiteral("prodotto")).toString() != QLatin1String("CartesioCAD"))
        return fail(QObject::tr("il manifesto non è di CartesioCAD"));
    UpdateManifest m;
    const auto version = Version::parse(o.value(QStringLiteral("versione")).toString().toStdString());
    if (!version)
        return fail(QObject::tr("versione del manifesto non valida"));
    m.version = *version;
    m.major = o.value(QStringLiteral("major")).toBool(false);
    m.archive = o.value(QStringLiteral("archivio")).toString();
    m.size = static_cast<qint64>(o.value(QStringLiteral("dimensione")).toDouble(0));
    m.sha256 = o.value(QStringLiteral("sha256")).toString().toLatin1().toLower();
    m.date = o.value(QStringLiteral("data")).toString();
    if (m.archive != archiveName(m.version))
        return fail(QObject::tr("nome dell'archivio non valido nel manifesto"));
    if (m.size <= 0 || m.size > kArchiveLimit)
        return fail(QObject::tr("dimensione dell'archivio non valida nel manifesto"));
    if (m.sha256.size() != 64 || QByteArray::fromHex(m.sha256).size() != 32)
        return fail(QObject::tr("impronta SHA-256 non valida nel manifesto"));
    return m;
}

bool Updater::verifyArchive(const QString& archive, const UpdateManifest& manifest, QString* error)
{
    QFile file(archive);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QObject::tr("archivio non leggibile: %1").arg(QDir::toNativeSeparators(archive));
        return false;
    }
    if (file.size() != manifest.size) {
        if (error)
            *error = QObject::tr("l'archivio non ha la dimensione indicata nel manifesto firmato");
        return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file) || hash.result().toHex() != manifest.sha256) {
        if (error)
            *error = QObject::tr("l'impronta SHA-256 dell'archivio non corrisponde al manifesto firmato");
        return false;
    }
    return true;
}

void Updater::get(const QString& url, qint64 limit, std::function<void(QByteArray, QString)> done)
{
    const QUrl target(url);
    if (!trustedUrl(target)) {
        done({}, tr("indirizzo non ammesso: %1").arg(url));
        return;
    }
    QNetworkRequest request(target);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("CartesioCAD-aggiornamenti"));
    // Solo HTTP/1.1: le vulnerabilità note del client HTTP/2 di Qt (2026) non si possono raggiungere.
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    request.setRawHeader("Accept", url.contains(QLatin1String("api.github.com")) ? "application/vnd.github+json"
                                                                                  : "application/octet-stream");
    QNetworkReply* reply = net_->get(request);
    active_ = reply;
    connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl& to) {
        if (!trustedUrl(to))
            reply->abort();
    });
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply, limit](qint64 received, qint64) {
        if (received > limit)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, limit, done] {
        reply->deleteLater();
        if (cancelled_) {
            done({}, tr("annullato"));
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            done({}, reply->error() == QNetworkReply::OperationCanceledError ? tr("risposta non ammessa o troppo grande")
                                                                            : reply->errorString());
            return;
        }
        const QByteArray data = reply->readAll();
        if (data.size() > limit) {
            done({}, tr("risposta troppo grande"));
            return;
        }
        done(data, {});
    });
}

void Updater::check(std::function<void(std::optional<UpdateOffer>, QString)> done)
{
    cancelled_ = false;
    get(QString::fromLatin1(kReleasesUrl), kApiLimit, [done](const QByteArray& data, const QString& error) {
        if (!error.isEmpty()) {
            done(std::nullopt, error);
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(data);
        if (!doc.isArray()) {
            done(std::nullopt, tr("risposta di GitHub non leggibile"));
            return;
        }
        const Version current = currentVersion();
        std::optional<UpdateOffer> best;
        for (const QJsonValue& value : doc.array()) {
            const QJsonObject release = value.toObject();
            if (release.value(QStringLiteral("draft")).toBool())
                continue;
            const auto version = Version::parse(release.value(QStringLiteral("tag_name")).toString().toStdString());
            if (!version || !(current < *version) || (best && !(best->version < *version)))
                continue;
            UpdateOffer offer;
            offer.version = *version;
            for (const QJsonValue& a : release.value(QStringLiteral("assets")).toArray()) {
                const QJsonObject asset = a.toObject();
                const QString name = asset.value(QStringLiteral("name")).toString();
                const QString url = asset.value(QStringLiteral("browser_download_url")).toString();
                if (name == manifestName(*version))
                    offer.manifestUrl = url;
                else if (name == manifestName(*version) + QStringLiteral(".sig"))
                    offer.signatureUrl = url;
                else if (name == archiveName(*version)) {
                    offer.archiveUrl = url;
                    offer.archiveSize = static_cast<qint64>(asset.value(QStringLiteral("size")).toDouble());
                }
            }
            if (offer.manifestUrl.isEmpty() || offer.signatureUrl.isEmpty() || offer.archiveUrl.isEmpty())
                continue;   // versione senza aggiornamento firmato: si scarica a mano
            offer.tag = release.value(QStringLiteral("tag_name")).toString();
            offer.title = release.value(QStringLiteral("name")).toString();
            offer.notes = release.value(QStringLiteral("body")).toString().left(6000);
            offer.pageUrl = release.value(QStringLiteral("html_url")).toString();
            offer.prerelease = release.value(QStringLiteral("prerelease")).toBool();
            best = offer;
        }
        done(best, {});
    });
}

QString Updater::downloadFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/aggiornamenti");
}

void Updater::download(const UpdateOffer& offer, std::function<void(qint64, qint64)> progress,
                       std::function<void(QString, std::optional<UpdateManifest>, QString)> done)
{
    cancelled_ = false;
    get(offer.manifestUrl, kManifestLimit, [this, offer, progress, done](const QByteArray& manifestData, const QString& e1) {
        if (!e1.isEmpty()) {
            done({}, std::nullopt, e1);
            return;
        }
        get(offer.signatureUrl, 1024, [this, offer, progress, done, manifestData](const QByteArray& signature, const QString& e2) {
            if (!e2.isEmpty()) {
                done({}, std::nullopt, e2);
                return;
            }
            if (!verifySignature(manifestData, signature)) {
                done({}, std::nullopt, tr("la firma del manifesto non è valida: aggiornamento rifiutato"));
                return;
            }
            QString error;
            const auto manifest = parseManifest(manifestData, &error);
            if (!manifest || !(manifest->version == offer.version)) {
                done({}, std::nullopt, manifest ? tr("il manifesto è di un'altra versione") : error);
                return;
            }
            // Archivio: scritto mentre arriva, con la dimensione del manifesto come limite.
            QDir().mkpath(downloadFolder());
            const QString path = downloadFolder() + u'/' + manifest->archive;
            // Manifesto e firma accanto all'archivio: se l'installazione chiede i diritti di amministratore, la copia
            // avviata con quei diritti li rilegge e verifica tutto da sola.
            {
                QSaveFile m(manifestPathFor(path)), s(manifestPathFor(path) + QStringLiteral(".sig"));
                if (!m.open(QIODevice::WriteOnly) || m.write(manifestData) != manifestData.size() || !m.commit()
                    || !s.open(QIODevice::WriteOnly) || s.write(signature) != signature.size() || !s.commit()) {
                    done({}, std::nullopt, tr("impossibile scrivere in %1").arg(QDir::toNativeSeparators(downloadFolder())));
                    return;
                }
            }
            auto file = std::make_shared<QFile>(path + QStringLiteral(".parziale"));
            if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                done({}, std::nullopt, tr("impossibile scrivere in %1").arg(QDir::toNativeSeparators(downloadFolder())));
                return;
            }
            QNetworkRequest request{QUrl(offer.archiveUrl)};
            if (!trustedUrl(request.url())) {
                done({}, std::nullopt, tr("indirizzo non ammesso"));
                return;
            }
            request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("CartesioCAD-aggiornamenti"));
            request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
            QNetworkReply* reply = net_->get(request);
            active_ = reply;
            const qint64 limit = manifest->size;
            connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl& to) {
                if (!trustedUrl(to))
                    reply->abort();
            });
            connect(reply, &QNetworkReply::readyRead, reply, [reply, file, limit] {
                file->write(reply->readAll());
                if (file->size() > limit)
                    reply->abort();
            });
            connect(reply, &QNetworkReply::downloadProgress, this, [progress, limit](qint64 received, qint64) {
                if (progress)
                    progress(received, limit);
            });
            connect(reply, &QNetworkReply::finished, this, [this, reply, file, path, manifest, done] {
                reply->deleteLater();
                file->write(reply->readAll());
                file->close();
                if (cancelled_ || reply->error() != QNetworkReply::NoError) {
                    file->remove();
                    done({}, std::nullopt, cancelled_ ? tr("annullato") : reply->errorString());
                    return;
                }
                QString error;
                if (!verifyArchive(file->fileName(), *manifest, &error)) {
                    file->remove();
                    done({}, std::nullopt, error);
                    return;
                }
                QFile::remove(path);
                if (!file->rename(path)) {
                    done({}, std::nullopt, tr("impossibile salvare l'archivio scaricato"));
                    return;
                }
                done(path, manifest, {});
            });
        });
    });
}

void Updater::cancel()
{
    cancelled_ = true;
    if (active_)
        active_->abort();
}

bool Updater::install(const QString& archive, const UpdateManifest& manifest, const QString& appDir, QString* error)
{
    const auto fail = [error](const QString& why) {
        if (error)
            *error = why;
        return false;
    };
    const QDir app(appDir);
    // Cartella scrivibile? (per esempio non in Programmi senza permessi)
    {
        QFile probe(app.filePath(QStringLiteral(".prova-scrittura")));
        if (!probe.open(QIODevice::WriteOnly))
            return fail(QObject::tr("la cartella del programma non è scrivibile (%1): scaricare l'archivio dalla pagina "
                                    "della versione e scompattarlo a mano")
                            .arg(QDir::toNativeSeparators(appDir)));
        probe.close();
        probe.remove();
    }

    // 1. Scompattato in una cartella di lavoro accanto al programma (stesso disco: si sposta senza copiare).
    // Archivio letto una volta in memoria e verificato: da qui si lavora solo su questa copia.
    QByteArray bytes;
    {
        QFile file(archive);
        if (!file.open(QIODevice::ReadOnly) || file.size() != manifest.size)
            return fail(QObject::tr("l'archivio non ha la dimensione indicata nel manifesto firmato"));
        bytes = file.readAll();
    }
    if (bytes.size() != manifest.size
        || QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != manifest.sha256)
        return fail(QObject::tr("l'impronta SHA-256 dell'archivio non corrisponde al manifesto firmato"));
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);

    const QString staging = app.filePath(QString::fromLatin1(kStaging));
    QDir(staging).removeRecursively();
    QZipReader zip(&buffer);
    if (!zip.isReadable() || zip.status() != QZipReader::NoError)
        return fail(QObject::tr("archivio non leggibile"));
    QStringList files;
    qint64 unpacked = 0;
    for (const QZipReader::FileInfo& info : zip.fileInfoList()) {
        QString path = info.filePath;
        path.replace(u'\\', u'/');
        if (!path.startsWith(QLatin1String("CartesioCAD/")))
            return fail(QObject::tr("contenuto dell'archivio non previsto: %1").arg(info.filePath));
        const QString rel = safeRelative(path.mid(12));
        if (info.isDir || path.endsWith(u'/'))
            continue;
        if (rel.isEmpty() || info.isSymLink)
            return fail(QObject::tr("percorso non ammesso nell'archivio: %1").arg(info.filePath));
        unpacked += info.size;
        if (unpacked > kUnpackedLimit)
            return fail(QObject::tr("archivio troppo grande"));
        const QString target = staging + u'/' + rel;
        QDir().mkpath(QFileInfo(target).absolutePath());
        QFile out(target);
        const QByteArray data = zip.fileData(path);
        if (data.size() != info.size || !out.open(QIODevice::WriteOnly) || out.write(data) != data.size())
            return fail(QObject::tr("impossibile scompattare %1").arg(rel));
        files << rel;
    }
    zip.close();
    if (!files.contains(QStringLiteral("CartesioCAD.exe")))
        return fail(QObject::tr("l'archivio non contiene CartesioCAD.exe"));

    // 2. Versione attuale in "versione-precedente" (sostituisce quella di prima), file per file, e i nuovi al loro posto.
    const QString previous = app.filePath(QString::fromLatin1(kPrevious));
    if (QFileInfo::exists(previous) && !QDir(previous).removeRecursively())
        return fail(QObject::tr("impossibile togliere la vecchia cartella %1").arg(QString::fromLatin1(kPrevious)));
    QDir().mkpath(previous);
    QStringList replaced, added;
    const auto undo = [&] {
        for (const QString& rel : added)
            QFile::remove(app.filePath(rel));
        for (const QString& rel : replaced)
            moveFile(previous + u'/' + rel, app.filePath(rel));
    };
    for (const QString& rel : files) {
        const QString target = app.filePath(rel);
        if (QFileInfo::exists(target)) {
            if (!moveFile(target, previous + u'/' + rel)) {
                undo();
                return fail(QObject::tr("impossibile spostare %1: aggiornamento annullato, nulla è cambiato").arg(rel));
            }
            replaced << rel;
        } else {
            added << rel;
        }
        if (!moveFile(staging + u'/' + rel, target)) {
            undo();   // il vecchio file torna al suo posto
            return fail(QObject::tr("impossibile installare %1: aggiornamento annullato, nulla è cambiato").arg(rel));
        }
    }
    // 3. File che la nuova versione non ha più: anche loro in "versione-precedente", così il ripristino li rimette.
    // Uno che non si riesce a spostare resta dov'è: non vale la pena di annullare l'aggiornamento.
    QStringList removed;
    for (const QString& rel : obsoleteFiles(app, files))
        if (moveFile(app.filePath(rel), previous + u'/' + rel)) {
            removed << rel;
            removeEmptyParents(app, rel);
        }
    const QString programList = app.filePath(QString::fromLatin1(kProgramList));
    if (QFileInfo::exists(programList))
        moveFile(programList, previous + u'/' + QString::fromLatin1(kProgramList));
    writeList(programList, files);

    writeList(previous + u'/' + QString::fromLatin1(kReplacedList), replaced);
    writeList(previous + u'/' + QString::fromLatin1(kAddedList), added);
    writeList(previous + u'/' + QString::fromLatin1(kRemovedList), removed);
    writeList(previous + u'/' + QString::fromLatin1(kPreviousVersion), {QString::fromStdString(currentVersion().text())});
    QDir(staging).removeRecursively();
    return true;
}

bool Updater::rollback(const QString& appDir, QString* error)
{
    const QDir app(appDir);
    const QString previous = app.filePath(QString::fromLatin1(kPrevious));
    const QStringList replaced = readList(previous + u'/' + QString::fromLatin1(kReplacedList));
    const QStringList added = readList(previous + u'/' + QString::fromLatin1(kAddedList));
    if (replaced.isEmpty()) {
        if (error)
            *error = QObject::tr("non c'è una versione precedente da ripristinare");
        return false;
    }
    // I file della versione attuale vanno in una cartella da cancellare al prossimo avvio (possono essere in uso).
    const QString discarded = app.filePath(QString::fromLatin1(kDiscarded));
    QDir(discarded).removeRecursively();
    QStringList moved;
    for (const QString& rel : replaced + added) {
        if (!QFileInfo::exists(app.filePath(rel)))
            continue;
        if (!moveFile(app.filePath(rel), discarded + u'/' + rel)) {
            for (const QString& back : moved)
                moveFile(discarded + u'/' + back, app.filePath(back));
            if (error)
                *error = QObject::tr("impossibile spostare %1: ripristino annullato").arg(rel);
            return false;
        }
        moved << rel;
    }
    for (const QString& rel : replaced)
        if (!moveFile(previous + u'/' + rel, app.filePath(rel))) {
            if (error)
                *error = QObject::tr("impossibile ripristinare %1").arg(rel);
            return false;
        }
    // File che l'aggiornamento aveva tolto perché la versione nuova non li aveva più.
    for (const QString& rel : readList(previous + u'/' + QString::fromLatin1(kRemovedList)))
        if (QFileInfo::exists(previous + u'/' + rel))
            moveFile(previous + u'/' + rel, app.filePath(rel));
    // Elenco dei file del programma: quello della versione ripristinata, o nessuno se non c'era.
    const QString programList = app.filePath(QString::fromLatin1(kProgramList));
    QFile::remove(programList);
    if (QFileInfo::exists(previous + u'/' + QString::fromLatin1(kProgramList)))
        moveFile(previous + u'/' + QString::fromLatin1(kProgramList), programList);
    QDir(previous).removeRecursively();
    return true;
}

QString Updater::previousVersion(const QString& appDir)
{
    const QString previous = QDir(appDir).filePath(QString::fromLatin1(kPrevious));
    if (readList(previous + u'/' + QString::fromLatin1(kReplacedList)).isEmpty())
        return {};
    QFile in(previous + u'/' + QString::fromLatin1(kPreviousVersion));
    if (!in.open(QIODevice::ReadOnly))
        return QObject::tr("sconosciuta");
    return QString::fromUtf8(in.readAll()).trimmed();
}

bool Updater::folderWritable(const QString& dir)
{
    QFile probe(QDir(dir).filePath(QStringLiteral(".prova-scrittura")));
    if (!probe.open(QIODevice::WriteOnly))
        return false;
    probe.close();
    probe.remove();
    return true;
}

bool Updater::installFromFiles(const QString& manifestPath, const QString& archive, const QString& appDir, QString* error)
{
    const auto fail = [error](const QString& why) {
        if (error)
            *error = why;
        return false;
    };
    QFile m(manifestPath), s(manifestPath + QStringLiteral(".sig"));
    if (!m.open(QIODevice::ReadOnly) || m.size() > 64 * 1024 || !s.open(QIODevice::ReadOnly) || s.size() > 1024)
        return fail(QObject::tr("manifesto o firma mancanti"));
    const QByteArray manifestData = m.readAll(), signature = s.readAll();
    if (!verifySignature(manifestData, signature))
        return fail(QObject::tr("la firma del manifesto non è valida: aggiornamento rifiutato"));
    QString why;
    const auto manifest = parseManifest(manifestData, &why);
    if (!manifest)
        return fail(why);
    // Mai indietro con i diritti di amministratore: per tornare a una versione precedente c'è il ripristino.
    if (manifest->version < currentVersion())
        return fail(QObject::tr("la versione %1 è più vecchia di quella installata").arg(QString::fromStdString(manifest->version.text())));
    if (QFileInfo(archive).fileName() != manifest->archive)
        return fail(QObject::tr("l'archivio non è quello indicato nel manifesto firmato"));
    return install(archive, *manifest, appDir, error);   // rilegge l'archivio in memoria e ne verifica l'impronta
}

bool Updater::runElevated(const QStringList& arguments, QString* error)
{
#ifdef Q_OS_WIN
    const QString outcomeDir = QDir::tempPath();
    const QString outcome = QDir(outcomeDir).filePath(QStringLiteral("cartesiocad-esito.txt"));
    QFile::remove(outcome);
    QStringList quoted;
    for (const QString& a : arguments + QStringList{QStringLiteral("--esito-in"), QDir::toNativeSeparators(outcomeDir)})
        quoted << u'"' + QString(a).remove(u'"') + u'"';
    const std::wstring file = QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
    const std::wstring params = quoted.join(u' ').toStdWString();
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    info.lpVerb = L"runas";
    info.lpFile = file.c_str();
    info.lpParameters = params.c_str();
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info) || !info.hProcess) {
        if (error)
            *error = GetLastError() == ERROR_CANCELLED ? QObject::tr("autorizzazione di amministratore non concessa")
                                                       : QObject::tr("impossibile avviare l'installazione con i diritti di amministratore");
        return false;
    }
    while (WaitForSingleObject(info.hProcess, 100) == WAIT_TIMEOUT)
        QCoreApplication::processEvents();
    DWORD code = 1;
    GetExitCodeProcess(info.hProcess, &code);
    CloseHandle(info.hProcess);
    QFile result(outcome);
    const QString text = result.open(QIODevice::ReadOnly) ? QString::fromUtf8(result.readAll()).trimmed() : QString();
    result.close();
    QFile::remove(outcome);
    if (code != 0) {
        if (error)
            *error = text.isEmpty() ? QObject::tr("installazione non riuscita (codice %1)").arg(code) : text;
        return false;
    }
    return true;
#else
    Q_UNUSED(arguments);
    if (error)
        *error = QObject::tr("non disponibile su questo sistema");
    return false;
#endif
}

int Updater::commandLineTask(const QStringList& arguments)
{
    if (arguments.size() < 2 || !arguments.at(1).startsWith(QLatin1String("--")))
        return -1;
    const QString task = arguments.at(1);
    // La cartella del programma è sempre quella di questa copia (non un argomento): con i diritti di amministratore
    // non si scrive altrove.
    const QString appDir = QCoreApplication::applicationDirPath();
    const qsizetype outcomeIndex = arguments.indexOf(QStringLiteral("--esito-in"));
    const auto finish = [&](bool ok, const QString& text) {
        if (outcomeIndex > 0 && outcomeIndex + 1 < arguments.size()) {
            const QDir dir(arguments.at(outcomeIndex + 1));
            if (dir.exists()) {
                QFile out(dir.filePath(QStringLiteral("cartesiocad-esito.txt")));
                if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
                    out.write(text.toUtf8());
            }
        }
        return ok ? 0 : 1;
    };
    if (task == QLatin1String("--installa-aggiornamento") && arguments.size() >= 4) {
        QString error;
        const bool ok = installFromFiles(arguments.at(2), arguments.at(3), appDir, &error);
        return finish(ok, ok ? QStringLiteral("ok") : error);
    }
    if (task == QLatin1String("--ripristina-versione")) {
        QString error;
        const bool ok = rollback(appDir, &error);
        return finish(ok, ok ? QStringLiteral("ok") : error);
    }
    if (task == QLatin1String("--rimuovi-connettore")) {
        const QString text = removeClaudeDesktopEntry(appDir);
        return finish(true, text);
    }
    return -1;
}

void Updater::cleanup(const QString& appDir)
{
    const QDir app(appDir);
    QDir(app.filePath(QString::fromLatin1(kStaging))).removeRecursively();
    QDir(app.filePath(QString::fromLatin1(kDiscarded))).removeRecursively();
}

} // namespace cartesio
