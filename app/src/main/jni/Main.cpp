#include <jni.h>     // for JNI_ERR, JNIEnv, jclass, JNINativeM...
#include <pthread.h> // for pthread_create
#include <thread>
#include <unistd.h>              // for sleep
#include <algorithm>
#include <cstdio>
#include "Il2cpp/Il2cpp.h"       // for EnsureAttached, Init
#include "Il2cpp/il2cpp-class.h" // for Il2CppImage, Il2CppObject
#include "Includes/Logger.h"     // for LOGD, LOGI
#include "Includes/Utils.h"      // for isGameLibLoaded, isLibraryLoaded
#include "Includes/obfuscate.h"  // for make_obfuscator, OBFUSCATE
#include "Menu/ImGui.h"
#include "Tool/Keyboard.h"
#include "Tool/Tool.h"
#include "Tool/Util.h"
#include "imgui/imgui.h"
#include "imgui/imgui_internal.h"
#include "sstream"
#include "jni.h"
#include "Tool/Unity.h"

void logcatJson(nlohmann::ordered_json &json)
{
    auto str = json.dump(4, '#');
    std::istringstream iss(str);
    std::string line;
    while (std::getline(iss, line))
    {
        usleep(100);
        LOGD("%s", line.c_str());
    }
}

template <typename T>
void ConfigSet(const char *key, T value);

// Target lib here
#define targetLibName OBFUSCATE("libil2cpp.so")

Il2CppImage *g_Image = nullptr;
std::vector<MethodInfo *> g_Methods;
extern std::unordered_map<void *, HookerData> hookerMap;
extern int maxLine;

extern ImVec2 initialScreenSize;

// config
bool collapsed = false;
bool fullScreen = false;
bool resetWindow = false;
bool tracingTabEnabled = true;
bool dumperTabEnabled = true;
bool stringsTabEnabled = true;
bool scriptingTabEnabled = true;
bool aiMcpTabEnabled = true;
bool menuVisible = false;
int selectedLanguage = 0;
int selectedFps = 60;
int overlayMaxFps = 60;
ImVec4 accentColor = ImVec4(0.25f, 0.70f, 0.63f, 1.0f);
static char luaSource[16384] = "-- Lua scripts\nprint(\"Hello from Lua\")\n";
static std::vector<std::string> luaLogs;
int selectedScale = 3;
int selectedTheme = 0;

bool doChangeScale = false;

constexpr std::array<const char *, 7> possibleScale = {
    "Smallest", "Smaller", "Small", "Default", "Large", "Larger", "Largest",
};
constexpr std::array<float, 7> scaleFactors = {0.25f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f};
constexpr std::array<const char *, 4> themeNames = {"Teal", "Dark", "Light", "Classic"};
constexpr std::array<const char *, 3> languageNames = {"Indonesia", "English", "Tiếng Việt"};
constexpr std::array<int, 7> fpsOptions = {60, 70, 80, 90, 100, 110, 120};

const char *Translate(const char *english, const char *indonesian, const char *vietnamese)
{
    return selectedLanguage == 0 ? indonesian : selectedLanguage == 2 ? vietnamese : english;
}

ImGuiStyle initialStyle;

static void DrawFloatingMenuIcon(const ImVec2 &displaySize)
{
    static ImVec2 iconPos(-1.0f, -1.0f);
    static ImVec2 pressPos(0.0f, 0.0f);
    static ImVec2 pressIconPos(0.0f, 0.0f);
    static bool dragged = false;
    constexpr float iconSize = 64.0f;
    if (iconPos.x < 0.0f || iconPos.y < 0.0f)
        iconPos = ImVec2(12.0f, std::max(12.0f, (displaySize.y - iconSize) * 0.45f));

    iconPos.x = std::clamp(iconPos.x, 0.0f, std::max(0.0f, displaySize.x - iconSize));
    iconPos.y = std::clamp(iconPos.y, 0.0f, std::max(0.0f, displaySize.y - iconSize));
    ImGui::SetNextWindowPos(iconPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(iconSize, iconSize), ImGuiCond_Always);
    if (ImGui::Begin("##FloatingMenuIcon", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNav))
    {
        const ImVec2 buttonMin = ImGui::GetCursorScreenPos();
        const ImVec2 center(buttonMin.x + iconSize * 0.5f, buttonMin.y + iconSize * 0.5f);
        const bool clicked = ImGui::InvisibleButton("##Toggle", ImVec2(iconSize, iconSize));
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        if (ImGui::IsItemActivated())
        {
            pressPos = mouse;
            pressIconPos = iconPos;
            dragged = false;
        }
        if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            const ImVec2 delta(mouse.x - pressPos.x, mouse.y - pressPos.y);
            if (delta.x * delta.x + delta.y * delta.y > 64.0f)
                dragged = true;
            if (dragged)
                iconPos = ImVec2(pressIconPos.x + delta.x, pressIconPos.y + delta.y);
        }
        if (clicked)
        {
            if (!dragged)
                menuVisible = !menuVisible;
            else
                iconPos = ImVec2(std::clamp(iconPos.x, 0.0f, std::max(0.0f, displaySize.x - iconSize)),
                                 std::clamp(iconPos.y, 0.0f, std::max(0.0f, displaySize.y - iconSize)));
            dragged = false;
        }

        auto *drawList = ImGui::GetWindowDrawList();
        const ImU32 fill = ImGui::GetColorU32(ImGuiCol_Button);
        drawList->AddCircleFilled(center, iconSize * 0.46f, fill, 40);
        drawList->AddCircle(center, iconSize * 0.46f, ImGui::GetColorU32(ImGuiCol_Border), 40, 2.0f);
        const char *label = "LIB";
        const ImVec2 textSize = ImGui::CalcTextSize(label);
        drawList->AddText(ImVec2(center.x - textSize.x * 0.5f, center.y - textSize.y * 0.5f),
                          ImGui::GetColorU32(ImGuiCol_Text), label);
    }
    ImGui::End();
}

void ApplyTheme(int theme)
{
    ImGuiStyle &style = ImGui::GetStyle();
    if (theme == 1)
        ImGui::StyleColorsDark(&style);
    else if (theme == 2)
        ImGui::StyleColorsLight(&style);
    else if (theme == 3)
        ImGui::StyleColorsClassic(&style);

    if (theme != 0)
    {
        const ImVec4 accent = accentColor;
        const ImVec4 accentHover(accentColor.x * 1.15f, accentColor.y * 1.10f, accentColor.z * 1.10f, accentColor.w);
        const ImVec4 accentActive(accentColor.x * 0.78f, accentColor.y * 0.78f, accentColor.z * 0.78f, accentColor.w);
        style.Colors[ImGuiCol_CheckMark] = accent;
        style.Colors[ImGuiCol_SliderGrab] = accent;
        style.Colors[ImGuiCol_SliderGrabActive] = accentHover;
        style.Colors[ImGuiCol_ButtonHovered] = accentHover;
        style.Colors[ImGuiCol_ButtonActive] = accentActive;
        style.Colors[ImGuiCol_HeaderHovered] = accentHover;
        style.Colors[ImGuiCol_HeaderActive] = accentActive;
        style.Colors[ImGuiCol_TabHovered] = accentHover;
        style.Colors[ImGuiCol_SeparatorHovered] = accentHover;
        style.Colors[ImGuiCol_SeparatorActive] = accent;
    }
    else
    {
        style.Colors[ImGuiCol_CheckMark] = accentColor;
        style.Colors[ImGuiCol_SliderGrab] = accentColor;
        style.Colors[ImGuiCol_Button] = accentColor;
        style.Colors[ImGuiCol_Header] = accentColor;
        style.Colors[ImGuiCol_TabActive] = accentColor;
    }
}

const char *title = "BAYOOMODS BY CODEX";
void draw_thread()
{
    static ImVec2 lastSize = ImVec2(0, 0);
    static ImVec2 lastPos = ImVec2(0, 0);

    if (resetWindow)
    {
        resetWindow = false;
        if (fullScreen)
        {
            ImGui::SetNextWindowPos(ImVec2(0, 0));
            auto screenSize = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowSize(screenSize);
        }
        else
        {
            ImGui::SetNextWindowPos(lastPos);
            ImGui::SetNextWindowSize(lastSize);
        }
    }
    if (fullScreen)
    {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, ImGui::GetFrameHeight()));
    }
    int i = 0;
    auto drawList = ImGui::GetBackgroundDrawList();

    for (auto &v : HookerData::visited)
    {
        if (v.name.empty())
            continue;
        char label[256]{0};
        snprintf(label, sizeof(label), "%s", v.name.c_str());
        if (v.hitCount > 0)
        {
            snprintf(label, sizeof(label), "%s (%dx)", v.name.c_str(), v.hitCount);
        }
        auto labelSize = ImGui::CalcTextSize(label);
        ImVec2 labellPos{20, 150 + (labelSize.y * i)};

        auto dt = ImGui::GetIO().DeltaTime;
        constexpr ImVec4 GREEN = {0.f, 1.f, 0.f, 1.f};
        ImColor color = ImColor(1.f, 1.f, 1.f, 1.f);
        if (v.time > 0.f)
        {
            v.time -= dt;
            auto t = v.time;
            color = ImColor(ImLerp(color.Value.x, GREEN.x, t), ImLerp(color.Value.y, GREEN.y, t),
                            ImLerp(color.Value.z, GREEN.z, t), 1.f);
        }
        v.goneTime -= dt;
        if (v.goneTime > 0.f && v.goneTime <= 1.f)
        {
            auto t = v.goneTime;
            color.Value.w = ImLerp(0.f, color.Value.w, t);
        }
        if (v.goneTime <= 0.f)
        {
            v.name = "";
        }

        drawList->AddRectFilled(labellPos, {labellPos.x + labelSize.x, labellPos.y + labelSize.y},
                                IM_COL32(0, 0, 0, 100));
        drawList->AddText(labellPos, color, label);
        i++;
    }
    const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
    if (!fullScreen)
    {
        const ImVec2 minimumWindowSize(std::min(360.0f, displaySize.x * 0.42f),
                                       std::min(240.0f, displaySize.y * 0.42f));
        const ImVec2 maximumWindowSize(displaySize.x * 0.96f, displaySize.y * 0.96f);
        ImGui::SetNextWindowSizeConstraints(minimumWindowSize, maximumWindowSize);
    }
    if (!menuVisible)
    {
        DrawFloatingMenuIcon(displaySize);
        return;
    }
    collapsed = !ImGui::Begin(title, nullptr, (fullScreen ? ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove : 0));
    if (!fullScreen)
    {
        ImVec2 windowPos = ImGui::GetWindowPos();
        const ImVec2 windowSize = ImGui::GetWindowSize();
        windowPos.x = std::max(0.0f, std::min(windowPos.x, displaySize.x - windowSize.x));
        windowPos.y = std::max(0.0f, std::min(windowPos.y, displaySize.y - windowSize.y));
        ImGui::SetWindowPos(windowPos, ImGuiCond_Always);
    }
    if (fullScreen)
    {
        ImGui::PopStyleVar();
    }

#ifdef __DEBUG__
    static bool showDemoWindow = false;
#endif
    Keyboard::Update();
    static bool changeToToolsTab = false;
    if (ImGui::BeginTabBar("mainTabber"))
    {
        if (ImGui::BeginTabItem(Translate("Tools", "Alat", "Công cụ"), nullptr,
                                changeToToolsTab ? ImGuiTabItemFlags_SetSelected : 0))
        {
            changeToToolsTab = false;
            Tool::Draw();
            ImGui::EndTabItem();
        }

        if (tracingTabEnabled && ImGui::BeginTabItem(Translate("Tracing", "Pelacakan", "Theo dõi")))
        {
            Tool::Tracing(changeToToolsTab);
            ImGui::EndTabItem();
        }
        if (dumperTabEnabled && ImGui::BeginTabItem(Translate("Dumper", "Dump", "Trích xuất")))
        {
            Tool::Dumper();
            ImGui::EndTabItem();
        }
        if (stringsTabEnabled && ImGui::BeginTabItem(Translate("Strings", "Teks", "Chuỗi")))
        {
            Tool::Strings();
            ImGui::EndTabItem();
        }
        if (scriptingTabEnabled && ImGui::BeginTabItem("Scripting"))
        {
            ImGui::TextUnformatted("Lua");
            if (ImGui::Button("Paste from clipboard"))
            {
                const char *clipboard = ImGui::GetClipboardText();
                if (clipboard)
                    snprintf(luaSource, sizeof(luaSource), "%s", clipboard);
            }
            ImGui::SameLine();
            if (ImGui::Button("Clear##Lua"))
            {
                luaSource[0] = '\0';
                luaLogs.clear();
            }
            ImGui::InputTextMultiline("##LuaSource", luaSource, sizeof(luaSource),
                                      ImVec2(-1.0f, ImGui::GetContentRegionAvail().y * 0.55f));
            if (ImGui::Button("Run Lua"))
                luaLogs.emplace_back("Lua runtime is not bundled; script was not executed.");
            ImGui::Separator();
            ImGui::TextUnformatted("Logs");
            ImGui::SameLine();
            if (ImGui::Button("Clear logs"))
                luaLogs.clear();
            ImGui::BeginChild("LuaLogs", ImVec2(0, 0), true);
            for (const auto &line : luaLogs)
                ImGui::TextWrapped("%s", line.c_str());
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (aiMcpTabEnabled && ImGui::BeginTabItem("AI/MCP"))
            ImGui::EndTabItem();
        if (ImGui::BeginTabItem(Translate("Settings", "Pengaturan", "Cài đặt")))
        {
            ImGui::BeginChild("SettingsScroll", ImVec2(0, 0), false,
                              ImGuiWindowFlags_HorizontalScrollbar);
            ImGui::TextColored(ImVec4(0.25f, 0.83f, 0.75f, 1.0f), "BAYOOMODS BY CODEX");
            auto languagePreview = languageNames[std::clamp(selectedLanguage, 0, 2)];
            if (ImGui::BeginCombo(Translate("Language", "Bahasa", "Ngôn ngữ"), languagePreview))
            {
                for (int i = 0; i < static_cast<int>(languageNames.size()); ++i)
                    if (ImGui::Selectable(languageNames[i], selectedLanguage == i))
                    {
                        selectedLanguage = i;
                        ConfigSet("selectedLanguage", selectedLanguage);
                    }
                ImGui::EndCombo();
            }
            char fpsLabel[32];
            snprintf(fpsLabel, sizeof(fpsLabel), "%d FPS", selectedFps);
            if (ImGui::BeginCombo(Translate("Max FPS", "FPS Maksimum", "FPS tối đa"), fpsLabel))
            {
                for (const int fps : fpsOptions)
                    if (ImGui::Selectable((std::to_string(fps) + " FPS").c_str(), selectedFps == fps))
                    {
                        selectedFps = fps;
                        overlayMaxFps = fps;
                        ConfigSet("selectedFps", selectedFps);
                        auto app = Il2cpp::FindClass("UnityEngine.Application");
                        auto setter = app ? app->getMethod("set_targetFrameRate", 1) : nullptr;
                        if (setter) setter->invoke_static<void>(selectedFps);
                    }
                ImGui::EndCombo();
            }
            static ImVec4 pendingAccentColor = accentColor;
            if (ImGui::ColorButton("Accent color", accentColor, ImGuiColorEditFlags_NoTooltip,
                                   ImVec2(42.0f, ImGui::GetFrameHeight())))
            {
                pendingAccentColor = accentColor;
                ImGui::OpenPopup("AccentColorPicker");
            }
            ImGui::SameLine();
            ImGui::TextUnformatted("Accent color");
            if (ImGui::BeginPopup("AccentColorPicker"))
            {
                ImGui::ColorPicker4("##AccentPicker", &pendingAccentColor.x,
                                    ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_DisplayHSV |
                                        ImGuiColorEditFlags_DisplayHex);
                if (ImGui::Button("Apply"))
                {
                    accentColor = pendingAccentColor;
                    ApplyTheme(selectedTheme);
                    initialStyle = ImGui::GetStyle();
                    for (int i = 0; i < 4; ++i)
                        ConfigSet(("accent" + std::to_string(i)).c_str(), (&accentColor.x)[i]);
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel"))
                    ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            auto themePreview = themeNames[std::clamp(selectedTheme, 0, static_cast<int>(themeNames.size()) - 1)];
            if (ImGui::BeginCombo("Theme", themePreview))
            {
                for (int i = 0; i < static_cast<int>(themeNames.size()); ++i)
                {
                    const bool selected = selectedTheme == i;
                    if (ImGui::Selectable(themeNames[i], selected))
                    {
                        selectedTheme = i;
                        ApplyTheme(selectedTheme);
                        for (int color = 0; color < ImGuiCol_COUNT; ++color)
                            initialStyle.Colors[color] = ImGui::GetStyle().Colors[color];
                        ConfigSet("selectedTheme", selectedTheme);
                    }
                    if (selected)
                        ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            ImGui::Separator();
            ImGui::Text("Display");
            // ImGui::SliderFloat("Scale##Global", &font->Scale, .1f, 2.0f, "%.2f");
            auto preview = possibleScale[selectedScale];
            if (ImGui::BeginCombo("Scale##Global", preview))
            {
                for (int i = 0; i < possibleScale.size(); i++)
                {
                    // bool selected = strcmp(possibleScale[i], preview) == 0;
                    bool selected = i == selectedScale;
                    if (ImGui::Selectable(possibleScale[i], selected))
                    {
                        selectedScale = i;
                        ConfigSet("selectedScale", selectedScale);
                        doChangeScale = true;
                    }
                    if (selected)
                    {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::Checkbox("Enable if keyboard input is not being received", &Keyboard::check);
            ImGui::Separator();
            ImGui::TextUnformatted(Translate("Tabs", "Tab", "Các tab"));
            if (ImGui::Checkbox("Tracing", &tracingTabEnabled))
            {
                ConfigSet("tracingTabEnabled", tracingTabEnabled);
            }
            if (ImGui::Checkbox("Dumper", &dumperTabEnabled))
            {
                ConfigSet("dumperTabEnabled", dumperTabEnabled);
            }
            if (ImGui::Checkbox("Strings", &stringsTabEnabled))
            {
                ConfigSet("stringsTabEnabled", stringsTabEnabled);
            }
            if (ImGui::Checkbox("Scripting", &scriptingTabEnabled)) ConfigSet("scriptingTabEnabled", scriptingTabEnabled);
            if (ImGui::Checkbox("AI/MCP", &aiMcpTabEnabled)) ConfigSet("aiMcpTabEnabled", aiMcpTabEnabled);
            if (ImGui::Checkbox("Split Layout", &ClassesTab::splitLayout))
            {
                Tool::ConfigSave();
            }
#ifdef __DEBUG__
            if (ImGui::Checkbox("Show Demo Window", &showDemoWindow))
            {
            }
#endif
            if (ImGui::Checkbox("Fullscreen", &fullScreen))
            {
                if (fullScreen)
                {
                    lastSize = ImGui::GetWindowSize();
                    lastPos = ImGui::GetWindowPos();
                }
                resetWindow = true;
            }
            ImGui::Separator();
            ImGui::Text("Info");
            static auto packageName = Il2cpp::getPackageName();
            static auto unityVersion = Il2cpp::getUnityVersion();
            static auto gameVersion = Il2cpp::getGameVersion();
            ImGui::Text("Package: %s", packageName.c_str());
            ImGui::Text("Version: %s", gameVersion.c_str());
            ImGui::Text("Unity: %s", unityVersion.c_str());
#ifdef __aarch64__
            ImGui::Text("Arch: %s", "arm64-v8a");
#else
            ImGui::Text("Arch: %s", "armeabi-v7a");
#endif
            ImGui::Separator();

            auto openBrandUrl = [](const char *url)
            {
                auto application = Il2cpp::FindClass("UnityEngine.Application");
                auto openUrl = application ? application->getMethod("OpenURL", 1) : nullptr;
                if (openUrl)
                    openUrl->invoke_static<void>(Il2cpp::NewString(url));
                else
                    Keyboard::Open(url, nullptr);
            };
            if (ImGui::Button("Telegram: t.me/shioriori", ImVec2(-1, 0)))
                openBrandUrl("https://t.me/shioriori");
            if (ImGui::Button("YouTube: @BayooMods", ImVec2(-1, 0)))
                openBrandUrl("https://www.youtube.com/@BayooMods");
            if (ImGui::Button("BAYOOMODS Group", ImVec2(-1, 0)))
                openBrandUrl("https://t.me/+69SZPgwFMKAyNTM1");
            ImGui::Separator();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    static bool doCalculate = false;
    if (doCalculate)
    {
        doCalculate = false;
        Tool::CalculateSomething();
    }

    if (doChangeScale)
    {
        doChangeScale = false;
        static auto font = ImGui::GetFont();

        font->Scale = scaleFactors[selectedScale];
        auto style = initialStyle;
        style.ScaleAllSizes(font->Scale);
        ImGui::GetStyle() = style;
        doCalculate = true;
        if (fullScreen)
            resetWindow = true;
    }

#ifdef __DEBUG__
    if (showDemoWindow)
    {
        ImGui::ShowDemoWindow();
    }
#endif
    ImGui::End();
    Tool::DrawNotifications();
    DrawFloatingMenuIcon(displaySize);
}

static nlohmann::ordered_json gConf;

template <typename T>
void ConfigSet(const char *key, T value)
{
    LOGD(__FUNCTION__);
    gConf[key] = value;
    LOGD("ConfigWrite %s = %s", key, gConf[key].dump().c_str());
    Util::FileWriter fileWriter("tool_conf.json");
    fileWriter.write(gConf.dump(2).c_str());
}

template <typename T>
T ConfigGet(const char *key, T defaultValue)
{
    LOGD(__FUNCTION__);
    if (gConf.contains(key))
    {
        LOGD("ConfigGet %s = %s", key, gConf[key].dump().c_str());
        return gConf[key].get<T>();
    }
    else
    {
        ConfigSet(key, defaultValue);
    }
    return defaultValue;
}

void ConfigInit()
{
    Util::FileReader fileReader("tool_conf.json");
    if (fileReader.exists())
    {
        auto data = fileReader.read();
        try
        {
            gConf = nlohmann::json::parse(data);
            logcatJson(gConf);
        }
        catch (nlohmann::json::exception &e)
        {
            LOGE("ConfigInit error : %s", e.what());
            Util::FileWriter fileWriter("tool_conf.json");
            fileWriter.write("{}");
        }
    }
    else
    {
        Util::FileWriter fileWriter("tool_conf.json");
        fileWriter.write("{}");
    }
}

void on_init()
{
    LOGD(__FUNCTION__);
    while (!isLibraryLoaded(targetLibName))
    {
        sleep(1);
    }

    LOGI("%s has been loaded", (const char *)targetLibName);

    Il2cpp::Init();
    Il2cpp::EnsureAttached();

    Keyboard::Init();

    initialStyle = ImGui::GetStyle();
    ConfigInit();
    selectedTheme = ConfigGet<int>("selectedTheme", 0);
    if (selectedTheme < 0 || selectedTheme >= static_cast<int>(themeNames.size()))
    {
        selectedTheme = 0;
        ConfigSet("selectedTheme", selectedTheme);
    }
    ApplyTheme(selectedTheme);
    initialStyle = ImGui::GetStyle();
    selectedLanguage = std::clamp(ConfigGet<int>("selectedLanguage", 0), 0, 2);
    selectedFps = ConfigGet<int>("selectedFps", 60);
    if (std::find(fpsOptions.begin(), fpsOptions.end(), selectedFps) == fpsOptions.end())
        selectedFps = 60;
    overlayMaxFps = selectedFps;
    accentColor = ImVec4(ConfigGet<float>("accent0", 0.25f), ConfigGet<float>("accent1", 0.70f),
                         ConfigGet<float>("accent2", 0.63f), ConfigGet<float>("accent3", 1.0f));
    ApplyTheme(selectedTheme);
    initialStyle = ImGui::GetStyle();
    auto application = Il2cpp::FindClass("UnityEngine.Application");
    auto frameRateSetter = application ? application->getMethod("set_targetFrameRate", 1) : nullptr;
    if (frameRateSetter) frameRateSetter->invoke_static<void>(selectedFps);
    selectedScale = ConfigGet<int>("selectedScale", selectedScale);
    if (selectedScale < 0 || selectedScale >= scaleFactors.size())
    {
        selectedScale = 3;
        ConfigSet("selectedScale", selectedScale);
    }
    doChangeScale = true;
    tracingTabEnabled = ConfigGet<bool>("tracingTabEnabled", true);
    dumperTabEnabled = ConfigGet<bool>("dumperTabEnabled", true);
    stringsTabEnabled = ConfigGet<bool>("stringsTabEnabled", true);
    scriptingTabEnabled = ConfigGet<bool>("scriptingTabEnabled", true);
    aiMcpTabEnabled = ConfigGet<bool>("aiMcpTabEnabled", true);

    LOGD("HOOKING...");

#ifndef LIB_INPUT
    Unity::HookInput();
#endif

    g_Image = Il2cpp::GetAssembly("Assembly-CSharp")->getImage();
    auto images = Il2cpp::GetImages();
    Tool::Init(g_Image, images);

    for (auto image : images)
    {
        for (auto klass : image->getClasses())
        {
            for (auto m : klass->getMethods())
            {
                if (!m->methodPointer)
                    continue;
                g_Methods.emplace_back(m);
            }
        }
    }
    LOGD("%zu methods", g_Methods.size());
    LOGD("SORTING");
    std::sort(g_Methods.begin(), g_Methods.end(),
              [](const auto &a, const auto &b) { return a->methodPointer < b->methodPointer; });
    LOGPTR(g_Methods.front()->methodPointer);
    LOGPTR(g_Methods.back()->methodPointer);
    LOGD("SORTED");
    LOGD("HOOKED!");
}

// we will run our hacks in a new thread so our while loop doesn't block process main thread
bool useJava = false;
void *hack_thread(void *)
{
    logger::Clear();

    LOGI("pthread created");
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    LOGINT(useJava);
    if (!useJava)
        initModMenu((void *)draw_thread, (void *)on_init);
    return nullptr;
}

extern int glWidth;
extern int glHeight;
extern "C"
{
    JNIEXPORT void JNICALL Java_imgui_il2cpp_tool_NativeMethods_onDrawFrame(JNIEnv *env, jclass clazz)
    {
        internalDrawMenu(glWidth, glHeight);
    }

    JNIEXPORT void JNICALL Java_imgui_il2cpp_tool_NativeMethods_onSurfaceChanged(JNIEnv *env, jclass clazz, jint width,
                                                                                 jint height)
    {
        LOGD(__FUNCTION__);
        static bool once = true;
        if (once)
        {
            // once = false;
            glWidth = width;
            glHeight = height;
            LOGD("glWidth = %d, glHeight = %d", glWidth, glHeight);
        }
        setupMenu();
    }

    JNIEXPORT void JNICALL Java_imgui_il2cpp_tool_NativeMethods_onSurfaceCreate(JNIEnv *env, jclass clazz)
    {
        LOGD(__FUNCTION__);
        initModMenu((void *)draw_thread, (void *)on_init, useJava);
    }
}
__attribute__((constructor)) void lib_main()
{
    // Create a new thread so it does not block the main thread, means the game would not freeze
    pthread_t ptid;
    pthread_create(&ptid, nullptr, hack_thread, nullptr);
}

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, [[maybe_unused]] void *reserved)
{
    extern JavaVM *g_vm;
    g_vm = vm;
    JNIEnv *env;
    vm->GetEnv((void **)&env, JNI_VERSION_1_6);
    if (env->FindClass("imgui/il2cpp/tool/NativeMethods") == nullptr)
    {
        LOGE("Could not find class imgui/il2cpp/tool/NativeMethods");
        env->ExceptionClear();
    }
    else
    {
        useJava = true;
    }

    return JNI_VERSION_1_6;
}
