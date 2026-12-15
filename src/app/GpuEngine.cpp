#include "app/GpuEngine.h"

#include <QFile>
#include <QGlyphRun>
#include <QMutex>
#include <QMutexLocker>
#include <QPainterPath>
#include <QQuickWindow>
#include <QRawFont>
#include <QSGRendererInterface>
#include <QTextLayout>
#include <private/qtriangulator_p.h>
#include <rhi/qrhi.h>
#include <rhi/qshader.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_map>

namespace cartesio {

bool gpuEngineEnabled()
{
    static const bool on = qgetenv("CARTESIO_MOTORE").toLower() != "vecchio";
    return on;
}

namespace {

constexpr float kInf = 3.0e38f;

// Intervallo di scala della vista (pixel per unità locale) in cui un tratto è visibile.
struct Range {
    float lo = 0.0f, hi = kInf;
    bool operator==(const Range&) const = default;
};
const Range kAlways{};

// Regola di dettaglio del disegno con i nodi: visibile se altezza * scala cade in [minimo, massimo).
Range lodRange(double h, double min, double max)
{
    if (h <= 0.0)
        return (min <= 0.0 && 0.0 < max) ? kAlways : Range{kInf, kInf};
    return {static_cast<float>(std::max(0.0, min / h)), max >= kInf ? kInf : static_cast<float>(max / h)};
}

Range both(Range a, Range b)
{
    return {std::max(a.lo, b.lo), std::min(a.hi, b.hi)};
}

class MeshWriter {
public:
    explicit MeshWriter(EngineMesh& mesh) : m_(mesh) {}

    // Vertici del vecchio formato (colori già premoltiplicati), in sequenza.
    void add(const std::vector<GpuVertex>& vertices, bool triangles, Range range, bool text = false)
    {
        if (vertices.empty() || range.lo >= range.hi)
            return;
        const auto base = static_cast<std::uint32_t>(m_.vertices.size());
        const auto first = static_cast<std::uint32_t>(m_.indices.size());
        for (const GpuVertex& v : vertices) {
            m_.vertices.push_back({v.x, v.y, v.r, v.g, v.b, v.a});
            m_.indices.push_back(static_cast<std::uint32_t>(m_.indices.size() - first) + base);
        }
        run(triangles, text, range, first);
    }

    // Vertici e indici già pronti (lettere dei testi).
    void addIndexed(const std::vector<EngineVertex>& vertices, const std::vector<std::uint32_t>& indices, Range range)
    {
        if (indices.empty() || range.lo >= range.hi)
            return;
        const auto base = static_cast<std::uint32_t>(m_.vertices.size());
        const auto first = static_cast<std::uint32_t>(m_.indices.size());
        m_.vertices.insert(m_.vertices.end(), vertices.begin(), vertices.end());
        for (std::uint32_t i : indices)
            m_.indices.push_back(i + base);
        run(true, true, range, first);
    }

private:
    void run(bool triangles, bool text, Range range, std::uint32_t first)
    {
        const auto count = static_cast<std::uint32_t>(m_.indices.size()) - first;
        if (count == 0)
            return;
        // Stesso tipo e stessa visibilità del tratto precedente: si allunga quello (meno chiamate di disegno).
        if (!m_.runs.empty()) {
            EngineRun& last = m_.runs.back();
            if (last.triangles == triangles && last.text == text && last.minScale == range.lo && last.maxScale == range.hi
                && last.first + last.count == first) {
                last.count += count;
                return;
            }
        }
        m_.runs.push_back({triangles, text, range.lo, range.hi, first, count});
    }

    EngineMesh& m_;
};

// Triangoli di un glifo (pixel del font, Y in basso, origine sulla linea di base), una volta per glifo.
struct Glyph {
    std::vector<QPointF> points;
    std::vector<std::uint32_t> indices;
};

// Finezza delle curve delle lettere: come per un font di questa altezza in pixel. Sopra si vedono i segmenti, ma
// i testi così grandi sullo schermo sono pochi.
double glyphDetailPx()
{
    static const double px = [] {
        bool ok = false;
        const double v = qEnvironmentVariable("CARTESIO_GLIFI_PX").toDouble(&ok);
        return ok && v >= 8.0 ? v : 96.0;
    }();
    return px;
}

// `fine`: quante volte più fitte le curve (potenza di 2, per le lettere ingrandite molto).
std::shared_ptr<const Glyph> glyphTriangles(const QRawFont& font, quint32 glyph, int fine = 1)
{
    static QMutex mutex;
    static std::unordered_map<QString, std::shared_ptr<const Glyph>> cache;
    const QString key = font.familyName() + u'|' + font.styleName() + u'|' + QString::number(font.pixelSize()) + u'|'
                        + QString::number(font.weight()) + u'|' + QString::number(int(font.style())) + u'|'
                        + QString::number(glyph) + u'|' + QString::number(fine);
    QMutexLocker lock(&mutex);
    if (const auto it = cache.find(key); it != cache.end())
        return it->second;
    if (cache.size() > 50000)
        cache.clear();   // tanti font e dimensioni diverse: si ricomincia (raro; chi li usa tiene i suoi)
    QPainterPath path = font.pathForGlyph(glyph);
    path.setFillRule(Qt::WindingFill);
    auto made = std::make_shared<Glyph>();
    Glyph& out = *made;
    if (!path.isEmpty()) {
        const double k = std::max(1.0, glyphDetailPx() / std::max(1.0, font.pixelSize())) * fine;
        const QTriangleSet set = qTriangulate(path, QTransform::fromScale(k, k), 1, true);
        const bool wide = set.indices.type() == QVertexIndexVector::UnsignedInt;
        const int n = set.indices.size();
        out.indices.reserve(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i)
            out.indices.push_back(wide ? static_cast<const quint32*>(set.indices.data())[i]
                                       : static_cast<const quint16*>(set.indices.data())[i]);
        out.points.reserve(static_cast<std::size_t>(set.vertices.size() / 2));
        for (qsizetype i = 0; i + 1 < set.vertices.size(); i += 2)
            out.points.emplace_back(set.vertices[i] / k, set.vertices[i + 1] / k);
    }
    cache.emplace(key, made);
    return made;
}

// Colore premoltiplicato di un testo.
EngineVertex textVertex(const QPointF& p, const QColor& color)
{
    const float a = static_cast<float>(color.alphaF());
    return {static_cast<float>(p.x()), static_cast<float>(p.y()), static_cast<std::uint8_t>(color.red() * a + 0.5f),
            static_cast<std::uint8_t>(color.green() * a + 0.5f), static_cast<std::uint8_t>(color.blue() * a + 0.5f),
            static_cast<std::uint8_t>(color.alpha())};
}

// Lettere TrueType di un testo come triangoli in coordinate locali, aggiunti a `vertices`/`indices`. `fineFor`: se
// > 0, scala della vista per cui spezzare le curve (lettere fini), altrimenti il dettaglio normale.
void addTextGlyphs(const GpuText& t, double fineFor, std::vector<EngineVertex>& vertices, std::vector<std::uint32_t>& indices)
{
    for (const GpuText::Run& run : t.runs) {
        QTextLayout layout(run.text, run.font);
        layout.beginLayout();
        QTextLine line = layout.createLine();
        layout.endLayout();
        if (!line.isValid())
            continue;
        int fine = 1;
        if (fineFor > 0.0) {
            // Pixel dello schermo per pixel del font: le curve si spezzano fini quanto i pixel dello schermo.
            const double perFontPx = std::sqrt(std::abs(run.toLocal.determinant())) * fineFor;
            while (fine < 256 && fine < perFontPx)
                fine *= 2;
        }
        const QPointF baseline(0.0, -line.ascent());   // linea di base su y = 0
        for (const QGlyphRun& glyphs : layout.glyphRuns()) {
            const QRawFont font = glyphs.rawFont();
            const QList<quint32> indexes = glyphs.glyphIndexes();
            const QList<QPointF> positions = glyphs.positions();
            for (qsizetype i = 0; i < indexes.size() && i < positions.size(); ++i) {
                const std::shared_ptr<const Glyph> glyph = glyphTriangles(font, indexes[i], fine);
                if (glyph->indices.empty())
                    continue;
                const QPointF at = positions[i] + baseline;
                const auto base = static_cast<std::uint32_t>(vertices.size());
                for (const QPointF& p : glyph->points)
                    vertices.push_back(textVertex(run.toLocal.map(p + at), t.color));
                for (std::uint32_t idx : glyph->indices)
                    indices.push_back(idx + base);
            }
        }
    }
}

QRhi* rhiOf(QQuickWindow* window)
{
    if (!window)
        return nullptr;
    return static_cast<QRhi*>(window->rendererInterface()->getResource(window, QSGRendererInterface::RhiResource));
}

QShader loadShader(const QString& name)
{
    QFile f(name);
    return f.open(QIODevice::ReadOnly) ? QShader::fromSerialized(f.readAll()) : QShader();
}

} // namespace

std::shared_ptr<const EngineMesh> buildEngineMesh(const GpuContent& c, double factor)
{
    auto mesh = std::make_shared<EngineMesh>();
    MeshWriter out(*mesh);
    for (const GpuBatch& b : c.batches) {
        if (!b.imageFile.isEmpty())
            continue;   // immagini: nodi a parte
        if (b.lodSpacing > 0.0) {
            // Tratteggio: linee del motivo se distano almeno 1,2 pixel (con il motivo dei tratti largo almeno 3 pixel,
            // altrimenti linee continue), sotto la tinta tenue. Come updateBuckets del disegno con i nodi.
            const double spacing = b.lodSpacing * factor;
            const double period = b.lodPeriod * factor;
            const Range near = lodRange(spacing, 1.2, kInf);
            const Range far = lodRange(spacing, -1.0, 1.2);
            const bool solid = !b.solidLines.empty();
            if (solid)
                out.add(b.solidLines, false, both(near, lodRange(period, -1.0, 3.0)));
            out.add(b.denseFill, true, far);
            out.add(b.vertices, false, solid ? both(near, lodRange(period, 3.0, kInf)) : near);
        } else if (b.lodPeriod > 0.0) {
            // Linee con tipo di linea: tratti se il motivo è largo almeno 4 pixel, altrimenti continue.
            const double period = b.lodPeriod * factor;
            out.add(b.solidLines, false, lodRange(period, -1.0, 4.0));
            out.add(b.vertices, false, lodRange(period, 4.0, kInf));
        } else {
            out.add(b.vertices, b.triangles, kAlways);
        }
    }
    // Testi, per gruppo di altezza (quarti di ottava, come il disegno con i nodi): lettere da 1 pixel di altezza in
    // su, sotto un trattino (da 0,25 pixel).
    struct Group {
        double h = 0.0;
        std::vector<GpuVertex> dashes, strokes;
        std::vector<EngineVertex> vertices;
        std::vector<std::uint32_t> indices;
    };
    std::map<int, Group> groups;
    for (std::size_t i = 0; i < c.texts.size(); ++i) {
        const GpuText& t = c.texts[i];
        if (t.height <= 0.0)
            continue;
        const int key = static_cast<int>(std::floor(std::log2(t.height) * 4.0));
        Group& g = groups[key];
        g.h = std::pow(2.0, (key + 0.5) / 4.0) * factor;
        const std::size_t from = g.vertices.size();
        addTextGlyphs(t, 0.0, g.vertices, g.indices);
        if (g.vertices.size() > from) {
            // Ingombro delle lettere: per scegliere quali rifare fini quando il testo è grande sullo schermo.
            EngineTextRef ref;
            ref.x0 = ref.x1 = g.vertices[from].x;
            ref.y0 = ref.y1 = g.vertices[from].y;
            for (std::size_t k = from + 1; k < g.vertices.size(); ++k) {
                ref.x0 = std::min(ref.x0, g.vertices[k].x);
                ref.x1 = std::max(ref.x1, g.vertices[k].x);
                ref.y0 = std::min(ref.y0, g.vertices[k].y);
                ref.y1 = std::max(ref.y1, g.vertices[k].y);
            }
            ref.h = static_cast<float>(g.h);
            ref.text = static_cast<std::uint32_t>(i);
            mesh->texts.push_back(ref);
        }
        g.strokes.insert(g.strokes.end(), t.strokes.begin(), t.strokes.end());   // font SHX
        g.dashes.insert(g.dashes.end(), t.dashes.begin(), t.dashes.end());
    }
    for (const auto& [key, g] : groups) {
        const Range letters = lodRange(g.h, 1.0, kInf);
        out.add(g.dashes, false, lodRange(g.h, 0.25, 1.0), true);
        // Lettere della mesh fino a kEngineFineTextPx; sopra quelle fini (buildEngineFineText).
        out.addIndexed(g.vertices, g.indices, lodRange(g.h, 1.0, kEngineFineTextPx));
        out.add(g.strokes, false, letters, true);
    }
    return mesh;
}

std::shared_ptr<const EngineMesh> buildEnginePage(const std::vector<std::shared_ptr<const EngineMesh>>& chunks)
{
    auto page = std::make_shared<EngineMesh>();
    std::size_t vertices = 0, indices = 0;
    for (const auto& c : chunks) {
        vertices += c->vertices.size();
        indices += c->indices.size();
    }
    page->vertices.reserve(vertices);
    page->indices.reserve(indices);
    const auto append = [&](bool triangles, bool text, float lo, float hi, const std::uint32_t* src, std::uint32_t n,
                          std::uint32_t base) {
        const auto first = static_cast<std::uint32_t>(page->indices.size());
        for (std::uint32_t i = 0; i < n; ++i)
            page->indices.push_back(src[i] + base);
        if (!page->runs.empty()) {
            EngineRun& last = page->runs.back();
            if (last.triangles == triangles && last.text == text && last.minScale == lo && last.maxScale == hi) {
                last.count += n;
                return;
            }
        }
        page->runs.push_back({triangles, text, lo, hi, first, n});
    };
    struct Pending {
        bool triangles = false;
        float lo = 0.0f, hi = 0.0f;
        std::vector<std::uint32_t> indices;   // già spostati sui vertici della pagina
    };
    std::vector<Pending> pending;
    const auto flush = [&] {
        for (const Pending& p : pending)
            append(p.triangles, true, p.lo, p.hi, p.indices.data(), static_cast<std::uint32_t>(p.indices.size()), 0);
        pending.clear();
    };
    for (const auto& c : chunks) {
        const auto base = static_cast<std::uint32_t>(page->vertices.size());
        page->vertices.insert(page->vertices.end(), c->vertices.begin(), c->vertices.end());
        for (const EngineRun& run : c->runs) {
            const std::uint32_t* src = c->indices.data() + run.first;
            if (run.text) {
                auto it = std::find_if(pending.begin(), pending.end(), [&run](const Pending& p) {
                    return p.triangles == run.triangles && p.lo == run.minScale && p.hi == run.maxScale;
                });
                if (it == pending.end()) {
                    pending.push_back({run.triangles, run.minScale, run.maxScale, {}});
                    it = pending.end() - 1;
                }
                for (std::uint32_t i = 0; i < run.count; ++i)
                    it->indices.push_back(src[i] + base);
                continue;
            }
            if (run.triangles)
                flush();   // una campitura copre i testi disegnati prima di lei
            append(run.triangles, false, run.minScale, run.maxScale, src, run.count, base);
        }
    }
    flush();
    return page;
}

std::shared_ptr<const EngineMesh> buildEngineFineText(const std::vector<std::pair<const GpuContent*, const EngineMesh*>>& chunks,
                                                      const QRectF& area, double scale)
{
    auto mesh = std::make_shared<EngineMesh>();
    MeshWriter out(*mesh);
    struct Group {
        std::vector<EngineVertex> vertices;
        std::vector<std::uint32_t> indices;
    };
    std::map<float, Group> groups;   // per altezza del gruppo: ognuno visibile da kEngineFineTextPx in su
    for (const auto& [content, chunk] : chunks) {
        for (const EngineTextRef& ref : chunk->texts) {
            if (ref.h * scale < kEngineFineTextPx || ref.text >= content->texts.size())
                continue;
            if (ref.x1 < area.left() || ref.x0 > area.right() || ref.y1 < area.top() || ref.y0 > area.bottom())
                continue;
            Group& g = groups[ref.h];
            addTextGlyphs(content->texts[ref.text], scale, g.vertices, g.indices);
        }
    }
    for (const auto& [h, g] : groups)
        out.addIndexed(g.vertices, g.indices, lodRange(h, kEngineFineTextPx, kInf));
    return mesh;
}

// ================================================================ nodo

EngineNode::EngineNode(QQuickWindow* window) : window_(window) {}

EngineNode::~EngineNode()
{
    releaseResources();
}

void EngineNode::setMeshes(std::vector<std::shared_ptr<const EngineMesh>> meshes)
{
    std::unordered_map<const EngineMesh*, GpuMesh> old;
    for (GpuMesh& m : meshes_)
        old.emplace(m.mesh.get(), m);
    std::vector<GpuMesh> next;
    next.reserve(meshes.size());
    for (auto& mesh : meshes) {
        if (const auto it = old.find(mesh.get()); it != old.end()) {
            next.push_back(it->second);
            old.erase(it);
        } else {
            GpuMesh m;
            m.mesh = std::move(mesh);
            next.push_back(std::move(m));
        }
    }
    for (auto& [mesh, m] : old) {
        if (m.vertices)
            retired_.push_back(m.vertices);
        if (m.indices)
            retired_.push_back(m.indices);
    }
    meshes_ = std::move(next);
    markDirty(QSGNode::DirtyMaterial);
}

void EngineNode::releaseResources()
{
    for (GpuMesh& m : meshes_) {
        delete m.vertices;
        m.vertices = nullptr;
        delete m.indices;
        m.indices = nullptr;
        m.uploaded = false;
    }
    for (QRhiBuffer* b : retired_)
        delete b;
    retired_.clear();
    delete lines_;
    lines_ = nullptr;
    delete triangles_;
    triangles_ = nullptr;
    delete bindings_;
    bindings_ = nullptr;
    delete uniforms_;
    uniforms_ = nullptr;
    passFormat_.clear();
}

QSGRenderNode::RenderingFlags EngineNode::flags() const
{
    return {};
}

QSGRenderNode::StateFlags EngineNode::changedStates() const
{
    return ViewportState | ScissorState;
}

bool EngineNode::ensurePipelines()
{
    QRhi* rhi = rhiOf(window_);
    QRhiRenderTarget* target = renderTarget();
    if (!rhi || !target || !target->renderPassDescriptor())
        return false;
    const QVector<quint32> format = target->renderPassDescriptor()->serializedFormat();
    const int samples = target->sampleCount();
    if (lines_ && triangles_ && format == passFormat_ && samples == samples_)
        return true;
    delete lines_;
    lines_ = nullptr;
    delete triangles_;
    triangles_ = nullptr;
    if (!uniforms_) {
        uniforms_ = rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 80);
        if (!uniforms_->create())
            return false;
        bindings_ = rhi->newShaderResourceBindings();
        bindings_->setBindings({QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, uniforms_)});
        if (!bindings_->create())
            return false;
    }
    static const QShader vertex = loadShader(QStringLiteral(":/shaders/scena.vert.qsb"));
    static const QShader fragment = loadShader(QStringLiteral(":/shaders/scena.frag.qsb"));
    if (!vertex.isValid() || !fragment.isValid())
        return false;
    const auto make = [&](QRhiGraphicsPipeline::Topology topology) -> QRhiGraphicsPipeline* {
        QRhiGraphicsPipeline* p = rhi->newGraphicsPipeline();
        QRhiGraphicsPipeline::TargetBlend blend;   // colori premoltiplicati
        blend.enable = true;
        blend.srcColor = QRhiGraphicsPipeline::One;
        blend.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
        blend.srcAlpha = QRhiGraphicsPipeline::One;
        blend.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
        p->setTargetBlends({blend});
        p->setTopology(topology);
        p->setSampleCount(samples);
        p->setFlags(QRhiGraphicsPipeline::UsesScissor);
        p->setDepthTest(false);
        p->setDepthWrite(false);
        p->setShaderStages({{QRhiShaderStage::Vertex, vertex}, {QRhiShaderStage::Fragment, fragment}});
        QRhiVertexInputLayout layout;
        layout.setBindings({{sizeof(EngineVertex)}});
        layout.setAttributes({{0, 0, QRhiVertexInputAttribute::Float2, offsetof(EngineVertex, x)},
                              {0, 1, QRhiVertexInputAttribute::UNormByte4, offsetof(EngineVertex, r)}});
        p->setVertexInputLayout(layout);
        p->setShaderResourceBindings(bindings_);
        p->setRenderPassDescriptor(target->renderPassDescriptor());
        if (!p->create()) {
            delete p;
            return nullptr;
        }
        return p;
    };
    lines_ = make(QRhiGraphicsPipeline::Lines);
    triangles_ = make(QRhiGraphicsPipeline::Triangles);
    passFormat_ = format;
    samples_ = samples;
    return lines_ && triangles_;
}

void EngineNode::prepare()
{
    QRhi* rhi = rhiOf(window_);
    QRhiCommandBuffer* cb = commandBuffer();
    if (!rhi || !cb)
        return;
    for (QRhiBuffer* b : retired_)
        b->deleteLater();
    retired_.clear();
    if (!ensurePipelines())
        return;
    QRhiResourceUpdateBatch* updates = rhi->nextResourceUpdateBatch();
    for (GpuMesh& m : meshes_) {
        if (m.uploaded || m.mesh->indices.empty())
            continue;
        const auto vbytes = static_cast<quint32>(m.mesh->vertices.size() * sizeof(EngineVertex));
        const auto ibytes = static_cast<quint32>(m.mesh->indices.size() * sizeof(std::uint32_t));
        m.vertices = rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, vbytes);
        m.indices = rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::IndexBuffer, ibytes);
        if (!m.vertices->create() || !m.indices->create()) {
            delete m.vertices;
            m.vertices = nullptr;
            delete m.indices;
            m.indices = nullptr;
            continue;
        }
        updates->uploadStaticBuffer(m.vertices, m.mesh->vertices.data());
        updates->uploadStaticBuffer(m.indices, m.mesh->indices.data());
        m.uploaded = true;
    }
    const QMatrix4x4 mvp = *projectionMatrix() * *matrix();
    const float opacity = static_cast<float>(inheritedOpacity());
    updates->updateDynamicBuffer(uniforms_, 0, 64, mvp.constData());
    updates->updateDynamicBuffer(uniforms_, 64, 4, &opacity);
    cb->resourceUpdate(updates);
}

void EngineNode::render(const RenderState* state)
{
    QRhiCommandBuffer* cb = commandBuffer();
    QRhiRenderTarget* target = renderTarget();
    if (!cb || !target || !lines_ || !triangles_)
        return;
    const QSize size = target->pixelSize();
    const QRhiViewport viewport(0, 0, size.width(), size.height());
    QRhiScissor scissor(0, 0, size.width(), size.height());
    if (state && state->scissorEnabled()) {
        const QRect r = state->scissorRect();
        scissor = QRhiScissor(r.x(), r.y(), r.width(), r.height());
    }
    QRhiGraphicsPipeline* current = nullptr;
    for (const GpuMesh& m : meshes_) {
        if (!m.vertices || !m.indices)
            continue;
        const QRhiCommandBuffer::VertexInput input(m.vertices, 0);
        bool inputSet = false;
        for (const EngineRun& run : m.mesh->runs) {
            if (scale_ < run.minScale || scale_ >= run.maxScale)
                continue;   // fuori dal suo livello di dettaglio
            QRhiGraphicsPipeline* wanted = run.triangles ? triangles_ : lines_;
            if (wanted != current) {
                cb->setGraphicsPipeline(wanted);
                cb->setViewport(viewport);
                cb->setScissor(scissor);
                cb->setShaderResources(bindings_);
                current = wanted;
                inputSet = false;
            }
            if (!inputSet) {
                cb->setVertexInput(0, 1, &input, m.indices, 0, QRhiCommandBuffer::IndexUInt32);
                inputSet = true;
            }
            cb->drawIndexed(run.count, 1, run.first, 0, 0);
        }
    }
}

} // namespace cartesio
