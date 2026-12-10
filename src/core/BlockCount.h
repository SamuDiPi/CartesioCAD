#pragma once

// Conteggio dei blocchi (CONTABLOCCHI): quanti inserimenti di ogni blocco ci sono nel disegno, in una finestra o in
// una selezione, divisi per nome (e per layer, a richiesta). La tabella del conteggio tiene nel disegno il modo di
// contare (TableEntity::countLink) e si aggiorna all'apertura, al salvataggio, alla stampa e con AGGIORNACONTEGGI;
// le sue celle hanno sempre i valori scritti, così gli altri programmi li vedono.

#include "core/Document.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace cartesio {

struct BlockCountOptions {
    int space = 0;                 // spazio contato: 0 modello, id del layout; -1 tutti gli spazi
    bool byLayer = false;          // una riga per blocco e layer
    bool nested = false;           // anche i blocchi dentro i blocchi (moltiplicati per gli inserimenti)
    std::optional<BBox> window;    // solo gli inserimenti con il punto d'inserimento dentro
    std::string filter;            // nomi con * e ?, separati da virgole; vuoto = tutti
    std::vector<EntityId> only;    // solo questi oggetti (selezione: non resta nel collegamento della tabella)
};

struct BlockCountRow {
    std::string name;
    std::string layer;   // vuoto senza la divisione per layer
    long long count = 0;
};

// Righe in ordine di nome (e di layer). Non contano i blocchi anonimi (tabelle, quote, tratteggi), le tabelle e i
// riferimenti esterni; per i blocchi dinamici vale il nome del blocco dinamico.
std::vector<BlockCountRow> countBlocks(const Document& doc, const BlockCountOptions& options);
long long totalCount(const std::vector<BlockCountRow>& rows);

// Inserimenti del disegno (non annidati) del blocco `name` (maiuscole ignorate) contati con queste opzioni: per
// evidenziarli selezionandoli.
std::vector<EntityId> blockReferences(const Document& doc, const BlockCountOptions& options, const std::string& name);

// Modo di contare in un testo breve da salvare con la tabella, e ritorno. La selezione non si salva.
std::string blockCountLink(const BlockCountOptions& options);
bool parseBlockCountLink(const std::string& link, BlockCountOptions& options);

// Tabella del conteggio: intestazione (Blocco, Layer, Quantità), una riga per voce e il totale. Restituisce la
// tabella con il collegamento (vuoto se `link` è falso: tabella fissa, es. da una selezione).
std::unique_ptr<TableEntity> makeBlockCountTable(const Document& doc, const BlockCountOptions& options, Vec2 position,
                                                 double textHeight, bool link);
// Riempie la tabella con le righe; le colonne non si stringono (larghezze scelte a mano restano).
void fillBlockCountTable(TableEntity& table, const std::vector<BlockCountRow>& rows, bool byLayer);

// Aggiorna le tabelle collegate del disegno; restituisce quante sono cambiate. `undoable`: un passo da annullare;
// altrimenti senza cronologia (apertura del file, il disegno resta com'era stato salvato).
int refreshBlockCountTables(Document& doc, bool undoable);

} // namespace cartesio
