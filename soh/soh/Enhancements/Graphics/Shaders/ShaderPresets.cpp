#include "ShaderPresets.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <libultraship/bridge/consolevariablebridge.h>
#include <spdlog/spdlog.h>
#include "ship/Context.h"
#include "ship/window/Window.h"
#include "ship/window/gui/Gui.h"
#include "fast/Fast3dWindow.h"

#include "ShaderChain.h"
#include "soh/cvar_prefixes.h"
#include "soh/OTRGlobals.h"
#include "soh/SohGui/MenuTypes.h"
#include "soh/SohGui/SohGui.hpp"
#include "soh/SohGui/SohMenu.h"
#include "soh/SohGui/UIWidgets.hpp"

namespace SohGui {
extern std::shared_ptr<SohMenu> mSohMenu;
}

#define CVAR_SHADERS_ENABLED CVAR_SETTING("Shaders.Enabled")
#define CVAR_SHADERS_PRESET CVAR_SETTING("Shaders.Preset")
#define CVAR_SHADERS_PARAMETERS CVAR_SETTING("Shaders.Parameters")

typedef struct PresetFolder {
    std::map<std::string, PresetFolder> folders;
    std::vector<std::string> presets;
} PresetFolder;

static std::unique_ptr<ShaderChain> chain;
static std::string loadedPreset;
static std::string errorMessage;

static PresetFolder presetTree;
static std::vector<std::string> presetPaths;
static bool presetsScanned = false;

static const std::map<int32_t, const char*> gameResolutionMap = {
    { 0, "Use Graphics Settings" },
    { 1, "N64 Mode (240p, 4:3)" },
    { 2, "240p Widescreen" },
    { 3, "480p Widescreen" },
};

static std::string ToUtf8(const std::filesystem::path& path) {
    const std::u8string text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

static std::string GetShaderFolder() {
    const std::string folder = Ship::Context::LocateFileAcrossAppDirs("shaders", appShortName);
    return std::filesystem::exists(folder) ? folder
                                           : Ship::Context::GetPathRelativeToAppDirectory("shaders", appShortName);
}

static std::string GetPresetParametersCVar() {
    std::string key = loadedPreset;
    // Characters with a special meaning in config paths.
    std::replace_if(
        key.begin(), key.end(), [](char c) { return c == '.' || c == '/' || c == '~'; }, '_');
    return std::string(CVAR_SHADERS_PARAMETERS ".") + key;
}

static std::string GetParameterCVar(const ShaderParameter& parameter) {
    return GetPresetParametersCVar() + "." + parameter.name;
}

static void SaveCVars() {
    Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
}

void ShaderPresets::Unload() {
    chain = nullptr;
    loadedPreset.clear();
    errorMessage.clear();
}

void ShaderPresets::Update() {
    const std::string preset =
        CVarGetInteger(CVAR_SHADERS_ENABLED, 0) ? CVarGetString(CVAR_SHADERS_PRESET, "") : std::string();
    if (preset == loadedPreset) {
        return;
    }

    Unload();
    loadedPreset = preset;
    if (preset.empty()) {
        return;
    }

    chain = ShaderChain::Create(GetShaderFolder() + "/" + preset, errorMessage);
    if (chain == nullptr) {
        SPDLOG_ERROR("Failed to load shader preset {}: {}", preset, errorMessage);
        return;
    }
    SPDLOG_INFO("Loaded shader preset {}", preset);

    for (ShaderParameter& parameter : chain->GetParameters()) {
        const float value = CVarGetFloat(GetParameterCVar(parameter).c_str(), parameter.initial);
        if (value != parameter.initial) {
            chain->SetParameter(parameter, value);
        }
    }
}

bool ShaderPresets::IsActive() {
    return chain != nullptr;
}

uint32_t ShaderPresets::Apply(uint32_t inputTexture, uint32_t inputWidth, uint32_t inputHeight, uint32_t outputWidth,
                              uint32_t outputHeight) {
    const uint32_t shadedTexture =
        chain->Render(inputTexture, inputWidth, inputHeight, outputWidth, outputHeight, errorMessage);
    if (shadedTexture == 0) {
        SPDLOG_ERROR("Failed to apply shader preset {}: {}", loadedPreset, errorMessage);
        chain = nullptr;
        return inputTexture;
    }
    return shadedTexture;
}

static void ScanPresets() {
    presetTree = {};
    presetPaths.clear();
    presetsScanned = true;

    const std::filesystem::path root = GetShaderFolder();
    constexpr auto options = std::filesystem::directory_options::follow_directory_symlink |
                             std::filesystem::directory_options::skip_permission_denied;
    constexpr int maxDepth = 16;
    std::error_code error;
    std::filesystem::create_directories(root, error);
    for (auto it = std::filesystem::recursive_directory_iterator(root, options, error);
         !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error)) {
        if (it.depth() >= maxDepth) {
            it.disable_recursion_pending();
        }
        if (it->path().extension() == ".slangp") {
            presetPaths.push_back(ToUtf8(it->path().lexically_relative(root)));
        }
    }
    if (error) {
        SPDLOG_WARN("Failed to scan shader folder: {}", error.message());
    }
    std::sort(presetPaths.begin(), presetPaths.end());

    for (const std::string& path : presetPaths) {
        PresetFolder* folder = &presetTree;
        size_t start = 0;
        for (size_t end = path.find('/'); end != std::string::npos; end = path.find('/', start)) {
            folder = &folder->folders[path.substr(start, end - start)];
            start = end + 1;
        }
        folder->presets.push_back(path);
    }
}

static void DrawPreset(const std::string& path, const std::string& label) {
    const bool selected = path == CVarGetString(CVAR_SHADERS_PRESET, "");
    if (ImGui::Selectable((label + "##" + path).c_str(), selected)) {
        CVarSetString(CVAR_SHADERS_PRESET, path.c_str());
        SaveCVars();
    }
}

static void DrawPresetFolder(const PresetFolder& folder) {
    for (const auto& [name, subfolder] : folder.folders) {
        if (ImGui::TreeNode(name.c_str())) {
            DrawPresetFolder(subfolder);
            ImGui::TreePop();
        }
    }
    for (const std::string& path : folder.presets) {
        DrawPreset(path, path.substr(path.rfind('/') + 1));
    }
}

static void PresetPickerWidget(WidgetInfo& info) {
    if (!presetsScanned) {
        ScanPresets();
    }

    const std::string preset = CVarGetString(CVAR_SHADERS_PRESET, "");
    ImGui::TextWrapped("Preset: %s", preset.empty() ? "None" : preset.c_str());
    if (!errorMessage.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, UIWidgets::ColorValues.at(UIWidgets::Colors::Orange));
        ImGui::TextWrapped("%s", errorMessage.c_str());
        ImGui::PopStyleColor();
    }

    if (UIWidgets::Button("Reload", UIWidgets::ButtonOptions()
                                        .Color(THEME_COLOR)
                                        .Size(UIWidgets::Sizes::Inline)
                                        .Tooltip("Rescans the shaders folder and reloads the current preset."))) {
        ScanPresets();
        ShaderPresets::Unload();
    }

    if (presetPaths.empty()) {
        ImGui::TextWrapped("No presets found. Place RetroArch slang shaders (.slangp) in:\n%s",
                           std::filesystem::absolute(GetShaderFolder()).string().c_str());
        return;
    }

    static ImGuiTextFilter search;
    UIWidgets::PushStyleInput(THEME_COLOR);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ImGui::InputTextWithHint("##ShaderSearch", "Search presets", search.InputBuf, sizeof(search.InputBuf))) {
        search.Build();
    }
    UIWidgets::PopStyleInput();

    if (ImGui::BeginChild("ShaderPresetList", ImVec2(0.0f, 400.0f), ImGuiChildFlags_Borders)) {
        if (search.IsActive()) {
            for (const std::string& path : presetPaths) {
                if (search.PassFilter(path.c_str())) {
                    DrawPreset(path, path);
                }
            }
        } else {
            DrawPresetFolder(presetTree);
        }
    }
    ImGui::EndChild();
}

static void SetParameter(ShaderParameter& parameter, float value) {
    chain->SetParameter(parameter, value);
    const std::string cvar = GetParameterCVar(parameter);
    if (value == parameter.initial) {
        CVarClear(cvar.c_str());
    } else {
        CVarSetFloat(cvar.c_str(), value);
    }
    SaveCVars();
}

static void ParametersWidget(WidgetInfo& info) {
    if (chain == nullptr) {
        ImGui::TextWrapped("Load a preset to edit its parameters.");
        return;
    }
    if (chain->GetParameters().empty()) {
        ImGui::TextWrapped("This preset has no parameters.");
        return;
    }

    if (UIWidgets::Button("Reset Parameters",
                          UIWidgets::ButtonOptions().Color(THEME_COLOR).Size(UIWidgets::Sizes::Inline))) {
        for (ShaderParameter& parameter : chain->GetParameters()) {
            SetParameter(parameter, parameter.initial);
        }
    }

    for (ShaderParameter& parameter : chain->GetParameters()) {
        const char* format = parameter.step >= 1.0f ? "%.0f" : (parameter.step >= 0.01f ? "%.2f" : "%.4f");
        float value = parameter.value;
        ImGui::TextWrapped("%s", parameter.description.c_str());
        if (UIWidgets::SliderFloat(("##" + parameter.name).c_str(), &value,
                                   UIWidgets::FloatSliderOptions()
                                       .Color(THEME_COLOR)
                                       .LabelPosition(UIWidgets::LabelPositions::None)
                                       .Format(format)
                                       .Step(parameter.step)
                                       .Min(parameter.minimum)
                                       .Max(parameter.maximum)
                                       .DefaultValue(parameter.initial))) {
            SetParameter(parameter, value);
        }
    }
}

static void HideUnlessOpenGL(WidgetInfo& info) {
    info.isHidden = Ship::Context::GetRawInstance()->GetWindow()->GetWindowBackend() !=
                    static_cast<int32_t>(Fast::WindowBackend::FAST3D_SDL_OPENGL);
}

static void RegisterShaderWidgets() {
    SohGui::mSohMenu->AddSidebarEntry("Settings", "Shaders", 2);
    WidgetPath path = { "Settings", "Shaders", SECTION_COLUMN_1 };

    SohGui::mSohMenu->AddWidget(path, "RetroArch Shaders", WIDGET_SEPARATOR_TEXT).RaceDisable(false);
    SohGui::mSohMenu
        ->AddWidget(path, "Shaders require the OpenGL renderer. Change \"Renderer API\" in the Graphics settings.",
                    WIDGET_TEXT)
        .RaceDisable(false)
        .PreFunc([](WidgetInfo& info) {
            HideUnlessOpenGL(info);
            info.isHidden = !info.isHidden;
        });
    SohGui::mSohMenu->AddWidget(path, "Enable Shaders", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_SHADERS_ENABLED)
        .RaceDisable(false)
        .PreFunc(HideUnlessOpenGL)
        .Options(UIWidgets::CheckboxOptions().Tooltip(
            "Applies a RetroArch slang shader preset (.slangp) to the game image."));
    SohGui::mSohMenu->AddWidget(path, "Game Resolution", WIDGET_CVAR_COMBOBOX)
        .CVar(CVAR_LOW_RES_MODE)
        .RaceDisable(false)
        .PreFunc(HideUnlessOpenGL)
        .Options(UIWidgets::ComboboxOptions()
                     .ComboMap(gameResolutionMap)
                     .Tooltip("The resolution the shader receives. CRT shaders draw one scanline per line of the game "
                              "image, so they look best at 240p."));
    SohGui::mSohMenu->AddWidget(path, "ShaderPresetPicker", WIDGET_CUSTOM)
        .CustomFunction(PresetPickerWidget)
        .RaceDisable(false)
        .PreFunc(HideUnlessOpenGL)
        .HideInSearch(true);

    path.column = SECTION_COLUMN_2;
    SohGui::mSohMenu->AddWidget(path, "Shader Parameters", WIDGET_SEPARATOR_TEXT)
        .RaceDisable(false)
        .PreFunc(HideUnlessOpenGL);
    SohGui::mSohMenu->AddWidget(path, "ShaderParameters", WIDGET_CUSTOM)
        .CustomFunction(ParametersWidget)
        .RaceDisable(false)
        .PreFunc(HideUnlessOpenGL)
        .HideInSearch(true);
}

static RegisterMenuInitFunc menuInitFunc(RegisterShaderWidgets);
