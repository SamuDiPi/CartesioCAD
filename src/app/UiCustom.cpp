#include "app/UiCustom.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSettings>

#include <algorithm>

namespace cartesio {

namespace {

constexpr int kMaxFile = 256 * 1024;   // un file di preferenze vero è di pochi KB
const QString kFormat = QStringLiteral("cartesiocad-preferenze");
const QString kKey = QStringLiteral("personalizzazione");

int bounded(const QJsonObject& o, const char* key, int fallback, int lo, int hi)
{
    const int v = o.value(QLatin1String(key)).toInt(fallback);
    return v >= lo && v <= hi ? v : fallback;
}

// Identificativo di un comando: testo breve senza caratteri di controllo.
bool validId(const QString& id)
{
    static const QRegularExpression ok(QStringLiteral("^[A-Za-z0-9:_.-]{1,60}$"));
    return ok.match(id).hasMatch();
}

QStringList idList(const QJsonValue& value)
{
    QStringList out;
    for (const QJsonValue& v : value.toArray()) {
        const QString id = v.toString();
        if (validId(id) && !out.contains(id))
            out << id;
        if (out.size() >= UiCustom::kMaxCommands)
            break;
    }
    return out;
}

} // namespace

QStringList UiCustom::defaultQuick()
{
    return {QStringLiteral("file.new"), QStringLiteral("file.open"), QStringLiteral("file.save"),
            QStringLiteral("file.saveas"), QStringLiteral("print.plot"), QStringLiteral("cmd.UNDO"),
            QStringLiteral("cmd.REDO")};
}

bool UiCustom::validAlias(const QString& alias)
{
    static const QRegularExpression ok(QStringLiteral("^(?=.*[A-Z])[A-Z0-9_]{1,20}$"));
    return ok.match(alias).hasMatch();
}

UiCustom UiCustom::load()
{
    UiCustom c;
    const QSettings s(QStringLiteral("CartesioCAD"), QStringLiteral("CartesioCAD"));
    const QByteArray text = s.value(kKey).toString().toUtf8();
    if (!text.isEmpty())
        fromJson(text, c);
    return c;
}

void UiCustom::save() const
{
    QSettings s(QStringLiteral("CartesioCAD"), QStringLiteral("CartesioCAD"));
    s.setValue(kKey, QString::fromUtf8(QJsonDocument(toJson()).toJson(QJsonDocument::Compact)));
}

QJsonObject UiCustom::toJson() const
{
    QJsonObject keys, words;
    for (auto it = shortcuts.begin(); it != shortcuts.end(); ++it)
        keys.insert(it.key(), it.value());
    for (auto it = aliases.begin(); it != aliases.end(); ++it)
        words.insert(it.key(), it.value());
    QJsonArray spaces;
    for (const Workspace& w : workspaces) {
        QJsonArray panels;
        for (bool on : w.panels)
            panels.append(on);
        spaces.append(QJsonObject{{QStringLiteral("nome"), w.name},
                                  {QStringLiteral("scheda"), w.tab},
                                  {QStringLiteral("pannelli"), panels},
                                  {QStringLiteral("sinistra"), w.leftWidth},
                                  {QStringLiteral("destra"), w.rightWidth}});
    }
    return {{QStringLiteral("formato"), kFormat},
            {QStringLiteral("versione"), 1},
            {QStringLiteral("tema"), theme},
            {QStringLiteral("colore"), accent},
            {QStringLiteral("testo"), textSize},
            {QStringLiteral("barra"), ribbonMode},
            {QStringLiteral("preferiti"), QJsonArray::fromStringList(favorites)},
            {QStringLiteral("accessoRapido"), QJsonArray::fromStringList(quick)},
            {QStringLiteral("statoNascosti"), QJsonArray::fromStringList(hiddenToggles)},
            {QStringLiteral("scorciatoie"), keys},
            {QStringLiteral("alias"), words},
            {QStringLiteral("spazi"), spaces}};
}

bool UiCustom::fromJson(const QByteArray& text, UiCustom& out, QString* error)
{
    const auto fail = [error](const QString& why) {
        if (error)
            *error = why;
        return false;
    };
    if (text.size() > kMaxFile)
        return fail(QCoreApplication::translate("UiCustom", "Il file è troppo grande per essere un file di preferenze."));
    const QJsonDocument doc = QJsonDocument::fromJson(text);
    const QJsonObject o = doc.object();
    if (!doc.isObject() || o.value(QStringLiteral("formato")).toString() != kFormat)
        return fail(QCoreApplication::translate("UiCustom", "Non è un file di preferenze di CartesioCAD."));
    if (o.value(QStringLiteral("versione")).toInt() != 1)
        return fail(QCoreApplication::translate("UiCustom", "Il file è di una versione di CartesioCAD più recente."));

    UiCustom c;
    c.theme = bounded(o, "tema", c.theme, Dark, System);
    c.accent = bounded(o, "colore", c.accent, 0, kAccents - 1);
    c.textSize = bounded(o, "testo", c.textSize, 0, 1);
    c.ribbonMode = bounded(o, "barra", c.ribbonMode, Names, Closed);
    c.favorites = idList(o.value(QStringLiteral("preferiti")));
    if (o.value(QStringLiteral("accessoRapido")).isArray())   // anche vuoto: l'utente può averlo svuotato
        c.quick = idList(o.value(QStringLiteral("accessoRapido")));
    c.hiddenToggles = idList(o.value(QStringLiteral("statoNascosti")));
    const QJsonObject keys = o.value(QStringLiteral("scorciatoie")).toObject();
    for (auto it = keys.begin(); it != keys.end() && c.shortcuts.size() < 500; ++it)
        if (validId(it.key()) && it.value().isString() && it.value().toString().size() <= 60)
            c.shortcuts.insert(it.key(), it.value().toString());
    const QJsonObject words = o.value(QStringLiteral("alias")).toObject();
    for (auto it = words.begin(); it != words.end() && c.aliases.size() < 500; ++it)
        if (validAlias(it.key()) && validAlias(it.value().toString()))   // un solo comando: niente spazi né opzioni
            c.aliases.insert(it.key(), it.value().toString());
    for (const QJsonValue& v : o.value(QStringLiteral("spazi")).toArray()) {
        const QJsonObject w = v.toObject();
        Workspace space;
        space.name = w.value(QStringLiteral("nome")).toString().simplified().left(40);
        space.tab = w.value(QStringLiteral("scheda")).toString().left(40);
        for (const QJsonValue& p : w.value(QStringLiteral("pannelli")).toArray())
            if (space.panels.size() < 16)
                space.panels << p.toBool();
        space.leftWidth = bounded(w, "sinistra", space.leftWidth, 100, 2000);
        space.rightWidth = bounded(w, "destra", space.rightWidth, 100, 2000);
        const bool repeated = std::any_of(c.workspaces.begin(), c.workspaces.end(), [&space](const Workspace& other) {
            return other.name.compare(space.name, Qt::CaseInsensitive) == 0;
        });
        if (!space.name.isEmpty() && !repeated && c.workspaces.size() < 20)
            c.workspaces << space;
    }
    out = c;
    return true;
}

UiCustom& uiCustom()
{
    static UiCustom custom = UiCustom::load();
    return custom;
}

} // namespace cartesio
