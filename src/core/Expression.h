#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace cartesio {

// Calcoli scritti al posto di un numero nella riga di comando e nell'input dinamico, es. "1200/3",
// "sqrt(2)*100", "(10+5)*2^3", "1m+20cm". Interprete scritto a mano (discesa ricorsiva), senza eccezioni
// in uscita e con limiti stretti su lunghezza e annidamento: il testo arriva dall'utente o da uno script.
//
// Sintassi:
//   numeri         12  12.5  .5  1e3        (punto decimale: la virgola separa le coordinate)
//   operatori      + - * / ^ e parentesi; il meno davanti (-2^2 = -4, come in matematica)
//   costante       pi
//   funzioni       sqrt abs round(x[,decimali]) min(a,b,...) max(a,b,...)
//                  sin cos tan (angolo in gradi)   asin acos atan(y[,x]) (risultato in gradi)
//   unità          mm cm m dopo un numero o una parentesi (es. 1.5m, (2+3)cm): convertite nelle unità del
//                  disegno; ammesse solo se il disegno ha unità note (metersPerUnit > 0)
//
// Nomi di funzioni, costanti e unità senza distinzione fra maiuscole e minuscole.

struct ExpressionOptions {
    double metersPerUnit = 0.0;   // metri per unità del disegno; 0 = unità sconosciute, niente suffissi
};

struct ExpressionResult {
    std::optional<double> value;  // sempre un numero finito quando c'è
    std::string error;            // spiegazione in italiano quando value è vuoto
};

constexpr std::size_t kMaxExpressionLength = 256;
constexpr int kMaxExpressionDepth = 32;

ExpressionResult evaluateExpression(std::string_view text, const ExpressionOptions& options = {});

// Metri per unità dei codici di $INSUNITS usati nei disegni tecnici; 0 per "senza unità" o codici non gestiti.
double metersPerInsUnit(int code);

} // namespace cartesio
