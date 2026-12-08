#pragma once
#include <memory>

#include "CollisionComponent.h"
#include "Entity.h"
#include "InputComponent.h"
#include "LocationComponent.h"
#include "MathUtil.h"
#include "Matrix.h"
#include "SFML/Window/Keyboard.hpp"
#include "SystemManager.h"
namespace ECSEngine {
     constexpr auto LEFT_BIND = Key::A;
     constexpr auto RIGHT_BIND = Key::D;
     constexpr auto DOWN_BIND = Key::S;
     constexpr auto UP_BIND = Key::W;
     constexpr auto JUMP_BIND = Key::Space;
     constexpr auto DASH_BIND = Key::LControl;
template<typename... Components>
class AISystem : public System<Components...> {
    std::unique_ptr<Matrix<bool>> collisionTiles;

    struct TileLoc {
        int x;
        int y;
    };

    TileLoc PositionToTile(const Point2D& position) const {
        const auto tileSizes = Point2D{static_cast<float>(collisionTiles->tileSizex), static_cast<float>(collisionTiles->tileSizey)};
        const Point2D tilePosition = position / tileSizes;
        return TileLoc{.x = static_cast<int>(tilePosition.x), .y = static_cast<int>(tilePosition.y)};
        // WARNING: Possible narrowing conversion from float to int.
    }

    bool ValidPosition(const TileLoc& tileLoc) const {
        return tileLoc.x >= 0 && tileLoc.y >= 0 && tileLoc.x < collisionTiles->rowSize && tileLoc.y < collisionTiles->columnSize;
        // FIXME: this is hardcoded based on the fact that the origin for the map is (0,0)
    }

    bool SafeToFall(const TileLoc& tileLoc) const {
        assert(!(*collisionTiles)(tileLoc.y, tileLoc.x));
        for (size_t i = 0 ; i < collisionTiles->rowCount ; ++i) {
            if ((*collisionTiles)(tileLoc.y, i)) return true;
        } return false;
    }

    const EntityID playerID; // system needs a handle to the players entity

public:
    const std::string& GetName() const override {
        static constexpr std::string name = "AISystem";
        return name;
    }

    explicit AISystem(std::unique_ptr<Matrix<bool>>  m, const EntityID& playerID) : collisionTiles(std::move(m)), playerID(playerID) {}

    tSystemReturn Run([[maybe_unused]] EngineView<Components...>* engine, SceneView<Components...>* scene) override {

        auto& entityManager = scene->GetEntityManager();

        const auto playerLoc = entityManager.template GetComponent<LocationComponent>(playerID).loc;

        for (auto& entity : entityManager) {
            const EntityID entityID = entity.GetID();
            if (!entityManager.IsValid(entityID)) continue;
            if (!entityManager.template HasComponent<CollisionComponent>(entityID)) continue;
            const CollisionComponent& zombieCol = entityManager.template GetComponent<CollisionComponent>(entityID);
            const auto& type = zombieCol.mTag;
            if (type != CollisionComponent::CollisionTag::ZOMBIE) continue;
            const Point2D& zombieLoc = entityManager.template GetComponent<LocationComponent>(entityID).loc;
            const TileLoc zombieTileLoc = PositionToTile(zombieLoc);

            int offset = 0;
            auto keyCode = Key::ScanCount;
            if (zombieLoc.x > playerLoc.x) { // i.e. if player is to the left of the zombie
                offset = -1;
                keyCode = LEFT_BIND;
            } else if (zombieLoc.x < playerLoc.x) { // ie. if player is to the right of the zombie
                offset = 1;
                keyCode = RIGHT_BIND;
            }

            const auto zombieTileSizeY = static_cast<int>(std::ceil(zombieCol.collisionBox.height / static_cast<float>(collisionTiles->tileSizey)));
            const TileLoc immediateTile{.x = zombieTileLoc.x + offset,.y = zombieTileLoc.y + zombieTileSizeY};
            // Have to get the tile coordinates of the floor that the zombie is standing on

            InputComponent& zombieComponent = entityManager.template GetComponent<InputComponent>(entityID);
            if (offset != 0 && ValidPosition(immediateTile) && (*collisionTiles)(immediateTile.y, immediateTile.x)) {
                auto oppositeKeyCode = Key::ScanCount;
                if (keyCode == LEFT_BIND) oppositeKeyCode = RIGHT_BIND;
                else if (keyCode == RIGHT_BIND) oppositeKeyCode = LEFT_BIND;
                else {assert(false && "INVALID KEYCODE");}
                zombieComponent.lastKeydown = zombieComponent.keydown;
                zombieComponent.keydown.set(static_cast<size_t>(keyCode));
                zombieComponent.keydown.reset(static_cast<size_t>(oppositeKeyCode));

            } else {
                zombieComponent.keydown.reset(static_cast<size_t>(LEFT_BIND));
                zombieComponent.keydown.reset(static_cast<size_t>(RIGHT_BIND));
            }
            // WARNING: WE HAVE TO CHECK THAT THE ZOMBIE AND PLAYER ARE WITHIN THE BOUNDS OF THE MAP
        }

        return kContinue;

    }
};
}