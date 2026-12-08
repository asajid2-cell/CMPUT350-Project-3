#pragma once

#include "Scene.h"
#include "SystemManager.h"

#include <algorithm>

#include "CameraComponent.h"
#include "EntityManager.h"
#include "LocationComponent.h"
#include "WindowManager.h"

namespace ECSEngine {

// The dead zone, as fractions of the window width. These are the ONLY values changed from the original:
// widening the outer band moves the player off the leading edge so more of the screen ahead is open
// to see a zombie before it reaches them. At outer 0.40 the player sits at 60% across, so four tenths
// of the screen is open ahead (the original held them at 90%, barely a tenth ahead). Zones and
// behaviour unchanged.
const float kCameraDeadZoneInner = 0.44f;
const float kCameraDeadZoneOuter = 0.40f;
const float kCameraTween = 0.05f;

// Fixed in y, follows in x. Three zones, straight from the assignment:

//   - player in the middle band          -> camera holds still
//   - player in the next band either side -> camera eases, so it feels like a slow track
//   - player in the outer band           -> camera follows directly, so they never reach the edge

// Shake is added on top and decays over its frame budget.

template <typename... Components>
class CameraSystem : public System<Components...> {
public:
    const std::string& GetName() const override {
        static std::string name("CameraSystem");
        return name;
    }

    tSystemReturn Run(EngineView<Components...>* /*engine*/, SceneView<Components...>* scene) override {
        auto& entities = scene->GetEntityManager();
        auto& window = scene->GetWindowManager();

        for (const Entity& entity : entities) {
            const EntityID id = entity.GetID();
            if (!entities.IsValid(id)) continue;
            if (!entities.template HasComponent<CameraComponent>(id)) continue;
            if (!entities.template HasComponent<CameraFollower>(id)) continue;

            auto& camera = entities.template GetComponent<CameraComponent>(id);
            const EntityID target = entities.template GetComponent<CameraFollower>(id).entityID;

            if (entities.IsValid(target) && entities.template HasComponent<LocationComponent>(target)) {
                const float playerX = entities.template GetComponent<LocationComponent>(target).loc.x;
                // The bounds are pixels; the camera works in world units. Convert before mixing them,
                // so a world scale other than 1 does not silently break the zones.
                const float width = window.GetWindowBounds().width * window.GetWorldScale();
                const float centre = camera.position.x;

                // Follow the player down with a look-ahead bias, then clamp so the view stays inside
                // the level. Without the clamp the camera pinned itself to the player's exact y, so a
                // player standing on a high platform dragged the ground below the bottom edge -- the
                // platform they were about to land on was not even on screen. The bias pushes the
                // centre down a little so more ground shows beneath the player, and the clamp stops
                // the view running past the top ceiling or the bottom floor.
                const float targetY =
                    entities.template GetComponent<LocationComponent>(target).loc.y + camera.lookDownBias;
                camera.position.y = std::clamp(targetY, camera.minCenterY, camera.maxCenterY);

                // Where the player sits across the window as a fraction, 0 = left edge.
                //   centre band  [inner, 1-inner]   -> no camera movement
                //   tween band   [outer, inner)      -> ease toward the player
                //   outer band   < outer or > 1-outer -> follow directly
                const float relative = (playerX - centre) / width + 0.5f;

                if (relative < kCameraDeadZoneOuter || relative > 1.0f - kCameraDeadZoneOuter) {
                    // Outer band: put the player exactly on the outer boundary so they never
                    // reach the edge of the window.
                    camera.position.x = relative < 0.5f
                                            ? playerX + (0.5f - kCameraDeadZoneOuter) * width
                                            : playerX - (0.5f - kCameraDeadZoneOuter) * width;
                } else if (relative < kCameraDeadZoneInner || relative > 1.0f - kCameraDeadZoneInner) {
                    // Tween band: drift toward the player instead of snapping.
                    camera.position.x += (playerX - centre) * kCameraTween;
                }
            }

            // Shake rides on top of the settled position and never feeds back into it, so it decays
            // to exactly the tracked centre. The shake lives on whatever the collision system hit,
            // which is the followed entity, not the camera itself.
            Point2D shaken = camera.position;
            if (entities.IsValid(target) && entities.template HasComponent<CameraShake>(target)) {
                auto& shake = entities.template GetComponent<CameraShake>(target);
                if (shake.frameLimit > 0) {
                    --shake.frameLimit;
                    shaken += shake.offset;
                }
            }

            window.SetWorldCenter(shaken);
        }

        return kContinue;
    }
};

}  // namespace ECSEngine
