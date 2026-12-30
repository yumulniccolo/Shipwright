#pragma once

#include <fast/Fast3dGui.h>

// Passes the game image through the selected shader preset before it is drawn to the window.
class ShaderGui : public Fast::Fast3dGui {
  public:
    using Fast::Fast3dGui::Fast3dGui;

  protected:
    void CalculateGameViewport() override;
    void DrawGame() override;
    void ImGuiBackendShutdown() override;

  private:
    bool mForcedFramebuffer = false;
};
