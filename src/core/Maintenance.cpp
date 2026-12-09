#include "core/Maintenance.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <set>

namespace cartesio::maintenance {

namespace {

// ------------------------------------------------------------------ schede interne
// Scritte per CartesioCAD: descrizioni generali e frequenze proposte, da confermare caso per caso con le istruzioni
// dei costruttori e le regole applicabili all'opera.

Activity act(const char* d, int months, Who who) { return Activity{d, months, who}; }

std::vector<Card> makeCards()
{
    std::vector<Card> c;
    const auto add = [&c](Card card) {
        card.origin = "CartesioCAD";
        c.push_back(std::move(card));
    };
    add({"quadro-bt", "Quadro elettrico di bassa tensione", "Quadri e protezioni",
         "Involucro con gli apparecchi di protezione, comando e sezionamento che alimenta e protegge i circuiti a valle: "
         "carpenteria, sbarre e cablaggi, morsettiere, targhe e schema.",
         "Il quadro va tenuto chiuso; lo aprono e ci lavorano solo persone esperte o avvertite. Le manovre degli "
         "apparecchi si fanno dal fronte. Davanti al quadro lo spazio resta libero e asciutto; non si appoggiano oggetti "
         "sopra o dentro l'involucro. Ogni modifica va riportata sullo schema conservato nel quadro.",
         {"Protezione contro i contatti diretti e la penetrazione di corpi solidi e acqua pari al grado IP di progetto",
          "Temperatura interna entro i limiti degli apparecchi installati",
          "Collegamenti serrati, senza surriscaldamenti", "Targhe e schema leggibili e aggiornati"},
         {"Surriscaldamento di morsetti o sbarre", "Polvere, umidità o condensa all'interno", "Portelle e serrature danneggiate",
          "Targhe mancanti o illeggibili", "Odore di bruciato o rumori anomali", "Schema non aggiornato"},
         {act("Controllo a vista dell'involucro, delle portelle e delle segnalazioni", 6, Who::User),
          act("Controllo dei serraggi dei collegamenti e delle sbarre", 12, Who::Technician),
          act("Controllo termografico dei collegamenti sotto carico", 24, Who::Technician),
          act("Controllo della continuità dei conduttori di protezione nel quadro", 24, Who::Technician)},
         {act("Pulizia interna con aspirazione della polvere, a quadro fuori tensione", 12, Who::Technician),
          act("Serraggio dei collegamenti allentati e sostituzione dei componenti danneggiati", 0, Who::Technician),
          act("Aggiornamento dello schema e delle targhe dopo ogni modifica", 0, Who::Qualified)},
         "Istruzioni del costruttore del quadro; dichiarazione di conformità dell'impianto.",
         "quadro; centralino; armadio elettrico; qgbt; quadretto", ""});
    add({"interruttore-mt", "Interruttore automatico magnetotermico", "Quadri e protezioni",
         "Apparecchio che apre il circuito in caso di sovraccarico o cortocircuito e permette di sezionarlo per la manovra.",
         "Si riarma solo dopo aver individuato ed eliminato la causa dell'intervento. Non va sostituito con un "
         "apparecchio di corrente nominale diversa senza verifica del progettista.",
         {"Intervento coordinato con la portata della linea protetta", "Manovra regolare, senza impuntamenti"},
         {"Interventi ripetuti senza causa evidente", "Leva dura o bloccata", "Riscaldamento o annerimento dei morsetti"},
         {act("Prova di manovra di apertura e chiusura", 12, Who::Technician),
          act("Controllo dei serraggi e della temperatura dei morsetti", 12, Who::Technician)},
         {act("Sostituzione dell'apparecchio guasto con uno di caratteristiche uguali", 0, Who::Qualified)},
         "Istruzioni del costruttore.", "magnetotermic; interruttore automatico; automatico; mcb", ""});
    add({"interruttore-diff", "Interruttore differenziale", "Quadri e protezioni",
         "Apparecchio che apre il circuito quando una corrente verso terra supera la soglia, per la protezione delle "
         "persone e contro gli incendi.",
         "Il tasto di prova va premuto alle scadenze indicate: l'apparecchio deve aprire subito. Se interviene spesso "
         "si chiama il manutentore; non si esclude né si sostituisce con un apparecchio di soglia diversa.",
         {"Intervento alla prova con il tasto", "Tempo e corrente di intervento entro i valori di targa"},
         {"Mancato intervento alla prova", "Interventi intempestivi", "Leva dura o bloccata"},
         {act("Prova di intervento con il tasto di prova", 6, Who::User),
          act("Misura della corrente e del tempo di intervento con lo strumento", 24, Who::Technician)},
         {act("Ricerca delle dispersioni verso terra in caso di interventi ripetuti", 0, Who::Technician),
          act("Sostituzione dell'apparecchio guasto con uno di caratteristiche uguali", 0, Who::Qualified)},
         "Istruzioni del costruttore.", "differenzial; salvavita; rcd; relè differenzial; toroide", ""});
    add({"interruttore-potenza", "Interruttore scatolato o aperto", "Quadri e protezioni",
         "Interruttore di potenza per le partenze principali, con sganciatori regolabili ed eventuali accessori "
         "(bobine, contatti, motori di manovra).",
         "Le regolazioni degli sganciatori si cambiano solo su indicazione del progettista e vanno annotate. Le "
         "manovre si fanno con le protezioni del quadro chiuse.",
         {"Regolazioni uguali a quelle di progetto", "Manovra e sgancio regolari", "Contatti senza usura eccessiva"},
         {"Regolazioni diverse da quelle annotate", "Manovra difficoltosa", "Riscaldamento dei terminali", "Accessori non funzionanti"},
         {act("Controllo delle regolazioni degli sganciatori", 12, Who::Technician),
          act("Prova di apertura con gli accessori di sgancio", 12, Who::Technician),
          act("Controllo termografico dei terminali sotto carico", 24, Who::Technician)},
         {act("Manutenzione dei meccanismi e dei contatti secondo il costruttore", 60, Who::Technician),
          act("Sostituzione dei componenti usurati", 0, Who::Qualified)},
         "Istruzioni del costruttore.", "scatolat; interruttore aperto; interruttore di potenza; mccb; acb", ""});
    add({"sezionatore", "Sezionatore e interruttore di manovra", "Quadri e protezioni",
         "Apparecchio per separare un circuito dalla rete e mettere in sicurezza le parti a valle.",
         "Il sezionamento si fa senza carico se l'apparecchio non è adatto a interromperlo; durante i lavori si blocca "
         "in posizione aperta.",
         {"Separazione visibile o segnalata in modo sicuro", "Manovra regolare"},
         {"Manovra difficoltosa", "Indicatore di posizione non affidabile", "Riscaldamento dei morsetti"},
         {act("Prova di manovra e controllo dell'indicatore di posizione", 12, Who::Technician)},
         {act("Sostituzione dell'apparecchio guasto", 0, Who::Qualified)},
         "Istruzioni del costruttore.", "sezionator; manovra; interruttore di manovra; ims", ""});
    add({"fusibili", "Fusibili e portafusibili", "Quadri e protezioni",
         "Protezione contro il cortocircuito e il sovraccarico con cartucce sostituibili.",
         "Le cartucce si sostituiscono a circuito sezionato con cartucce dello stesso tipo e della stessa corrente.",
         {"Cartucce del tipo e della corrente di progetto", "Contatti puliti e serrati"},
         {"Cartuccia di tipo diverso", "Contatti ossidati o surriscaldati", "Portafusibile danneggiato"},
         {act("Controllo del tipo delle cartucce e dello stato dei contatti", 12, Who::Technician)},
         {act("Sostituzione delle cartucce intervenute", 0, Who::Technician)},
         "Istruzioni del costruttore.", "fusibil; portafusibil", ""});
    add({"spd", "Limitatore di sovratensione (SPD)", "Quadri e protezioni",
         "Apparecchio che scarica verso terra le sovratensioni di origine atmosferica o di manovra.",
         "L'indicatore di stato si guarda alle scadenze indicate e dopo ogni temporale forte: se segnala la fine "
         "della vita va chiamato il manutentore.",
         {"Indicatore di stato nella posizione di funzionamento", "Collegamento a terra corto e serrato"},
         {"Indicatore di fine vita", "Cartuccia mancante", "Collegamento a terra allentato"},
         {act("Controllo dell'indicatore di stato", 6, Who::User),
          act("Controllo dei collegamenti e della protezione a monte", 12, Who::Technician)},
         {act("Sostituzione delle cartucce a fine vita con altre dello stesso tipo", 0, Who::Technician)},
         "Istruzioni del costruttore.", "scaricator; spd; sovratension; limitator", ""});
    add({"strumenti", "Strumenti di misura e analizzatori", "Quadri e protezioni",
         "Strumenti per la lettura delle grandezze elettriche: tensioni, correnti, potenze, energia.",
         "Le letture anomale si segnalano al manutentore; i trasformatori di corrente non si aprono mai con il circuito "
         "secondario in tensione.",
         {"Letture coerenti con i carichi", "Display e comunicazione funzionanti"},
         {"Letture assenti o incoerenti", "Display spento"},
         {act("Confronto delle letture con uno strumento portatile", 24, Who::Technician)},
         {act("Sostituzione dello strumento guasto", 0, Who::Technician)},
         "Istruzioni del costruttore.", "strumento; multimetr; analizzator; contator; voltmetr; amperometr", ""});
    add({"cavi", "Linee in cavo", "Distribuzione",
         "Cavi di alimentazione dei quadri e dei circuiti terminali, posati nelle vie cavi.",
         "Le linee non vanno sovraccaricate con utenze non previste. Nelle vie cavi non si aggiungono cavi senza "
         "verificare il riempimento e la portata.",
         {"Isolamento verso terra e fra i conduttori adeguato", "Temperatura di esercizio entro i limiti",
          "Guaine integre e cavi identificati"},
         {"Guaine danneggiate, schiacciate o surriscaldate", "Isolamento ridotto", "Identificazioni mancanti"},
         {act("Controllo a vista delle guaine nei tratti accessibili", 12, Who::Technician),
          act("Misura della resistenza di isolamento delle linee principali", 60, Who::Technician)},
         {act("Sostituzione dei tratti di cavo danneggiati", 0, Who::Qualified)},
         "Istruzioni del costruttore dei cavi.", "cavo; cavi; conduttor; fg16; fg18; fg17; fs17; n07; linea in cavo", ""});
    add({"tubazioni", "Tubazioni protettive e cassette di derivazione", "Distribuzione",
         "Tubi rigidi e flessibili, a vista o incassati, con le cassette di derivazione e i raccordi.",
         "Le cassette restano chiuse con i coperchi; non si fanno passare nei tubi cavi di sistemi diversi senza "
         "separazione.",
         {"Continuità della protezione meccanica", "Grado di protezione delle cassette mantenuto", "Fissaggi stabili"},
         {"Tubi rotti o staccati", "Coperchi mancanti", "Infiltrazioni d'acqua nelle cassette"},
         {act("Controllo a vista di tubi, raccordi e coperchi nei tratti a vista", 12, Who::Technician)},
         {act("Ripristino dei tratti danneggiati e dei coperchi", 0, Who::Technician)},
         "", "tubo; tubi; tubazion; corrugat; guaina; cassett; scatola di derivazion", ""});
    add({"canali", "Canali e passerelle portacavi", "Distribuzione",
         "Canali chiusi e passerelle con i loro accessori e staffaggi.",
         "Non si appoggiano carichi sulle passerelle; i coperchi dei canali restano montati.",
         {"Stabilità degli staffaggi", "Continuità del collegamento a terra se metallici", "Coperchi e separatori al loro posto"},
         {"Staffe allentate o deformate", "Coperchi mancanti", "Corrosione", "Accumulo di polvere"},
         {act("Controllo a vista di staffaggi, coperchi e giunzioni", 12, Who::Technician),
          act("Controllo della continuità a terra dei tratti metallici", 60, Who::Technician)},
         {act("Pulizia e ripristino di staffe e coperchi", 0, Who::Technician)},
         "", "canale; canal; passerell; canalin; portacav", ""});
    add({"cavidotti", "Cavidotti interrati e pozzetti", "Distribuzione",
         "Tubi interrati per i cavi all'esterno con i pozzetti di ispezione e i chiusini.",
         "I chiusini restano chiusi; sopra i tracciati non si scava senza conoscere la posizione dei cavidotti.",
         {"Pozzetti asciutti e accessibili", "Chiusini integri e carrabili dove previsto"},
         {"Acqua o detriti nei pozzetti", "Chiusini rotti o mancanti", "Cedimenti del terreno lungo il tracciato"},
         {act("Ispezione dei pozzetti e dei chiusini", 12, Who::Technician)},
         {act("Pulizia dei pozzetti e sostituzione dei chiusini danneggiati", 0, Who::Technician)},
         "", "cavidott; pozzett; interrat; chiusin", ""});
    add({"terra", "Impianto di terra", "Terra e fulmini",
         "Dispersori, conduttore di terra, collettore principale, conduttori di protezione e collegamenti equipotenziali.",
         "I collegamenti a terra non si scollegano; i nuovi apparecchi e le nuove masse vanno collegati dal manutentore.",
         {"Resistenza di terra coordinata con le protezioni", "Continuità dei conduttori di protezione ed equipotenziali",
          "Collegamenti serrati e senza corrosione"},
         {"Collegamenti allentati o corrosi", "Conduttori interrotti", "Valori di resistenza aumentati"},
         {act("Controllo a vista del collettore e dei collegamenti accessibili", 12, Who::Technician),
          act("Misura della resistenza di terra e prova della continuità dei conduttori di protezione", 24, Who::Technician),
          act("Verifica periodica dove prevista per i luoghi di lavoro (D.P.R. 462/2001): ogni 5 anni, ogni 2 anni nei "
              "cantieri, nei locali a uso medico e negli ambienti a maggior rischio in caso d'incendio", 60, Who::Verifier)},
         {act("Ripristino dei collegamenti allentati o corrosi", 0, Who::Technician)},
         "D.P.R. 462/2001; D.Lgs. 81/2008.", "terra; dispersor; collettor; equipotenzial; nodo equipotenzial; picchett", ""});
    add({"lps", "Impianto di protezione contro i fulmini", "Terra e fulmini",
         "Captatori, calate, dispersori e collegamenti che conducono a terra la corrente del fulmine.",
         "Non si fissano antenne o altri impianti sui captatori e sulle calate; dopo una fulminazione si chiama il manutentore.",
         {"Continuità di captatori e calate", "Fissaggi stabili", "Collegamento all'impianto di terra"},
         {"Calate staccate o interrotte", "Corrosione dei giunti", "Danni dopo una fulminazione"},
         {act("Controllo a vista di captatori, calate e giunti", 12, Who::Technician),
          act("Verifica periodica dove prevista per i luoghi di lavoro (D.P.R. 462/2001)", 60, Who::Verifier)},
         {act("Ripristino delle parti danneggiate", 0, Who::Qualified)},
         "D.P.R. 462/2001.", "parafulmin; captator; fulmin; calat; lps", ""});
    add({"prese-comandi", "Prese e apparecchi di comando", "Utilizzatori",
         "Prese a spina, interruttori, deviatori e pulsanti dei circuiti terminali con le loro scatole e placche.",
         "Le spine si inseriscono e tolgono tenendo la spina, non il cavo; non si usano adattatori multipli in "
         "cascata; le placche rotte si fanno sostituire.",
         {"Placche integre", "Contatti saldi, senza riscaldamento", "Grado di protezione adatto al locale"},
         {"Placche rotte", "Prese allentate o annerite", "Comandi che non rispondono"},
         {act("Controllo a vista di placche e prese", 12, Who::User),
          act("Controllo della continuità del conduttore di protezione delle prese", 60, Who::Technician)},
         {act("Sostituzione dei frutti e delle placche danneggiate", 0, Who::Technician)},
         "", "presa; prese; deviator; invertitor; pulsant; comando; frutto; interruttore luce; schuko", ""});
    add({"illuminazione", "Apparecchi di illuminazione", "Utilizzatori",
         "Apparecchi di illuminazione ordinaria interni ed esterni con le loro sorgenti e alimentatori.",
         "La pulizia si fa ad apparecchio spento e freddo; le sorgenti si sostituiscono con altre delle stesse "
         "caratteristiche.",
         {"Illuminamento adeguato all'uso del locale", "Apparecchi puliti e ben fissati", "Grado di protezione mantenuto"},
         {"Sorgenti spente o tremolanti", "Diffusori sporchi o rotti", "Fissaggi allentati", "Ingresso di acqua o insetti"},
         {act("Controllo del funzionamento", 6, Who::User),
          act("Controllo dei fissaggi e del grado di protezione", 24, Who::Technician)},
         {act("Pulizia di diffusori e ottiche", 12, Who::Technician),
          act("Sostituzione di sorgenti e alimentatori guasti", 0, Who::Technician)},
         "Istruzioni del costruttore.",
         "lampad; illuminazion; plafonier; punto luce; luce; luci; faretto; proiettor; downlight; lampion; armatura stradal; apparecchio illuminant", ""});
    add({"illuminazione-sicurezza", "Illuminazione di sicurezza", "Utilizzatori",
         "Apparecchi che illuminano le vie di esodo e segnalano le uscite quando manca la rete, autonomi o alimentati "
         "da una sorgente centralizzata.",
         "Le spie di presenza rete e di carica si guardano alle scadenze indicate; gli apparecchi non si coprono e "
         "non si spostano. Le prove e il loro esito si annotano nel registro.",
         {"Accensione alla mancanza di rete", "Autonomia dichiarata in progetto", "Segnaletica visibile"},
         {"Spie spente o in allarme", "Autonomia ridotta", "Batterie esaurite", "Apparecchi coperti o danneggiati"},
         {act("Controllo delle spie di presenza rete e di carica", 1, Who::User),
          act("Prova di accensione simulando la mancanza di rete", 6, Who::Technician),
          act("Prova di autonomia completa e annotazione nel registro", 12, Who::Technician)},
         {act("Sostituzione delle batterie a fine vita secondo il costruttore", 0, Who::Technician),
          act("Sostituzione degli apparecchi guasti", 0, Who::Technician)},
         "Istruzioni del costruttore; registro dei controlli.",
         "emergenz; illuminazione di sicurezza; lampada di sicurezza; segnaletic; uscita di sicurezza; autonom", ""});
    add({"ups", "Gruppo di continuità (UPS)", "Sorgenti",
         "Apparecchio che alimenta i carichi privilegiati con le batterie quando manca la rete.",
         "Gli allarmi del pannello si segnalano al manutentore; il locale resta ventilato e alla temperatura indicata "
         "dal costruttore.",
         {"Commutazione senza interruzione dei carichi", "Autonomia di progetto", "Ventilazione efficiente"},
         {"Allarmi sul pannello", "Batterie gonfie o con perdite", "Ventole rumorose o ferme", "Temperatura del locale alta"},
         {act("Controllo degli allarmi e delle segnalazioni", 1, Who::User),
          act("Prova di intervento e controllo dell'autonomia", 12, Who::Technician)},
         {act("Pulizia dei filtri e delle ventole", 12, Who::Technician),
          act("Sostituzione delle batterie a fine vita secondo il costruttore", 0, Who::Technician)},
         "Istruzioni del costruttore.", "ups; gruppo di continuit; continuita; batteri", ""});
    add({"gruppo-elettrogeno", "Gruppo elettrogeno", "Sorgenti",
         "Motore con generatore che alimenta l'impianto quando manca la rete, con quadro di commutazione.",
         "Il gruppo resta in automatico; il serbatoio si mantiene rifornito; le prove si annotano nel registro.",
         {"Avviamento e commutazione nei tempi di progetto", "Livelli di carburante, olio e liquido regolari"},
         {"Mancato avviamento", "Perdite di olio o carburante", "Batteria di avviamento scarica", "Allarmi sul quadro"},
         {act("Controllo dei livelli e delle segnalazioni", 1, Who::User),
          act("Prova di avviamento e di funzionamento sotto carico", 1, Who::Technician)},
         {act("Tagliando del motore secondo il costruttore", 12, Who::Technician),
          act("Sostituzione della batteria di avviamento", 0, Who::Technician)},
         "Istruzioni del costruttore.", "elettrogen; generator; motogenerator", ""});
    add({"fotovoltaico", "Impianto fotovoltaico", "Sorgenti",
         "Moduli, strutture di sostegno, quadri di campo, inverter e collegamenti alla rete.",
         "La produzione si controlla con il sistema di monitoraggio; sui moduli non si cammina e non si interviene con "
         "l'impianto in esercizio.",
         {"Produzione coerente con l'irraggiamento", "Moduli puliti e integri", "Isolamento del campo adeguato"},
         {"Calo della produzione", "Moduli sporchi o rotti", "Allarmi dell'inverter", "Connettori danneggiati"},
         {act("Controllo della produzione e degli allarmi", 1, Who::User),
          act("Controllo a vista di moduli, strutture e connettori", 12, Who::Technician),
          act("Misura dell'isolamento del campo e prova delle protezioni d'interfaccia", 24, Who::Technician)},
         {act("Pulizia dei moduli", 12, Who::Technician),
          act("Sostituzione dei componenti guasti", 0, Who::Qualified)},
         "Istruzioni del costruttore; regole del gestore di rete.", "fotovoltaic; inverter; modulo fotovoltaic; pannell solar", ""});
    return c;
}

std::string lower(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {   // lettere accentate latine più comuni
            const auto n = static_cast<unsigned char>(s[i + 1]);
            const char* map = "aaaaaaaceeeeiiiidnooooo//uuuuyty";   // ×, ÷, Ø e ø separano (diametro)
            const unsigned idx = (n | 0x20) - 0xA0;
            if (n >= 0x80 && n <= 0xBF && idx < 32) {
                out += map[idx];
                ++i;
                continue;
            }
        }
        out += static_cast<char>(std::tolower(c));
    }
    return out;
}

std::string trim(std::string_view s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a])))
        ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])))
        --b;
    return std::string(s.substr(a, b - a));
}

std::vector<std::string> split(std::string_view s, char sep)
{
    std::vector<std::string> out;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= s.size(); ++i)
        if (i == s.size() || s[i] == sep) {
            out.push_back(trim(s.substr(start, i - start)));
            start = i + 1;
        }
    return out;
}

std::string number(double v)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.2f", v);
    std::string s = buf;
    while (!s.empty() && s.back() == '0')
        s.pop_back();
    if (!s.empty() && s.back() == '.')
        s.pop_back();
    std::replace(s.begin(), s.end(), '.', ',');
    return s;
}

} // namespace

// ------------------------------------------------------------------ nomi

const char* whoName(Who w)
{
    switch (w) {
    case Who::User: return "utente";
    case Who::Technician: return "manutentore";
    case Who::Qualified: return "impresa abilitata";
    case Who::Verifier: return "organismo di verifica";
    }
    return "manutentore";
}

bool whoFromName(std::string_view name, Who& out)
{
    const std::string n = lower(trim(name));
    if (n.empty())
        return false;
    for (Who w : {Who::User, Who::Technician, Who::Qualified, Who::Verifier}) {
        const std::string full = whoName(w);
        if (full.rfind(n, 0) == 0 || n.rfind(full, 0) == 0) {
            out = w;
            return true;
        }
    }
    if (n.rfind("tecnic", 0) == 0) {
        out = Who::Technician;
        return true;
    }
    if (n.rfind("organism", 0) == 0 || n.rfind("verific", 0) == 0) {
        out = Who::Verifier;
        return true;
    }
    return false;
}

std::string frequencyText(int months)
{
    if (months <= 0)
        return "quando serve";
    if (months == 1)
        return "ogni mese";
    if (months == 12)
        return "ogni anno";
    if (months % 12 == 0)
        return "ogni " + std::to_string(months / 12) + " anni";
    return "ogni " + std::to_string(months) + " mesi";
}

const Card* Plan::card(const std::string& id) const
{
    for (const Card& c : cards)
        if (c.id == id)
            return &c;
    return nullptr;
}

Card* Plan::card(const std::string& id)
{
    for (Card& c : cards)
        if (c.id == id)
            return &c;
    return nullptr;
}

const std::vector<Card>& builtinCards()
{
    static const std::vector<Card> cards = makeCards();
    return cards;
}

std::vector<std::string> words(std::string_view text)
{
    std::vector<std::string> out;
    std::string cur;
    for (char ch : lower(text)) {
        if (std::isalnum(static_cast<unsigned char>(ch))) {
            cur += ch;
        } else if (!cur.empty()) {
            out.push_back(cur);
            cur.clear();
        }
    }
    if (!cur.empty())
        out.push_back(cur);
    return out;
}

std::string matchCard(std::string_view text, const std::vector<Card>& cards)
{
    const std::vector<std::string> ws = words(text);
    std::string best;
    std::size_t bestScore = 0;
    for (const Card& c : cards) {
        for (const std::string& keyword : split(c.keywords, ';')) {
            const std::vector<std::string> kw = words(keyword);
            if (kw.empty())
                continue;
            std::size_t score = 0;
            bool all = true;
            for (const std::string& k : kw) {
                // Parole di una o due lettere (sigle): uguali; le altre: radice all'inizio della parola.
                const bool found = std::any_of(ws.begin(), ws.end(), [&k](const std::string& w) {
                    return k.size() <= 3 ? w == k : w.rfind(k, 0) == 0;
                });
                if (!found) {
                    all = false;
                    break;
                }
                score += k.size();
            }
            if (all && score > bestScore) {
                bestScore = score;
                best = c.id;
            }
        }
    }
    return best;
}

// ------------------------------------------------------------------ elementi dal disegno

std::string nextElementId(const Plan& plan)
{
    std::set<std::string> used;
    for (const Element& e : plan.elements)
        used.insert(e.id);
    for (int n = 1;; ++n)
        if (!used.count("E" + std::to_string(n)))
            return "E" + std::to_string(n);
}

std::vector<Element> proposeElements(const DrawingFacts& facts, const std::vector<Card>& cards, std::vector<std::string>* unmatched)
{
    std::vector<Element> out;
    const auto push = [&out](std::string name, std::string card, std::string location, double qty, std::string unit, std::string origin) {
        Element e;
        e.id = "E" + std::to_string(out.size() + 1);
        e.name = std::move(name);
        e.card = std::move(card);
        e.location = std::move(location);
        e.quantity = qty;
        e.unit = std::move(unit);
        e.origin = std::move(origin);
        out.push_back(std::move(e));
    };
    const std::string boardCard = matchCard("quadro", cards);
    for (const BoardFacts& b : facts.boards) {
        push("Quadro " + b.name, boardCard, b.name, 1.0, "cad", "quadri");
        for (const auto& [kind, n] : b.devices) {
            const std::string card = matchCard(kind, cards);
            if (card.empty()) {
                if (unmatched)
                    unmatched->push_back(kind + " (" + b.name + ")");
                continue;
            }
            const Card* c = nullptr;
            for (const Card& x : cards)
                if (x.id == card)
                    c = &x;
            push((c ? c->name : kind) + " - " + b.name, card, b.name, n, "cad", "quadri");
        }
    }
    // Vie cavi e cavi: una riga per scheda e unità, con le quantità sommate.
    std::vector<std::pair<std::string, std::string>> order;
    std::map<std::pair<std::string, std::string>, double> sums;
    for (const auto& q : facts.routes) {
        const std::string card = matchCard(q.description, cards);
        if (card.empty()) {
            if (unmatched)
                unmatched->push_back(q.description);
            continue;
        }
        if (!(q.qty > 0.0))
            continue;
        const auto key = std::make_pair(card, q.unit);
        if (!sums.count(key))
            order.push_back(key);
        sums[key] += q.qty;
    }
    for (const auto& key : order) {
        std::string name = key.first;
        for (const Card& c : cards)
            if (c.id == key.first)
                name = c.name;
        push(name, key.first, "", std::round(sums[key] * 100.0) / 100.0, key.second, "impianto");
    }
    // Legenda dei punti: una riga per lettera riconosciuta.
    for (const auto& l : facts.legend) {
        const std::string card = matchCard(l.description, cards);
        if (card.empty()) {
            if (unmatched)
                unmatched->push_back("legenda " + l.letter + ": " + l.description);
            continue;
        }
        std::string name = l.description;
        if (!name.empty())
            name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        push(name + " (tipo " + l.letter + ")", card, "", std::max(0, l.points), "cad", "legenda");
    }
    // Blocchi riconosciuti dal nome.
    for (const auto& [block, n] : facts.blocks) {
        const std::string card = matchCard(block, cards);
        if (card.empty()) {
            if (unmatched)
                unmatched->push_back("blocco " + block);
            continue;
        }
        // Gli stessi punti già contati dalla legenda non si ripetono.
        if (std::any_of(out.begin(), out.end(), [&card](const Element& e) { return e.origin == "legenda" && e.card == card; }))
            continue;
        push(block, card, "", n, "cad", "blocchi");
    }
    // L'impianto di terra c'è in ogni impianto con quadri, anche se il disegno non lo mostra.
    const std::string earth = matchCard("impianto di terra", cards);
    if (!earth.empty() && std::none_of(out.begin(), out.end(), [&earth](const Element& e) { return e.card == earth; }))
        push("Impianto di terra", earth, "", 1.0, "cad", "proposta");
    return out;
}

std::vector<std::string> checkPlan(const Plan& plan)
{
    std::vector<std::string> problems;
    std::set<std::string> ids;
    for (const Element& e : plan.elements) {
        if (e.id.empty() || !ids.insert(e.id).second)
            problems.push_back("codice dell'elemento mancante o ripetuto: \"" + e.id + "\"");
        if (trim(e.name).empty())
            problems.push_back(e.id + ": manca il nome");
        if (e.card.empty())
            problems.push_back(e.id + " " + e.name + ": manca la scheda");
        else if (!plan.card(e.card))
            problems.push_back(e.id + " " + e.name + ": la scheda \"" + e.card + "\" non c'è");
    }
    std::set<std::string> cardIds;
    for (const Card& c : plan.cards) {
        if (c.id.empty() || !cardIds.insert(c.id).second)
            problems.push_back("codice della scheda mancante o ripetuto: \"" + c.id + "\"");
        const bool used = std::any_of(plan.elements.begin(), plan.elements.end(), [&c](const Element& e) { return e.card == c.id; });
        if (used && c.controls.empty() && c.interventions.empty())
            problems.push_back(c.name + ": nessun controllo e nessun intervento");
    }
    if (plan.elements.empty())
        problems.push_back("nessun elemento");
    return problems;
}

// ------------------------------------------------------------------ testi della finestra

std::string formatActivities(const std::vector<Activity>& list)
{
    std::string out;
    for (const Activity& a : list)
        out += a.description + "; " + std::to_string(a.months) + "; " + whoName(a.who) + "\n";
    if (!out.empty())
        out.pop_back();
    return out;
}

bool parseActivities(std::string_view text, std::vector<Activity>& out, std::string* error)
{
    out.clear();
    int line = 0;
    for (const std::string& raw : split(text, '\n')) {
        ++line;
        if (raw.empty())
            continue;
        const std::vector<std::string> f = split(raw, ';');
        Activity a;
        a.description = f[0];
        if (a.description.empty()) {
            if (error)
                *error = "riga " + std::to_string(line) + ": manca la descrizione";
            return false;
        }
        if (f.size() > 1 && !f[1].empty()) {
            const std::string m = lower(f[1]);
            if (m.rfind("quando", 0) == 0 || m.rfind("a guasto", 0) == 0) {
                a.months = 0;
            } else {
                char* end = nullptr;
                const long v = std::strtol(m.c_str(), &end, 10);
                if (end == m.c_str() || v < 0 || v > 240) {
                    if (error)
                        *error = "riga " + std::to_string(line) + ": la frequenza è in mesi, da 0 (quando serve) a 240";
                    return false;
                }
                a.months = static_cast<int>(v);
            }
        }
        if (f.size() > 2 && !f[2].empty() && !whoFromName(f[2], a.who)) {
            if (error)
                *error = "riga " + std::to_string(line) + ": esecutore \"" + f[2] +
                         "\" sconosciuto (utente, manutentore, impresa abilitata, organismo di verifica)";
            return false;
        }
        out.push_back(std::move(a));
    }
    return true;
}

std::string formatLines(const std::vector<std::string>& lines)
{
    std::string out;
    for (const std::string& l : lines)
        out += l + "\n";
    if (!out.empty())
        out.pop_back();
    return out;
}

std::vector<std::string> parseLines(std::string_view text)
{
    std::vector<std::string> out;
    for (std::string l : split(text, '\n')) {
        while (!l.empty() && (l[0] == '-' || l[0] == '*'))
            l = trim(l.substr(1));
        if (!l.empty())
            out.push_back(l);
    }
    return out;
}

// ------------------------------------------------------------------ documento

namespace {

Block heading(Block::Kind k, std::string text) { return Block{k, std::move(text), {}, {}}; }
Block para(std::string text) { return Block{Block::Kind::Paragraph, std::move(text), {}, {}}; }
Block bullet(std::string text) { return Block{Block::Kind::Bullet, std::move(text), {}, {}}; }

// Schede usate, nell'ordine del primo elemento che le usa.
std::vector<const Card*> usedCards(const Plan& plan)
{
    std::vector<const Card*> out;
    for (const Element& e : plan.elements)
        if (const Card* c = plan.card(e.card); c && std::find(out.begin(), out.end(), c) == out.end())
            out.push_back(c);
    std::stable_sort(out.begin(), out.end(), [&plan](const Card* a, const Card* b) {
        // Per famiglia, nell'ordine in cui le famiglie compaiono.
        const auto rank = [&plan](const Card* c) {
            int i = 0;
            std::vector<std::string> seen;
            for (const Element& e : plan.elements)
                if (const Card* x = plan.card(e.card); x && std::find(seen.begin(), seen.end(), x->family) == seen.end()) {
                    if (x->family == c->family)
                        return i;
                    seen.push_back(x->family);
                    ++i;
                }
            return i;
        };
        return rank(a) < rank(b);
    });
    return out;
}

std::string quantityText(const Element& e)
{
    if (!(e.quantity > 0.0))
        return "";
    return number(e.quantity) + " " + e.unit;
}

std::string elementList(const Plan& plan, const std::string& card)
{
    std::string out;
    for (const Element& e : plan.elements)
        if (e.card == card) {
            if (!out.empty())
                out += "\n";
            out += e.id + " " + e.name;
            const std::string q = quantityText(e);
            if (!e.location.empty() || !q.empty())
                out += " (" + e.location + (e.location.empty() || q.empty() ? "" : ", ") + q + ")";
        }
    return out;
}

std::string elementCodes(const Plan& plan, const std::string& card)
{
    std::string out;
    for (const Element& e : plan.elements)
        if (e.card == card)
            out += (out.empty() ? "" : ", ") + e.id;
    return out;
}

void activityTable(std::vector<Block>& doc, const std::vector<Activity>& list)
{
    Block t{Block::Kind::Table, {}, {{"Attività", "Frequenza", "Esecutore"}}, {60, 20, 20}};
    for (const Activity& a : list)
        t.rows.push_back({a.description, frequencyText(a.months), whoName(a.who)});
    doc.push_back(std::move(t));
}

} // namespace

std::vector<Block> buildDocument(const Plan& plan)
{
    std::vector<Block> doc;
    const std::vector<const Card*> cards = usedCards(plan);
    doc.push_back(heading(Block::Kind::Title, "Piano di manutenzione dell'impianto elettrico"));
    Block data{Block::Kind::Table, {}, {{"Dati generali", ""}}, {30, 70}};
    const std::pair<const char*, const std::string*> rows[] = {
        {"Opera", &plan.work}, {"Committente", &plan.client}, {"Luogo", &plan.place}, {"Redattore", &plan.author}, {"Data", &plan.date}};
    for (const auto& [label, value] : rows)
        if (!value->empty())
            data.rows.push_back({label, *value});
    if (data.rows.size() > 1)
        doc.push_back(std::move(data));

    doc.push_back(heading(Block::Kind::Heading1, "Premessa"));
    if (!trim(plan.introduction).empty()) {
        for (const std::string& l : parseLines(plan.introduction))
            doc.push_back(para(l));
    } else {
        doc.push_back(para("Il presente piano di manutenzione riguarda l'impianto elettrico dell'opera ed è redatto come "
                           "documento del progetto esecutivo (D.Lgs. 36/2023, Allegato I.7). Si compone del manuale d'uso, "
                           "del manuale di manutenzione e del programma di manutenzione, articolato nei sottoprogrammi delle "
                           "prestazioni, dei controlli e degli interventi."));
        doc.push_back(para("Le frequenze e gli esecutori indicati sono quelli previsti in progetto: le istruzioni dei "
                           "costruttori degli apparecchi effettivamente installati e le verifiche obbligatorie per legge "
                           "prevalgono e vanno riportate nel piano all'atto della consegna dell'opera. Il piano va "
                           "aggiornato durante la vita dell'opera con gli interventi eseguiti e le modifiche dell'impianto."));
    }
    doc.push_back(para("Esecutori: utente = chi usa l'opera, senza attrezzi né apertura di involucri; manutentore = "
                       "personale esperto o avvertito con la strumentazione adatta; impresa abilitata = impresa abilitata "
                       "all'installazione degli impianti elettrici (D.M. 37/2008), che rilascia la dichiarazione di "
                       "conformità delle modifiche; organismo di verifica = soggetto abilitato alle verifiche periodiche "
                       "previste dalla legge."));

    doc.push_back(heading(Block::Kind::Heading1, "Elenco degli elementi"));
    Block list{Block::Kind::Table, {}, {{"Codice", "Elemento", "Ubicazione", "Quantità", "Scheda"}}, {10, 38, 16, 12, 24}};
    for (const Element& e : plan.elements) {
        const Card* c = plan.card(e.card);
        list.rows.push_back({e.id, e.name, e.location, quantityText(e), c ? c->name : e.card});
    }
    doc.push_back(std::move(list));

    // Manuale d'uso.
    doc.push_back(Block{Block::Kind::PageBreak, {}, {}, {}});
    doc.push_back(heading(Block::Kind::Heading1, "Manuale d'uso"));
    doc.push_back(para("Per ogni parte dell'impianto: dove si trova, che cosa fa, come si usa correttamente, quali anomalie "
                       "si possono riconoscere e quali controlli può fare l'utente."));
    std::string family;
    for (const Card* c : cards) {
        if (c->family != family) {
            family = c->family;
            if (!family.empty())
                doc.push_back(heading(Block::Kind::Heading2, family));
        }
        doc.push_back(heading(Block::Kind::Heading3, c->name));
        doc.push_back(para("Collocazione: " + elementCodes(plan, c->id) + "."));
        if (!c->description.empty())
            doc.push_back(para("Descrizione. " + c->description));
        if (!c->use.empty())
            doc.push_back(para("Modalità d'uso corretto. " + c->use));
        if (!c->anomalies.empty()) {
            doc.push_back(para("Anomalie riscontrabili:"));
            for (const std::string& a : c->anomalies)
                doc.push_back(bullet(a));
        }
        std::vector<Activity> user;
        for (const Activity& a : c->controls)
            if (a.who == Who::User)
                user.push_back(a);
        if (user.empty()) {
            doc.push_back(para("Controlli eseguibili dall'utente: nessuno; le anomalie vanno segnalate al manutentore."));
        } else {
            doc.push_back(para("Controlli eseguibili dall'utente:"));
            for (const Activity& a : user)
                doc.push_back(bullet(a.description + " (" + frequencyText(a.months) + ")"));
        }
    }

    // Manuale di manutenzione.
    doc.push_back(Block{Block::Kind::PageBreak, {}, {}, {}});
    doc.push_back(heading(Block::Kind::Heading1, "Manuale di manutenzione"));
    doc.push_back(para("Per ogni parte dell'impianto: collocazione, prestazioni attese, anomalie, controlli e interventi con "
                       "la frequenza e l'esecutore."));
    family.clear();
    for (const Card* c : cards) {
        if (c->family != family) {
            family = c->family;
            if (!family.empty())
                doc.push_back(heading(Block::Kind::Heading2, family));
        }
        doc.push_back(heading(Block::Kind::Heading3, c->name));
        doc.push_back(para("Collocazione:"));
        for (const std::string& l : split(elementList(plan, c->id), '\n'))
            doc.push_back(bullet(l));
        if (!c->description.empty())
            doc.push_back(para("Descrizione. " + c->description));
        if (!c->performance.empty()) {
            doc.push_back(para("Prestazioni:"));
            for (const std::string& p : c->performance)
                doc.push_back(bullet(p));
        }
        if (!c->anomalies.empty()) {
            doc.push_back(para("Anomalie riscontrabili:"));
            for (const std::string& a : c->anomalies)
                doc.push_back(bullet(a));
        }
        if (!c->controls.empty()) {
            doc.push_back(para("Controlli:"));
            activityTable(doc, c->controls);
        }
        if (!c->interventions.empty()) {
            doc.push_back(para("Interventi:"));
            activityTable(doc, c->interventions);
        }
        if (!c->references.empty())
            doc.push_back(para("Riferimenti: " + c->references));
    }

    // Programma di manutenzione.
    doc.push_back(Block{Block::Kind::PageBreak, {}, {}, {}});
    doc.push_back(heading(Block::Kind::Heading1, "Programma di manutenzione"));
    doc.push_back(heading(Block::Kind::Heading2, "Sottoprogramma delle prestazioni"));
    Block perf{Block::Kind::Table, {}, {{"Scheda", "Elementi", "Prestazioni"}}, {28, 17, 55}};
    for (const Card* c : cards)
        perf.rows.push_back({c->name, elementCodes(plan, c->id), formatLines(c->performance)});
    doc.push_back(std::move(perf));
    const auto program = [&](const char* title, bool controls) {
        doc.push_back(heading(Block::Kind::Heading2, title));
        struct Row { int months; std::string card, codes, what, who; };
        std::vector<Row> rows;
        for (const Card* c : cards)
            for (const Activity& a : controls ? c->controls : c->interventions)
                rows.push_back({a.months, c->name, elementCodes(plan, c->id), a.description, whoName(a.who)});
        // Prima le frequenze più fitte, "quando serve" in fondo.
        std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
            return (a.months <= 0 ? 100000 : a.months) < (b.months <= 0 ? 100000 : b.months);
        });
        Block t{Block::Kind::Table, {}, {{"Frequenza", "Scheda", "Elementi", controls ? "Controllo" : "Intervento", "Esecutore"}},
                {14, 21, 12, 37, 16}};
        for (const Row& r : rows)
            t.rows.push_back({frequencyText(r.months), r.card, r.codes, r.what, r.who});
        doc.push_back(std::move(t));
    };
    program("Sottoprogramma dei controlli", true);
    program("Sottoprogramma degli interventi", false);
    doc.push_back(para("Gli esiti dei controlli e gli interventi eseguiti si annotano con la data, l'esecutore e le "
                       "eventuali anomalie trovate, e si conservano insieme al piano."));
    return doc;
}

// ------------------------------------------------------------------ HTML

namespace {

std::string escapeXml(std::string_view s)
{
    std::string out;
    out.reserve(s.size() + 16);
    for (char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        switch (ch) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default:
            if (c >= 0x20 || ch == '\t' || ch == '\n')
                out += ch;   // gli altri caratteri di controllo non sono ammessi nell'XML
        }
    }
    return out;
}

std::string htmlCell(std::string_view s)
{
    std::string out;
    for (const std::string& l : split(s, '\n'))
        out += (out.empty() ? "" : "<br>") + escapeXml(l);
    return out;
}

} // namespace

std::string documentHtml(const std::vector<Block>& blocks, const std::string& title)
{
    std::string h = "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>" + escapeXml(title) +
                    "</title><style>"
                    "body{font-family:'Segoe UI',Arial,sans-serif;font-size:10pt;color:#000}"
                    "h1.title{font-size:20pt;margin:0 0 12pt 0}"
                    "h1{font-size:15pt;margin:16pt 0 6pt 0}"
                    "h2{font-size:12.5pt;margin:12pt 0 4pt 0}"
                    "h3{font-size:11pt;margin:10pt 0 3pt 0}"
                    "p{margin:3pt 0}"
                    "ul{margin:0 0 3pt 0}"
                    "table{border-collapse:collapse;margin:4pt 0 8pt 0}"
                    "th{background:#e6e6e6;text-align:left;font-weight:bold}"
                    "td,th{border:0.5pt solid #808080;padding:2pt 4pt;vertical-align:top}"
                    "</style></head><body>";
    bool breakNext = false, inList = false;
    for (const Block& b : blocks) {
        if (inList && b.kind != Block::Kind::Bullet) {
            h += "</ul>";
            inList = false;
        }
        const std::string brk = breakNext ? " style=\"page-break-before:always\"" : "";
        if (b.kind != Block::Kind::PageBreak)
            breakNext = false;
        switch (b.kind) {
        case Block::Kind::Title: h += "<h1 class=\"title\"" + brk + ">" + escapeXml(b.text) + "</h1>"; break;
        case Block::Kind::Heading1: h += "<h1" + brk + ">" + escapeXml(b.text) + "</h1>"; break;
        case Block::Kind::Heading2: h += "<h2" + brk + ">" + escapeXml(b.text) + "</h2>"; break;
        case Block::Kind::Heading3: h += "<h3" + brk + ">" + escapeXml(b.text) + "</h3>"; break;
        case Block::Kind::Paragraph: h += "<p" + brk + ">" + escapeXml(b.text) + "</p>"; break;
        case Block::Kind::Bullet:
            if (!inList) {
                h += "<ul" + brk + ">";
                inList = true;
            }
            h += "<li>" + escapeXml(b.text) + "</li>";
            break;
        case Block::Kind::PageBreak: breakNext = true; break;
        case Block::Kind::Table: {
            int total = 0;
            for (int w : b.widths)
                total += w;
            // Bordi come attributi: la stampa di Qt (QTextDocument) non legge i bordi delle celle dallo stile.
            h += std::string("<table width=\"100%\" border=\"0.5\" cellspacing=\"0\" cellpadding=\"3\" style=\"border-collapse:collapse;"
                             "border-style:solid;border-color:#808080;") +
                 (brk.empty() ? "" : "page-break-before:always;") + "\">";
            for (std::size_t r = 0; r < b.rows.size(); ++r) {
                h += "<tr>";
                for (std::size_t c = 0; c < b.rows[r].size(); ++c) {
                    const char* tag = r == 0 ? "th" : "td";
                    std::string width;
                    if (r == 0 && c < b.widths.size() && total > 0)
                        width = " width=\"" + std::to_string(b.widths[c] * 100 / total) + "%\"";
                    h += std::string("<") + tag + width + ">" + htmlCell(b.rows[r][c]) + "</" + tag + ">";
                }
                h += "</tr>";
            }
            h += "</table>";
            break;
        }
        }
    }
    if (inList)
        h += "</ul>";
    return h + "</body></html>";
}

// ------------------------------------------------------------------ Word (.docx)

namespace {

constexpr int kTextWidth = 9638;   // A4 con margini di 2 cm, in ventesimi di punto

std::string run(std::string_view text, bool bold = false)
{
    std::string out;
    bool first = true;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i < text.size() && text[i] != '\n')
            continue;   // a differenza di split() gli spazi agli estremi restano
        const std::string_view l = text.substr(start, i - start);
        start = i + 1;
        if (!first)
            out += "<w:r><w:br/></w:r>";
        first = false;
        out += "<w:r>";
        if (bold)
            out += "<w:rPr><w:b/></w:rPr>";
        out += "<w:t xml:space=\"preserve\">" + escapeXml(l) + "</w:t></w:r>";
    }
    return out;
}

std::string paragraph(std::string_view style, std::string_view text, bool pageBreak = false)
{
    std::string p = "<w:p><w:pPr>";
    if (!style.empty())
        p += "<w:pStyle w:val=\"" + std::string(style) + "\"/>";
    if (pageBreak)
        p += "<w:pageBreakBefore/>";
    p += "</w:pPr>" + run(text) + "</w:p>";
    return p;
}

std::string table(const Block& b)
{
    int total = 0;
    for (int w : b.widths)
        total += w;
    const std::size_t cols = b.rows.empty() ? 0 : b.rows[0].size();
    std::vector<int> widths;
    for (std::size_t c = 0; c < cols; ++c)
        widths.push_back(total > 0 && c < b.widths.size() ? b.widths[c] * kTextWidth / total : kTextWidth / static_cast<int>(cols));
    std::string t = "<w:tbl><w:tblPr><w:tblStyle w:val=\"Tabella\"/><w:tblW w:w=\"" + std::to_string(kTextWidth) +
                    "\" w:type=\"dxa\"/><w:tblLayout w:type=\"fixed\"/></w:tblPr><w:tblGrid>";
    for (int w : widths)
        t += "<w:gridCol w:w=\"" + std::to_string(w) + "\"/>";
    t += "</w:tblGrid>";
    for (std::size_t r = 0; r < b.rows.size(); ++r) {
        t += "<w:tr>";
        if (r == 0)
            t += "<w:trPr><w:tblHeader/><w:cantSplit/></w:trPr>";
        for (std::size_t c = 0; c < cols; ++c) {
            t += "<w:tc><w:tcPr><w:tcW w:w=\"" + std::to_string(widths[c]) + "\" w:type=\"dxa\"/>";
            if (r == 0)
                t += "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"E6E6E6\"/>";
            t += "</w:tcPr><w:p><w:pPr><w:pStyle w:val=\"Cella\"/></w:pPr>" +
                 run(c < b.rows[r].size() ? b.rows[r][c] : std::string(), r == 0) + "</w:p></w:tc>";
        }
        t += "</w:tr>";
    }
    return t + "</w:tbl><w:p><w:pPr><w:pStyle w:val=\"Spazio\"/></w:pPr></w:p>";
}

const char* kStyles =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
    "<w:styles xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
    "<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"Calibri\" w:hAnsi=\"Calibri\" w:cs=\"Calibri\" w:eastAsia=\"Calibri\"/>"
    "<w:sz w:val=\"20\"/><w:szCs w:val=\"20\"/><w:lang w:val=\"it-IT\"/></w:rPr></w:rPrDefault>"
    "<w:pPrDefault><w:pPr><w:spacing w:after=\"80\" w:line=\"264\" w:lineRule=\"auto\"/></w:pPr></w:pPrDefault></w:docDefaults>"
    "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/><w:qFormat/></w:style>"
    "<w:style w:type=\"paragraph\" w:styleId=\"Title\"><w:name w:val=\"Title\"/><w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:qFormat/>"
    "<w:pPr><w:spacing w:after=\"240\"/></w:pPr><w:rPr><w:b/><w:sz w:val=\"40\"/><w:szCs w:val=\"40\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:styleId=\"Heading1\"><w:name w:val=\"heading 1\"/><w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:qFormat/>"
    "<w:pPr><w:keepNext/><w:spacing w:before=\"360\" w:after=\"120\"/><w:outlineLvl w:val=\"0\"/></w:pPr><w:rPr><w:b/><w:sz w:val=\"30\"/><w:szCs w:val=\"30\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:styleId=\"Heading2\"><w:name w:val=\"heading 2\"/><w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:qFormat/>"
    "<w:pPr><w:keepNext/><w:spacing w:before=\"240\" w:after=\"80\"/><w:outlineLvl w:val=\"1\"/></w:pPr><w:rPr><w:b/><w:sz w:val=\"25\"/><w:szCs w:val=\"25\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:styleId=\"Heading3\"><w:name w:val=\"heading 3\"/><w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:qFormat/>"
    "<w:pPr><w:keepNext/><w:spacing w:before=\"200\" w:after=\"60\"/><w:outlineLvl w:val=\"2\"/></w:pPr><w:rPr><w:b/><w:sz w:val=\"22\"/><w:szCs w:val=\"22\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Elenco\"><w:name w:val=\"Elenco puntato\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:tabs><w:tab w:val=\"left\" w:pos=\"567\"/></w:tabs><w:spacing w:after=\"40\"/><w:ind w:left=\"567\" w:hanging=\"283\"/></w:pPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Cella\"><w:name w:val=\"Testo della tabella\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:spacing w:after=\"0\" w:line=\"240\" w:lineRule=\"auto\"/></w:pPr><w:rPr><w:sz w:val=\"18\"/><w:szCs w:val=\"18\"/></w:rPr></w:style>"
    "<w:style w:type=\"paragraph\" w:customStyle=\"1\" w:styleId=\"Spazio\"><w:name w:val=\"Spazio dopo la tabella\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:spacing w:after=\"0\" w:line=\"120\" w:lineRule=\"exact\"/></w:pPr></w:style>"
    "<w:style w:type=\"paragraph\" w:styleId=\"Footer\"><w:name w:val=\"footer\"/><w:basedOn w:val=\"Normal\"/>"
    "<w:pPr><w:jc w:val=\"center\"/></w:pPr><w:rPr><w:sz w:val=\"16\"/><w:szCs w:val=\"16\"/></w:rPr></w:style>"
    "<w:style w:type=\"table\" w:default=\"1\" w:styleId=\"TableNormal\"><w:name w:val=\"Normal Table\"/>"
    "<w:tblPr><w:tblInd w:w=\"0\" w:type=\"dxa\"/><w:tblCellMar><w:top w:w=\"0\" w:type=\"dxa\"/><w:left w:w=\"108\" w:type=\"dxa\"/>"
    "<w:bottom w:w=\"0\" w:type=\"dxa\"/><w:right w:w=\"108\" w:type=\"dxa\"/></w:tblCellMar></w:tblPr></w:style>"
    "<w:style w:type=\"table\" w:customStyle=\"1\" w:styleId=\"Tabella\"><w:name w:val=\"Tabella del piano\"/><w:basedOn w:val=\"TableNormal\"/>"
    "<w:tblPr><w:tblBorders><w:top w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"808080\"/><w:left w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"808080\"/>"
    "<w:bottom w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"808080\"/><w:right w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"808080\"/>"
    "<w:insideH w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"808080\"/><w:insideV w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"808080\"/></w:tblBorders>"
    "<w:tblCellMar><w:top w:w=\"40\" w:type=\"dxa\"/><w:left w:w=\"80\" w:type=\"dxa\"/><w:bottom w:w=\"40\" w:type=\"dxa\"/><w:right w:w=\"80\" w:type=\"dxa\"/></w:tblCellMar>"
    "</w:tblPr></w:style>"
    "</w:styles>";

} // namespace

std::vector<std::pair<std::string, std::string>> documentDocx(const std::vector<Block>& blocks, const std::string& title,
                                                              const std::string& author)
{
    const char* ns = "xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
                     "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"";
    std::string body;
    bool breakNext = false;
    for (const Block& b : blocks) {
        const bool brk = breakNext && b.kind != Block::Kind::PageBreak;
        if (b.kind != Block::Kind::PageBreak)
            breakNext = false;
        switch (b.kind) {
        case Block::Kind::Title: body += paragraph("Title", b.text, brk); break;
        case Block::Kind::Heading1: body += paragraph("Heading1", b.text, brk); break;
        case Block::Kind::Heading2: body += paragraph("Heading2", b.text, brk); break;
        case Block::Kind::Heading3: body += paragraph("Heading3", b.text, brk); break;
        case Block::Kind::Paragraph: body += paragraph("", b.text, brk); break;
        case Block::Kind::Bullet: body += paragraph("Elenco", "\xE2\x80\xA2\t" + b.text, brk); break;   // •
        case Block::Kind::PageBreak: breakNext = true; break;
        case Block::Kind::Table:
            if (brk)
                body += "<w:p><w:pPr><w:pageBreakBefore/></w:pPr></w:p>";
            body += table(b);
            break;
        }
    }
    std::string document = std::string("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><w:document ") + ns +
                           "><w:body>" + body +
                           "<w:sectPr><w:footerReference w:type=\"default\" r:id=\"rId2\"/>"
                           "<w:pgSz w:w=\"11906\" w:h=\"16838\"/>"
                           "<w:pgMar w:top=\"1134\" w:right=\"1134\" w:bottom=\"1134\" w:left=\"1134\" w:header=\"567\" w:footer=\"567\" w:gutter=\"0\"/>"
                           "</w:sectPr></w:body></w:document>";
    std::string footer = std::string("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><w:ftr ") + ns +
                         "><w:p><w:pPr><w:pStyle w:val=\"Footer\"/></w:pPr>" + run(title + " - pagina ") +
                         "<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText xml:space=\"preserve\"> PAGE </w:instrText></w:r>"
                         "<w:r><w:fldChar w:fldCharType=\"separate\"/></w:r><w:r><w:t>1</w:t></w:r><w:r><w:fldChar w:fldCharType=\"end\"/></w:r>"
                         "</w:p></w:ftr>";
    return {
        {"[Content_Types].xml",
         "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
         "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
         "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
         "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
         "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
         "<Override PartName=\"/word/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>"
         "<Override PartName=\"/word/footer1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.footer+xml\"/>"
         "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/>"
         "</Types>"},
        {"_rels/.rels",
         "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
         "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
         "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>"
         "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/>"
         "</Relationships>"},
        {"docProps/core.xml",
         "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
         "<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" "
         "xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>" +
             escapeXml(title) + "</dc:title><dc:creator>" + escapeXml(author) + "</dc:creator><dc:language>it-IT</dc:language></cp:coreProperties>"},
        {"word/_rels/document.xml.rels",
         "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
         "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
         "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
         "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/footer\" Target=\"footer1.xml\"/>"
         "</Relationships>"},
        {"word/document.xml", std::move(document)},
        {"word/styles.xml", kStyles},
        {"word/footer1.xml", std::move(footer)},
    };
}

// ------------------------------------------------------------------ CSV

std::string programCsv(const Plan& plan)
{
    const auto cell = [](std::string s) {
        std::replace(s.begin(), s.end(), '\n', ' ');
        if (s.find_first_of(";\"") == std::string::npos)
            return s;
        std::string q = "\"";
        for (char c : s)
            q += c == '"' ? std::string("\"\"") : std::string(1, c);
        return q + "\"";
    };
    std::string out = "\xEF\xBB\xBF" "Scheda;Elementi;Tipo;Attività;Frequenza;Mesi;Esecutore\r\n";
    for (const Card* c : usedCards(plan)) {
        for (int pass = 0; pass < 2; ++pass)
            for (const Activity& a : pass == 0 ? c->controls : c->interventions)
                out += cell(c->name) + ";" + cell(elementCodes(plan, c->id)) + ";" + (pass == 0 ? "controllo" : "intervento") + ";" +
                       cell(a.description) + ";" + frequencyText(a.months) + ";" + std::to_string(a.months) + ";" + whoName(a.who) + "\r\n";
    }
    return out;
}

} // namespace cartesio::maintenance
