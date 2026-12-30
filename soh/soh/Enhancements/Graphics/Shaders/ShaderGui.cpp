#include "ShaderGui.h"

#include <cmath>
#include <limits>

#include <imgui_internal.h>
#include <fast/interpreter.h>

#include "ShaderPresets.h"

void ShaderGui::CalculateGameViewport() {
    Fast3dGui::CalculateGameViewport();

    if (mImpl.Backend != Fast::WindowBackend::FAST3D_SDL_OPENGL) {
        return;
    }
    ShaderPresets::Update();

    // The game is drawn straight to the window when the sizes match, which leaves no texture to feed the shader.
    const auto interpreter = mInterpreter.lock();
    if (ShaderPresets::IsActive() && interpreter->ViewportMatchesRendererResolution()) {
        interpreter->mGameWindowViewport.width++;
        mForcedFramebuffer = true;
    }
}

void ShaderGui::DrawGame() {
    const auto interpreter = mInterpreter.lock();
    if (mForcedFramebuffer) {
        interpreter->mGameWindowViewport.width--;
        mForcedFramebuffer = false;
    }

    Fast3dGui::DrawGame();

    const auto gameTexture = reinterpret_cast<ImTextureID>(interpreter->mGfxFrameBuffer);
    const ImGuiWindow* window = ImGui::FindWindowByName("Main Game");
    if (!ShaderPresets::IsActive() || gameTexture == nullptr || window == nullptr) {
        return;
    }

    const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
    ImDrawList* drawList = window->DrawList;
    for (ImDrawCmd& command : drawList->CmdBuffer) {
        if (command.TextureId != gameTexture || command.ElemCount == 0) {
            continue;
        }

        constexpr float limit = std::numeric_limits<float>::max();
        ImVec2 min(limit, limit);
        ImVec2 max(-limit, -limit);
        for (unsigned int i = 0; i < command.ElemCount; i++) {
            const int index = static_cast<int>(drawList->IdxBuffer[static_cast<int>(command.IdxOffset + i)]);
            const ImVec2 position = drawList->VtxBuffer[static_cast<int>(command.VtxOffset) + index].pos;
            min = ImMin(min, position);
            max = ImMax(max, position);
        }

        const auto width = static_cast<uint32_t>(std::lround((max.x - min.x) * scale.x));
        const auto height = static_cast<uint32_t>(std::lround((max.y - min.y) * scale.y));
        if (width == 0 || height == 0) {
            continue;
        }
        const uint32_t shadedTexture =
            ShaderPresets::Apply(static_cast<uint32_t>(interpreter->mGfxFrameBuffer), interpreter->mCurDimensions.width,
                                 interpreter->mCurDimensions.height, width, height);
        command.TextureId = reinterpret_cast<ImTextureID>(static_cast<uintptr_t>(shadedTexture));
        return;
    }
}

void ShaderGui::ImGuiBackendShutdown() {
    ShaderPresets::Unload();
    Fast3dGui::ImGuiBackendShutdown();
}
