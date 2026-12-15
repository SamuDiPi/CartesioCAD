#pragma once

// Motore di disegno su GPU (QRhi): i vertici del disegno si caricano una volta sola sulla scheda video e a ogni
// fotogramma cambia solo la trasformazione della vista (uniform). Pan e zoom ridisegnano tutto davvero, nitido e
// allineato ai clic, a costo quasi nullo per il processore.
//
// Prima (scene graph di Qt Quick con un nodo per gruppo di geometrie sotto la trasformazione della vista) a ogni pan
// o zoom Qt poteva ritrasformare e ricaricare i vertici, e i cambi di dettaglio dei testi rifacevano le liste di
// disegno: scatti di centinaia di ms sui disegni grandi.
//
// I livelli di dettaglio (testi minuscoli come trattini, tratteggi fitti come tinta tenue, motivi troppo fitti come
// linee continue) sono intervalli di scala per tratto: il processore salta i tratti fuori scala, la GPU non li vede.
// Le lettere dei testi TrueType sono triangoli (una cache per glifo, con indici), così stanno nello stesso flusso.
// I blocchi della scena si uniscono in pagine (un buffer ciascuna, i testi raggruppati per altezza) per fare poche
// chiamate di disegno.
//
// CARTESIO_MOTORE=vecchio torna al disegno con i nodi di Qt Quick.

#include "app/GpuView.h"

#include <QSGRenderNode>

#include <cstdint>
#include <memory>
#include <vector>

class QQuickWindow;
class QRhiBuffer;
class QRhiGraphicsPipeline;
class QRhiShaderResourceBindings;

namespace cartesio {

// Vertice del motore (12 byte): posizione e colore premoltiplicato.
struct EngineVertex {
    float x = 0.0f, y = 0.0f;
    std::uint8_t r = 0, g = 0, b = 0, a = 0;
};

// Tratto di indici dello stesso tipo (linee a coppie o triangoli), nell'ordine di disegno, visibile con la scala della
// vista (pixel per unità locale) in [minScale, maxScale).
struct EngineRun {
    bool triangles = false;
    bool text = false;   // testo: nelle pagine si raggruppa con i testi degli altri blocchi
    float minScale = 0.0f;
    float maxScale = 3.0e38f;
    std::uint32_t first = 0;   // primo indice
    std::uint32_t count = 0;   // numero di indici
};

// Testo TrueType di un blocco: ingombro in coordinate locali e altezza del suo gruppo (per le lettere fini).
struct EngineTextRef {
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
    float h = 0.0f;              // altezza del gruppo * factor
    std::uint32_t text = 0;      // indice in GpuContent::texts
};

struct EngineMesh {
    std::vector<EngineVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<EngineRun> runs;
    std::vector<EngineTextRef> texts;   // solo nelle mesh dei blocchi
};

// Sopra questa altezza a schermo (pixel) le lettere della mesh lasciano il posto a quelle fini.
constexpr double kEngineFineTextPx = 160.0;

// Il motore nuovo è attivo (predefinito; CARTESIO_MOTORE=vecchio lo spegne).
bool gpuEngineEnabled();

// Da un contenuto (un blocco della scena) alla mesh del motore. `factor`: pixel per unità locale = scala della
// vista * factor (1 nel modello; la scala della finestra nei layout). Le immagini raster restano fuori.
std::shared_ptr<const EngineMesh> buildEngineMesh(const GpuContent& content, double factor);

// Più blocchi consecutivi in una pagina: un buffer solo, tratti uguali uniti. I testi si raggruppano per altezza fra
// i blocchi (fra testi l'ordine non si vede); prima di una campitura si disegnano quelli in sospeso, così una campitura
// copre i testi disegnati prima di lei come nel disegno con i nodi.
std::shared_ptr<const EngineMesh> buildEnginePage(const std::vector<std::shared_ptr<const EngineMesh>>& chunks);

// Lettere fini dei testi grandi sullo schermo (altezza a schermo da kEngineFineTextPx in su) che cadono in `area`
// (coordinate locali), con le curve spezzate per la scala `scale`. A quell'ingrandimento i testi visibili sono pochi:
// si fanno al volo e si rifanno quando la vista esce dall'area o la scala cambia di livello.
std::shared_ptr<const EngineMesh> buildEngineFineText(const std::vector<std::pair<const GpuContent*, const EngineMesh*>>& chunks,
                                                      const QRectF& area, double scale);

// Nodo che disegna le mesh con QRhi, dentro la scena di Qt Quick (rispetta trasformazione, ritaglio e opacità).
class EngineNode final : public QSGRenderNode {
public:
    explicit EngineNode(QQuickWindow* window);
    ~EngineNode() override;

    // Dal thread della scena (sincronizzazione): mesh da disegnare, nell'ordine, e scala della vista.
    void setMeshes(std::vector<std::shared_ptr<const EngineMesh>> meshes);
    void setScale(double scale) { scale_ = static_cast<float>(scale); }

    void prepare() override;
    void render(const RenderState* state) override;
    void releaseResources() override;
    RenderingFlags flags() const override;
    StateFlags changedStates() const override;

private:
    struct GpuMesh {
        std::shared_ptr<const EngineMesh> mesh;
        QRhiBuffer* vertices = nullptr;
        QRhiBuffer* indices = nullptr;
        bool uploaded = false;
    };
    bool ensurePipelines();

    QQuickWindow* window_ = nullptr;
    std::vector<GpuMesh> meshes_;
    std::vector<QRhiBuffer*> retired_;   // buffer delle mesh tolte, da liberare nel prossimo prepare
    QRhiBuffer* uniforms_ = nullptr;
    QRhiShaderResourceBindings* bindings_ = nullptr;
    QRhiGraphicsPipeline* lines_ = nullptr;
    QRhiGraphicsPipeline* triangles_ = nullptr;
    QVector<quint32> passFormat_;   // formato del render target con cui sono state create le pipeline
    int samples_ = 0;
    float scale_ = 1.0f;
};

} // namespace cartesio
