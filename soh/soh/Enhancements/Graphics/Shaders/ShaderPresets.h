#pragma once

#include <cstdint>

namespace ShaderPresets {
// Loads or unloads the shader chain to match the settings. Requires the OpenGL context to be current.
void Update();
void Unload();
[[nodiscard]] bool IsActive();
// Returns the texture holding the shaded image, or the input texture if shading failed.
uint32_t Apply(uint32_t inputTexture, uint32_t inputWidth, uint32_t inputHeight, uint32_t outputWidth,
               uint32_t outputHeight);
} // namespace ShaderPresets
