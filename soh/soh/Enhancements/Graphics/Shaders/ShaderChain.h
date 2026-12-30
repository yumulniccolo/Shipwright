#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

typedef struct _filter_chain_gl* libra_gl_filter_chain_t;

typedef struct ShaderParameter {
    std::string name;
    std::string description;
    float initial;
    float minimum;
    float maximum;
    float step;
    float value;
} ShaderParameter;

// A RetroArch shader preset (.slangp) compiled by librashader for the current OpenGL context.
class ShaderChain {
  public:
    static std::unique_ptr<ShaderChain> Create(const std::string& presetPath, std::string& error);
    ~ShaderChain();
    ShaderChain(const ShaderChain&) = delete;
    ShaderChain& operator=(const ShaderChain&) = delete;

    // Returns the texture holding the shaded image, or 0 on failure.
    uint32_t Render(uint32_t inputTexture, uint32_t inputWidth, uint32_t inputHeight, uint32_t outputWidth,
                    uint32_t outputHeight, std::string& error);
    void SetParameter(ShaderParameter& parameter, float value);
    std::vector<ShaderParameter>& GetParameters();

  private:
    ShaderChain() = default;

    libra_gl_filter_chain_t mChain = nullptr;
    std::vector<ShaderParameter> mParameters;
    size_t mFrameCount = 0;
    uint32_t mOutputTexture = 0;
    uint32_t mOutputWidth = 0;
    uint32_t mOutputHeight = 0;
};
