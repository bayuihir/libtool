#include "Tool.h"
#include "Il2cpp/Il2cpp.h"
#include "Tool/Frida.h"
#include "Tool/Keyboard.h"
#include "Tool/Util.h"
#include "imgui/imgui.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <future>
#include <mutex>
#include <set>
#include <span>
#include <thread>
#include <utility>

// __attribute__((visibility("default"))) float placeholder()
// {
//     return 99.99f;
// }

extern ImVec2 initialScreenSize;
extern std::unordered_map<void *, HookerData> hookerMap;
extern std::mutex hookerMtx;

std::vector<Il2CppImage *> g_Images;

CircularBuffer<HookerTrace> HookerData::visited{50};
std::unordered_map<Il2CppClass *, std::set<Il2CppObject *>> HookerData::collectSet{};

namespace Tool
{
    struct CallData
    {
        MethodInfo *method;
        Il2CppObject *thiz;
        Il2CppArray<Il2CppObject *> *params;
    };

    struct ParamValue
    {
        std::string value;
        Il2CppObject *object;
    };

    std::vector<Il2CppClass *> tracer;

    std::vector<ClassesTab> classesTabs;

    struct Notification
    {
        std::string title;
        std::string message;
        float remaining;
        bool success;
    };

    std::mutex notificationMutex;
    std::vector<Notification> notifications;

    void AddNotification(const std::string &title, const std::string &message, bool success, float duration)
    {
        std::lock_guard<std::mutex> lock(notificationMutex);
        if (notifications.size() >= 6)
            notifications.erase(notifications.begin());
        notifications.push_back({title, message, std::max(0.5f, duration), success});
    }

    void DrawNotifications()
    {
        std::lock_guard<std::mutex> lock(notificationMutex);
        if (notifications.empty())
            return;

        ImGuiIO &io = ImGui::GetIO();
        const float scale = std::max(0.75f, ImGui::GetFontSize() / 20.0f);
        float y = 16.0f * scale;
        for (size_t i = 0; i < notifications.size();)
        {
            auto &notification = notifications[i];
            notification.remaining -= io.DeltaTime;
            if (notification.remaining <= 0.0f)
            {
                notifications.erase(notifications.begin() + i);
                continue;
            }

            const float width = std::min(io.DisplaySize.x * 0.82f, 380.0f * scale);
            ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - width - 16.0f * scale, y), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
            ImGui::SetNextWindowBgAlpha(0.96f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f * scale);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 9.0f * scale));
            ImGui::PushStyleColor(ImGuiCol_Border, notification.success ? ImVec4(0.2f, 0.72f, 0.62f, 0.9f)
                                                                         : ImVec4(0.85f, 0.32f, 0.28f, 0.9f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
            const std::string id = "##notification_" + std::to_string(i);
            if (ImGui::Begin(id.c_str(), nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoFocusOnAppearing |
                                 ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::TextColored(notification.success ? ImVec4(0.35f, 0.88f, 0.72f, 1.0f)
                                                       : ImVec4(1.0f, 0.48f, 0.4f, 1.0f),
                                   "%s", notification.title.c_str());
                ImGui::TextWrapped("%s", notification.message.c_str());
            }
            ImGui::End();
            ImGui::PopStyleVar(3);
            ImGui::PopStyleColor();
            y += ImGui::GetTextLineHeightWithSpacing() * 3.0f + 22.0f * scale;
            ++i;
        }
    }

    void ConfigLoad()
    {
        LOGD(__FUNCTION__);
        try
        {
            Util::FileReader configFile("class_tabs.json");
            nlohmann::ordered_json j = nlohmann::ordered_json::parse(configFile.read());
            classesTabs = j.template get<std::vector<ClassesTab>>();
        }
        catch (nlohmann::json::exception &e)
        {
            LOGE("Failed to load class_tabs.json: %s", e.what());
            ConfigSave();
        }
    }
    void ConfigSave()
    {
        LOGD(__FUNCTION__);
        Util::FileWriter configFile("class_tabs.json");
        nlohmann::ordered_json j = classesTabs;
        configFile.write(j.dump(2, ' ').c_str());
    }
    void ConfigInit()
    {
        LOGD(__FUNCTION__);
        // check if class_tabs.json exists
        Util::FileReader config("class_tabs.json");
        if (config.exists())
        {
            ConfigLoad();
        }
        else
        {
            ConfigSave();
        }
    }

    void CalculateSomething()
    {
        constexpr auto *placeholder = "BRUH";
        int max = 10;

        for (int i = 0; i < 100; i++)
        {
            auto labelSize = ImGui::CalcTextSize(placeholder);
            ImVec2 labellPos{20, 150 + (labelSize.y * i)};
            if (labellPos.y >= ImGui::GetIO().DisplaySize.y)
            {
                max = i - 5;
                break;
            }
        }
        LOGINT(max);
        HookerData::visited = CircularBuffer<HookerTrace>(max);
    }

    void InitScreenSize()
    {
        auto Display = Il2cpp::FindClass("UnityEngine.Display");
        if (!Display)
        {
            LOGE("Failed to find class 'Display'");
            return;
        }
        auto mainDisplay = Display->invoke_static_method<Il2CppObject *>("get_main");
        if (!mainDisplay)
        {
            LOGE("Failed to get main display");
            return;
        }
        // public System.Int32 get_systemWidth(); // 0x2c2c768
        // public System.Int32 get_systemHeight(); // 0x2c2c860
        auto systemWidth = mainDisplay->invoke_method<int32_t>("get_systemWidth");
        auto systemHeight = mainDisplay->invoke_method<int32_t>("get_systemHeight");

        // auto renderingWidth = mainDisplay->invoke_method<int32_t>("get_renderingWidth");
        // auto renderingHeight = mainDisplay->invoke_method<int32_t>("get_renderingHeight");
        // if (renderingWidth && renderingHeight)
        // {
        //     float scaleX = static_cast<float>(renderingWidth) / systemWidth;
        //     float scaleY = static_cast<float>(renderingHeight) / systemHeight;
        //     float scale = std::min(static_cast<float>(renderingWidth) / systemWidth,
        //                            static_cast<float>(renderingHeight) / systemHeight);
        //     ImGui::GetStyle().ScaleAllSizes(scale);

        //     LOGD("Rendring size: %d x %d", renderingWidth, renderingHeight);
        //     LOGD("Scale: %f %f", scaleX, scaleY);
        // }

        if (systemWidth && systemHeight)
        {
            initialScreenSize.x = systemWidth;
            initialScreenSize.y = systemHeight;
            LOGI("Screen size: %d x %d", systemWidth, systemHeight);
        }
    }

    ClassesTab &GetFirstTab()
    {
        return classesTabs[0];
    }

    ClassesTab &OpenNewTab()
    {
        ClassesTab clone;
        for (auto &c : classesTabs)
        {
            if (c.currentlyOpened)
            {
                clone.selectedImage = c.selectedImage;
                break;
            }
        }
        return classesTabs.emplace_back(clone);
    }
    ClassesTab &OpenNewTabFromClass(Il2CppClass *klass)
    {
        auto &tab = OpenNewTab();
        tab.filter = klass->getFullName();
        tab.selectedImage = klass->getImage();
        tab.FilterClasses(tab.filter);
        return tab;
    }

    void Init(Il2CppImage *image, std::vector<Il2CppImage *> images)
    {
        ConfigInit();
        InitScreenSize();
        g_Images = images;
        std::sort(g_Images.begin(), g_Images.end(),
                  [](Il2CppImage *img1, Il2CppImage *img2)
                  { return std::strcmp(img1->getName(), img2->getName()) < 0; });
        classesTabs.reserve(32);
        if (classesTabs.empty())
            OpenNewTab();

        for (ClassesTab &tab : classesTabs)
        {
            tab.FilterClasses(tab.filter);
        }
#ifdef USE_FRIDA
        Frida::Init();
#endif
    }

    void Draw()
    {
        [[maybe_unused]] static auto _ = []
        {
            CalculateSomething();
            return true;
        }();
        if (ImGui::BeginTabBar("tabber", ImGuiTabBarFlags_AutoSelectNewTabs | ImGuiTabBarFlags_FittingPolicyScroll |
                                             ImGuiTabBarFlags_TabListPopupButton))
        {
            if (ImGui::TabItemButton("+", ImGuiTabItemFlags_NoTooltip | ImGuiTabItemFlags_Leading))
            {
                auto &tab = OpenNewTab();
                tab.FilterClasses(tab.filter);
            }
            // ClassesTab();
            int i = 0;
            auto it = std::begin(classesTabs);
            while (it != std::end(classesTabs))
            {
                if (!it->opened)
                {
                    LOGD("Closing %d", i);
                    it = classesTabs.erase(it);
                    if (classesTabs.empty())
                    {
                        auto &tab = OpenNewTab();
                        tab.FilterClasses(tab.filter);
                        break;
                    }
                    ConfigSave();
                }
                else
                {
                    ImGui::PushID(i);
                    it->Draw(i, true);
                    it->DrawTabMap();
                    ImGui::PopID();
                    ++it;
                    i++;
                }
            }
            ImGui::EndTabBar();
        }
    }

    void Tracing(bool &changeToToolsTab)
    {
        static std::atomic<bool> processing = false;
        static std::atomic<bool> cancelRequested = false;
        static std::atomic<int> progress = 0;
        static std::atomic<int> maxProgress = 0;
        static std::vector<MethodInfo *> tracedMethods;
        static std::mutex tracedMethodsMutex;

        auto &tab = GetFirstTab();
        const bool disabled = processing.load();
        if (disabled)
        {
            if (ImGui::Button("Stop All"))
            {
                cancelRequested.store(true);
                tab.traceState = false;
                for (auto klass : tab.filteredClasses)
                    ClassesTab::states[klass] = false;
            }
        }
        else
        {
            if (ImGui::Button(tab.traceState ? "Restore" : "Trace all"))
            {
                if (!tab.traceState)
                    ImGui::OpenPopup("TracingConfirmPopup");
                else
                {
                    tab.traceState = false;
                    std::vector<MethodInfo *> methods;
                    {
                        std::lock_guard<std::mutex> lock(tracedMethodsMutex);
                        methods = tracedMethods;
                    }
                    cancelRequested.store(false);
                    processing.store(true);
                    maxProgress.store(static_cast<int>(methods.size()));
                    progress.store(0);
                    std::thread(
                        [methods = std::move(methods)]() mutable
                        {
                            LOGD("Restoring all methods...");
                            for (auto method : methods)
                            {
                                ToggleHooker(method, 0);
                                progress.fetch_add(1);
                            }
                            {
                                std::lock_guard<std::mutex> lock(tracedMethodsMutex);
                                tracedMethods.clear();
                            }
                            processing.store(false);
                            maxProgress.store(0);
                            progress.store(0);
                            LOGD("Done");
                        })
                        .detach();
                }
            }
        }

        if (ImGui::BeginPopup("TracingConfirmPopup"))
        {
            ImGui::TextColored(ImVec4(0.8f, 0.8f, 0.0f, 1.0f), "WARNING: There's a high-risk of crash");
            if (ImGui::Button("Continue?"))
            {
                tab.traceState = true;
                auto filteredClasses = tab.filteredClasses;
                auto methodMap = tab.methodMap;
                for (auto klass : filteredClasses)
                {
                    ClassesTab::states[klass] = true;
                }

                processing.store(true);
                cancelRequested.store(false);
                maxProgress.store(0);
                progress.store(0);
                std::thread(
                    [filteredClasses = std::move(filteredClasses),
                     methodMap = std::move(methodMap)]() mutable
                    {
                        LOGD("Tracing all methods...");
                        int count = 0;
                        for (auto klass : filteredClasses)
                        {
                            for (auto &[method, paramsInfo] : methodMap[klass])
                            {
                                if (!method->methodPointer && !Il2cpp::GetIsMethodInflated(method))
                                    continue;
                                ++count;
                            }
                        }
                        maxProgress.store(count);

                        std::vector<MethodInfo *> methods;
                        for (auto klass : filteredClasses)
                        {
                            if (cancelRequested.load())
                                break;
                            for (auto &[method, paramsInfo] : methodMap[klass])
                            {
                                if (cancelRequested.load())
                                    break;
                                if (!method->methodPointer && !Il2cpp::GetIsMethodInflated(method))
                                    continue;

                                if (ToggleHooker(method, 1))
                                {
                                    methods.push_back(method);
                                }
                                progress.fetch_add(1);
                            }
                        }
                        const bool cancelled = cancelRequested.load();
                        if (cancelled)
                        {
                            for (auto method : methods)
                            {
                                ToggleHooker(method, 0);
                                progress.fetch_add(1);
                            }
                        }
                        else
                        {
                            std::lock_guard<std::mutex> lock(tracedMethodsMutex);
                            tracedMethods = std::move(methods);
                        }
                        LOGD("%s %zu methods", cancelled ? "Stopped and restored" : "Traced",
                             cancelled ? methods.size() : tracedMethods.size());
                        processing.store(false);
                        cancelRequested.store(false);
                        maxProgress.store(0);
                        progress.store(0);
                        LOGD("Done");
                    })
                    .detach();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        if (processing.load())
        {
            ImGui::Text("Processing %d of %d ...", progress.load(), maxProgress.load());
        }

        ImGui::Separator();
        ImGui::Text("Traced method count : %zu", hookerMap.size());
        std::vector<HookerData *> sortedHooker;
        for (auto &[name, data] : hookerMap)
        {
            if (data.hitCount > 0)
            {
                sortedHooker.push_back(&data);
            }
        }

        if (sortedHooker.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 0, 0, 255));
            ImGui::Text("No traced method has been called yet");
            ImGui::PopStyleColor();
            return;
        }

        if (ImGui::Button("Quick Restore"))
        {
            ImGui::OpenPopup("QuickRestorePopup");
        }
        std::sort(sortedHooker.begin(), sortedHooker.end(),
                  [](const HookerData *a, const HookerData *b) { return a->hitCount > b->hitCount; });
        ImGui::BeginChild("TracerList", ImVec2(0, 0), ImGuiChildFlags_None,
                          ImGuiWindowFlags_HorizontalScrollbar);
        for (auto v : sortedHooker)
        {
            char label[256]{0};
            snprintf(label, sizeof(label), "%s::%s (%dx)###%p", v->method->getClass()->getName(),
                     v->method->getName(), v->hitCount, v->method);

            ImGui::PushID(v->method);
            bool opened = tab.MethodViewer(v->method->getClass(), v->method, tab.getCachedParams(v->method));
            if (!opened && !changeToToolsTab && ImGui::IsItemHeld())
            {
                LOGD("IsItemHeld %s", v->method->getName());
                changeToToolsTab = true;
                OpenNewTabFromClass(v->method->getClass()).setOpenedTab = true;
                ImGui::PopID();
                break;
            }
            ImGui::PopID();
        }
        ImGui::EndChild();

        static auto &io = ImGui::GetIO();
        ImGui::SetNextWindowSizeConstraints(ImVec2(io.DisplaySize.x / 1.2f, 0),
                                            ImVec2(io.DisplaySize.x / 1.2f, io.DisplaySize.y / 2));
        if (ImGui::BeginPopup("QuickRestorePopup",
                              ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_MenuBar))
        {
            HookerData *toBeErased = nullptr;
            for (auto v : sortedHooker)
            {
                char label[256]{0};
                snprintf(label, sizeof(label), "%s::%s (%dx)###%p", v->method->getClass()->getName(),
                         v->method->getName(), v->hitCount, v->method);
                if (ImGui::Button(label, ImVec2(ImGui::GetContentRegionAvail().x, 0)))
                {
                    toBeErased = v;
                }
            }
            if (toBeErased)
            {
                ToggleHooker(toBeErased->method, 0);
            }
            ImGui::EndPopup();
        }
    }

    void Strings()
    {
        static char filter[256] = "";
        static std::vector<std::string> strings;
        static bool externalChanged = false;

        auto searchStrings = [](const char *query)
        {
            auto stringClass = Il2cpp::FindClass("System.String");
            strings.clear();
            if (!stringClass)
            {
                AddNotification("Strings", "System.String is not available in this runtime.", false);
                return;
            }

            const auto objects = Il2cpp::GC::FindObjects(stringClass);
            for (auto *object : objects)
            {
                if (!object)
                    continue;
                const std::string value = static_cast<Il2CppString *>(object)->to_string();
                if (query[0] == '\0' || value.find(query) != std::string::npos)
                {
                    strings.push_back(value);
                    if (strings.size() >= 500)
                        break;
                }
            }
        };

        struct SyncData
        {
            char *filter;
            bool *externalChanged;
        };
        static SyncData syncData{filter, &externalChanged};

        if (ImGui::InputText("Search Text", filter, sizeof(filter), ImGuiInputTextFlags_CallbackAlways,
                             [](ImGuiInputTextCallbackData *data)
                             {
                                 auto *sync = static_cast<SyncData *>(data->UserData);
                                 if (*sync->externalChanged)
                                 {
                                     data->DeleteChars(0, data->BufTextLen);
                                     data->InsertChars(0, sync->filter);
                                     *sync->externalChanged = false;
                                 }
                                 return 0;
                             },
                             &syncData))
        {
            searchStrings(filter);
        }
        if (ImGui::IsItemClicked() && !Keyboard::IsOpen())
        {
            Keyboard::Open(filter, [&](const std::string &text)
                           {
                               snprintf(filter, sizeof(filter), "%s", text.c_str());
                               externalChanged = true;
                               searchStrings(filter);
                           });
        }
        ImGui::SameLine();
        if (ImGui::Button("Refresh"))
            searchStrings(filter);

        ImGui::Separator();
        ImGui::Text("Found: %zu", strings.size());
        ImGui::BeginChild("##StringList", ImVec2(0, 0), ImGuiChildFlags_None,
                          ImGuiWindowFlags_HorizontalScrollbar);
        for (size_t i = 0; i < strings.size(); ++i)
        {
            ImGui::PushID(static_cast<int>(i));
            ImGui::Text("[%zu]: %s", i, strings[i].c_str());
            if (ImGui::IsItemClicked())
            {
                ImGui::SetClipboardText(strings[i].c_str());
                AddNotification("Copied", "String copied to clipboard.", true, 2.0f);
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
    }

    void Dumper()
    {
        struct DumpState
        {
            std::mutex mutex;
            bool running = false;
            bool completed = false;
            bool succeeded = false;
            float progress = 0.0f;
            std::string status = "Ready";
            std::string currentAssembly;
            std::string outputPath;
        };
        static DumpState state;

        std::string outputPath;
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            outputPath = state.outputPath;
        }
        ImGui::Text("Output: game app files folder");
        ImGui::TextWrapped("%s", (Il2cpp::getDataPath() + "/" + Il2cpp::getPackageName() + "_" +
                                   Il2cpp::getGameVersion() + ".cs")
                                      .c_str());

        bool running = false;
        bool completed = false;
        bool succeeded = false;
        float progress = 0.0f;
        std::string status;
        std::string currentAssembly;
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            running = state.running;
            completed = state.completed;
            succeeded = state.succeeded;
            progress = state.progress;
            status = state.status;
            currentAssembly = state.currentAssembly;
        }

        if (!running && ImGui::Button("Dump IL2CPP", ImVec2(-1, 0)))
        {
            const std::string path = Il2cpp::getDataPath() + "/" + Il2cpp::getPackageName() + "_" +
                                     Il2cpp::getGameVersion() + ".cs";
            {
                std::lock_guard<std::mutex> lock(state.mutex);
                state.running = true;
                state.completed = false;
                state.succeeded = false;
                state.progress = 0.0f;
                state.status = "Starting";
                state.currentAssembly.clear();
                state.outputPath = path;
            }

            auto *statePtr = &state;
            std::thread([path, statePtr]()
                        {
                            Il2cpp::EnsureAttached();
                            const size_t totalImages = std::max<size_t>(1, Il2cpp::GetImages().size());
                            il2cpp_dump(path.c_str(), [statePtr, totalImages](const char *name, int index, int total)
                                        {
                                            std::lock_guard<std::mutex> lock(statePtr->mutex);
                                            const size_t count = total > 0 ? static_cast<size_t>(total) : totalImages;
                                            statePtr->progress = std::clamp(static_cast<float>(index + 1) /
                                                                             static_cast<float>(std::max<size_t>(1, count)),
                                                                         0.0f, 0.99f);
                                            statePtr->currentAssembly = name ? name : "";
                                            statePtr->status = "Processing assembly " + std::to_string(index + 1) + "/" +
                                                           std::to_string(count);
                                        });

                            std::ifstream result(path, std::ios::binary | std::ios::ate);
                            const bool success = result.is_open() && result.tellg() > 0;
                            {
                                std::lock_guard<std::mutex> lock(statePtr->mutex);
                                statePtr->running = false;
                                statePtr->completed = true;
                                statePtr->succeeded = success;
                                statePtr->progress = success ? 1.0f : statePtr->progress;
                                statePtr->status = success ? "Dump complete" : "Dump failed; check the output path";
                            }
                            AddNotification(success ? "Dump complete" : "Dump failed",
                                            success ? path : "Could not write the dump to the game files folder.",
                                            success, 4.0f);
                        })
                .detach();
            running = true;
            completed = false;
        }

        if (running || completed)
        {
            ImGui::ProgressBar(progress, ImVec2(-1.0f, 0.0f));
            ImGui::Text("Status: %s", status.c_str());
            if (!currentAssembly.empty())
                ImGui::TextWrapped("Assembly: %s", currentAssembly.c_str());
        }
        if (completed && succeeded && !outputPath.empty())
        {
            if (ImGui::Button("Copy output path", ImVec2(-1, 0)))
            {
                ImGui::SetClipboardText(outputPath.c_str());
                AddNotification("Copied", "Dump path copied to clipboard.", true, 2.0f);
            }
        }

        struct RuntimeCaptureState
        {
            std::mutex mutex;
            bool starting = false;
            bool capturing = false;
            bool stopping = false;
            bool captureAll = false;
            int imageIndex = 0;
            int maxMethods = 5000;
            std::vector<MethodInfo *> methods;
        };
        static RuntimeCaptureState capture;

        ImGui::Separator();
        ImGui::SeparatorText("Runtime API Dumper");
        bool captureBusy = false;
        {
            std::lock_guard<std::mutex> lock(capture.mutex);
            captureBusy = capture.starting || capture.capturing || capture.stopping;
        }
        ImGui::BeginDisabled(captureBusy);
        if (ImGui::BeginCombo("Image##RuntimeCapture",
                              g_Images.empty() ? "None" : g_Images[std::min<int>(capture.imageIndex,
                                  static_cast<int>(g_Images.size()) - 1)]->getName()))
        {
            for (int i = 0; i < static_cast<int>(g_Images.size()); ++i)
            {
                const bool selected = capture.imageIndex == i;
                if (ImGui::Selectable(g_Images[i]->getName(), selected))
                    capture.imageIndex = i;
                if (selected)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::Checkbox("All images", &capture.captureAll);
        ImGui::SliderInt("Max methods", &capture.maxMethods, 1, 10000);
        ImGui::EndDisabled();

        bool isStarting = false;
        bool isCapturing = false;
        bool isStopping = false;
        std::vector<MethodInfo *> capturedMethods;
        {
            std::lock_guard<std::mutex> lock(capture.mutex);
            isStarting = capture.starting;
            isCapturing = capture.capturing;
            isStopping = capture.stopping;
            capturedMethods = capture.methods;
        }

        if (!isCapturing)
        {
            ImGui::BeginDisabled(isStarting || isStopping || g_Images.empty());
            if (ImGui::Button(isStarting ? "Starting capture..." : "Start capture",
                              ImVec2(ImGui::GetContentRegionAvail().x / 2.0f, 0)))
            {
                const bool captureAll = capture.captureAll;
                const int imageIndex = std::clamp(capture.imageIndex, 0, std::max(0, static_cast<int>(g_Images.size()) - 1));
                const int maxMethods = std::max(1, capture.maxMethods);
                {
                    std::lock_guard<std::mutex> lock(capture.mutex);
                    capture.starting = true;
                    capture.methods.clear();
                }

                auto *captureState = &capture;
                std::thread([captureState, captureAll, imageIndex, maxMethods]()
                            {
                                Il2cpp::EnsureAttached();
                                std::vector<MethodInfo *> hookedMethods;
                                int count = 0;
                                auto hookClasses = [&](const std::vector<Il2CppClass *> &classes)
                                {
                                    for (auto *klass : classes)
                                    {
                                        if (!klass || Il2cpp::GetClassIsEnum(klass))
                                            continue;
                                        for (auto *method : klass->getMethods())
                                        {
                                            if (method && method->methodPointer && count < maxMethods &&
                                                ToggleHooker(method, 1))
                                            {
                                                hookedMethods.push_back(method);
                                                ++count;
                                            }
                                            if (count >= maxMethods)
                                                return;
                                        }
                                    }
                                };

                                if (captureAll)
                                {
                                    for (auto *image : g_Images)
                                    {
                                        if (image)
                                            hookClasses(image->getClasses());
                                        if (count >= maxMethods)
                                            break;
                                    }
                                }
                                else if (imageIndex >= 0 && imageIndex < static_cast<int>(g_Images.size()))
                                {
                                    hookClasses(g_Images[imageIndex]->getClasses());
                                }

                                {
                                    std::lock_guard<std::mutex> lock(captureState->mutex);
                                    captureState->methods = std::move(hookedMethods);
                                    captureState->capturing = count > 0;
                                    captureState->starting = false;
                                }
                                AddNotification(count ? "Capture started" : "Capture unavailable",
                                                count ? "Watching " + std::to_string(count) + " methods."
                                                      : "No methods could be hooked in the selected image.",
                                                count > 0);
                            })
                    .detach();
                isStarting = true;
            }
            ImGui::EndDisabled();
        }
        else
        {
            int calledCount = 0;
            {
                std::lock_guard<std::mutex> lock(hookerMtx);
                for (auto *method : capturedMethods)
                {
                    const auto it = hookerMap.find(method->methodPointer);
                    if (it != hookerMap.end() && it->second.hitCount > 0)
                        ++calledCount;
                }
            }
            ImGui::Text("Methods watched: %zu", capturedMethods.size());
            ImGui::Text("Methods called: %d", calledCount);
            ImGui::BeginDisabled(isStopping);
            if (ImGui::Button(isStopping ? "Saving capture..." : "Stop and save",
                              ImVec2(ImGui::GetContentRegionAvail().x / 2.0f, 0)))
            {
                std::vector<MethodInfo *> methodsToSave;
                {
                    std::lock_guard<std::mutex> lock(capture.mutex);
                    methodsToSave.swap(capture.methods);
                    capture.capturing = false;
                    capture.stopping = true;
                }
                const std::string path = Il2cpp::getDataPath() + "/runtime_dump.c";
                auto *captureState = &capture;
                std::thread([captureState, path, methodsToSave = std::move(methodsToSave)]()
                            {
                                std::ofstream file(path, std::ios::out | std::ios::trunc);
                                std::vector<std::pair<MethodInfo *, int>> calledMethods;
                                if (file.is_open())
                                {
                                    std::lock_guard<std::mutex> lock(hookerMtx);
                                    for (auto *method : methodsToSave)
                                    {
                                        const auto it = hookerMap.find(method->methodPointer);
                                        if (it != hookerMap.end() && it->second.hitCount > 0)
                                            calledMethods.emplace_back(method, it->second.hitCount);
                                    }
                                }
                                if (file.is_open())
                                {
                                    for (const auto &[method, hits] : calledMethods)
                                    {
                                        file << "// 0x" << std::hex << method->getAbsAddress() << std::dec << "\n";
                                        file << method->getClass()->getFullName() << "::" << method->getName()
                                             << " // called " << hits << " times\n\n";
                                    }
                                    file.close();
                                }
                                for (auto *method : methodsToSave)
                                    ToggleHooker(method, 0);

                                const bool success = file.good() || (file.is_open() == false && !calledMethods.empty());
                                {
                                    std::lock_guard<std::mutex> lock(captureState->mutex);
                                    captureState->stopping = false;
                                }
                                AddNotification(success ? "Capture saved" : "Capture failed",
                                                success ? path : "Could not save runtime_dump.c in the game files folder.",
                                                success, 4.0f);
                            })
                    .detach();
                isStopping = true;
            }
            ImGui::EndDisabled();
        }

        ImGui::SameLine();
        if (ImGui::Button("Clear traces", ImVec2(-1, 0)))
        {
            std::lock_guard<std::mutex> lock(hookerMtx);
            for (auto &[address, data] : hookerMap)
                data.hitCount = 0;
            HookerData::visited.clear();
            AddNotification("Cleared", "Method hit counts and traces cleared.", true, 2.0f);
        }
    }

    struct Vec3
    {
        float x, y, z;
    };

    void GameObjects()
    {
        static std::vector<Il2CppObject *> GameObjects = []()
        {
            auto GO = Il2cpp::FindClass("UnityEngine.GameObject");
            return Il2cpp::GC::FindObjects(GO);
        }();
        static std::vector<Il2CppObject *> Transforms = []()
        {
            auto t = Il2cpp::FindClass("UnityEngine.Transform");
            return Il2cpp::GC::FindObjects(t);
        }();
        static Il2CppObject *cam = []()
        {
            auto Camera = Il2cpp::FindClass("UnityEngine.Camera");
            auto cam = Camera->invoke_static_method<Il2CppObject *>("get_current");
            LOGPTR(cam);
            return cam;
        }();
        static MethodInfo *WorldToScreenPoint = []()
        {
            // public UnityEngine.Vector3 WorldToScreenPoint(UnityEngine.Vector3 position); // 0x28c04bc
            auto M = cam->klass->getMethods("WorldToScreenPoint")[1];
            LOGPTR(M);
            LOGPTR(M->methodPointer);
            return M;
        }();

        static MethodInfo *IsNativeObjectAlive = []()
        {
            // private static System.Boolean IsNativeObjectAlive(UnityEngine.Object o); // 0x28c8058
            auto UnityObject = Il2cpp::FindClass("UnityEngine.Object");
            return UnityObject->getMethod("IsNativeObjectAlive");
        }();

        ImGui::Text("GameObjects %zu", GameObjects.size());
        // if (ImGui::Button("CC"))
        // {
        // std::vector<Vec3> vecs;
        // for (auto go : GameObjects)
        // {
        //     auto transform = go->invoke_method<Il2CppObject *>("get_transform");
        //     auto position = transform->invoke_method<ValueType<Vec3>>("get_position");
        //     // auto screen = WorldToScreenPoint->invoke_static<Vec3>(cam, position);
        //     auto arrParam = new Il2CppObject *[1];
        //     arrParam[0] = position.box(Il2cpp::FindClass("UnityEngine.Vector3"));
        //     auto screenObj = Il2cpp::RuntimeInvokeConvertArgs(WorldToScreenPoint, cam, arrParam, 1);
        //     delete[] arrParam;
        //     auto screen = Il2cpp::GetUnboxedValue<Vec3>(screenObj);
        //     vecs.push_back(screen);
        //     // LOGD("%.2f %.2f %.2f | %.2f %.2f %.2f", position.value.x, position.value.y, position.value.z,
        //     // screen.x,
        //     //      screen.y, screen.z);
        // }
        // LOGD("%d", vecs.size());
        auto drawList = ImGui::GetForegroundDrawList();
        static auto center = ImVec2(ImGui::GetIO().DisplaySize.x / 2, ImGui::GetIO().DisplaySize.y / 2);
        for (auto go : GameObjects)
        {
            static bool (*IsAlive)(void *) = (decltype(IsAlive))IsNativeObjectAlive->methodPointer;
            // if (!IsAlive(go))
            // {
            //     continue;
            // }
            if (IsNativeObjectAlive->invoke_static<bool>(go) == false)
            {
                continue;
            }
            auto transform = go->invoke_method<Il2CppObject *>("get_transform");
            auto position = transform->invoke_method<Vec3>("get_position");
            // LOGD("%.2f %.2f %.2f", position.x, position.y, position.z);
            auto screen = WorldToScreenPoint->invoke_static<Vec3>(cam, position);
            // static Vec3 (*WTS)(void *, Vec3) = (decltype(WTS))WorldToScreenPoint->methodPointer;
            // auto screen = WTS(cam, position);
            ImVec2 pos = ImVec2(screen.x, screen.y);
            drawList->AddLine(center, pos, IM_COL32(255, 50, 50, 255));

            // LOGD("%.2f %.2f %.2f | %.2f %.2f %.2f", position.x, position.y, position.z, screen.x, screen.y,
            //      screen.z);
        }
        // }
    }

    //-1 = Auto
    // 0 = Off
    // 1 = On
    bool ToggleHooker(MethodInfo *method, int state)
    {
        bool patched = ClassesTab::oMap[method].bytes.empty() == false;
        if (patched)
        {
            LOGE("Can't hook while patched!");
            return false;
        }

        static auto printHex = [](void *ptr, int row = 1)
        {
            if (row < 1)
            {
                row = 1;
            }
            for (int i = 0; i < row; i++)
            {
                char buffer[512]{0};
                std::span<uint8_t> bytes((uint8_t *)ptr + i * 16, 16);
                for (int j = 0; j < bytes.size(); j++)
                {
                    sprintf(buffer + j * 3, "%02X ", bytes[j]);
                }
                LOGD("%s", buffer);
            }
        };
        auto it = hookerMap.find(method->methodPointer);
        bool hooked = it != hookerMap.end();
#ifndef USE_FRIDA
        auto EnableHookerDobby = [&method]
        {
            LOGD("%s", method->getName());
            printHex(method->methodPointer);
            std::span<uint8_t> originalBytes((uint8_t *)method->methodPointer, (uint8_t *)method->methodPointer + 8);
    #ifdef __aarch64__
            constexpr std::array<uint8_t, 4> ret = {0xC0, 0x03, 0x5F, 0xD6};
            auto it = std::search(originalBytes.begin(), originalBytes.end(), ret.begin(), ret.end());
    #else
            constexpr std::array<uint8_t, 4> bxLr = {0x1E, 0xFF, 0x2F, 0xE1};
            auto it = std::search(originalBytes.begin(), originalBytes.end(), bxLr.begin(), bxLr.end());
    #endif
            auto shortFunction = it != originalBytes.end();
            if (shortFunction)
            {
                dobby_enable_near_branch_trampoline();
            }
            // 1E FF 2F E1 = bx lr
            if (DobbyInstrument((void *)method->methodPointer, hookerHandler) == 0)
            {
                printHex(method->methodPointer);
                std::lock_guard guard(hookerMtx);
                hookerMap[method->methodPointer].hitCount = 0;
                hookerMap[method->methodPointer].method = method;
            }
            else
            {
                LOGE("Failed to instrument %s", method->getName());
            }

            if (shortFunction)
            {
                dobby_disable_near_branch_trampoline();
            }
        };

        auto DisableHookerDobby = [&method]
        {
            if (DobbyDestroy(method->methodPointer) == 0)
            {
                std::lock_guard guard(hookerMtx);
                hookerMap.erase(method->methodPointer);
            }
            else
            {
                LOGE("Failed to restore %s", method->getName());
            }
        };
        auto EnableHooker = EnableHookerFrida;
        auto DisableHooker = DisableHookerFrida;
#else
        auto EnableHookerFrida = [&method]()
        {
            bool result = true;
            LOGD("%s", method->getName());
            printHex(method->methodPointer);
            std::span<uint8_t> originalBytes((uint8_t *)method->methodPointer, (uint8_t *)method->methodPointer + 8);
    #ifdef __aarch64__
            constexpr std::array<uint8_t, 4> ret = {0xC0, 0x03, 0x5F, 0xD6};
            auto it = std::search(originalBytes.begin(), originalBytes.end(), ret.begin(), ret.end());
    #else
            constexpr std::array<uint8_t, 4> bxLr = {0x1E, 0xFF, 0x2F, 0xE1};
            auto it = std::search(originalBytes.begin(), originalBytes.end(), bxLr.begin(), bxLr.end());
    #endif
            auto shortFunction = it != originalBytes.end();
            if (shortFunction)
            {
                LOGD("Short function");
            }
            std::lock_guard guard(hookerMtx);
            hookerMap[method->methodPointer].hitCount = 0;
            hookerMap[method->methodPointer].method = method;
            if (!Frida::Trace(method, &hookerMap[method->methodPointer]))
            {
                hookerMap.erase(method->methodPointer);
                LOGE("Failed to instrument %s", method->getName());
                result = false;
            }
            printHex(method->methodPointer);
            return result;
        };

        auto DisableHookerFrida = [&method]
        {
            if (Frida::Untrace(method))
            {
                std::lock_guard guard(hookerMtx);
                hookerMap.erase(method->methodPointer);
                return true;
            }
            LOGE("Failed to restore %s", method->getName());
            return false;
        };
        auto EnableHooker = EnableHookerFrida;
        auto DisableHooker = DisableHookerFrida;
#endif

        if (state == -1)
        {
            if (!hooked)
            {
                return EnableHooker();
            }
            else
            {
                return DisableHooker();
            }
        }
        else if (state == 0)
        {
            if (hooked)
            {
                return DisableHooker();
            }
        }
        else if (state == 1)
        {
            if (!hooked)
            {
                return EnableHooker();
            }
        }
        return false;
    }
} // namespace Tool
