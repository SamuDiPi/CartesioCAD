#pragma once

// Sistemazione degli oggetti appena importati (disegni da PDF): scala vera da una distanza nota e punto di
// inserimento indicato nel disegno.

#include "core/commands/Command.h"

#include <memory>
#include <vector>

namespace cartesio {

// Con `calibrate` chiede due punti e la distanza vera fra loro e scala gli oggetti `ids` attorno al primo punto;
// con `place` chiede il punto in cui portare `base` (l'angolo della pagina) e li sposta. Invio salta il passo.
std::unique_ptr<Command> makePlaceImportedCommand(std::vector<EntityId> ids, Vec2 base, bool calibrate, bool place);

} // namespace cartesio
