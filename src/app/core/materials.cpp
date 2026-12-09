// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/materials.h"

#include <QSGMaterialShader>

#include <algorithm>
#include <cstring>

namespace lectern {

namespace {

QVector4D toVector(const QColor &color)
{
    return QVector4D(color.redF(), color.greenF(), color.blueF(), 1.0f);
}

float smoothstep(float edge0, float edge1, float x)
{
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Offsets into the std140 uniform block of tile.vert and tile.frag.
constexpr int kMatrix = 0;
constexpr int kPaper = 64;
constexpr int kInk = 80;
constexpr int kParams = 96;
constexpr int kTileOpacity = 112;

class TileShader : public QSGMaterialShader {
public:
    TileShader()
    {
        setShaderFileName(VertexStage, QStringLiteral(":/shaders/tile.vert.qsb"));
        setShaderFileName(FragmentStage, QStringLiteral(":/shaders/tile.frag.qsb"));
    }

    bool updateUniformData(RenderState &state, QSGMaterial *newMaterial, QSGMaterial *) override
    {
        const auto *material = static_cast<const TileMaterial *>(newMaterial);
        char *buffer = state.uniformData()->data();

        const QMatrix4x4 matrix = state.combinedMatrix();
        std::memcpy(buffer + kMatrix, matrix.constData(), 64);
        const QVector4D paper = toVector(material->colors.paper);
        const QVector4D ink = toVector(material->colors.ink);
        const QVector4D params(material->recolor ? material->colors.amount : 0.0f, material->colors.chroma,
                               material->colors.contrast, material->gain);
        std::memcpy(buffer + kPaper, &paper, 16);
        std::memcpy(buffer + kInk, &ink, 16);
        std::memcpy(buffer + kParams, &params, 16);
        const float opacity = state.opacity();
        std::memcpy(buffer + kTileOpacity, &opacity, 4);
        return true;
    }

    void updateSampledImage(RenderState &state, int binding, QSGTexture **texture, QSGMaterial *newMaterial,
                            QSGMaterial *) override
    {
        if (binding != 1)
            return;
        auto *material = static_cast<TileMaterial *>(newMaterial);
        material->texture->commitTextureOperations(state.rhi(), state.resourceUpdateBatch());
        *texture = material->texture;
    }
};

class BlendShader : public QSGMaterialShader {
public:
    explicit BlendShader(BlendMaterial::Mode mode) : m_mode(mode)
    {
        setShaderFileName(VertexStage, QStringLiteral(":/shaders/flat.vert.qsb"));
        setShaderFileName(FragmentStage, QStringLiteral(":/shaders/flat.frag.qsb"));
        setFlag(UpdatesGraphicsPipelineState, true);
    }

    bool updateUniformData(RenderState &state, QSGMaterial *, QSGMaterial *) override
    {
        char *buffer = state.uniformData()->data();
        bool changed = false;
        if (state.isMatrixDirty()) {
            const QMatrix4x4 matrix = state.combinedMatrix();
            std::memcpy(buffer, matrix.constData(), 64);
            changed = true;
        }
        if (state.isOpacityDirty()) {
            const float opacity = state.opacity();
            std::memcpy(buffer + 64, &opacity, 4);
            changed = true;
        }
        return changed;
    }

    bool updateGraphicsPipelineState(RenderState &, GraphicsPipelineState *pipeline, QSGMaterial *, QSGMaterial *) override
    {
        // Colours arrive premultiplied. Destination alpha is left alone in both modes.
        pipeline->blendEnable = true;
        pipeline->separateBlendFactors = true;
        pipeline->srcAlpha = GraphicsPipelineState::Zero;
        pipeline->dstAlpha = GraphicsPipelineState::One;
        if (m_mode == BlendMaterial::Multiply) {
            // dst * src + dst * (1 - a): a blend of dst and dst * colour by the source alpha.
            pipeline->srcColor = GraphicsPipelineState::DstColor;
            pipeline->dstColor = GraphicsPipelineState::OneMinusSrcAlpha;
        } else {
            // src * (1 - dst) + dst: lifts dark pixels towards the colour, leaves light ones.
            pipeline->srcColor = GraphicsPipelineState::OneMinusDstColor;
            pipeline->dstColor = GraphicsPipelineState::One;
        }
        return true;
    }

private:
    BlendMaterial::Mode m_mode;
};

} // namespace

QColor PageColors::apply(const QColor &color) const
{
    if (amount <= 0.0f)
        return color;
    const float rgb[3] = {color.redF(), color.greenF(), color.blueF()};
    const float inkRgb[3] = {ink.redF(), ink.greenF(), ink.blueF()};
    const float paperRgb[3] = {paper.redF(), paper.greenF(), paper.blueF()};
    const float y = 0.2126f * rgb[0] + 0.7152f * rgb[1] + 0.0722f * rgb[2];
    const float yc = y + (smoothstep(0.25f, 0.75f, y) - y) * contrast;

    float out[3];
    for (int i = 0; i < 3; ++i) {
        const float grey = inkRgb[i] + (paperRgb[i] - inkRgb[i]) * yc;
        const float themed = std::clamp(grey + (rgb[i] - y) * chroma, 0.0f, 1.0f);
        out[i] = rgb[i] + (themed - rgb[i]) * amount;
    }
    return QColor::fromRgbF(out[0], out[1], out[2], color.alphaF());
}

TileMaterial::TileMaterial()
{
    setFlag(Blending, false);
}

QSGMaterialType *TileMaterial::type() const
{
    static QSGMaterialType type;
    return &type;
}

QSGMaterialShader *TileMaterial::createShader(QSGRendererInterface::RenderMode) const
{
    return new TileShader;
}

int TileMaterial::compare(const QSGMaterial *other) const
{
    const auto *that = static_cast<const TileMaterial *>(other);
    if (texture != that->texture)
        return texture < that->texture ? -1 : 1;
    if (colors == that->colors && gain == that->gain && recolor == that->recolor)
        return 0;
    return this < that ? -1 : 1;
}

BlendMaterial::BlendMaterial(Mode mode) : mode(mode)
{
    setFlag(Blending, true);
}

QSGMaterialType *BlendMaterial::type() const
{
    static QSGMaterialType types[2];
    return &types[mode];
}

QSGMaterialShader *BlendMaterial::createShader(QSGRendererInterface::RenderMode) const
{
    return new BlendShader(mode);
}

int BlendMaterial::compare(const QSGMaterial *) const
{
    return 0;
}

} // namespace lectern
