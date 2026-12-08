#include "SFML/Audio.hpp"
#include "SoundNames.h"
#include  "SoundManager.h"


struct SoundComponent {
    SoundComponent() = default;
    SoundComponent(const std::string& name, const ECSEngine::SoundManager& sm) : mSound(sm.GetSound(name)) {}
    std::optional<sf::Sound> mSound; // optional to allow a default constructor
};