#include <windows.h>
#include "kfc7_api.h"
#include "scene_hooks.h"

namespace {

HANDLE g_initThread = nullptr;
volatile bool g_stopping = false;

DWORD WINAPI InitWorker(LPVOID) {
    kfc7::LogMsg("fxrestore.dll loaded, waiting for soundvoltex.dll...");

    HMODULE svMod = nullptr;
    while (!g_stopping) {
        svMod = GetModuleHandleA("soundvoltex.dll");
        if (svMod && GetModuleHandleA("afp-core.dll")) break;
        Sleep(50);
    }
    if (g_stopping || !svMod) return 0;

    if (!kfc7::InitApi(reinterpret_cast<uintptr_t>(svMod))) {
        kfc7::LogMsg("InitApi failed; aborting hook installation.");
        return 1;
    }

    if (!scenes::InstallSceneHooks()) {
        kfc7::LogMsg("InstallSceneHooks encountered failures; rolling back.");
        scenes::UninstallSceneHooks();
        return 1;
    }

    kfc7::LogMsg("All scene hooks installed successfully.");
    return 0;
}

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        g_initThread = CreateThread(nullptr, 0, InitWorker, nullptr, 0, nullptr);
    } else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        g_stopping = true;
        if (g_initThread) {
            WaitForSingleObject(g_initThread, 1000);
            CloseHandle(g_initThread);
            g_initThread = nullptr;
        }
        scenes::UninstallSceneHooks();
    }
    return TRUE;
}
