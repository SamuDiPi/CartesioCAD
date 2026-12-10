#pragma once

// Strumenti su blocchi, file e spazi:
//  - BLOCCOSUFILE: un blocco, o degli oggetti con un punto base, in un disegno nuovo da salvare a parte, con i layer,
//    i tipi di linea, gli stili e i blocchi annidati che servono;
//  - SPOSTASPAZIO: oggetti dal layout al modello attraverso una finestra (o dal modello al layout), scalati con la
//    scala della finestra così da apparire uguali sul foglio.

#include "core/Document.h"

#include <string>
#include <vector>

namespace cartesio {

// Disegno nuovo (`out` appena creato) con le copie degli oggetti, spostate in modo che `base` vada nell'origine,
// tutte nello spazio modello (le finestre dei layout non si copiano). Restituisce quanti oggetti ha copiato.
int extractObjects(const Document& src, const std::vector<EntityId>& ids, Vec2 base, Document& out);
// Il contenuto del blocco `name` con il suo punto base nell'origine. False se il blocco non c'è o è un riferimento
// esterno.
bool extractBlock(const Document& src, const std::string& name, Document& out, std::string* error = nullptr);

// Da spazio carta a modello attraverso la finestra `vp` (e ritorno): le coordinate passano per la scala e il centro
// della finestra, la scala del tipo di linea si adatta. Restituiscono quanti oggetti hanno spostato (le finestre
// non si spostano). Un passo da annullare.
int moveToModel(Document& doc, const std::vector<EntityId>& ids, const ViewportEntity& vp);
int moveToLayout(Document& doc, const std::vector<EntityId>& ids, const ViewportEntity& vp);
// Trasformazione dal foglio al modello attraverso la finestra.
Affine paperToModel(const ViewportEntity& vp);

} // namespace cartesio
