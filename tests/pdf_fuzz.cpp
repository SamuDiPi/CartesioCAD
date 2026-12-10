// Prova a caso dei disegni da PDF: PDF rovinati (byte cambiati, tagli, pezzi ripetuti, operatori senza senso) non
// devono far cadere la lettura della pagina né la conversione in oggetti.
// Uso: cartesio_pdf_fuzz file1.pdf [file2.pdf ...] [-giri N]
#include "app/PdfGeometry.h"
#include "core/PdfImport.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace cartesio;

namespace {

std::mt19937 rng(20261210);

std::string mutate(std::string s)
{
    static const char* tokens[] = {" q ", " Q ", " cm ", " re ", " c ", " v ", " y ", " h ", " S ", " f ", " B ", " W n ",
                                   " Tj ", " TJ ", " BT ", " ET ", " Do ", " gs ", " 1e308 ", " -1e308 ", " 99999999999 ",
                                   " 0 0 0 0 0 0 ", "<<", ">>", "[", "]", "(", ")", "/Length 999999999", "endstream",
                                   "/FlateDecode", " R ", " obj ", "\xff\xfe", "%%EOF", "xref"};
    const int n = 1 + static_cast<int>(rng() % 10);
    for (int k = 0; k < n && !s.empty(); ++k) {
        const std::size_t at = rng() % s.size();
        switch (rng() % 6) {
        case 0: s.erase(at, rng() % 64); break;
        case 1: s.insert(at, tokens[rng() % (sizeof tokens / sizeof *tokens)]); break;
        case 2: s[at] = static_cast<char>(rng() % 256); break;
        case 3: s.insert(at, s.substr(rng() % s.size(), rng() % 400)); break;
        case 4: s.resize(at); break;
        case 5:
            for (int r = 0; r < 50 && at + r < s.size(); ++r)
                s[at + r] = static_cast<char>(rng() % 256);
            break;
        }
    }
    return s;
}

} // namespace

int main(int argc, char** argv)
{
    std::vector<std::string> seeds;
    int rounds = 2000;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "-giri") == 0 && i + 1 < argc) {
            rounds = std::atoi(argv[++i]);
            continue;
        }
        std::ifstream in(argv[i], std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        if (!ss.str().empty())
            seeds.push_back(ss.str());
    }
    if (seeds.empty()) {
        std::printf("Uso: cartesio_pdf_fuzz file.pdf [...] [-giri N]\n");
        return 2;
    }
    PdfReadLimits limits;
    limits.seconds = 5.0;
    std::size_t read = 0, objects = 0;
    const auto start = std::chrono::steady_clock::now();
    for (int r = 0; r < rounds; ++r) {
        const std::string bad = mutate(seeds[static_cast<std::size_t>(r) % seeds.size()]);
        std::string error;
        const int pages = pdfPageCount(bad, &error, limits);
        PdfPage page;
        if (readPdfPage(bad, pages > 1 ? 1 + static_cast<int>(rng() % static_cast<unsigned>(pages)) : 1, page, &error, limits)) {
            ++read;
            PdfImportOptions o;
            o.splines = r % 2 == 0;
            o.fills = static_cast<PdfFills>(r % 3);
            const PdfConversion c = convertPdfPage(page, o);
            objects += c.entities.size();
        }
        if ((r + 1) % 200 == 0)
            std::printf("%d giri, %zu pagine lette, %zu oggetti\n", r + 1, read, objects);
    }
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("Finito: %d giri in %.1f s, %zu pagine lette, %zu oggetti, nessun crollo\n", rounds, s, read, objects);
    return 0;
}
