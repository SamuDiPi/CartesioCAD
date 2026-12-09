#include "core/Schedule.h"

#include "core/Document.h"
#include "core/Entity.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

namespace cartesio::schedule {

namespace {

constexpr int kSearchLimit = 20 * 366;   // nessuna lavorazione oltre 20 anni dall'inizio

std::string lower(std::string_view s)
{
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return out;
}

// Minuscole senza accenti (lettere accentate italiane in UTF-8), per confronti e ricerche.
std::string fold(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {
            const auto n = static_cast<unsigned char>(s[i + 1]);
            char base = 0;
            if ((n >= 0x80 && n <= 0x85) || (n >= 0xA0 && n <= 0xA5))
                base = 'a';
            else if ((n >= 0x88 && n <= 0x8B) || (n >= 0xA8 && n <= 0xAB))
                base = 'e';
            else if ((n >= 0x8C && n <= 0x8F) || (n >= 0xAC && n <= 0xAF))
                base = 'i';
            else if ((n >= 0x92 && n <= 0x96) || (n >= 0xB2 && n <= 0xB6))
                base = 'o';
            else if ((n >= 0x99 && n <= 0x9C) || (n >= 0xB9 && n <= 0xBC))
                base = 'u';
            if (base) {
                out += base;
                ++i;
                continue;
            }
        }
        out += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
    }
    return out;
}

std::string trim(std::string_view s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n'))
        ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n'))
        --b;
    return std::string(s.substr(a, b - a));
}

// Numero con la virgola decimale italiana ("12,5"); `decimals` cifre al massimo, senza zeri inutili.
std::string num(double v, int decimals = 1)
{
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
    std::string s = buf;
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0')
            s.pop_back();
        if (!s.empty() && s.back() == '.')
            s.pop_back();
    }
    for (char& c : s)
        if (c == '.')
            c = ',';
    if (s == "-0")
        s = "0";
    return s;
}

std::size_t utf8Length(std::string_view s)
{
    std::size_t n = 0;
    for (const char c : s)
        n += (static_cast<unsigned char>(c) & 0xC0) != 0x80 ? 1 : 0;
    return n;
}

// Primi `max` caratteri (UTF-8), con "…" se il testo è più lungo.
std::string clip(const std::string& s, std::size_t max)
{
    if (utf8Length(s) <= max)
        return s;
    std::size_t n = 0, i = 0;
    for (; i < s.size(); ++i)
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80 && n++ == max - 1)
            break;
    return s.substr(0, i) + "\xE2\x80\xA6";
}

} // namespace

// ------------------------------------------------------------------ date

int dayFromDate(int y, int m, int d)
{
    // Algoritmo "days from civil" (calendario gregoriano prolettico).
    y -= m <= 2 ? 1 : 0;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const int yoe = y - era * 400;
    const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

void dateFromDay(int z, int& year, int& month, int& day)
{
    z += 719468;
    const int era = (z >= 0 ? z : z - 146096) / 146097;
    const int doe = z - era * 146097;
    const int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int mp = (5 * doy + 2) / 153;
    day = doy - (153 * mp + 2) / 5 + 1;
    month = mp < 10 ? mp + 3 : mp - 9;
    year = yoe + era * 400 + (month <= 2 ? 1 : 0);
}

int weekday(int d)
{
    // 1/1/1970 era giovedì (3 con lunedì = 0).
    return ((d % 7) + 7 + 3) % 7;
}

int easterSunday(int year)
{
    // Computo gregoriano (algoritmo anonimo, "Meeus/Jones/Butcher").
    const int a = year % 19, b = year / 100, c = year % 100, d = b / 4, e = b % 4;
    const int f = (b + 8) / 25, g = (b - f + 1) / 3, h = (19 * a + b - d - g + 15) % 30;
    const int i = c / 4, k = c % 4, l = (32 + 2 * e + 2 * i - h - k) % 7, m = (a + 11 * h + 22 * l) / 451;
    const int month = (h + l - 7 * m + 114) / 31, day = (h + l - 7 * m + 114) % 31 + 1;
    return dayFromDate(year, month, day);
}

std::string formatDate(int d)
{
    if (d < -700000)
        return {};
    int y, m, dd;
    dateFromDay(d, y, m, dd);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%02d/%02d/%04d", dd, m, y);
    return buf;
}

std::string isoDate(int d)
{
    int y, m, dd;
    dateFromDay(d, y, m, dd);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d", y, m, dd);
    return buf;
}

std::optional<int> parseDate(std::string_view text)
{
    const std::string s = trim(text);
    int parts[3] = {0, 0, 0};
    int lengths[3] = {0, 0, 0};
    int n = 0;
    for (const char c : s) {
        if (c >= '0' && c <= '9') {
            if (n > 2 || lengths[n] >= 4)
                return std::nullopt;
            parts[n] = parts[n] * 10 + (c - '0');
            ++lengths[n];
        } else if ((c == '-' || c == '/' || c == '.') && lengths[n] > 0 && n < 2) {
            ++n;
        } else {
            return std::nullopt;
        }
    }
    if (n != 2 || lengths[2] == 0)
        return std::nullopt;
    int y, m, d;
    if (lengths[0] == 4) {   // anno-mese-giorno
        y = parts[0];
        m = parts[1];
        d = parts[2];
    } else if (lengths[2] == 4) {   // giorno/mese/anno
        d = parts[0];
        m = parts[1];
        y = parts[2];
    } else {
        return std::nullopt;
    }
    if (y < 1900 || y > 2200 || m < 1 || m > 12 || d < 1 || d > 31)
        return std::nullopt;
    const int day = dayFromDate(y, m, d);
    int y2, m2, d2;
    dateFromDay(day, y2, m2, d2);
    if (y2 != y || m2 != m || d2 != d)
        return std::nullopt;   // 31/02...
    return day;
}

// ------------------------------------------------------------------ calendario

std::string Calendar::closedReason(int d) const
{
    const int wd = weekday(d);
    if (wd == 5 && !saturday)
        return "sabato";
    if (wd == 6 && !sunday)
        return "domenica";
    int y, m, dd;
    dateFromDay(d, y, m, dd);
    if (nationalHolidays) {
        static const struct { int m, d; const char* name; } fixed[] = {
            {1, 1, "Capodanno"},       {1, 6, "Epifania"},        {4, 25, "Festa della Liberazione"},
            {5, 1, "Festa del lavoro"}, {6, 2, "Festa della Repubblica"}, {8, 15, "Ferragosto"},
            {11, 1, "Ognissanti"},     {12, 8, "Immacolata"},     {12, 25, "Natale"},
            {12, 26, "Santo Stefano"}};
        for (const auto& f : fixed)
            if (f.m == m && f.d == dd)
                return f.name;
        const int easter = easterSunday(y);
        if (d == easter)
            return "Pasqua";
        if (d == easter + 1)
            return "Lunedì dell'Angelo";
    }
    if (patronMonth == m && patronDay == dd)
        return "santo patrono";
    for (const Closure& c : closures)
        if (d >= c.from && d <= c.to)
            return c.reason.empty() ? std::string("chiusura") : c.reason;
    return {};
}

int Calendar::nextWorkingDay(int d) const
{
    for (int i = 0; i < kSearchLimit; ++i, ++d)
        if (isWorkingDay(d))
            return d;
    return d;
}

int Calendar::previousWorkingDay(int d) const
{
    for (int i = 0; i < kSearchLimit; ++i, --d)
        if (isWorkingDay(d))
            return d;
    return d;
}

int Calendar::shiftWorkingDays(int d, int n) const
{
    d = n >= 0 ? nextWorkingDay(d) : previousWorkingDay(d);
    while (n > 0) {
        d = nextWorkingDay(d + 1);
        --n;
    }
    while (n < 0) {
        d = previousWorkingDay(d - 1);
        ++n;
    }
    return d;
}

int Calendar::workingDaysBetween(int from, int to) const
{
    int n = 0;
    for (int d = from; d <= to && d - from < kSearchLimit; ++d)
        n += isWorkingDay(d) ? 1 : 0;
    return n;
}

int Calendar::finishWork(int start, double need, bool outdoor) const
{
    int d = nextWorkingDay(start);
    double done = 0.0;
    for (int i = 0; i < kSearchLimit; ++i, ++d) {
        if (!isWorkingDay(d))
            continue;
        int y, m, dd;
        dateFromDay(d, y, m, dd);
        const double loss = outdoor ? std::clamp(weatherLoss[static_cast<std::size_t>(m - 1)], 0.0, 0.9) : 0.0;
        done += 1.0 - loss;
        if (done >= need - 1e-9)
            return d;
    }
    return d;
}

// ------------------------------------------------------------------ nomi

const char* linkTypeName(LinkType t)
{
    return t == LinkType::StartStart ? "SS" : t == LinkType::FinishFinish ? "FF" : "FS";
}

std::optional<LinkType> linkTypeFromName(std::string_view name)
{
    const std::string n = lower(trim(name));
    if (n == "fs" || n == "fi" || n.empty())
        return LinkType::FinishStart;
    if (n == "ss" || n == "ii")
        return LinkType::StartStart;
    if (n == "ff")
        return LinkType::FinishFinish;
    return std::nullopt;
}

const char* taskKindName(TaskKind k)
{
    return k == TaskKind::Delivery ? "fornitura" : k == TaskKind::Milestone ? "traguardo" : "lavoro";
}

std::optional<TaskKind> taskKindFromName(std::string_view name)
{
    const std::string n = lower(trim(name));
    if (n == "lavoro" || n.empty())
        return TaskKind::Work;
    if (n == "fornitura")
        return TaskKind::Delivery;
    if (n == "traguardo")
        return TaskKind::Milestone;
    return std::nullopt;
}

const char* sourceName(Source s)
{
    switch (s) {
    case Source::Site: return "cantiere";
    case Source::PriceList: return "prezzario";
    case Source::Estimate: return "stima";
    case Source::Manual: return "manuale";
    default: return "";
    }
}

std::optional<Source> sourceFromName(std::string_view name)
{
    const std::string n = lower(trim(name));
    if (n.empty())
        return Source::None;
    if (n == "cantiere")
        return Source::Site;
    if (n == "prezzario")
        return Source::PriceList;
    if (n == "stima")
        return Source::Estimate;
    if (n == "manuale")
        return Source::Manual;
    return std::nullopt;
}

double Task::hours() const
{
    double h = 0.0;
    for (const WorkItem& it : items)
        h += std::max(0.0, it.quantity) * std::max(0.0, it.hoursPerUnit);
    return h;
}

const Task* Plan::task(const std::string& id) const
{
    for (const Task& t : tasks)
        if (t.id == id)
            return &t;
    return nullptr;
}

const TaskResult* Result::task(const std::string& id) const
{
    for (const TaskResult& t : tasks)
        if (t.id == id)
            return &t;
    return nullptr;
}

// ------------------------------------------------------------------ calcolo

namespace {

// Indice dei giorni lavorativi: per i margini (giorni lavorativi fra due date).
struct WorkIndex {
    const Calendar* cal = nullptr;
    int first = 0;
    std::vector<int> before;   // lavorativi prima di first + i

    WorkIndex(const Calendar& c, int from, int to) : cal(&c), first(from)
    {
        before.resize(static_cast<std::size_t>(std::max(1, to - from + 2)));
        int n = 0;
        for (std::size_t i = 0; i < before.size(); ++i) {
            before[i] = n;
            n += c.isWorkingDay(from + static_cast<int>(i)) ? 1 : 0;
        }
    }
    int at(int d) const
    {
        const int i = std::clamp(d - first, 0, static_cast<int>(before.size()) - 1);
        return before[static_cast<std::size_t>(i)] + (d - first - i);
    }
    // Indice di un inizio (il lavorativo da quel giorno in poi) e di una fine (l'ultimo lavorativo fino a quel giorno).
    int ofStart(int d) const { return at(d); }
    int ofFinish(int d) const { return at(d + 1) - 1; }
};

// La più debole fra le origini (stima < prezzario < cantiere < manuale), per dire quanto è affidabile la durata.
Source weakest(Source a, Source b)
{
    const auto rank = [](Source s) {
        switch (s) {
        case Source::None: return 0;
        case Source::Estimate: return 1;
        case Source::PriceList: return 2;
        case Source::Site: return 3;
        case Source::Manual: return 4;
        }
        return 0;
    };
    return rank(a) <= rank(b) ? a : b;
}

} // namespace

Result computePlan(const Plan& plan)
{
    Result res;
    const Calendar& cal = plan.calendar;
    const std::size_t n = plan.tasks.size();
    if (plan.start < 0)
        res.errors.push_back("manca la data di inizio dei lavori");
    if (n == 0)
        res.errors.push_back("nessuna lavorazione");
    if (!(cal.hoursPerDay > 0.0 && cal.hoursPerDay <= 24.0))
        res.errors.push_back("ore lavorative al giorno non valide");
    std::map<std::string, std::size_t> index;
    for (std::size_t i = 0; i < n; ++i) {
        const Task& t = plan.tasks[i];
        if (t.id.empty())
            res.errors.push_back("lavorazione senza codice: " + t.name);
        else if (!index.emplace(t.id, i).second)
            res.errors.push_back("codice ripetuto: " + t.id);
    }
    std::vector<std::vector<std::pair<std::size_t, const Link*>>> preds(n), succs(n);
    for (std::size_t i = 0; i < n; ++i)
        for (const Link& l : plan.tasks[i].predecessors) {
            const auto it = index.find(l.task);
            if (it == index.end()) {
                res.errors.push_back(plan.tasks[i].id + ": precedenza da una lavorazione che non c'è (" + l.task + ")");
                continue;
            }
            if (it->second == i) {
                res.errors.push_back(plan.tasks[i].id + ": precede se stessa");
                continue;
            }
            preds[i].push_back({it->second, &l});
            succs[it->second].push_back({i, &l});
        }
    // Ordine topologico (le precedenze circolari sono un errore).
    std::vector<std::size_t> topo;
    {
        std::vector<int> missing(n);
        for (std::size_t i = 0; i < n; ++i)
            missing[i] = static_cast<int>(preds[i].size());
        std::vector<std::size_t> ready;
        for (std::size_t i = 0; i < n; ++i)
            if (missing[i] == 0)
                ready.push_back(i);
        while (!ready.empty()) {
            const std::size_t i = ready.front();
            ready.erase(ready.begin());
            topo.push_back(i);
            for (const auto& [s, l] : succs[i])
                if (--missing[s] == 0)
                    ready.push_back(s);
        }
        if (topo.size() != n) {
            std::string ids;
            for (std::size_t i = 0; i < n; ++i)
                if (missing[i] > 0)
                    ids += (ids.empty() ? "" : ", ") + plan.tasks[i].id;
            res.errors.push_back("precedenze circolari fra: " + ids);
        }
    }
    if (!res.errors.empty())
        return res;

    // Giorni di lavoro della squadra per ogni lavorazione.
    std::vector<double> need(n, 0.0);
    res.tasks.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const Task& t = plan.tasks[i];
        TaskResult& r = res.tasks[i];
        r.id = t.id;
        if (t.kind == TaskKind::Milestone)
            continue;
        if (t.kind == TaskKind::Delivery) {
            need[i] = std::max(1.0, std::ceil(t.fixedDays));
            r.durationSource = t.fixedDays > 0.0 ? t.fixedSource : Source::None;
            if (t.fixedDays <= 0.0)
                res.warnings.push_back(t.id + " " + t.name + ": fornitura senza tempo di consegna (1 giorno)");
            continue;
        }
        const int team = std::max(1, t.workers) * std::max(1, t.crews);
        if (t.fixedDays > 0.0) {
            need[i] = t.fixedDays;
            r.durationSource = t.fixedSource;
            r.manDays = t.fixedDays * team;
        } else {
            const double hours = t.hours();
            Source src = Source::Manual;
            bool missingRate = false;
            for (const WorkItem& it : t.items) {
                src = weakest(src, it.hoursPerUnit > 0.0 ? it.source : Source::None);
                missingRate = missingRate || (it.quantity > 0.0 && it.hoursPerUnit <= 0.0);
            }
            if (t.items.empty())
                src = Source::None;
            r.durationSource = src;
            if (hours <= 0.0) {
                need[i] = 1.0;
                res.warnings.push_back(t.id + " " + t.name + ": durata non nota (né voci con resa né giorni): 1 giorno");
            } else {
                need[i] = hours / (team * cal.hoursPerDay);
                r.manDays = hours / cal.hoursPerDay;
                if (missingRate)
                    res.warnings.push_back(t.id + " " + t.name + ": voci senza resa non contate nella durata");
            }
        }
        r.crewDays = need[i];
        r.workersOnSite = team;
    }

    const bool status = plan.statusDate >= 0;
    std::map<std::string, int> companyCrews;
    for (const Company& c : plan.companies)
        if (!c.name.empty())
            companyCrews[c.name] = std::max(1, c.crews);

    // Programmazione in serie: le lavorazioni nell'ordine topologico, ognuna al primo giorno in cui le precedenze
    // sono rispettate e la sua impresa ha squadre libere. `useCrews` falso = senza limiti di squadre (per le
    // priorità).
    auto schedulePass = [&](bool useCrews, const std::vector<std::size_t>& order, std::vector<int>& S, std::vector<int>& F,
                            std::vector<int>* waited) {
        S.assign(n, -1);
        F.assign(n, -1);
        std::map<std::string, std::map<int, int>> busy;   // impresa -> giorno -> squadre impegnate
        const auto occupy = [&](std::size_t i, int from, int to) {
            const Task& t = plan.tasks[i];
            if (t.kind != TaskKind::Work || t.company.empty())
                return;
            for (int d = from; d <= to; ++d)
                if (cal.isWorkingDay(d))
                    busy[t.company][d] += std::max(1, t.crews);
        };
        for (const std::size_t i : order) {
            const Task& t = plan.tasks[i];
            // Inizio minimo dalle precedenze fine-inizio e inizio-inizio, fine minima dalle fine-fine.
            int earliest = plan.start;
            int finishMin = -1000000;
            for (const auto& [p, l] : preds[i]) {
                const bool zeroGap = plan.tasks[p].kind == TaskKind::Milestone || t.kind == TaskKind::Milestone;
                if (l->type == LinkType::FinishStart) {
                    const int base = zeroGap ? cal.nextWorkingDay(F[p]) : cal.nextWorkingDay(F[p] + 1);
                    earliest = std::max(earliest, cal.shiftWorkingDays(base, l->lag));
                } else if (l->type == LinkType::StartStart) {
                    earliest = std::max(earliest, cal.shiftWorkingDays(S[p], l->lag));
                } else {
                    finishMin = std::max(finishMin, cal.shiftWorkingDays(F[p], l->lag));
                }
            }
            if (t.notBefore >= 0)
                earliest = std::max(earliest, t.notBefore);
            // Avanzamento: le date effettive valgono così come sono.
            if (t.actualStart >= 0 || t.actualFinish >= 0) {
                const int s = t.actualStart >= 0 ? t.actualStart : t.actualFinish;
                S[i] = s;
                if (t.actualFinish >= 0) {
                    F[i] = std::max(s, t.actualFinish);
                } else if (t.kind == TaskKind::Milestone) {
                    F[i] = s;
                } else if (t.kind == TaskKind::Delivery) {
                    F[i] = std::max(s + static_cast<int>(need[i]) - 1, status ? plan.statusDate : s);
                } else {
                    const double left = need[i] * (1.0 - std::clamp(t.progress, 0.0, 1.0));
                    const int from = std::max(s, status ? plan.statusDate : s);
                    F[i] = left <= 1e-9 ? std::max(s, cal.previousWorkingDay(from)) : cal.finishWork(from, left, t.outdoor);
                }
                occupy(i, S[i], F[i]);
                continue;
            }
            if (status)
                earliest = std::max(earliest, plan.statusDate);
            if (t.kind == TaskKind::Milestone) {
                int d = cal.nextWorkingDay(earliest);
                if (finishMin > d)
                    d = cal.nextWorkingDay(finishMin);
                S[i] = F[i] = d;
                continue;
            }
            if (t.kind == TaskKind::Delivery) {   // giorni di calendario, senza squadre
                int s = earliest;
                const int days = static_cast<int>(need[i]);
                if (finishMin > s + days - 1)
                    s = finishMin - days + 1;
                S[i] = s;
                F[i] = s + days - 1;
                continue;
            }
            const int first = cal.nextWorkingDay(earliest);
            int s = first;
            const int team = std::max(1, t.crews);
            const auto cap = companyCrews.find(t.company);
            int noCrewStart = -1;   // primo inizio possibile senza contare le squadre
            for (int guard = 0; guard < kSearchLimit; ++guard) {
                s = cal.nextWorkingDay(s);
                const int f = cal.finishWork(s, need[i], t.outdoor);
                if (f < finishMin) {   // fine-fine: si sposta l'inizio
                    s = cal.nextWorkingDay(s + 1);
                    continue;
                }
                if (noCrewStart < 0)
                    noCrewStart = s;
                int clash = -1;
                if (useCrews && cap != companyCrews.end()) {
                    const auto& days = busy[t.company];
                    for (int d = s; d <= f && clash < 0; ++d) {
                        const auto it = days.find(d);
                        if (it != days.end() && it->second + std::min(team, cap->second) > cap->second)
                            clash = d;
                    }
                }
                if (clash >= 0) {
                    s = clash + 1;
                    continue;
                }
                S[i] = s;
                F[i] = f;
                break;
            }
            if (S[i] < 0) {
                S[i] = first;
                F[i] = cal.finishWork(first, need[i], t.outdoor);
            }
            if (waited)
                (*waited)[i] = noCrewStart >= 0 && S[i] > noCrewStart ? cal.workingDaysBetween(noCrewStart, S[i]) - 1 : 0;
            occupy(i, S[i], F[i]);
        }
    };

    // Indici dei giorni lavorativi da poco prima dell'inizio fino a ben oltre la fine.
    std::vector<int> S0, F0;
    schedulePass(false, topo, S0, F0, nullptr);
    int lastDay = plan.start;
    int firstDay = plan.start;
    for (std::size_t i = 0; i < n; ++i) {
        lastDay = std::max(lastDay, F0[i]);
        firstDay = std::min(firstDay, S0[i]);
    }

    // Ritroso: ultima fine ammessa di ogni lavorazione senza ritardare la fine dei lavori (giorni lavorativi).
    auto backward = [&](const std::vector<int>& S, const std::vector<int>& F, int projectFinish, const WorkIndex& wi,
                        std::vector<int>& lateFinishIdx) {
        lateFinishIdx.assign(n, wi.ofFinish(projectFinish));
        std::vector<int> lateStartIdx(n, 0);
        for (auto it = topo.rbegin(); it != topo.rend(); ++it) {
            const std::size_t i = *it;
            const Task& t = plan.tasks[i];
            const int dur = t.kind == TaskKind::Milestone ? 0 : wi.ofFinish(F[i]) - wi.ofStart(S[i]);
            int lf = wi.ofFinish(projectFinish);
            for (const auto& [s, l] : succs[i]) {
                const bool zeroGap = t.kind == TaskKind::Milestone || plan.tasks[s].kind == TaskKind::Milestone;
                if (l->type == LinkType::FinishStart)
                    lf = std::min(lf, lateStartIdx[s] - l->lag - (zeroGap ? 0 : 1));
                else if (l->type == LinkType::StartStart)
                    lf = std::min(lf, lateStartIdx[s] - l->lag + dur);
                else
                    lf = std::min(lf, lateFinishIdx[s] - l->lag);
            }
            lateFinishIdx[i] = lf;
            lateStartIdx[i] = lf - dur;
        }
    };

    // Priorità: prima le lavorazioni con l'ultimo inizio ammesso più vicino (senza limiti di squadre), poi
    // nell'ordine del piano; sempre dopo le loro precedenze.
    std::vector<std::size_t> order;
    {
        const WorkIndex wi0(cal, firstDay - 10, lastDay + 10);
        std::vector<int> lf0;
        backward(S0, F0, lastDay, wi0, lf0);
        std::vector<int> priority(n);
        for (std::size_t i = 0; i < n; ++i) {
            const int dur = plan.tasks[i].kind == TaskKind::Milestone ? 0 : wi0.ofFinish(F0[i]) - wi0.ofStart(S0[i]);
            priority[i] = lf0[i] - dur;
        }
        std::vector<int> missing(n);
        for (std::size_t i = 0; i < n; ++i)
            missing[i] = static_cast<int>(preds[i].size());
        std::vector<std::size_t> ready;
        for (std::size_t i = 0; i < n; ++i)
            if (missing[i] == 0)
                ready.push_back(i);
        while (!ready.empty()) {
            const auto best = std::min_element(ready.begin(), ready.end(), [&](std::size_t a, std::size_t b) {
                return priority[a] != priority[b] ? priority[a] < priority[b] : a < b;
            });
            const std::size_t i = *best;
            ready.erase(best);
            order.push_back(i);
            for (const auto& [s, l] : succs[i])
                if (--missing[s] == 0)
                    ready.push_back(s);
        }
    }
    std::vector<int> S, F, waited(n, 0);
    schedulePass(true, order, S, F, &waited);
    res.start = S.empty() ? plan.start : *std::min_element(S.begin(), S.end());
    res.finish = S.empty() ? plan.start : *std::max_element(F.begin(), F.end());
    res.start = std::min(res.start, plan.start);
    const WorkIndex wi(cal, res.start - 10, res.finish + 10);
    std::vector<int> lf;
    backward(S, F, res.finish, wi, lf);

    for (std::size_t i = 0; i < n; ++i) {
        const Task& t = plan.tasks[i];
        TaskResult& r = res.tasks[i];
        r.start = S[i];
        r.finish = F[i];
        r.waitedForCrew = waited[i];
        r.workingDays = t.kind == TaskKind::Milestone ? 0 : cal.workingDaysBetween(S[i], F[i]);
        r.totalFloat = lf[i] - wi.ofFinish(F[i]);
        const bool done = t.actualFinish >= 0 || (t.kind == TaskKind::Milestone && t.actualStart >= 0);
        r.critical = !done && r.totalFloat <= 0;
        r.status = done ? "finita" : t.actualStart >= 0 ? "in corso" : "da iniziare";
        // Il giorno ultimo ammesso.
        int d = F[i];
        int steps = r.totalFloat;
        while (steps > 0) {
            d = cal.nextWorkingDay(d + 1);
            --steps;
        }
        r.lateFinish = d;
        if (const auto b = plan.baseline.find(t.id); b != plan.baseline.end()) {
            r.baselineStart = b->second.first;
            r.baselineFinish = b->second.second;
            r.slip = wi.ofFinish(F[i]) - wi.ofFinish(r.baselineFinish);
        }
        if (t.kind == TaskKind::Work) {
            for (int day = S[i]; day <= F[i]; ++day)
                if (cal.isWorkingDay(day))
                    res.workersByDay[day] += r.workersOnSite;
            if (t.actualStart < 0 && r.waitedForCrew > 0 && !t.company.empty())
                res.warnings.push_back(t.id + " " + t.name + ": attende " + std::to_string(r.waitedForCrew)
                                       + " giorni lavorativi una squadra libera di " + t.company);
            if (const auto cap = companyCrews.find(t.company); cap != companyCrews.end() && t.crews > cap->second)
                res.warnings.push_back(t.id + " " + t.name + ": chiede " + std::to_string(t.crews) + " squadre, " + t.company
                                       + " ne ha " + std::to_string(cap->second));
        }
        res.manDays += r.manDays;
        ++res.sources[t.kind == TaskKind::Milestone ? std::string("traguardo")
                      : r.durationSource == Source::None ? std::string("non nota")
                                                         : std::string(sourceName(r.durationSource))];
    }
    for (const auto& [day, workers] : res.workersByDay)
        if (workers > res.peakWorkers) {
            res.peakWorkers = workers;
            res.peakDay = day;
        }
    res.workingDays = cal.workingDaysBetween(res.start, res.finish);
    res.calendarDays = res.finish - res.start + 1;

    // Sovrapposizioni nella stessa area fra imprese diverse (interferenze da gestire nel PSC).
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = i + 1; j < n; ++j) {
            const Task& a = plan.tasks[i];
            const Task& b = plan.tasks[j];
            if (a.kind != TaskKind::Work || b.kind != TaskKind::Work || a.area.empty() || fold(a.area) != fold(b.area)
                || a.company.empty() || b.company.empty() || fold(a.company) == fold(b.company))
                continue;
            const int from = std::max(S[i], S[j]), to = std::min(F[i], F[j]);
            if (from > to)
                continue;
            const int days = cal.workingDaysBetween(from, to);
            if (days > 0)
                res.interferences.push_back({a.id, b.id, a.area, from, to, days});
        }

    // Avvisi per il PSC e la notifica preliminare (da verificare da parte del coordinatore).
    std::set<std::string> companies;
    for (const Task& t : plan.tasks)
        if (t.kind == TaskKind::Work && !t.company.empty())
            companies.insert(fold(t.company));
    if (companies.size() > 1)
        res.warnings.push_back(std::to_string(companies.size())
                               + " imprese esecutrici: coordinatore per la sicurezza, PSC e notifica preliminare "
                                 "(D.Lgs. 81/2008 artt. 90 e 99), da verificare");
    else if (res.manDays >= 200.0)
        res.warnings.push_back("entità presunta di " + num(res.manDays, 0)
                               + " uomini-giorno (almeno 200): notifica preliminare (D.Lgs. 81/2008 art. 99), da verificare");
    if (!res.interferences.empty())
        res.warnings.push_back(std::to_string(res.interferences.size())
                               + " sovrapposizioni di imprese diverse nella stessa area: sfasarle nel tempo o nello spazio "
                                 "oppure prevedere le misure di coordinamento nel PSC");
    int estimates = 0;
    for (const TaskResult& r : res.tasks)
        estimates += r.durationSource == Source::Estimate ? 1 : 0;
    if (estimates > 0)
        res.warnings.push_back(std::to_string(estimates)
                               + " lavorazioni con durata stimata: da confermare con le rese dei cantieri o del prezzario");
    res.ok = true;
    return res;
}

std::vector<ObservedRate> observedRates(const Plan& plan)
{
    std::vector<ObservedRate> out;
    for (const Task& t : plan.tasks) {
        if (t.kind != TaskKind::Work || t.actualStart < 0 || t.actualFinish < t.actualStart || t.fixedDays > 0.0)
            continue;
        const double realHours = plan.calendar.workingDaysBetween(t.actualStart, t.actualFinish) * std::max(1, t.workers)
                                 * std::max(1, t.crews) * plan.calendar.hoursPerDay;
        const double planned = t.hours();
        if (realHours <= 0.0)
            continue;
        if (planned > 0.0) {
            const double factor = realHours / planned;
            for (const WorkItem& it : t.items)
                if (it.quantity > 0.0 && it.hoursPerUnit > 0.0)
                    out.push_back({it.description, it.unit, it.hoursPerUnit * factor, t.id});
        } else if (t.items.size() == 1 && t.items[0].quantity > 0.0) {
            out.push_back({t.items[0].description, t.items[0].unit, realHours / t.items[0].quantity, t.id});
        }
    }
    return out;
}

void setBaseline(Plan& plan, const Result& result, int today)
{
    plan.baseline.clear();
    for (const TaskResult& r : result.tasks)
        plan.baseline[r.id] = {r.start, r.finish};
    plan.baselineDate = today;
}

// ------------------------------------------------------------------ prezzario

namespace {

std::vector<std::vector<std::string>> parseCsvRows(std::string_view csv, char sep, std::size_t maxRows)
{
    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> row;
    std::string cell;
    bool quoted = false, any = false;
    for (std::size_t i = 0; i < csv.size() && rows.size() < maxRows; ++i) {
        const char c = csv[i];
        if (quoted) {
            if (c == '"') {
                if (i + 1 < csv.size() && csv[i + 1] == '"') {
                    cell += '"';
                    ++i;
                } else {
                    quoted = false;
                }
            } else {
                cell += c;
            }
            continue;
        }
        if (c == '"' && cell.empty()) {
            quoted = true;
            any = true;
        } else if (c == sep) {
            row.push_back(std::move(cell));
            cell.clear();
            any = true;
        } else if (c == '\n' || c == '\r') {
            if (c == '\r' && i + 1 < csv.size() && csv[i + 1] == '\n')
                ++i;
            if (any || !cell.empty()) {
                row.push_back(std::move(cell));
                rows.push_back(std::move(row));
            }
            row.clear();
            cell.clear();
            any = false;
        } else {
            cell += c;
            any = true;
        }
    }
    if (any || !cell.empty()) {
        row.push_back(std::move(cell));
        rows.push_back(std::move(row));
    }
    return rows;
}

// "1.234,56", "1234.56", "12,5 %", "€ 3,20": nullopt se non è un numero.
std::optional<double> parseNumber(std::string_view text)
{
    std::string s;
    for (const char c : text)
        if ((c >= '0' && c <= '9') || c == ',' || c == '.' || c == '-')
            s += c;
    if (s.empty() || s == "-")
        return std::nullopt;
    const auto comma = s.rfind(','), dot = s.rfind('.');
    if (comma != std::string::npos && dot != std::string::npos) {
        const char decimal = comma > dot ? ',' : '.';
        std::string t;
        for (const char c : s)
            if (c == decimal)
                t += '.';
            else if (c != ',' && c != '.')
                t += c;
        s = t;
    } else if (comma != std::string::npos) {
        std::replace(s.begin(), s.end(), ',', '.');
    }
    if (std::count(s.begin(), s.end(), '.') > 1)
        return std::nullopt;
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (end == s.c_str())
        return std::nullopt;
    return v;
}

} // namespace

PriceList parsePriceListCsv(std::string_view csv, double hourlyCost)
{
    PriceList out;
    if (csv.size() >= 3 && static_cast<unsigned char>(csv[0]) == 0xEF && static_cast<unsigned char>(csv[1]) == 0xBB
        && static_cast<unsigned char>(csv[2]) == 0xBF)
        csv.remove_prefix(3);
    const std::string_view firstLine = csv.substr(0, csv.find('\n'));
    char sep = ';';
    std::size_t best = 0;
    for (const char c : {';', '\t', ','}) {
        const auto k = static_cast<std::size_t>(std::count(firstLine.begin(), firstLine.end(), c));
        if (k > best) {
            best = k;
            sep = c;
        }
    }
    const auto rows = parseCsvRows(csv, sep, 300000);
    if (rows.empty()) {
        out.error = "file vuoto";
        return out;
    }
    // Colonne dall'intestazione.
    int code = -1, desc = -1, unit = -1, price = -1, labor = -1, hours = -1;
    const auto& head = rows.front();
    for (std::size_t c = 0; c < head.size(); ++c) {
        const std::string h = fold(trim(head[c]));
        const int ci = static_cast<int>(c);
        const auto has = [&h](const char* w) { return h.find(w) != std::string::npos; };
        if (hours < 0 && (h == "ore" || has("ore/") || has("ore per") || has("h/") || has("ore unit") || has("resa")))
            hours = ci;
        else if (labor < 0 && (has("manodopera") || has("incidenza") || has("m.o.") || h == "mo" || h == "% mo"))
            labor = ci;
        else if (code < 0 && (has("codice") || h == "cod" || h == "cod." || has("articolo") || h == "tariffa" || h == "voce"))
            code = ci;
        else if (desc < 0 && (has("descri") || has("declaratoria")))
            desc = ci;
        else if (unit < 0 && (h == "um" || h == "u.m." || h == "u.m" || has("unita") || has("misura")))
            unit = ci;
        else if (price < 0 && (has("prezzo") || has("importo") || has("euro") || h == "€"))
            price = ci;
    }
    const auto name = [&out](int c, const char* n) {
        if (c >= 0)
            out.columns.push_back(n);
    };
    name(code, "codice");
    name(desc, "descrizione");
    name(unit, "unità di misura");
    name(price, "prezzo");
    name(labor, "incidenza manodopera");
    name(hours, "ore per unità");
    if (desc < 0 && code < 0) {
        out.error = "nella prima riga mancano le colonne codice e descrizione";
        return out;
    }
    if (hours < 0 && (labor < 0 || price < 0)) {
        out.error = "servono le colonne delle ore per unità, oppure del prezzo e dell'incidenza della manodopera";
        return out;
    }
    if (hours < 0 && !(hourlyCost > 0.0)) {
        out.error = "per ricavare le ore dall'incidenza della manodopera serve il costo orario della manodopera";
        return out;
    }
    const auto cell = [](const std::vector<std::string>& r, int c) {
        return c >= 0 && static_cast<std::size_t>(c) < r.size() ? trim(r[static_cast<std::size_t>(c)]) : std::string();
    };
    for (std::size_t i = 1; i < rows.size(); ++i) {
        const auto& r = rows[i];
        PriceItem it;
        it.code = cell(r, code);
        it.description = cell(r, desc);
        it.unit = cell(r, unit);
        if (it.code.empty() && it.description.empty())
            continue;
        it.price = parseNumber(cell(r, price)).value_or(0.0);
        it.laborPct = parseNumber(cell(r, labor)).value_or(0.0);
        if (it.laborPct > 0.0 && it.laborPct <= 1.0 && cell(r, labor).find('%') == std::string::npos)
            it.laborPct *= 100.0;   // incidenza scritta come frazione (0,35)
        it.laborPct = std::clamp(it.laborPct, 0.0, 100.0);
        const auto h = parseNumber(cell(r, hours));
        if (h && *h > 0.0)
            it.hoursPerUnit = *h;
        else if (hourlyCost > 0.0)
            it.hoursPerUnit = it.price * it.laborPct / 100.0 / hourlyCost;
        out.items.push_back(std::move(it));
    }
    if (out.items.empty())
        out.error = "nessuna voce dopo l'intestazione";
    return out;
}

std::vector<const PriceItem*> searchPriceList(const PriceList& list, std::string_view words, std::size_t max)
{
    std::vector<std::string> tokens;
    std::string w;
    for (const char c : fold(words) + " ") {
        if (c == ' ' || c == '\t' || c == ',' || c == ';') {
            if (!w.empty())
                tokens.push_back(w);
            w.clear();
        } else {
            w += c;
        }
    }
    std::vector<const PriceItem*> out;
    for (const PriceItem& it : list.items) {
        const std::string text = fold(it.code + " " + it.description);
        bool all = true;
        for (const std::string& t : tokens)
            all = all && text.find(t) != std::string::npos;
        if (all) {
            out.push_back(&it);
            if (out.size() >= max)
                break;
        }
    }
    return out;
}

// ------------------------------------------------------------------ testi della finestra

std::string formatNumber(double v, int decimals) { return num(v, decimals); }

std::string formatLinks(const std::vector<Link>& links)
{
    std::string out;
    for (const Link& l : links) {
        out += (out.empty() ? "" : ", ") + l.task;
        if (l.type != LinkType::FinishStart)
            out += std::string(" ") + linkTypeName(l.type);
        if (l.lag != 0)
            out += (l.type == LinkType::FinishStart ? " " : "") + std::string(l.lag > 0 ? "+" : "") + std::to_string(l.lag);
    }
    return out;
}

std::optional<std::vector<Link>> parseLinks(std::string_view text, std::string* error)
{
    std::vector<Link> out;
    std::string part;
    const auto fail = [error](const std::string& why) -> std::optional<std::vector<Link>> {
        if (error)
            *error = why;
        return std::nullopt;
    };
    const std::string all = std::string(text) + ",";
    for (const char c : all) {
        if (c != ',' && c != ';' && c != '\n') {
            part += c;
            continue;
        }
        const std::string p = trim(part);
        part.clear();
        if (p.empty())
            continue;
        std::size_t i = 0;
        Link l;
        while (i < p.size() && (std::isalnum(static_cast<unsigned char>(p[i])) || p[i] == '_' || p[i] == '.'))
            l.task += p[i++];
        if (l.task.empty())
            return fail("\"" + p + "\": manca il codice della lavorazione");
        while (i < p.size() && p[i] == ' ')
            ++i;
        if (i + 1 < p.size() && std::isalpha(static_cast<unsigned char>(p[i]))) {
            const auto type = linkTypeFromName(p.substr(i, 2));
            if (!type)
                return fail("\"" + p + "\": tipo FS, SS o FF");
            l.type = *type;
            i += 2;
            while (i < p.size() && p[i] == ' ')
                ++i;
        }
        if (i < p.size()) {
            const std::string lag = trim(p.substr(i));
            char* end = nullptr;
            const long v = std::strtol(lag.c_str(), &end, 10);
            if (lag.empty() || (lag[0] != '+' && lag[0] != '-') || *end != '\0' || v < -365 || v > 365)
                return fail("\"" + p + "\": ritardo come +3 o -2 (giorni lavorativi, al massimo 365)");
            l.lag = static_cast<int>(v);
        }
        out.push_back(l);
    }
    return out;
}

std::string formatItems(const std::vector<WorkItem>& items)
{
    std::string out;
    for (const WorkItem& it : items) {
        std::string line = it.description + "; " + num(it.quantity, 3) + "; " + it.unit;
        if (it.hoursPerUnit > 0.0 || !it.reference.empty())
            line += "; " + (it.hoursPerUnit > 0.0 ? num(it.hoursPerUnit, 4) : std::string()) + "; " + sourceName(it.source);
        if (!it.reference.empty())
            line += "; " + it.reference;
        out += (out.empty() ? "" : "\n") + line;
    }
    return out;
}

std::optional<std::vector<WorkItem>> parseItems(std::string_view text, std::string* error)
{
    std::vector<WorkItem> out;
    std::size_t lineNo = 0;
    const auto fail = [error, &lineNo](const std::string& why) -> std::optional<std::vector<WorkItem>> {
        if (error)
            *error = "riga " + std::to_string(lineNo) + ": " + why;
        return std::nullopt;
    };
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos)
            end = text.size();
        const std::string line = trim(text.substr(start, end - start));
        start = end + 1;
        ++lineNo;
        if (line.empty())
            continue;
        std::vector<std::string> f;
        std::string cell;
        for (const char c : line + ";") {
            if (c == ';') {
                f.push_back(trim(cell));
                cell.clear();
            } else {
                cell += c;
            }
        }
        WorkItem it;
        it.description = f[0];
        if (it.description.empty())
            return fail("manca la descrizione");
        const auto qty = f.size() > 1 ? parseNumber(f[1]) : std::nullopt;
        if (!qty || *qty < 0.0 || *qty > 1e7)
            return fail("quantità non valida (descrizione; quantità; unità; ore per unità; origine; riferimento)");
        it.quantity = *qty;
        it.unit = f.size() > 2 ? f[2] : std::string();
        if (f.size() > 3 && !f[3].empty()) {
            const auto h = parseNumber(f[3]);
            if (!h || *h < 0.0 || *h > 1000.0)
                return fail("ore per unità non valide (da 0 a 1000)");
            it.hoursPerUnit = *h;
        }
        if (f.size() > 4 && !f[4].empty()) {
            const auto src = sourceFromName(f[4]);
            if (!src)
                return fail("origine cantiere, prezzario, stima o manuale");
            it.source = *src;
        }
        if (it.hoursPerUnit > 0.0 && it.source == Source::None)
            it.source = Source::Manual;
        for (std::size_t k = 5; k < f.size(); ++k)   // il riferimento può contenere ";"
            it.reference += (k > 5 ? "; " : "") + f[k];
        it.reference = trim(it.reference);
        out.push_back(std::move(it));
        if (out.size() > 200)
            return fail("al massimo 200 voci");
    }
    return out;
}

// ------------------------------------------------------------------ CSV

std::string scheduleCsv(const Plan& plan, const Result& result)
{
    const auto cell = [](const std::string& s) {
        if (s.find_first_of(";\"\n\r") == std::string::npos)
            return s;
        std::string out = "\"";
        for (const char c : s)
            out += c == '"' ? std::string("\"\"") : std::string(1, c);
        return out + "\"";
    };
    std::string out = "\xEF\xBB\xBF";
    out += "Cronoprogramma;" + cell(plan.title) + "\r\n";
    out += "Redatto da;" + cell(plan.author) + (plan.role.empty() ? "" : " (" + plan.role + ")") + "\r\n";
    out += "Inizio lavori;" + formatDate(result.start) + "\r\nFine lavori;" + formatDate(result.finish) + "\r\n";
    out += "Durata;" + std::to_string(result.workingDays) + " giorni lavorativi, " + std::to_string(result.calendarDays)
           + " giorni naturali e consecutivi\r\n";
    out += "Uomini-giorno;" + num(result.manDays, 1) + "\r\nPicco di operai in cantiere;" + std::to_string(result.peakWorkers)
           + "\r\n";
    if (plan.statusDate >= 0)
        out += "Data di avanzamento;" + formatDate(plan.statusDate) + "\r\n";
    out += "\r\n";
    out += "Codice;Lavorazione;Tipo;Fase;Impresa;Area;Inizio;Fine;Giorni lavorativi;Operai;Uomini-giorno;Margine (gg "
           "lav.);Critica;Origine della durata;Precedenze;Stato;Inizio di riferimento;Fine di riferimento;Scostamento "
           "(gg lav.);Voci\r\n";
    for (std::size_t i = 0; i < plan.tasks.size() && i < result.tasks.size(); ++i) {
        const Task& t = plan.tasks[i];
        const TaskResult& r = result.tasks[i];
        std::string links = formatLinks(t.predecessors), items;
        for (const WorkItem& it : t.items)
            items += (items.empty() ? "" : " | ") + it.description + " " + num(it.quantity, 1) + " " + it.unit + " x "
                     + num(it.hoursPerUnit, 3) + " h" + (it.source == Source::None ? "" : " (" + std::string(sourceName(it.source))
                                                                                   + (it.reference.empty() ? "" : " " + it.reference) + ")");
        out += cell(t.id) + ";" + cell(t.name) + ";" + taskKindName(t.kind) + ";" + cell(t.phase) + ";" + cell(t.company) + ";"
               + cell(t.area) + ";" + formatDate(r.start) + ";" + formatDate(r.finish) + ";" + std::to_string(r.workingDays) + ";"
               + (t.kind == TaskKind::Work ? std::to_string(r.workersOnSite) : "") + ";" + num(r.manDays, 1) + ";"
               + std::to_string(r.totalFloat) + ";" + (r.critical ? "sì" : "") + ";"
               + (r.durationSource == Source::None ? "" : sourceName(r.durationSource)) + ";" + cell(links) + ";" + r.status + ";"
               + (r.baselineStart >= 0 ? formatDate(r.baselineStart) : "") + ";"
               + (r.baselineFinish >= 0 ? formatDate(r.baselineFinish) : "") + ";"
               + (r.baselineFinish >= 0 ? std::to_string(r.slip) : "") + ";" + cell(items) + "\r\n";
    }
    if (!result.interferences.empty()) {
        out += "\r\nSovrapposizioni nella stessa area;Lavorazione;Lavorazione;Dal;Al;Giorni lavorativi\r\n";
        for (const Interference& f : result.interferences)
            out += cell(f.area) + ";" + cell(f.a) + ";" + cell(f.b) + ";" + formatDate(f.from) + ";" + formatDate(f.to) + ";"
                   + std::to_string(f.days) + "\r\n";
    }
    if (!result.warnings.empty()) {
        out += "\r\nAvvisi\r\n";
        for (const std::string& w : result.warnings)
            out += cell(w) + "\r\n";
    }
    return out;
}

// ------------------------------------------------------------------ Gantt

namespace {

int ensureLayer(Document& doc, const char* name, int color, int lineweight)
{
    const int i = doc.findLayer(name);
    if (i >= 0)
        return i;
    Layer layer{name, color, true};
    layer.lineweight = lineweight;
    return doc.addLayer(layer);
}

const char* const kMonths[] = {"gennaio", "febbraio", "marzo", "aprile", "maggio", "giugno",
                               "luglio", "agosto", "settembre", "ottobre", "novembre", "dicembre"};

struct Pen {
    std::vector<std::unique_ptr<Entity>>& out;

    void line(int layer, Vec2 a, Vec2 b)
    {
        auto l = std::make_unique<LineEntity>(a, b);
        l->setLayer(layer);
        l->setColor(kColorByLayer);
        l->setLineweight(kLineweightByLayer);
        out.push_back(std::move(l));
    }
    void rect(int layer, double x, double y, double w, double h)
    {
        std::vector<PolyVertex> v{{{x, y}}, {{x + w, y}}, {{x + w, y + h}}, {{x, y + h}}};
        auto p = std::make_unique<PolylineEntity>(std::move(v), true);
        p->setLayer(layer);
        p->setColor(kColorByLayer);
        p->setLineweight(kLineweightByLayer);
        out.push_back(std::move(p));
    }
    void fill(int layer, double x, double y, double w, double h)
    {
        auto s = std::make_unique<SolidEntity>(std::array<Vec2, 4>{Vec2{x, y}, Vec2{x + w, y}, Vec2{x + w, y + h}, Vec2{x, y + h}});
        s->setLayer(layer);
        s->setColor(kColorByLayer);
        s->setLineweight(kLineweightByLayer);
        out.push_back(std::move(s));
    }
    void diamond(int layer, Vec2 c, double r)
    {
        auto s = std::make_unique<SolidEntity>(std::array<Vec2, 4>{Vec2{c.x - r, c.y}, Vec2{c.x, c.y + r}, Vec2{c.x + r, c.y}, Vec2{c.x, c.y - r}});
        s->setLayer(layer);
        s->setColor(kColorByLayer);
        s->setLineweight(kLineweightByLayer);
        out.push_back(std::move(s));
    }
    // align: 0 sinistra, 1 centro, 2 destra; il testo è centrato in verticale su p.y.
    void text(int layer, Vec2 p, double h, const std::string& s, int align = 0)
    {
        if (s.empty())
            return;
        auto t = std::make_unique<TextEntity>(p, h, s);
        t->vAlign = TextEntity::VMiddle;
        t->hAlign = align == 1 ? TextEntity::Center : align == 2 ? TextEntity::Right : TextEntity::Left;
        t->alignPoint = p;
        t->setLayer(layer);
        t->setColor(kColorByLayer);
        t->setLineweight(kLineweightByLayer);
        out.push_back(std::move(t));
    }
};

} // namespace

std::vector<std::unique_ptr<Entity>> drawGantt(Document& doc, const Plan& plan, const Result& result, Vec2 origin, BBox* extent)
{
    std::vector<std::unique_ptr<Entity>> out;
    if (!result.ok || result.tasks.empty())
        return out;
    Pen p{out};
    const int grid = ensureLayer(doc, "CRONO-GRIGLIA", 8, 13);
    const int frame = ensureLayer(doc, "CRONO-TABELLA", 7, 25);
    const int texts = ensureLayer(doc, "CRONO-TESTI", 7, 18);
    const int closed = ensureLayer(doc, "CRONO-NON-LAVORATIVI", 254, 0);
    const int bars = ensureLayer(doc, "CRONO-BARRE", 5, 18);
    const int critical = ensureLayer(doc, "CRONO-CRITICO", 1, 18);
    const int deliveries = ensureLayer(doc, "CRONO-FORNITURE", 30, 25);
    const int milestones = ensureLayer(doc, "CRONO-TRAGUARDI", 7, 18);
    const int baseline = ensureLayer(doc, "CRONO-RIFERIMENTO", 8, 18);
    const int progress = ensureLayer(doc, "CRONO-AVANZAMENTO", 3, 18);
    const int workers = ensureLayer(doc, "CRONO-OPERAI", 4, 18);
    const int statusLine = ensureLayer(doc, "CRONO-DATA-AVANZAMENTO", 6, 35);

    const Calendar& cal = plan.calendar;
    const double th = 2.5;      // testi
    const double rowH = 6.0;    // righe delle lavorazioni
    // Colonne della tabella: codice, lavorazione, impresa, gg, inizio, fine, uomini-giorno, precedenze.
    const double colW[] = {12.0, 78.0, 34.0, 11.0, 22.0, 22.0, 14.0, 24.0};
    const char* colHead[] = {"Cod.", "Lavorazione", "Impresa", "Gg", "Inizio", "Fine", "U-g", "Dopo"};
    constexpr int kCols = 8;
    double tableW = 0.0;
    for (const double w : colW)
        tableW += w;

    // Scala dei tempi: giorni, settimane o mesi secondo la durata; il diagramma resta sotto i 700 mm circa.
    int first = result.start;
    int last = result.finish;
    for (const TaskResult& r : result.tasks) {
        if (r.baselineStart >= 0)
            first = std::min(first, r.baselineStart);
        if (r.baselineFinish >= 0)
            last = std::max(last, r.baselineFinish);
    }
    // Da lunedì a domenica.
    first -= weekday(first);
    last += 6 - weekday(last);
    const int span = last - first + 1;
    const double dayW = span <= 63 ? 5.0 : span <= 182 ? 2.5 : span <= 400 ? 1.2 : std::max(0.25, 600.0 / span);
    const double chartW = span * dayW;
    const double x0 = origin.x, top = origin.y;
    const double titleH = 22.0, headH = 12.0;
    const double gx = x0 + tableW;                  // inizio del diagramma
    const auto xOf = [&](int day) { return gx + (day - first) * dayW; };
    const std::size_t rows = plan.tasks.size();
    const double bodyTop = top - titleH - headH;
    const double bodyH = rows * rowH;
    const double histH = 30.0;
    const double histTop = bodyTop - bodyH - 4.0;
    const double totalW = tableW + chartW;

    // Titolo.
    p.rect(frame, x0, top - titleH, totalW, titleH);
    p.text(texts, {x0 + 3.0, top - 6.0}, 4.0, "CRONOPROGRAMMA DEI LAVORI" + (plan.title.empty() ? std::string() : " - " + plan.title));
    std::string who = plan.author;
    if (!plan.role.empty()) {
        const std::string role = plan.role == "csp" ? "coordinatore per la sicurezza in progettazione"
                                 : plan.role == "dl" ? "direzione lavori"
                                                     : plan.role;
        who += (who.empty() ? "" : " - ") + role;
    }
    p.text(texts, {x0 + 3.0, top - 12.5}, th,
           "Inizio " + formatDate(result.start) + " - fine " + formatDate(result.finish) + " - " + std::to_string(result.workingDays)
               + " giorni lavorativi, " + std::to_string(result.calendarDays) + " giorni naturali e consecutivi - "
               + num(result.manDays, 0) + " uomini-giorno - picco " + std::to_string(result.peakWorkers) + " operai");
    p.text(texts, {x0 + 3.0, top - 18.0}, th,
           (who.empty() ? std::string() : "Redatto da " + who + " - ")
               + (plan.statusDate >= 0 ? "avanzamento al " + formatDate(plan.statusDate) + " - " : std::string())
               + (plan.baselineDate >= 0 ? "riferimento del " + formatDate(plan.baselineDate) : std::string("senza riferimento")));

    // Intestazione della tabella.
    const double headTop = top - titleH;
    p.rect(frame, x0, bodyTop, totalW, headH);
    double cx = x0;
    for (int c = 0; c < kCols; ++c) {
        p.text(texts, {cx + 1.5, headTop - headH / 2.0}, th, colHead[c]);
        cx += colW[c];
        p.line(frame, {cx, headTop}, {cx, bodyTop - bodyH});
    }
    // Scala dei tempi: mesi sopra, settimane (o giorni) sotto.
    const double midHead = headTop - headH / 2.0;
    p.line(grid, {gx, midHead}, {gx + chartW, midHead});
    for (int d = first; d <= last + 1; ++d) {
        int y, m, dd;
        dateFromDay(d, y, m, dd);
        if (dd == 1 || d == first) {
            const double x = xOf(d);
            if (d != first)
                p.line(frame, {x, headTop}, {x, bodyTop - bodyH});
            int nextMonth = d;
            for (; nextMonth <= last; ++nextMonth) {
                int y2, m2, d2;
                dateFromDay(nextMonth, y2, m2, d2);
                if (m2 != m)
                    break;
            }
            const double w = (nextMonth - d) * dayW;
            const std::string label = std::string(kMonths[m - 1]) + " " + std::to_string(y);
            if (w > label.size() * th * 0.75)
                p.text(texts, {x + w / 2.0, headTop - headH / 4.0}, th, label, 1);
            else if (w > 3.5 * th)
                p.text(texts, {x + w / 2.0, headTop - headH / 4.0}, th, std::string(kMonths[m - 1]).substr(0, 3), 1);
        }
        if (d > last)
            break;
        if (dayW >= 4.0) {   // giorni
            p.text(texts, {xOf(d) + dayW / 2.0, midHead - headH / 4.0}, th * 0.7, std::to_string(dd), 1);
            p.line(grid, {xOf(d), midHead}, {xOf(d), bodyTop});
        } else if (weekday(d) == 0) {   // settimane: il lunedì
            const double x = xOf(d);
            p.line(grid, {x, midHead}, {x, bodyTop - bodyH});
            if (7.0 * dayW >= 4.0 * th * 0.7)
                p.text(texts, {x + 3.5 * dayW, midHead - headH / 4.0}, th * 0.7,
                       (dd < 10 ? "0" : "") + std::to_string(dd) + "/" + (m < 10 ? "0" : "") + std::to_string(m), 1);
        }
    }
    // Giorni non lavorativi (fasce grigie), a gruppi consecutivi.
    for (int d = first; d <= last;) {
        if (cal.isWorkingDay(d)) {
            ++d;
            continue;
        }
        int e = d;
        while (e + 1 <= last && !cal.isWorkingDay(e + 1))
            ++e;
        p.fill(closed, xOf(d), bodyTop - bodyH, (e - d + 1) * dayW, bodyH);
        d = e + 1;
    }

    // Righe.
    for (std::size_t i = 0; i < rows; ++i) {
        const Task& t = plan.tasks[i];
        const TaskResult& r = result.tasks[i];
        const double yTop = bodyTop - i * rowH, yMid = yTop - rowH / 2.0;
        p.line(grid, {x0, yTop - rowH}, {x0 + totalW, yTop - rowH});
        const std::string links = formatLinks(t.predecessors);
        const std::string cells[kCols] = {
            t.id,
            t.name,
            t.company,
            t.kind == TaskKind::Milestone ? std::string() : t.kind == TaskKind::Delivery ? std::to_string(r.finish - r.start + 1) + "n"
                                                                                         : std::to_string(r.workingDays),
            formatDate(r.start),
            formatDate(r.finish),
            r.manDays > 0.0 ? num(r.manDays, 0) : std::string(),
            links};
        cx = x0;
        for (int c = 0; c < kCols; ++c) {
            const auto chars = static_cast<std::size_t>(std::max(3.0, (colW[c] - 3.0) / (th * 0.62)));
            p.text(texts, {cx + 1.5, yMid}, th, clip(cells[c], chars));
            cx += colW[c];
        }
        // Barre.
        const double barH = rowH * 0.5;
        if (r.baselineStart >= 0 && r.baselineFinish >= 0)
            p.fill(baseline, xOf(r.baselineStart), yMid - barH / 2.0 - 1.2, (r.baselineFinish - r.baselineStart + 1) * dayW, 0.9);
        if (t.kind == TaskKind::Milestone) {
            p.diamond(r.critical ? critical : milestones, {xOf(r.start) + dayW / 2.0, yMid}, rowH * 0.32);
            p.text(texts, {xOf(r.start) + dayW / 2.0 + rowH * 0.5, yMid}, th * 0.8, formatDate(r.start));
            continue;
        }
        const double bx = xOf(r.start), bw = std::max(dayW, (r.finish - r.start + 1) * dayW);
        if (t.kind == TaskKind::Delivery) {
            p.rect(deliveries, bx, yMid - barH / 2.0, bw, barH);
            p.line(deliveries, {bx, yMid - barH / 2.0}, {bx + bw, yMid + barH / 2.0});
        } else {
            p.fill(r.critical ? critical : bars, bx, yMid - barH / 2.0 + 0.6, bw, barH - 0.6);
            // Avanzamento: barra verde sottile sulla parte fatta.
            const double done = r.status == "finita" ? 1.0 : std::clamp(t.progress, 0.0, 1.0);
            if (done > 0.0)
                p.fill(progress, bx, yMid + barH / 2.0, bw * done, 0.9);
        }
        if (r.status != "finita" && r.totalFloat > 0 && r.lateFinish > r.finish)   // margine fino all'ultima fine ammessa
            p.line(grid, {bx + bw, yMid}, {xOf(r.lateFinish + 1), yMid});
    }
    p.rect(frame, x0, bodyTop - bodyH, totalW, bodyH);
    if (plan.statusDate >= first && plan.statusDate <= last)
        p.line(statusLine, {xOf(plan.statusDate + 1), midHead}, {xOf(plan.statusDate + 1), bodyTop - bodyH});

    // Operai in cantiere per giorno (istogramma).
    p.rect(frame, x0, histTop - histH, totalW, histH);
    p.text(texts, {x0 + 3.0, histTop - 5.0}, th, "Operai in cantiere");
    p.text(texts, {x0 + 3.0, histTop - 11.0}, th, "picco " + std::to_string(result.peakWorkers) + " il "
                                                      + (result.peakDay >= 0 ? formatDate(result.peakDay) : std::string("-")));
    p.text(texts, {x0 + 3.0, histTop - 17.0}, th, "uomini-giorno " + num(result.manDays, 0));
    const double unit = result.peakWorkers > 0 ? (histH - 8.0) / result.peakWorkers : 0.0;
    for (int d = first; d <= last;) {
        const auto it = result.workersByDay.find(d);
        const int w = it == result.workersByDay.end() ? 0 : it->second;
        int e = d;
        while (e + 1 <= last) {
            const auto nx = result.workersByDay.find(e + 1);
            if ((nx == result.workersByDay.end() ? 0 : nx->second) != w)
                break;
            ++e;
        }
        if (w > 0) {
            p.fill(workers, xOf(d), histTop - histH + 2.0, (e - d + 1) * dayW, w * unit);
            if ((e - d + 1) * dayW >= th * 1.6)
                p.text(texts, {xOf(d) + (e - d + 1) * dayW / 2.0, histTop - histH + 4.0 + w * unit}, th * 0.7, std::to_string(w), 1);
        }
        d = e + 1;
    }

    // Legenda e note.
    double ly = histTop - histH - 7.0;
    double lx = x0;
    const auto legend = [&](int layer, int kind, const std::string& label) {
        if (kind == 0)
            p.fill(layer, lx, ly - 1.5, 10.0, 3.0);
        else if (kind == 1)
            p.diamond(layer, {lx + 5.0, ly}, 1.9);
        else if (kind == 2) {
            p.rect(layer, lx, ly - 1.5, 10.0, 3.0);
            p.line(layer, {lx, ly - 1.5}, {lx + 10.0, ly + 1.5});
        } else {
            p.fill(layer, lx, ly - 0.45, 10.0, 0.9);
        }
        p.text(texts, {lx + 12.0, ly}, th, label);
        lx += 18.0 + utf8Length(label) * th * 0.75;
    };
    legend(bars, 0, "lavorazione");
    legend(critical, 0, "percorso critico");
    legend(deliveries, 2, "fornitura (giorni naturali)");
    legend(milestones, 1, "traguardo");
    legend(baseline, 3, "riferimento");
    legend(progress, 3, "avanzamento");
    legend(closed, 0, "non lavorativo");
    ly -= 7.0;
    std::string sources;
    for (const auto& [name, count] : result.sources)
        if (name != "traguardo")
            sources += (sources.empty() ? "" : ", ") + name + " " + std::to_string(count);
    p.text(texts, {x0, ly}, th,
           "Durate da quantità del disegno e rese (ore di manodopera per unità) - origine: " + sources
               + ". Ore lavorative al giorno: " + num(cal.hoursPerDay, 1) + (cal.saturday ? "; si lavora il sabato" : "")
               + ". Valori da verificare a cura del redattore.");
    for (const std::string& w : result.warnings) {
        ly -= 4.5;
        p.text(texts, {x0, ly}, th * 0.85, "- " + w);
    }

    if (extent) {
        BBox box;
        for (const auto& e : out)
            box.expand(e->bounds());
        *extent = box;
    }
    for (auto& e : out)
        e->setSpace(0);
    return out;
}

} // namespace cartesio::schedule
