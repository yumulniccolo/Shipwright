#include "ShaderChain.h"

// libultraship always builds its OpenGL backend, but this define isn't passed to soh on every platform.
#ifndef ENABLE_OPENGL
#define ENABLE_OPENGL
#endif
#include <fast/backends/gfx_opengl.h>

#define LIBRA_RUNTIME_OPENGL
#include <librashader/librashader.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>

#include <spdlog/spdlog.h>
#include "ship/Context.h"
#include "soh/OTRGlobals.h"

#if defined(_WIN32)
static constexpr std::array libraryNames = { "librashader.dll" };
#elif defined(__APPLE__)
static constexpr std::array libraryNames = { "librashader.dylib" };
#else
static constexpr std::array libraryNames = { "librashader.so", "librashader.so.2" };
#endif

typedef struct Librashader {
    PFN_libra_instance_abi_version instance_abi_version;
    PFN_libra_preset_create preset_create;
    PFN_libra_preset_free preset_free;
    PFN_libra_preset_get_runtime_params preset_get_runtime_params;
    PFN_libra_preset_free_runtime_params preset_free_runtime_params;
    PFN_libra_error_write error_write;
    PFN_libra_error_free error_free;
    PFN_libra_error_free_string error_free_string;
    PFN_libra_gl_filter_chain_create gl_filter_chain_create;
    PFN_libra_gl_filter_chain_frame gl_filter_chain_frame;
    PFN_libra_gl_filter_chain_set_param gl_filter_chain_set_param;
    PFN_libra_gl_filter_chain_free gl_filter_chain_free;
} Librashader;

static std::optional<Librashader> librashader;

template <typename T> static bool LoadFunction(void* library, const char* name, T& function) {
    function = reinterpret_cast<T>(SDL_LoadFunction(library, name));
    return function != nullptr;
}

static void* OpenLibrary() {
    for (const char* name : libraryNames) {
        const std::string localPath = Ship::Context::LocateFileAcrossAppDirs(name, appShortName);
        if (std::filesystem::exists(localPath)) {
            if (void* library = SDL_LoadObject(std::filesystem::absolute(localPath).string().c_str())) {
                return library;
            }
            SPDLOG_ERROR("Failed to load {}: {}", localPath, SDL_GetError());
        }
        if (void* library = SDL_LoadObject(name)) {
            return library;
        }
    }
    return nullptr;
}

static bool LoadLibrashader(std::string& error) {
    if (librashader.has_value()) {
        return true;
    }

    void* library = OpenLibrary();
    if (library == nullptr) {
        error = std::string("The librashader library (") + libraryNames.front() + ") was not found.";
        return false;
    }

    Librashader loaded = {};
    const bool complete =
        LoadFunction(library, "libra_instance_abi_version", loaded.instance_abi_version) &&
        LoadFunction(library, "libra_preset_create", loaded.preset_create) &&
        LoadFunction(library, "libra_preset_free", loaded.preset_free) &&
        LoadFunction(library, "libra_preset_get_runtime_params", loaded.preset_get_runtime_params) &&
        LoadFunction(library, "libra_preset_free_runtime_params", loaded.preset_free_runtime_params) &&
        LoadFunction(library, "libra_error_write", loaded.error_write) &&
        LoadFunction(library, "libra_error_free", loaded.error_free) &&
        LoadFunction(library, "libra_error_free_string", loaded.error_free_string) &&
        LoadFunction(library, "libra_gl_filter_chain_create", loaded.gl_filter_chain_create) &&
        LoadFunction(library, "libra_gl_filter_chain_frame", loaded.gl_filter_chain_frame) &&
        LoadFunction(library, "libra_gl_filter_chain_set_param", loaded.gl_filter_chain_set_param) &&
        LoadFunction(library, "libra_gl_filter_chain_free", loaded.gl_filter_chain_free);
    if (!complete || loaded.instance_abi_version() != LIBRASHADER_CURRENT_ABI) {
        SDL_UnloadObject(library);
        error = "The installed librashader version is incompatible (ABI version " +
                std::to_string(LIBRASHADER_CURRENT_ABI) + " is required).";
        return false;
    }

    librashader = loaded;
    return true;
}

static bool Succeeded(libra_error_t result, std::string& error) {
    if (result == nullptr) {
        return true;
    }
    char* message = nullptr;
    if (librashader->error_write(result, &message) == 0 && message != nullptr) {
        error = message;
        librashader->error_free_string(&message);
    } else {
        error = "Unknown librashader error.";
    }
    librashader->error_free(&result);
    return false;
}

// The Fast3D OpenGL backend caches GL state between frames, so everything librashader touches must be put back.
class GlStateGuard {
  public:
    GlStateGuard() {
        glGetIntegerv(GL_CURRENT_PROGRAM, &mProgram);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &mVertexArray);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &mArrayBuffer);
        glGetIntegerv(GL_UNIFORM_BUFFER_BINDING, &mUniformBuffer);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &mDrawFramebuffer);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &mReadFramebuffer);
        glGetIntegerv(GL_VIEWPORT, mViewport.data());
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &mUnpackAlignment);
        glGetBooleanv(GL_COLOR_WRITEMASK, mColorMask.data());
        glGetIntegerv(GL_ACTIVE_TEXTURE, &mActiveTexture);
        for (size_t i = 0; i < mTextures.size(); i++) {
            glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(i));
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &mTextures.at(i));
            glGetIntegerv(GL_SAMPLER_BINDING, &mSamplers.at(i));
        }
    }

    ~GlStateGuard() {
        for (size_t i = 0; i < mTextures.size(); i++) {
            glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(i));
            glBindTexture(GL_TEXTURE_2D, mTextures.at(i));
            glBindSampler(static_cast<GLuint>(i), mSamplers.at(i));
        }
        glActiveTexture(mActiveTexture);
        glColorMask(mColorMask.at(0), mColorMask.at(1), mColorMask.at(2), mColorMask.at(3));
        glPixelStorei(GL_UNPACK_ALIGNMENT, mUnpackAlignment);
        glViewport(mViewport.at(0), mViewport.at(1), mViewport.at(2), mViewport.at(3));
        glBindFramebuffer(GL_READ_FRAMEBUFFER, mReadFramebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, mDrawFramebuffer);
        glBindBuffer(GL_UNIFORM_BUFFER, mUniformBuffer);
        glBindVertexArray(mVertexArray);
        glBindBuffer(GL_ARRAY_BUFFER, mArrayBuffer);
        glUseProgram(mProgram);
    }

    GlStateGuard(const GlStateGuard&) = delete;
    GlStateGuard& operator=(const GlStateGuard&) = delete;

  private:
    static constexpr size_t textureUnits = 32;

    GLint mProgram = 0;
    GLint mVertexArray = 0;
    GLint mArrayBuffer = 0;
    GLint mUniformBuffer = 0;
    GLint mDrawFramebuffer = 0;
    GLint mReadFramebuffer = 0;
    GLint mUnpackAlignment = 0;
    GLint mActiveTexture = 0;
    std::array<GLint, 4> mViewport = {};
    std::array<GLboolean, 4> mColorMask = {};
    std::array<GLint, textureUnits> mTextures = {};
    std::array<GLint, textureUnits> mSamplers = {};
};

static std::vector<ShaderParameter> ReadParameters(libra_shader_preset_t preset) {
    std::vector<ShaderParameter> parameters;
    libra_preset_param_list_t list = {};
    std::string error;
    if (!Succeeded(librashader->preset_get_runtime_params(&preset, &list), error)) {
        SPDLOG_WARN("Failed to read shader parameters: {}", error);
        return parameters;
    }

    for (uint64_t i = 0; i < list.length; i++) {
        const libra_preset_param_t& param = list.parameters[i];
        // Presets use parameters without a range as section headings.
        if (param.minimum < param.maximum) {
            parameters.push_back({ param.name, param.description, param.initial, param.minimum, param.maximum,
                                   param.step, param.initial });
        }
    }
    librashader->preset_free_runtime_params(list);

    // librashader returns the parameters in a random order.
    std::sort(parameters.begin(), parameters.end(),
              [](const ShaderParameter& a, const ShaderParameter& b) { return a.name < b.name; });
    return parameters;
}

std::unique_ptr<ShaderChain> ShaderChain::Create(const std::string& presetPath, std::string& error) {
    if (!LoadLibrashader(error)) {
        return nullptr;
    }

    libra_shader_preset_t preset = nullptr;
    if (!Succeeded(librashader->preset_create(presetPath.c_str(), &preset), error)) {
        return nullptr;
    }

    std::unique_ptr<ShaderChain> chain(new ShaderChain());
    chain->mParameters = ReadParameters(preset);

    const GlStateGuard guard;
    const auto loader = [](const char* name) -> const void* { return SDL_GL_GetProcAddress(name); };
    // Creating the chain consumes the preset, even on failure.
    if (!Succeeded(librashader->gl_filter_chain_create(&preset, loader, nullptr, &chain->mChain), error)) {
        return nullptr;
    }
    return chain;
}

ShaderChain::~ShaderChain() {
    if (SDL_GL_GetCurrentContext() == nullptr) {
        return;
    }
    if (mChain != nullptr) {
        const GlStateGuard guard;
        librashader->gl_filter_chain_free(&mChain);
    }
    glDeleteTextures(1, &mOutputTexture);
}

uint32_t ShaderChain::Render(uint32_t inputTexture, uint32_t inputWidth, uint32_t inputHeight, uint32_t outputWidth,
                             uint32_t outputHeight, std::string& error) {
    const GlStateGuard guard;

    if (mOutputTexture == 0) {
        glGenTextures(1, &mOutputTexture);
        glBindTexture(GL_TEXTURE_2D, mOutputTexture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    if (mOutputWidth != outputWidth || mOutputHeight != outputHeight) {
        glBindTexture(GL_TEXTURE_2D, mOutputTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, outputWidth, outputHeight, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
        mOutputWidth = outputWidth;
        mOutputHeight = outputHeight;
    }

    // librashader samples with mipmap filters, which reads black unless the texture is limited to its only level.
    glBindTexture(GL_TEXTURE_2D, inputTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);

    const libra_image_gl_t input = { inputTexture, GL_RGB8, inputWidth, inputHeight };
    const libra_image_gl_t output = { mOutputTexture, GL_RGB8, outputWidth, outputHeight };
    if (!Succeeded(librashader->gl_filter_chain_frame(&mChain, mFrameCount++, input, output, nullptr, nullptr, nullptr),
                   error)) {
        return 0;
    }
    return mOutputTexture;
}

void ShaderChain::SetParameter(ShaderParameter& parameter, float value) {
    parameter.value = value;
    std::string error;
    if (!Succeeded(librashader->gl_filter_chain_set_param(&mChain, parameter.name.c_str(), value), error)) {
        SPDLOG_WARN("Failed to set shader parameter {}: {}", parameter.name, error);
    }
}

std::vector<ShaderParameter>& ShaderChain::GetParameters() {
    return mParameters;
}
