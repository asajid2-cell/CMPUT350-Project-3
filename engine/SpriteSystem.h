#pragma once

#include <algorithm>
#include <cassert>
#include <string>
#include <vector>

#include "EntityManager.h"
#include "LocationComponent.h"
#include "MathUtil.h"
#include "Scene.h"
#include "ShaderManager.h"
#include "SpriteComponent.h"
#include "SpriteManager.h"
#include "SystemManager.h"
#include "WindowManager.h"
#include <SFML/Graphics/Color.hpp>
#include <SFML/Graphics/PrimitiveType.hpp>
#include <SFML/Graphics/RenderStates.hpp>
#include <SFML/Graphics/Vertex.hpp>
#include <SFML/Graphics/VertexArray.hpp>
#include <SFML/System/Vector2.hpp>

namespace ECSEngine {

// Draws every sprite in the scene as one batched vertex array per (layer, shader) run.
//
// Why batched: every sprite already lives in the same atlas texture (SpriteManager packs them), so
// one quad is four vertices carrying a position and an atlas UV. Building one array and issuing one
// draw call per group replaces a draw call per sprite -- the point of the atlas work.
//
// Why layers: batching in arbitrary order would scramble draw order, so sprites are sorted by
// (layer, shader) first. The array is then built in exactly the order it draws, and one array can
// cover a whole run.
//
// Parallax: a sprite's scroll speed comes from its layer, so a low layer creeps and a high layer
// tracks the camera. That is what makes backgrounds move at different speeds as the camera moves.
template <typename... Components>
class SpriteSystem : public System<Components...> {
public:
    const std::string& GetName() const override {
        static std::string name("SpriteSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* engine, SceneView<Components...>* scene) override {
        auto& entities = scene->GetEntityManager();
        const WindowManager& window = scene->GetWindowManager();
        auto& spriteManager = engine->GetSpriteManager();
        auto& shaderManager = engine->GetShaderManager();

        // One sprite ready to batch: the key it sorts on, and its four corners.
        struct Drawable {
            int layer;
            const std::string* shader;
            sf::Vertex quad[4];
        };

        std::vector<Drawable> drawables;
        drawables.reserve(256);

        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<SpriteComponent>(id)) continue;

            assert(entities.template HasComponent<LocationComponent>(id) &&
                   "every SpriteComponent needs a LocationComponent to place it");

            const SpriteComponent& sprite = entities.template GetComponent<SpriteComponent>(id);
            const Point2D location = entities.template GetComponent<LocationComponent>(id).loc;

            // Where this sprite's rect lands on screen. World sprites go through the camera, with the
            // parallax offset applied first so a low layer lags behind the camera.
            Rect onScreen = sprite.bounds;
            onScreen.topLeft += location;
            if (sprite.worldSpace) {
                const float parallax = ParallaxFactor(sprite.layer);
                onScreen.topLeft.x += window.GetWorldCenter().x * (1.0f - parallax);
                onScreen.topLeft.y += window.GetWorldCenter().y * (1.0f - parallax);
                onScreen = window.WorldToWindow(onScreen);
            }

            Drawable d;
            d.layer = sprite.layer;
            d.shader = &sprite.shaderName;
            BuildQuad(onScreen, spriteManager.GetAtlasRect(sprite.textureID),
                      spriteManager.GetTexture().getSize(), d.quad);
            drawables.push_back(d);
        }

        // Order by layer first, then shader, so each run is contiguous in both.
        std::stable_sort(drawables.begin(), drawables.end(), [](const Drawable& a, const Drawable& b) {
            if (a.layer != b.layer) return a.layer < b.layer;
            return *a.shader < *b.shader;
        });

        // Emit one vertex array per run of the same (layer, shader). Triangles rather than a strip:
        // a strip has to be split with degenerate vertices between disconnected quads, and that
        // whole class of "stray triangle across the screen" bug disappears with plain triangles.
        size_t i = 0;
        while (i < drawables.size()) {
            const int layer = drawables[i].layer;
            const std::string& shaderName = *drawables[i].shader;

            sf::VertexArray batch(sf::PrimitiveType::Triangles);
            while (i < drawables.size() && drawables[i].layer == layer &&
                   *drawables[i].shader == shaderName) {
                const sf::Vertex* q = drawables[i].quad;
                batch.append(q[0]);
                batch.append(q[1]);
                batch.append(q[2]);
                batch.append(q[1]);
                batch.append(q[3]);
                batch.append(q[2]);
                ++i;
            }

            sf::RenderStates states;
            states.texture = &spriteManager.GetTexture();
            if (!shaderName.empty()) {
                if (sf::Shader* shader = shaderManager.GetShader(shaderName)) states.shader = shader;
            }
            window.GetWindow()->draw(batch, states);
        }

        return kContinue;
    }

    // Builds the four corners of one sprite quad: screen-space positions and atlas UVs. Split out
    // from Run so the geometry can be checked without a window, which is the part most likely to be
    // wrong and the hardest to see in a screenshot.
    //
    // Corner order is top-left, top-right, bottom-left, bottom-right -- the order the triangle pairs
    // in Run expect.
    static void BuildQuad(const Rect& onScreen, const sf::IntRect& atlasRect,
                          const sf::Vector2u& atlasSize, sf::Vertex out[4]) {
        const float atlasW = static_cast<float>(atlasSize.x);
        const float atlasH = static_cast<float>(atlasSize.y);
        const float u0 = static_cast<float>(atlasRect.position.x) / atlasW;
        const float v0 = static_cast<float>(atlasRect.position.y) / atlasH;
        const float u1 = static_cast<float>(atlasRect.position.x + atlasRect.size.x) / atlasW;
        const float v1 = static_cast<float>(atlasRect.position.y + atlasRect.size.y) / atlasH;

        const float x0 = onScreen.topLeft.x;
        const float y0 = onScreen.topLeft.y;
        const float x1 = x0 + onScreen.width;
        const float y1 = y0 + onScreen.height;

        out[0] = sf::Vertex({x0, y0}, sf::Color::White, {u0, v0});
        out[1] = sf::Vertex({x1, y0}, sf::Color::White, {u1, v0});
        out[2] = sf::Vertex({x0, y1}, sf::Color::White, {u0, v1});
        out[3] = sf::Vertex({x1, y1}, sf::Color::White, {u1, v1});
    }

    // Scroll multiplier for a parallax layer, matching the draw order: layer 0 draws first and is the
    // farthest background, so it moves slowest; the factor grows with the layer until the ordinary
    // play plane sits at 1.0 (moves exactly with the camera) and anything above moves faster, which
    // reads as being in front. Floored at a small positive value so a far layer still drifts and a
    // negative layer can never invert the scroll.
    static float ParallaxFactor(int layer) {
        const float factor = kParallaxBase + static_cast<float>(layer) * kParallaxStep;
        return std::max(factor, kParallaxFloor);
    }

    static constexpr float kParallaxBase = 0.4f;  // layer 0: the farthest background
    static constexpr float kParallaxStep = 0.2f;  // +0.2 per layer; layer 3 reaches 1.0
    static constexpr float kParallaxFloor = 0.05f;
};

}  // namespace ECSEngine
