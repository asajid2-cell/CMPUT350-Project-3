#include "ShaderManager.h"

#include <cassert>

namespace ECSEngine {

void ShaderManager::RegisterShader(const std::string& shaderPath, const std::string& shaderName,
                                   sf::Shader::Type type) {
    // Already loaded under this name: keep the existing shader and do nothing. That makes a second
    // call harmless instead of a reload.
    if (mShaders.find(shaderName) != mShaders.end()) return;

    // operator[] default-constructs the shader in place and hands back a reference. The map owns it,
    // so its address is stable for the manager's whole life -- which is what lets GetShader hand out
    // a plain pointer.
    sf::Shader& shader = mShaders[shaderName];
    const bool loaded = shader.loadFromFile(shaderPath, type);
    assert(loaded && "ShaderManager::RegisterShader could not load the file");
    (void)loaded;  // in a release build an unloaded shader just draws unshaded

    mSources[shaderName] = ShaderSource{shaderPath, type};
}

void ShaderManager::ReloadShaders() {
    // Recompile through the same object rather than replacing the map: GetShader hands out pointers
    // into it, and the game may still be holding one from before the toggle. A failed reload leaves
    // the shader with no program, which draws unshaded -- the same outcome as a shader that was
    // never registered, so a broken file does not take the window down with it.
    for (auto& [name, shader] : mShaders) {
        const auto source = mSources.find(name);
        if (source == mSources.end()) continue;
        const bool loaded = shader.loadFromFile(source->second.path, source->second.type);
        assert(loaded && "ShaderManager::ReloadShaders could not recompile a shader");
        (void)loaded;
    }
}

sf::Shader* ShaderManager::GetShader(const std::string& shaderName) {
    auto it = mShaders.find(shaderName);
    return it == mShaders.end() ? nullptr : &it->second;
}

bool ShaderManager::HasShader(const std::string& shaderName) const {
    return mShaders.find(shaderName) != mShaders.end();
}

void ShaderManager::SetUniform(const std::string& shaderName, const std::string& uniform, float value) {
    auto it = mShaders.find(shaderName);
    if (it != mShaders.end()) it->second.setUniform(uniform, value);
}

void ShaderManager::SetUniform(const std::string& shaderName, const std::string& uniform,
                               const sf::Glsl::Vec2& value) {
    auto it = mShaders.find(shaderName);
    if (it != mShaders.end()) it->second.setUniform(uniform, value);
}

void ShaderManager::SetUniform(const std::string& shaderName, const std::string& uniform,
                               const sf::Glsl::Vec4& value) {
    auto it = mShaders.find(shaderName);
    if (it != mShaders.end()) it->second.setUniform(uniform, value);
}

}  // namespace ECSEngine
