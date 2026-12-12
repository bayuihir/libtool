
#include "ImGui.h"
#include "Il2cpp/Il2cpp.h"
#include "KittyMemory/KittyMemory.h"
#include "dobby.h"
#include "Includes/Utils.h"
#include "Includes/obfuscate.h"
#include "Includes/Logger.h"
#include "imgui/imgui.h"
#include "Includes/Roboto-Regular.h"
#include "imgui/backends/imgui_impl_opengl3.h"
#include "imgui/backends/imgui_impl_android.h"
#include <GLES3/gl3.h>
#include <jni.h>
#include <unistd.h>
#include <chrono>
#include <thread>
#include <algorithm>
#include "EGL/egl.h"

using swapbuffers_orig = EGLBoolean (*)(EGLDisplay dpy, EGLSurface surf);
EGLBoolean swapbuffers_hook(EGLDisplay dpy, EGLSurface surf);
swapbuffers_orig o_swapbuffers = nullptr;

void (*menuAddress)();
void (*onInitAddr)();

bool isInitialized = false;
extern int overlayMaxFps;
int glWidth = 0;
int glHeight = 0;

int getGlWidth()
{
    return glWidth;
}
int getGlHeight()
{
    return glHeight;
}

// Taken from https://github.com/fedes1to/Zygisk-ImGui-Menu/blob/main/module/src/main/cpp/hook.cpp
#define HOOKINPUT(ret, func, ...)                                                                                      \
    ret (*orig##func)(__VA_ARGS__);                                                                                    \
    ret my##func(__VA_ARGS__)

HOOKINPUT(void, Input, void *thiz, void *ex_ab, void *ex_ac)
{
    origInput(thiz, ex_ab, ex_ac);
    if (isInitialized)
        ImGui_ImplAndroid_HandleInputEvent((AInputEvent *)thiz);
    return;
}

ImVec2 initialScreenSize;
JavaVM *g_vm = nullptr;

namespace
{
    JNIEnv *GetJniEnv(bool &attached)
    {
        attached = false;
        if (!g_vm)
            return nullptr;

        JNIEnv *env = nullptr;
        const jint status = g_vm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6);
        if (status == JNI_EDETACHED && g_vm->AttachCurrentThread(&env, nullptr) == JNI_OK)
            attached = true;
        else if (status != JNI_OK)
            return nullptr;
        return env;
    }

    bool SetAndroidClipboard(const char *text)
    {
        bool attached = false;
        JNIEnv *env = GetJniEnv(attached);
        if (!env)
            return false;

        bool success = false;
        jclass unityPlayer = env->FindClass("com/unity3d/player/UnityPlayer");
        if (unityPlayer)
        {
            jfieldID activityField = env->GetStaticFieldID(unityPlayer, "currentActivity", "Landroid/app/Activity;");
            jobject activity = activityField ? env->GetStaticObjectField(unityPlayer, activityField) : nullptr;
            if (activity)
            {
                jclass activityClass = env->GetObjectClass(activity);
                jmethodID getSystemService = activityClass ? env->GetMethodID(
                    activityClass, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;") : nullptr;
                jstring serviceName = env->NewStringUTF("clipboard");
                jobject clipboard = getSystemService && serviceName
                                        ? env->CallObjectMethod(activity, getSystemService, serviceName)
                                        : nullptr;
                jclass clipDataClass = env->FindClass("android/content/ClipData");
                jmethodID newPlainText = clipDataClass ? env->GetStaticMethodID(
                    clipDataClass, "newPlainText",
                    "(Ljava/lang/CharSequence;Ljava/lang/CharSequence;)Landroid/content/ClipData;") : nullptr;
                jstring label = env->NewStringUTF("BAYOOMODS");
                jstring value = env->NewStringUTF(text ? text : "");
                jobject clip = newPlainText && label && value
                                   ? env->CallStaticObjectMethod(clipDataClass, newPlainText, label, value)
                                   : nullptr;
                jclass clipboardClass = clipboard ? env->GetObjectClass(clipboard) : nullptr;
                jmethodID setPrimaryClip = clipboardClass ? env->GetMethodID(
                    clipboardClass, "setPrimaryClip", "(Landroid/content/ClipData;)V") : nullptr;
                if (setPrimaryClip && clip)
                {
                    env->CallVoidMethod(clipboard, setPrimaryClip, clip);
                    success = !env->ExceptionCheck();
                }

                if (clipboardClass) env->DeleteLocalRef(clipboardClass);
                if (clip) env->DeleteLocalRef(clip);
                if (value) env->DeleteLocalRef(value);
                if (label) env->DeleteLocalRef(label);
                if (clipDataClass) env->DeleteLocalRef(clipDataClass);
                if (clipboard) env->DeleteLocalRef(clipboard);
                if (serviceName) env->DeleteLocalRef(serviceName);
                if (activityClass) env->DeleteLocalRef(activityClass);
                env->DeleteLocalRef(activity);
            }
            env->DeleteLocalRef(unityPlayer);
        }
        if (env->ExceptionCheck())
            env->ExceptionClear();
        if (attached)
            g_vm->DetachCurrentThread();
        return success;
    }
}

static void SetClipboardText(void *, const char *text)
{
    auto guiUtility = Il2cpp::FindClass("UnityEngine.GUIUtility");
    if (guiUtility)
    {
        auto setter = guiUtility->getMethod("set_systemCopyBuffer", 1);
        if (setter)
        {
            setter->invoke_static<void>(Il2cpp::NewString(text ? text : ""));
            return;
        }
    }
    SetAndroidClipboard(text);
}

static const char *GetClipboardText(void *)
{
    static std::string clipboard;
    auto guiUtility = Il2cpp::FindClass("UnityEngine.GUIUtility");
    if (!guiUtility)
        return nullptr;
    auto value = guiUtility->invoke_static_method<Il2CppString *>("get_systemCopyBuffer");
    if (!value)
        return nullptr;
    clipboard = value->to_string();
    return clipboard.c_str();
}

void ApplyModernStyle()
{
    ImGuiStyle &style = ImGui::GetStyle();
    style.ScaleAllSizes(2.0f);
    style.WindowPadding = ImVec2(16.0f, 14.0f);
    style.FramePadding = ImVec2(12.0f, 8.0f);
    style.ItemSpacing = ImVec2(10.0f, 8.0f);
    style.ItemInnerSpacing = ImVec2(8.0f, 6.0f);
    style.IndentSpacing = 20.0f;
    style.ScrollbarSize *= 2.5f;
    style.WindowRounding = 12.0f;
    style.ChildRounding = 9.0f;
    style.FrameRounding = 7.0f;
    style.PopupRounding = 9.0f;
    style.ScrollbarRounding = 9.0f;
    style.GrabRounding = 7.0f;
    style.TabRounding = 7.0f;
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;

    ImVec4 *colors = style.Colors;
    colors[ImGuiCol_Text] = ImVec4(0.91f, 0.94f, 0.98f, 1.00f);
    colors[ImGuiCol_TextDisabled] = ImVec4(0.54f, 0.60f, 0.69f, 1.00f);
    colors[ImGuiCol_WindowBg] = ImVec4(0.055f, 0.075f, 0.11f, 0.96f);
    colors[ImGuiCol_ChildBg] = ImVec4(0.075f, 0.10f, 0.15f, 0.90f);
    colors[ImGuiCol_PopupBg] = ImVec4(0.08f, 0.11f, 0.16f, 0.98f);
    colors[ImGuiCol_Border] = ImVec4(0.18f, 0.23f, 0.31f, 0.80f);
    colors[ImGuiCol_FrameBg] = ImVec4(0.12f, 0.16f, 0.23f, 1.00f);
    colors[ImGuiCol_FrameBgHovered] = ImVec4(0.17f, 0.24f, 0.33f, 1.00f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(0.20f, 0.30f, 0.40f, 1.00f);
    colors[ImGuiCol_TitleBg] = ImVec4(0.07f, 0.09f, 0.14f, 1.00f);
    colors[ImGuiCol_TitleBgActive] = ImVec4(0.09f, 0.13f, 0.19f, 1.00f);
    colors[ImGuiCol_MenuBarBg] = ImVec4(0.08f, 0.11f, 0.16f, 1.00f);
    colors[ImGuiCol_ScrollbarBg] = ImVec4(0.05f, 0.07f, 0.10f, 0.65f);
    colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.24f, 0.32f, 0.43f, 1.00f);
    colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.31f, 0.43f, 0.56f, 1.00f);
    colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.25f, 0.70f, 0.63f, 1.00f);
    colors[ImGuiCol_CheckMark] = ImVec4(0.31f, 0.83f, 0.72f, 1.00f);
    colors[ImGuiCol_SliderGrab] = ImVec4(0.25f, 0.70f, 0.63f, 1.00f);
    colors[ImGuiCol_SliderGrabActive] = ImVec4(0.35f, 0.86f, 0.74f, 1.00f);
    colors[ImGuiCol_Button] = ImVec4(0.13f, 0.19f, 0.27f, 1.00f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(0.16f, 0.34f, 0.38f, 1.00f);
    colors[ImGuiCol_ButtonActive] = ImVec4(0.13f, 0.48f, 0.43f, 1.00f);
    colors[ImGuiCol_Header] = ImVec4(0.14f, 0.22f, 0.30f, 1.00f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(0.17f, 0.34f, 0.38f, 1.00f);
    colors[ImGuiCol_HeaderActive] = ImVec4(0.13f, 0.48f, 0.43f, 1.00f);
    colors[ImGuiCol_Tab] = ImVec4(0.08f, 0.12f, 0.18f, 1.00f);
    colors[ImGuiCol_TabHovered] = ImVec4(0.17f, 0.34f, 0.38f, 1.00f);
    colors[ImGuiCol_TabActive] = ImVec4(0.13f, 0.22f, 0.30f, 1.00f);
    colors[ImGuiCol_TabUnfocused] = ImVec4(0.07f, 0.10f, 0.15f, 1.00f);
    colors[ImGuiCol_TabUnfocusedActive] = ImVec4(0.10f, 0.15f, 0.21f, 1.00f);
    colors[ImGuiCol_TableHeaderBg] = ImVec4(0.11f, 0.16f, 0.23f, 1.00f);
    colors[ImGuiCol_TableBorderStrong] = ImVec4(0.20f, 0.27f, 0.36f, 1.00f);
    colors[ImGuiCol_TableBorderLight] = ImVec4(0.15f, 0.20f, 0.28f, 1.00f);
    colors[ImGuiCol_TableRowBg] = ImVec4(0.08f, 0.11f, 0.16f, 0.30f);
    colors[ImGuiCol_TableRowBgAlt] = ImVec4(0.12f, 0.16f, 0.23f, 0.35f);
    colors[ImGuiCol_Separator] = ImVec4(0.20f, 0.27f, 0.36f, 0.80f);
    colors[ImGuiCol_SeparatorHovered] = ImVec4(0.25f, 0.70f, 0.63f, 0.78f);
    colors[ImGuiCol_SeparatorActive] = ImVec4(0.25f, 0.70f, 0.63f, 1.00f);
}

// This menu_addr is used to allow for multiple game support in the future
bool needClear = true;
void *initModMenu(void *menu_addr, void *on_init_addr, bool isJni)
{
    menuAddress = (void (*)())menu_addr;
    onInitAddr = (void (*)())on_init_addr;
    // do
    // {
    //     sleep(1);
    // } while (!isLibraryLoaded(OBFUSCATE("libEGL.so")));
    if (!isJni)
    {
        needClear = false;
        while (!isLibraryLoaded(OBFUSCATE("libEGL.so")))
        {
            sleep(1);
        }
        auto swapBuffers = ((uintptr_t)DobbySymbolResolver(OBFUSCATE("libEGL.so"), OBFUSCATE("eglSwapBuffers")));
        KittyMemory::ProtectAddr((void *)swapBuffers, sizeof(swapBuffers), PROT_READ | PROT_WRITE | PROT_EXEC);
        DobbyHook((void *)swapBuffers, (void *)swapbuffers_hook, (void **)&o_swapbuffers);

// // Taken from https://github.com/fedes1to/Zygisk-ImGui-Menu/blob/main/module/src/main/cpp/hook.cpp
#ifdef LIB_INPUT
        void *sym_input = DobbySymbolResolver(
            OBFUSCATE("/system/lib/libinput.so"),
            OBFUSCATE("_ZN7android13InputConsumer21initializeMotionEventEPNS_11MotionEventEPKNS_12InputMessageE"));
        if (sym_input != nullptr)
        {
            DobbyHook((void *)sym_input, (void *)myInput, (void **)&origInput);
        }
#endif
    }
    LOGI("%s", (char *)OBFUSCATE("ImGUI Hooks initialized"));
    return nullptr;
}

void setupMenu()
{
    if (isInitialized)
        return;

    auto ctx = ImGui::CreateContext();
    if (!ctx)
    {
        LOGI("%s", (char *)OBFUSCATE("Failed to create context"));
        return;
    }

    ImGuiIO &io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)glWidth, (float)glHeight);
    // io.ConfigWindowsMoveFromTitleBarOnly = true;
    io.IniFilename = nullptr;
    // enable docking
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.SetClipboardTextFn = SetClipboardText;
    io.GetClipboardTextFn = GetClipboardText;

    // Setup Platform/Renderer backends
    ImGui_ImplAndroid_Init();
    ImGui_ImplOpenGL3_Init("#version 300 es");

    // int systemScale = (1.0 / glWidth) * glWidth;
    // ImFontConfig font_cfg;
    // font_cfg.SizePixels = systemScale * 22.0f;
    io.Fonts->AddFontFromMemoryTTF(Roboto_Regular, sizeof(Roboto_Regular), 40.0f);

    ApplyModernStyle();

    if (onInitAddr)
        onInitAddr();

    isInitialized = true;
    LOGI("setup done.");
}
void internalDrawMenu(int width, int height)
{
    if (!isInitialized)
        return;

    static auto nextFrame = std::chrono::steady_clock::now();
    const auto interval = std::chrono::microseconds(1000000 / std::max(1, overlayMaxFps));
    if (nextFrame > std::chrono::steady_clock::now())
        std::this_thread::sleep_until(nextFrame);
    nextFrame = std::chrono::steady_clock::now() + interval;

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplAndroid_NewFrame(width, height);
    ImGui::NewFrame();

    ImGui::SetNextWindowSize(ImVec2((float)width / 2, (float)height / 2), ImGuiCond_Once);
    menuAddress();

    ImGui::Render();

    if (needClear)
    {
        glViewport(0, 0, width, height);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

EGLBoolean swapbuffers_hook(EGLDisplay dpy, EGLSurface surf)
{
    EGLint w, h;
    eglQuerySurface(dpy, surf, EGL_WIDTH, &w);
    eglQuerySurface(dpy, surf, EGL_HEIGHT, &h);
    glWidth = w;
    glHeight = h;
    static bool initialScreenSet = false;
    if (!initialScreenSet)
    {
        initialScreenSize.x = w;
        initialScreenSize.y = h;
        initialScreenSet = true;
    }
    setupMenu();
    internalDrawMenu(w, h);

    return o_swapbuffers(dpy, surf);
}
