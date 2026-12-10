#pragma once

// Strumenti sui layer che toccano gli oggetti: unire layer (UNISCILAYER), eliminare un layer anche se usato
// (ELIMINALAYER), copiare oggetti su un altro layer (COPIASULAYER), riportare colore, tipo e spessore di linea a
// DaLayer (IMPOSTADALAYER). Ogni operazione è un solo passo da annullare, anche quando toglie dei layer.

#include "core/Document.h"

#include <string>
#include <vector>

namespace cartesio {

// Layer con questi nomi (separati da virgole, con * e ?, maiuscole ignorate): indici senza doppioni, in ordine.
std::vector<int> layersMatching(const Document& doc, const std::string& names);

// Oggetti che stanno su questi layer: nel disegno (tutti gli spazi) e dentro le definizioni dei blocchi.
struct LayerUsage {
    int objects = 0;
    int inBlocks = 0;
};
LayerUsage layerUsage(const Document& doc, const std::vector<int>& layers);

struct LayerToolResult {
    bool ok = false;
    std::string error;
    int objects = 0;        // oggetti del disegno spostati o eliminati
    int blockObjects = 0;   // oggetti dentro le definizioni dei blocchi spostati o eliminati
    std::vector<std::string> removedLayers;
    // Layer rimasti perché usati nei blocchi (senza l'opzione "anche nei blocchi").
    std::vector<std::string> keptLayers;
};

// Gli oggetti dei layer `sources` passano su `target` (dentro i blocchi solo con `insideBlocks`) e i layer di
// origine si eliminano. Il layer 0 e il layer di destinazione non si eliminano.
LayerToolResult mergeLayers(Document& doc, const std::vector<int>& sources, int target, bool insideBlocks);

// Elimina i layer e i loro oggetti (anche quelli dentro i blocchi con `insideBlocks`). Se il layer corrente sparisce
// diventa corrente il layer 0. Il layer 0 non si elimina.
LayerToolResult deleteLayers(Document& doc, const std::vector<int>& layers, bool insideBlocks);

// Copie degli oggetti sul layer `target` (gli originali restano). Restituisce gli id delle copie.
std::vector<EntityId> copyToLayer(Document& doc, const std::vector<EntityId>& ids, int target);

// Colore, tipo e spessore di linea DaLayer (anche gli attributi). Con `blockContents` anche gli oggetti dentro i
// blocchi usati dagli inserimenti scelti (e da quelli annidati), esclusi i riferimenti esterni.
struct ByLayerResult {
    int objects = 0;        // oggetti del disegno cambiati
    int blockObjects = 0;   // oggetti dentro i blocchi cambiati
    int blocks = 0;         // definizioni di blocco cambiate
};
ByLayerResult setByLayer(Document& doc, const std::vector<EntityId>& ids, bool blockContents);

} // namespace cartesio
