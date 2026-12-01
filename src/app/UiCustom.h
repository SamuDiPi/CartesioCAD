#pragma once

// Personalizzazione dell'interfaccia: preferiti, accesso rapido, scorciatoie, alias, barra di stato, aspetto e spazi di
// lavoro. Si salva come un solo testo JSON, lo stesso formato del file che si esporta e si importa: niente percorsi,
// file recenti, stampanti o dati dei disegni.
// I comandi si indicano con l'identificativo della loro QAction (objectName), che non cambia con la lingua.

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

namespace cartesio {

struct Workspace {
    QString name;
    QString tab;                 // scheda della barra; con un'altra lingua non si trova e resta quella aperta
    QList<bool> panels;          // come MainView::Panel
    int leftWidth = 320;
    int rightWidth = 440;
};

struct UiCustom {
    enum Theme { Dark = 0, Light = 1, System = 2 };
    enum RibbonMode { Names = 0, IconsOnly = 1, Closed = 2 };
    static constexpr int kAccents = 5;   // corallo, petrolio, blu, verde, ambra
    static constexpr int kMaxCommands = 60;

    int theme = Dark;
    int accent = 0;
    int textSize = 0;            // 0 normale, 1 grande
    int ribbonMode = Names;
    QStringList favorites;
    QStringList quick = defaultQuick();
    QStringList hiddenToggles;   // pulsanti della barra di stato nascosti
    QMap<QString, QString> shortcuts;   // identificativo -> tasti (testo portabile; vuoto = nessuna scorciatoia)
    QMap<QString, QString> aliases;     // abbreviazione -> comando
    QList<Workspace> workspaces;

    static QStringList defaultQuick();
    static UiCustom load();
    void save() const;

    QJsonObject toJson() const;
    // Legge solo le voci conosciute e con valori ammessi; il resto si ignora. `error` se non è un file di preferenze.
    static bool fromJson(const QByteArray& text, UiCustom& out, QString* error = nullptr);

    // Abbreviazione valida: lettere, cifre e "_", non solo cifre, al massimo 20 caratteri.
    static bool validAlias(const QString& alias);
};

// Personalizzazione corrente (caricata alla prima richiesta).
UiCustom& uiCustom();

} // namespace cartesio
