#include "Keyboard.h"
#include "Il2cpp/Il2cpp.h"
#include "string"

namespace Keyboard
{
    Il2CppClass *TouchScreenKeyboard = nullptr;
    Il2CppObject *openedKeyboard = nullptr;
    std::function<void(const std::string &)> lastCallback = nullptr;
    std::string lastText;

    static TouchScreenKeyboardStatus GetStatus()
    {
        static auto get_statusMethod = TouchScreenKeyboard->getMethod("get_status");
        if (!get_statusMethod)
        {
            LOGE("Failed to find keyboard status method");
            return Canceled;
        }

        if (check)
        {
            return openedKeyboard->invoke_method<TouchScreenKeyboardStatus>("get_status");
        }

        auto result = Il2cpp::RuntimeInvoke(get_statusMethod, openedKeyboard, nullptr, nullptr);
        if (!result)
        {
            LOGE("Failed to get status");
            return Canceled;
        }
        return Il2cpp::GetUnboxedValue<TouchScreenKeyboardStatus>(result);
    }

    static Il2CppString *GetText()
    {
        static auto get_textMethod = TouchScreenKeyboard->getMethod("get_text");
        if (!get_textMethod)
        {
            LOGE("Failed to find keyboard text method");
            return nullptr;
        }

        if (check)
        {
            return openedKeyboard->invoke_method<Il2CppString *>("get_text");
        }

        auto result = Il2cpp::RuntimeInvoke(get_textMethod, openedKeyboard, nullptr, nullptr);
        return reinterpret_cast<Il2CppString *>(result);
    }

    static bool UpdateText()
    {
        auto text = GetText();
        if (!text)
        {
            LOGE("Failed to get keyboard text");
            return false;
        }

        auto value = text->to_string();
        if (value != lastText)
        {
            lastText = value;
            if (lastCallback)
            {
                lastCallback(value);
            }
        }
        return true;
    }

    void Init()
    {
        TouchScreenKeyboard = Il2cpp::FindClass("UnityEngine.TouchScreenKeyboard");
        LOGPTR(TouchScreenKeyboard);
    }

    void Open(const std::function<void(const std::string &)> &callback)
    {
        Open("", callback);
    }
    void Open(const char *text, const std::function<void(const std::string &)> &callback)
    {
        LOGD("Keyboard Open");
        if (!TouchScreenKeyboard)
        {
            LOGE("TouchScreenKeyboard class is not initialized");
            return;
        }
        if (openedKeyboard)
        {
            LOGE("Keyboard is already open");
            return;
        }

        auto openMethod = TouchScreenKeyboard->getMethod("Open");
        if (!openMethod)
        {
            LOGE("Failed to find keyboard open method");
            return;
        }
        openedKeyboard = openMethod->invoke_static<Il2CppObject *>(Il2cpp::NewString(text), 0, 0, 0, 0,
                                                                   Il2cpp::NewString(""), 0);
        if (!openedKeyboard)
        {
            LOGE("Failed to open keyboard");
            return;
        }
        lastText = text;
        lastCallback = callback;
    }

    void Reset()
    {
        lastCallback = nullptr;
        lastText.clear();
        if (!openedKeyboard)
        {
            return;
        }
        openedKeyboard = nullptr;
    }

    void Update()
    {
        if (openedKeyboard)
        {
            if (!TouchScreenKeyboard)
            {
                LOGE("TouchScreenKeyboard class is not initialized");
                return Reset();
            }
            auto status = GetStatus();
            if (status == Done)
            {
                UpdateText();
                Reset();
                LOGD("Keyboard Done");
            }
            else if (status == Visible)
            {
                UpdateText();
            }
            else if (status != Visible)
            {
                Reset();
                LOGD("Keyboard Canceled");
            }
        }
    }

    bool IsOpen()
    {
        return openedKeyboard != nullptr;
    }
} // namespace Keyboard
