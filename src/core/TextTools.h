#pragma once

// Strumenti per i testi: numerazione progressiva (sigle di circuiti, morsetti, punti luce), allineamento, unione di
// più testi in un testo multilinea, cambio di altezza e di giustificazione mantenendo la posizione.
// Solo logica, senza interfaccia: i comandi sono in commands/TextToolCommands.cpp.

#include "core/Entity.h"
#include "core/Vec2.h"

#include <memory>
#include <string>
#include <vector>

namespace cartesio {

// ------------------------------------------------------------------ numerazione

struct NumberingOptions {
    // Come entra il numero nel testo.
    enum class Mode {
        Replace,   // il testo diventa prefisso + numero + suffisso
        Before,    // prefisso + numero + suffisso davanti al testo che c'è
        After,     // in fondo al testo che c'è
        Inner,     // solo l'ultimo numero già presente nel testo ("QE C-3" -> "QE C-" + numero)
    };
    // Ordine in cui i testi ricevono i numeri.
    enum class Order { ByX, ByY, Selection };

    long long start = 1;
    long long step = 1;
    int digits = 0;   // cifre minime con gli zeri davanti (2 -> 01, 02...); 0 = come viene
    Mode mode = Mode::Inner;
    Order order = Order::Selection;
    std::string prefix;
    std::string suffix;
};

// Numero con almeno `digits` cifre (zeri davanti; il segno meno resta davanti agli zeri).
std::string paddedNumber(long long n, int digits);

// Posizione dell'ultimo numero (cifre consecutive) del testo; `mtext` = salta i codici di formattazione del testo
// multilinea (\H2.5; \W0.8; ...). Falso se non c'è.
bool lastNumberSpan(const std::string& text, bool mtext, std::size_t& begin, std::size_t& length);

// Nuovo contenuto di un testo che riceve il numero `n`. In modo Inner, se il numero vecchio aveva zeri davanti
// (es. "03") e non sono chieste cifre minime, si tiene la stessa larghezza; un testo senza numeri riceve il numero
// in fondo. Nei testi multilinea il numero si scrive fuori dai codici di formattazione.
std::string applyNumber(const std::string& text, long long n, const NumberingOptions& options, bool mtext = false);

// Ordine dei testi da numerare: indici di `positions` per X crescente (a pari X dall'alto in basso), per Y dall'alto
// in basso (a pari Y da sinistra a destra) o com'erano. Valori che differiscono meno di `tolerance` sono "pari".
std::vector<std::size_t> numberingOrder(const std::vector<Vec2>& positions, NumberingOptions::Order order,
                                        double tolerance = 0.0);

// Numeri in ordine: start, start + step...
std::vector<long long> numberSequence(std::size_t count, long long start, long long step);

// ------------------------------------------------------------------ allineamento

// Punto di inserimento visibile di un testo (la maniglia): quello di allineamento se il testo non è sinistra/linea di
// base.
Vec2 textInsertionPoint(const TextEntity& t);
// Sposta il testo in modo che il punto di inserimento visibile vada in `p`.
void moveTextInsertion(TextEntity& t, Vec2 p);

enum class TextAlignMode {
    SameX,        // stessa X del riferimento `a`
    SameY,        // stessa Y del riferimento `a`
    OnLine,       // proiettati sulla retta a-b
    Distribute,   // in fila da a a b, a distanze uguali, nell'ordine in cui stanno lungo a-b
};
// Nuove posizioni dei punti di inserimento.
std::vector<Vec2> alignedPositions(const std::vector<Vec2>& points, TextAlignMode mode, Vec2 a, Vec2 b = {});

// ------------------------------------------------------------------ unione

// Testo di un TEXT da mettere in un MTEXT: barre rovesciate e graffe protette (i codici %% restano).
std::string escapeForMText(const std::string& text);
// Testi su una riga uniti in un testo multilinea: dall'alto in basso (a pari altezza da sinistra a destra), con
// stile, altezza, rotazione, layer e colore del primo; il riquadro parte dall'angolo in alto a sinistra del primo.
// nullptr se la lista è vuota.
std::unique_ptr<MTextEntity> mergeTexts(const std::vector<const TextEntity*>& texts);

// ------------------------------------------------------------------ altezza e giustificazione

// Altezza nuova: il punto di inserimento resta dov'è.
void setTextHeight(Entity& e, double height);

// Giustificazione del testo su una riga (TextEntity::HAlign/VAlign; Aligned e Fit non ammessi): il testo resta
// dove si vede, cambia solo il punto di inserimento. Falso se l'oggetto non è un testo o la giustificazione non va.
bool setTextJustification(TextEntity& t, int hAlign, int vAlign);
// Attacco del testo multilinea (1..9): il riquadro resta fermo.
bool setMTextAttachment(MTextEntity& m, int attachment);

// Giustificazione da una sigla: S, C, D, A, M, F (come nel comando TESTO) e le combinazioni AS, AC, AD, MS, MC, MD,
// BS, BC, BD (Alto/Mezzo/Basso + Sinistra/Centro/Destra). Falso se non riconosciuta.
bool parseJustification(const std::string& code, int& hAlign, int& vAlign, int& attachment);

} // namespace cartesio
