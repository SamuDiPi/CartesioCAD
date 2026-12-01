#pragma once

// Ricerca dei comandi (Ctrl+K): si scrive parte del nome e si sceglie dall'elenco, che dice anche dove sta il comando
// nella barra. Finestra senza cornice con qml/CommandSearch.qml: si chiude con Esc o cliccando fuori.

#include <QAction>
#include <QDialog>
#include <QPointer>
#include <QVariant>

#include <functional>
#include <vector>

class QQuickWidget;

namespace cartesio {

struct CommandEntry {
    QString id;        // objectName dell'azione (vuoto = non si può mettere fra i preferiti)
    QString name;
    QString where;     // "Disegno > Modifica"
    QString keywords;  // altri nomi e posti dello stesso comando
    QString command;   // parola da scrivere nella riga di comando (può mancare)
    QPointer<QAction> action;
};

// Comandi che corrispondono a tutte le parole cercate (senza accenti e maiuscole), i più vicini per primi.
std::vector<CommandEntry> searchCommands(const std::vector<CommandEntry>& all, const QString& query, int limit = 12);

class CommandSearch : public QDialog {
    Q_OBJECT
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)

public:
    CommandSearch(std::vector<CommandEntry> commands, QWidget* parent);
    ~CommandSearch() override;

    // Preferito sì/no di un comando e cambio (dalla stella accanto al risultato).
    std::function<bool(const QString& id)> isFavorite;
    std::function<void(const QString& id)> toggleFavorite;

    QVariantList results() const;
    Q_INVOKABLE void search(const QString& query);
    Q_INVOKABLE void run(int index);
    Q_INVOKABLE void favorite(int index);
    Q_INVOKABLE void cancel() { reject(); }

signals:
    void resultsChanged();

protected:
    void showEvent(QShowEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    std::vector<CommandEntry> commands_;
    std::vector<CommandEntry> found_;
    QQuickWidget* view_ = nullptr;
};

} // namespace cartesio
