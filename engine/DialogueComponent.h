#pragma once
#include <algorithm>
#include <array>
#include <random>
#include "SoundManager.h"
#include "ECSEngine.h"
#include "SFML/Audio.hpp"
#include <SFML/System/String.hpp>
constexpr size_t kKillSoundCount{3};
constexpr size_t kKilledSoundCount{3};
constexpr size_t kSpawnedInCount{3}; // 4th is reserved for not having died before.

namespace ECSEngine{

template <size_t N>
size_t Inc(size_t& s) {
    const auto s_ = s;
    s = (s + 1) % N;
    return s_;
}



class DialogueComponent {
public:
    using KillArray = std::array<std::string, 3>;
    using SpawnArray = std::array<std::string, 3>;
    using KilledArray = std::array<std::string, 3>;
    // 100% chance of voice line upon death
    // 100% chance of voice line upon spawning in
    // 30% chance of voiceline upon getting a kill
    DialogueComponent(const KilledArray& killed, const SpawnArray& spawn, const KillArray& kill) :
    mDeathSounds(killed), mSpawnSounds(spawn), mKillSounds(kill) {}

    DialogueComponent() = default;

    void KillLine(SoundManager& manager) { // Only Deathlines get to interrupt other voicelines
        if (!ANYONE(manager) ) manager.DirectPlay(mKillSounds[Inc<kKillSoundCount>(mKillIdx)]);
    }

    void DeathLine(SoundManager& manager) {
        if (!(AnyPlaying(mDeathSounds,manager))) {
            KillAll(mSpawnSounds,manager);
            KillAll(mKillSounds,manager);
            manager.DirectPlay(mDeathSounds[Inc<kKilledSoundCount>(mDeadIdx)]);
        }

    }

    void SpawnLine(SoundManager& manager) {
        if (!ANYONE(manager)) manager.DirectPlay(mSpawnSounds[Inc<kSpawnedInCount>(mSpawnIdx)]);
    }

private:
    KilledArray mDeathSounds;
    SpawnArray mSpawnSounds;
    KillArray mKillSounds;
    size_t mDeadIdx{0}, mSpawnIdx{0}, mKillIdx{0};

    template <typename T>
    inline bool AnyPlaying(const T& arr, SoundManager& manager) const {
        return std::any_of(std::begin(arr), std::end(arr), [&manager](const std::string& s) -> bool {return
            manager.GetSound(s).getStatus() == sf::Sound::Status::Playing;});
    }

    template <typename T>
    inline void KillAll(T& arr,SoundManager& manager) {
        std::ranges::for_each(arr, [&manager](const std::string& s) {manager.GetSound(s).stop();});
    }

    inline bool ANYONE(SoundManager& manager) const {
        return AnyPlaying<>(mKillSounds,manager) || AnyPlaying<>(mDeathSounds,manager) || AnyPlaying<>(mSpawnSounds,manager);

    }


};


}