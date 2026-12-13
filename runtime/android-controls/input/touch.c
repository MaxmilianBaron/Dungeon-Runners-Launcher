#include "combat.h"

static uintptr_t image;
static UINT command;
static CombatSession combat;

__declspec(dllexport) LRESULT CALLBACK AardvarkTouchHook(int code, WPARAM sent, LPARAM parameter) {
    if (code >= 0) {
        const CWPSTRUCT *message = (const CWPSTRUCT*)parameter;
        unsigned action = message->wParam & 15;
        if (message->message == command && (message->wParam & ~15u) == TOUCH_MAGIC && action >= 1 && action <= AssistBegin) {
            DWORD process = 0;
            wchar_t kind[32];
            GetWindowThreadProcessId(message->hwnd, &process);
            int result = TouchUnavailable;
            DWORD started = input_millis();
            if (process == GetCurrentProcessId() && GetForegroundWindow() == message->hwnd &&
                GetClassNameW(message->hwnd, kind, 32) && lstrcmpW(kind, L"DRMainWindow") == 0) {
                result = TouchUnsupported;
                begin_sample();
                if (supported(image)) {
                    uintptr_t icon = 0;
                    unsigned aim = 0;
                    result = action >= AssistPoll ? combat_sample(image, &combat, action, started, &icon, &aim)
                                                  : select_icon(image, action, &icon);
                    end_sample();
                    /* Only item use has a side effect in this callback.
                       The phone bounds the complete round trip for aiming,
                       without mixing clocks from two emulated processes. */
                    if (result == TouchApplied && icon &&
                        !timely_input(action, (DWORD)message->lParam, started, input_millis()))
                        result = TouchLate;
                    if (GetForegroundWindow() != message->hwnd) result = TouchFocus;
                    if (result == TouchApplied && aim) SetPropW(message->hwnd, TOUCH_AIM, (HANDLE)(uintptr_t)aim);
                    if (result == TouchApplied && icon) {
                        typedef void (__attribute__((thiscall)) *UseItem)(void*);
                        ((UseItem)(image + 0x380e0))((void*)icon);
                    }
                } else end_sample();
            }
            SetPropW(message->hwnd, TOUCH_RESULT, (HANDLE)(uintptr_t)result);
        }
    }
    return CallNextHookEx(NULL, code, sent, parameter);
}

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, void *reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        image = (uintptr_t)GetModuleHandleW(NULL);
        command = RegisterWindowMessageW(TOUCH_MESSAGE);
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}
