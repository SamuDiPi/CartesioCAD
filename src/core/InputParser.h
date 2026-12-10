#pragma once

#include "core/Expression.h"
#include "core/Vec2.h"

#include <optional>
#include <string>
#include <string_view>

namespace cartesio {

// Interpretazione del testo digitato nella riga di comando, con la sintassi:
//   10,20      punto assoluto
//   @5,0       punto relativo all'ultimo punto
//   50<30      punto polare assoluto (distanza<angolo in gradi)
//   @50<30     punto polare relativo
//   @          l'ultimo punto
//   25         valore numerico (es. raggio, o distanza nella direzione del cursore)
//   LINE, L    parola: nome di comando o opzione (convertita in maiuscolo)
// Al posto di ogni numero si può scrivere un calcolo (vedi core/Expression.h): "@1200/3,0", "100+50,200",
// "@2*500<45", "sqrt(2)*100". La virgola separa le coordinate solo fuori dalle parentesi: "max(1,2)" è un valore.
// Una parola di sole lettere resta una parola anche se è un nome noto al calcolo ("PI" è un'opzione; "(pi)" o
// "1*pi" sono il numero).
struct ParsedInput {
    enum class Kind { Empty, Point, Value, Word };

    Kind kind = Kind::Empty;
    Vec2 point;
    double value = 0.0;
    std::string word;
};

// Restituisce std::nullopt se il testo non è valido; in quel caso, se error non è nullo, vi scrive il motivo
// (in italiano) quando è un calcolo sbagliato, altrimenti lo lascia vuoto.
std::optional<ParsedInput> parseInput(std::string_view text, std::optional<Vec2> lastPoint,
                                      const ExpressionOptions& options = {}, std::string* error = nullptr);

} // namespace cartesio
