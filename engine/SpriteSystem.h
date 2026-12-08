#pragma once

#include <algorithm>
#include <cassert>
#include <cmath>
#include <string>
#include <vector>

#include "EntityManager.h"
#include "HitFlashComponent.h"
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

        // One sprite ready to batch: the key it sorts on, its four corners, and the uniforms its
        // shader needs this frame. The uniforms are read off the first sprite in a run, so a shader
        // whose per-entity values differ between sprites would need the run split by value too --
        // true of the player's hit flash (one entity) and the sky vignette (one shared strength).
        struct Drawable {
            int layer;
            const std::string* shader;
            sf::Vertex quad[4];
            float flashStrength = 0.0f;  // hit_flash: 0 = no flash, 1 = full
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
            // parallax offset applied first so a sprite below 1.0 scrolls slower than the play plane.
            // The offset is what sells depth: at 1.0 it is zero and the sprite moves exactly with the
            // world, which is what keeps the player on the ground plane.
            Rect onScreen = sprite.bounds;
            onScreen.topLeft += location;
            if (sprite.worldSpace) {
                // The parallax term moves the sprite by (1 - factor) of the camera centre, which is
                // what makes a band below 1.0 lag the play plane. X and Y take their own factor: a
                // sky band uses parallaxY = 0 so its horizon stays put while the camera follows a
                // jump, instead of bobbing with the player.
                onScreen.topLeft.x += window.GetWorldCenter().x * (1.0f - sprite.parallax);
                onScreen.topLeft.y += window.GetWorldCenter().y * (1.0f - sprite.parallaxY);
                onScreen = window.WorldToWindow(onScreen);
            }

            Drawable d;
            d.layer = sprite.layer;
            d.shader = &sprite.shaderName;
            // The flash is per-entity state; copy it onto the drawable so the batch can set the
            // shader uniform from whichever sprite it drew first.
            if (entities.template HasComponent<HitFlashComponent>(id))
                d.flashStrength = entities.template GetComponent<HitFlashComponent>(id).flashStrength;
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
            // Read once from the run's first sprite; see the Drawable note on why uniforms are per
            // run rather than per sprite.
            const float firstFlash = drawables[i].flashStrength;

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

            // SFML 3.1 reads vertex texcoords as texels unless this is Normalized, and the quads below
            // carry 0..1 UVs. Without it every sprite samples the atlas's first texel (0,0, transparent),
            // so the whole scene draws as nothing -- the black window.
            sf::RenderStates states;
            states.texture = &spriteManager.GetTexture();
            states.coordinateType = sf::CoordinateType::Normalized;
            if (!shaderName.empty()) {
                if (sf::Shader* shader = shaderManager.GetShader(shaderName)) {
                    states.shader = shader;
                    // Push this run's uniforms before the draw. A shader that takes none simply
                    // ignores the calls; a run whose name was never registered draws unshaded.
                    SetRunUniforms(shaderName, firstFlash, window, shaderManager);
                }
            }
            window.GetWindow()->draw(batch, states);
        }

        return kContinue;
    }

    // Push the uniforms a named shader needs for this run. Only the shaders this game ships are
    // handled; any other name is left to whatever it defaults to, so registering a new shader does
    // not require editing this function unless it takes uniforms.
    static void SetRunUniforms(const std::string& shaderName, float flashStrength,
                               const WindowManager& window, ShaderManager& shaders) {
        if (shaderName == "hit_flash") {
            // White tint, and the flash strength the component decayed this frame.
            shaders.SetUniform(shaderName, "tintColor", sf::Glsl::Vec4(1.0f, 1.0f, 1.0f, 1.0f));
            shaders.SetUniform(shaderName, "flashStrength", flashStrength);
        } else if (shaderName == "vignette") {
            const Rect bounds = window.GetWindowBounds();
            const sf::Glsl::Vec2 centre(bounds.width * 0.5f, bounds.height * 0.5f);
            // Corner radius: half the diagonal, so the falloff reaches the corners at strength 1.
            const float radius = 0.5f * std::sqrt(bounds.width * bounds.width +
                                                  bounds.height * bounds.height);
            shaders.SetUniform(shaderName, "vignetteStrength", 0.45f);
            shaders.SetUniform(shaderName, "screenCentre", centre);
            shaders.SetUniform(shaderName, "screenRadius", radius);
        }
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

    // Parallax used to be derived from layer here. That coupled draw order to scroll speed, and the
    // moment the ground was put on a lower layer than the player (so it draws behind it) it also
    // started scrolling slower -- the floor slid out from under the player's feet while the physics
    // said they were resting on it. Each sprite now carries its own `parallax`, set to 1.0 by
    // default, and the level only lowers it for background layers.
};

}  // namespace ECSEngine
