// SPDX-License-Identifier: GPL-3.0-or-later
// Scene graph materials for the page view.
#pragma once

#include <QColor>
#include <QSGMaterial>
#include <QSGTexture>
#include <QVector4D>

namespace lectern {

/// How the page view tints what it draws. The values mirror lectern::recolor::PageTheme.
struct PageColors {
    QColor paper = Qt::white;
    QColor ink = Qt::black;
    float amount = 0.0f;
    float chroma = 1.0f;
    float contrast = 0.0f;
    float pictureDim = 1.0f;

    /// True when the theme turns the page dark, which flips how highlights must blend.
    bool isDark() const { return amount > 0.5f && paper.lightnessF() < ink.lightnessF(); }
    /// The same arithmetic as the tile shader, for colours drawn as geometry.
    QColor apply(const QColor &color) const;
    friend bool operator==(const PageColors &, const PageColors &) = default;
};

/// Draws an opaque page texture through the recolour formula.
class TileMaterial : public QSGMaterial {
public:
    TileMaterial();
    QSGMaterialType *type() const override;
    QSGMaterialShader *createShader(QSGRendererInterface::RenderMode) const override;
    int compare(const QSGMaterial *other) const override;

    QSGTexture *texture = nullptr;
    PageColors colors;
    float gain = 1.0f;     ///< Brightness multiplier applied after recolouring.
    bool recolor = true;   ///< False draws the texture as it is (protected pictures).
};

/// Vertex-coloured geometry with a chosen blend.
class BlendMaterial : public QSGMaterial {
public:
    enum Mode {
        Multiply, ///< Darkens what is behind: highlighter on light paper.
        Screen,   ///< Lightens what is behind: highlighter on dark paper.
    };
    explicit BlendMaterial(Mode mode);
    QSGMaterialType *type() const override;
    QSGMaterialShader *createShader(QSGRendererInterface::RenderMode) const override;
    int compare(const QSGMaterial *other) const override;

    Mode mode;
};

} // namespace lectern
