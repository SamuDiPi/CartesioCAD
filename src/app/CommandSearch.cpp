#include "app/CommandSearch.h"

#include "app/QmlUi.h"
#include "app/Theme.h"

#include <QEvent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace cartesio {

namespace {

// Minuscole senza accenti: "Proprietà" si trova anche scrivendo "proprieta".
QString plain(const QString& text)
{
    QString out;
    for (const QChar c : text.toLower().normalized(QString::NormalizationForm_D))
        if (c.category() != QChar::Mark_NonSpacing)
            out += c;
    return out;
}

// Quanto è vicina una parola cercata: 0 è la migliore, -1 non corrisponde.
int wordScore(const QString& word, const QString& name, const QString& command, const QString& where,
              const QString& keywords)
{
    if (command == word || name == word)
        return 0;
    if (name.startsWith(word))
        return 1;
    if (name.contains(QLatin1Char(' ') + word))
        return 2;
    if (command.startsWith(word))
        return 3;
    if (name.contains(word))
        return 4;
    // Nei posti singolare e plurale valgono lo stesso: "quota" trova anche il gruppo "Quote".
    const QString stem = word.size() >= 5 ? word.chopped(1) : word;
    if (where.startsWith(stem) || where.contains(QLatin1Char(' ') + stem))
        return 6;
    if (keywords.contains(QLatin1Char(' ') + stem))
        return 7;
    return -1;
}

} // namespace

std::vector<CommandEntry> searchCommands(const std::vector<CommandEntry>& all, const QString& query, int limit)
{
    const QStringList words = plain(query).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    std::vector<std::pair<int, const CommandEntry*>> hits;
    for (const CommandEntry& e : all) {
        if (words.isEmpty())
            break;
        const QString name = plain(e.name), command = plain(e.command), where = plain(e.where),
                      keywords = QLatin1Char(' ') + plain(e.keywords);
        int score = 0;
        for (const QString& w : words) {
            const int s = wordScore(w, name, command, where, keywords);
            if (s < 0) {
                score = -1;
                break;
            }
            score += s;
        }
        if (score >= 0)
            hits.emplace_back(score, &e);
    }
    std::stable_sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) {
        return a.first != b.first ? a.first < b.first : a.second->name.size() < b.second->name.size();
    });
    std::vector<CommandEntry> out;
    for (const auto& [score, entry] : hits) {
        if (static_cast<int>(out.size()) >= limit)
            break;
        out.push_back(*entry);
    }
    return out;
}

CommandSearch::CommandSearch(std::vector<CommandEntry> commands, QWidget* parent)
    : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint), commands_(std::move(commands))
{
    setWindowTitle(tr("Cerca un comando"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    view_ = makeQuickWidget(this, theme::kWindow);
    view_->setResizeMode(QQuickWidget::SizeRootObjectToView);
    view_->rootContext()->setContextProperty(QStringLiteral("finder"), this);
    layout->addWidget(view_);
    resize(theme::scaledSize(560, 440, this));
}

// Il QML legge il modello (this): va eliminato prima.
CommandSearch::~CommandSearch()
{
    delete view_;
}

void CommandSearch::showEvent(QShowEvent* event)
{
    if (view_->source().isEmpty())
        view_->setSource(QUrl(QStringLiteral("qrc:/qml/CommandSearch.qml")));
    QDialog::showEvent(event);
    view_->setFocus();
}

void CommandSearch::changeEvent(QEvent* event)
{
    QDialog::changeEvent(event);
    if (event->type() == QEvent::ActivationChange && isVisible() && !isActiveWindow())
        QTimer::singleShot(0, this, &QDialog::reject);   // clic fuori dalla finestra
}

QVariantList CommandSearch::results() const
{
    QVariantList out;
    for (const CommandEntry& e : found_) {
        const bool enabled = e.action && e.action->isEnabled();
        out << QVariantMap{
            {QStringLiteral("name"), e.name},
            {QStringLiteral("where"), e.where},
            {QStringLiteral("command"), e.command},
            {QStringLiteral("keys"), e.action ? e.action->shortcut().toString(QKeySequence::NativeText) : QString()},
            {QStringLiteral("icon"), e.action ? IconProvider::url(e.action->icon()) : QString()},
            {QStringLiteral("enabled"), enabled},
            {QStringLiteral("canFavorite"), !e.id.isEmpty()},
            {QStringLiteral("favorite"), !e.id.isEmpty() && isFavorite && isFavorite(e.id)}};
    }
    return out;
}

void CommandSearch::search(const QString& query)
{
    found_ = searchCommands(commands_, query);
    emit resultsChanged();
}

void CommandSearch::run(int index)
{
    if (index < 0 || index >= static_cast<int>(found_.size()))
        return;
    const QPointer<QAction> action = found_[static_cast<std::size_t>(index)].action;
    if (!action || !action->isEnabled())
        return;
    accept();
    // Dopo la chiusura: il comando può aprire un'altra finestra. Un pulsante con il solo menu non ha un comando.
    QTimer::singleShot(0, action, [action] {
        if (action)
            action->trigger();
    });
}

void CommandSearch::favorite(int index)
{
    if (index < 0 || index >= static_cast<int>(found_.size()) || !toggleFavorite)
        return;
    const QString id = found_[static_cast<std::size_t>(index)].id;
    if (id.isEmpty())
        return;
    toggleFavorite(id);
    emit resultsChanged();
}

} // namespace cartesio
