#pragma once

// Campi nei testi: pezzi di testo che si aggiornano da soli (data, nome e percorso del file, nome del foglio, numero di
// fogli, scala della finestra, area e lunghezza di un oggetto).
//
// Un testo con campi tiene il modello in TextEntity::fieldTemplate / MTextEntity::fieldTemplate: il testo con i codici
//   %<DATA dd/MM/yyyy>%   %<NOMEFILE>%  %<NOMEFILE S>% (senza estensione)   %<PERCORSO>%   %<FOGLIO>%
//   %<NUMFOGLI>%   %<SCALA>%  %<SCALA id>% (finestra indicata)   %<AREA id fattore decimali>%
//   %<LUNGHEZZA id fattore decimali>%
// e in `text` sempre l'ultimo valore calcolato: qualunque programma che apre il file vede il valore giusto.
// `fieldValue` è il testo scritto dall'ultimo aggiornamento: se `text` non è più quello (testo cambiato a mano, anche in
// un altro programma) i campi non valgono più e si tolgono al primo aggiornamento.

#include "core/Document.h"

#include <ctime>
#include <map>
#include <string>
#include <vector>

namespace cartesio {

// Un codice %<...>% trovato nel modello.
struct FieldToken {
    std::size_t begin = 0;   // posizione di "%<"
    std::size_t end = 0;     // subito dopo ">%"
    std::string name;        // DATA, NOMEFILE...
    std::string args;        // il resto, spazi compresi
};
// Codici dei campi conosciuti, in ordine. I pezzi "%<...>%" con un nome sconosciuto restano testo normale.
std::vector<FieldToken> parseFieldTokens(const std::string& tpl);
bool isKnownField(const std::string& name);

// Data e ora con un formato: d dd (giorno), ddd dddd (nome del giorno), M MM (mese), MMM MMMM (nome del mese),
// yy yyyy (anno), H HH (ore), m mm (minuti), s ss (secondi); testo fra apici singoli preso così com'è; gli altri
// caratteri restano. Nomi in italiano.
std::string formatFieldDate(const std::tm& when, const std::string& format);
// Misura moltiplicata per `factor` con `decimals` decimali (0..8) e la virgola come separatore.
std::string formatFieldMeasure(double value, double factor, int decimals);

// Lunghezza (linee, archi, cerchi, polilinee, ellissi, spline) e area (polilinee chiuse, cerchi, ellissi intere,
// tratteggi) di un oggetto. Falso se l'oggetto non ce l'ha.
bool entityLength(const Entity& e, double& length);
bool entityArea(const Entity& e, double& area);

// Dati che non stanno nel documento.
struct FieldContext {
    std::string filePath;   // percorso del disegno (vuoto = mai salvato)
    std::tm now{};          // data e ora dell'aggiornamento
};
FieldContext currentFieldContext(const Document& doc);

// Valore di un campo per il testo `owner` (lo spazio dell'oggetto decide foglio e scala). "####" se non si può
// calcolare (oggetto cancellato, finestra mancante...).
std::string evaluateField(const FieldToken& token, const Document& doc, const Entity& owner, const FieldContext& ctx);
// Modello con i campi sostituiti dai valori. `mtext` = i valori si proteggono per il testo multilinea (barre rovesciate
// e graffe dei percorsi).
std::string evaluateFieldTemplate(const std::string& tpl, const Document& doc, const Entity& owner,
                                  const FieldContext& ctx, bool mtext);

// Modello dei campi di un testo o testo multilinea (nullptr se l'oggetto non è un testo).
const std::string* fieldTemplateOf(const Entity& e);
bool hasFields(const Entity& e);

// Id degli oggetti citati dai campi del modello (AREA, LUNGHEZZA, SCALA con id).
std::vector<EntityId> fieldReferences(const std::string& tpl);
// Modello con gli id cambiati secondo `map` (vecchio -> nuovo); gli id senza corrispondenza diventano 0 (campo che
// mostra "####").
std::string remapFieldReferences(const std::string& tpl, const std::map<EntityId, EntityId>& map);

// Aggiunge un campo a un testo: il modello diventa quello vecchio (o il testo, se non ne aveva) + `code`, il testo
// il valore calcolato. Falso se l'oggetto non è un testo.
bool appendField(Entity& e, const std::string& code, const Document& doc, const FieldContext& ctx);

// Esito di updateFields.
struct FieldUpdate {
    int texts = 0;      // testi con campi trovati
    int changed = 0;    // testi il cui valore è cambiato
    int detached = 0;   // testi cambiati a mano: campi tolti
};
// Ricalcola tutti i campi del disegno. `undoable` = un solo passo di annullamento; altrimenti senza cronologia
// (all'apertura, al salvataggio e alla stampa il disegno non deve sembrare modificato da un passo in più).
FieldUpdate updateFields(Document& doc, const FieldContext& ctx, bool undoable);

} // namespace cartesio
