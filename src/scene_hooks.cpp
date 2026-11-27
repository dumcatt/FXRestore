#include "scene_hooks.h"
#include "hook.h"
#include "kfc7_api.h"
#include "option_select.h"
#include <cstdio>
#include <cstring>
#include <memory>

namespace scenes {

namespace {

// CMusicSelectScene offsets (KFC7)
constexpr size_t MS_OFF_NEXT_STATE_FN   = 0x158; // 16-byte std::function-like slot
constexpr size_t MS_OFF_PENDING_STATE   = 0x174; // int32 stateId + uint8 dirtyFlag
constexpr size_t MS_OFF_STATE_INDEX     = 0x168; // int32 current state index (0=normal, 1=option)
constexpr size_t MS_OFF_STATE_FRAME     = 0x180; // int32 state frame counter
constexpr size_t MS_OFF_MUSIC_LIST      = 0x1d0; // CMusicList*

// CSkillLevelSelectScene offsets (KFC7)
constexpr size_t SS_OFF_NEXT_STATE_FN   = 0x158;
constexpr size_t SS_OFF_PENDING_STATE   = 0x174;
constexpr size_t SS_OFF_STATE_INDEX     = 0x168;
constexpr size_t SS_OFF_STATE_FRAME     = 0x180;

CTextureCache g_texCache;
std::unique_ptr<COptionSelect> g_musicOptionSelect;
std::unique_ptr<COptionSelect> g_skillOptionSelect;
bool g_msOptionEntered = false;
bool g_ssOptionEntered = false;

using FnVoidScene = void(__fastcall*)(void* scene);
using FnBoolPtr   = bool(__fastcall*)(void* fnObj);

FnVoidScene g_origMsLoadMain         = nullptr;
FnVoidScene g_origMsCreateComponents = nullptr;
FnVoidScene g_origMsRelease          = nullptr;
FnVoidScene g_origMsUpdate           = nullptr;
FnVoidScene g_origMsDraw             = nullptr;
FnVoidScene g_origMsStateNormal      = nullptr;
FnVoidScene g_origMsUpdateLeds       = nullptr;
FnBoolPtr   g_origMsLanePreviewCanOpen = nullptr;

FnVoidScene g_origSsLoadMain         = nullptr;
FnVoidScene g_origSsCreateComponents = nullptr;
FnVoidScene g_origSsRelease          = nullptr;
FnVoidScene g_origSsUpdate           = nullptr;
FnVoidScene g_origSsDraw             = nullptr;
FnVoidScene g_origSsStateNormal      = nullptr;
FnBoolPtr   g_origSsLanePreviewCanOpen = nullptr;

void EnsureOptionAssetsLoaded() {
    if (!kfc7::GetIfsHandle("ver06/option.ifs")) {
        bool okMain = kfc7::LoadIfsPackage("ver06/option.ifs");
        char langIfs[64]{};
        std::snprintf(langIfs, sizeof(langIfs), "ver06/option_%s.ifs", kfc7::GetLangCode());
        if (!kfc7::LoadIfsPackage(langIfs)) {
            kfc7::LoadIfsPackage("ver06/option_ja.ifs");
        }
        kfc7::LogMsg("Loaded ver06/option.ifs=%d", okMain ? 1 : 0);
    }
    g_texCache.PreloadAll();
}

void TransitionSceneState(void* scene, void* stateFn, int stateId) {
    uint8_t* p = reinterpret_cast<uint8_t*>(scene);
    *reinterpret_cast<void**>(p + MS_OFF_NEXT_STATE_FN) = stateFn;
    *reinterpret_cast<uint64_t*>(p + MS_OFF_NEXT_STATE_FN + 8) = 0;
    *reinterpret_cast<int32_t*>(p + MS_OFF_PENDING_STATE) = stateId;
    *reinterpret_cast<uint8_t*>(p + MS_OFF_PENDING_STATE + 4) = 1;
}

void ClearFxHeldFlags() {
    *kfc7::Addr<uint8_t*>(kfc7::g_rva.g_bFxLHeld) = 0;
    *kfc7::Addr<uint8_t*>(kfc7::g_rva.g_bFxRHeld) = 0;
}

// Counterpart of KFC6 0x476650 for CMusicSelectScene
void __fastcall MsStateOptionSelect(void* scene) {
    uint8_t* p = reinterpret_cast<uint8_t*>(scene);
    int stateIdx = *reinterpret_cast<int32_t*>(p + MS_OFF_STATE_INDEX);

    if (stateIdx == 0) {
        if (!g_msOptionEntered && g_musicOptionSelect) {
            g_msOptionEntered = true;
            void* musicList = *reinterpret_cast<void**>(p + MS_OFF_MUSIC_LIST);
            kfc7::ClearMusicListHelp(musicList);
            g_musicOptionSelect->Open();
            kfc7::NotifySubmoniOptionState(kfc7::g_struct.submoniOptionState);
            ClearFxHeldFlags();
        } else if (g_musicOptionSelect && g_musicOptionSelect->IsIdle()) {
            TransitionSceneState(scene, reinterpret_cast<void*>(kfc7::g_svBase + kfc7::g_rva.MusicSelect_StateNormal), 0);
        } else {
            void* timer = *reinterpret_cast<void**>(p + kfc7::g_struct.msTimerOffset);
            if (timer && kfc7::IsTimerExpired(timer) && g_musicOptionSelect) {
                g_musicOptionSelect->RequestForceClose();
            }
        }
    } else if (stateIdx == 1) {
        if (!g_msOptionEntered) {
            g_msOptionEntered = true;
            if (g_musicOptionSelect) g_musicOptionSelect->RequestForceClose();
        } else if (g_musicOptionSelect && g_musicOptionSelect->IsIdle()) {
            TransitionSceneState(scene, reinterpret_cast<void*>(kfc7::g_svBase + kfc7::g_rva.MusicSelect_StateNormal), 0);
        }
    }
}

// Counterpart of KFC6 0x4c2dba/state for CSkillLevelSelectScene
void __fastcall SsStateOptionSelect(void* scene) {
    if (!g_ssOptionEntered && g_skillOptionSelect) {
        g_ssOptionEntered = true;
        g_skillOptionSelect->Open();
        kfc7::NotifySubmoniOptionState(kfc7::g_struct.submoniOptionState);
        ClearFxHeldFlags();
    } else if (g_skillOptionSelect && g_skillOptionSelect->IsIdle()) {
        TransitionSceneState(scene, reinterpret_cast<void*>(kfc7::g_svBase + kfc7::g_rva.SkillSelect_StateNormal), 0);
    }
}

void __fastcall HookMsLoadMain(void* scene) {
    g_origMsLoadMain(scene);
    EnsureOptionAssetsLoaded();
}

void __fastcall HookMsCreateComponents(void* scene) {
    g_origMsCreateComponents(scene);
    void* ifs = kfc7::GetIfsHandle("ver06/option.ifs");
    void* lanePreview = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(scene) + kfc7::g_struct.msLanePreviewOffset);
    kfc7::LogMsg("MsCreateComponents: ifs=%p, lanePreview=%p", ifs, lanePreview);
    g_musicOptionSelect = std::make_unique<COptionSelect>(0, lanePreview, ifs, &g_texCache);
    kfc7::LogMsg("MsCreateComponents: COptionSelect ready");
}

void __fastcall HookMsRelease(void* scene) {
    g_musicOptionSelect.reset();
    g_texCache.Clear();
    g_origMsRelease(scene);
}

void __fastcall HookMsUpdate(void* scene) {
    if (g_musicOptionSelect) g_musicOptionSelect->Update();
    g_origMsUpdate(scene);
}

void __fastcall HookMsDraw(void* scene) {
    g_origMsDraw(scene);
    if (g_musicOptionSelect) g_musicOptionSelect->Draw();
}

void __fastcall HookMsUpdateLeds(void* scene) {
    if (g_musicOptionSelect && g_musicOptionSelect->IsOpen()) return;
    g_origMsUpdateLeds(scene);
}

void __fastcall HookMsStateNormal(void* scene) {
    uint8_t* p = reinterpret_cast<uint8_t*>(scene);
    int stateFrame = *reinterpret_cast<int32_t*>(p + MS_OFF_STATE_FRAME);
    void* timer = *reinterpret_cast<void**>(p + kfc7::g_struct.msTimerOffset);

    if (stateFrame > 0 && g_musicOptionSelect && g_musicOptionSelect->IsIdle() &&
        (!timer || !kfc7::IsTimerExpired(timer)) && !kfc7::IsSubmoniSettingPageOpen() &&
        kfc7::IsFxLFxRPressed()) {
        ClearFxHeldFlags();
        g_msOptionEntered = false;
        TransitionSceneState(scene, reinterpret_cast<void*>(&MsStateOptionSelect), 0);
        return;
    }
    g_origMsStateNormal(scene);
}

void __fastcall HookSsLoadMain(void* scene) {
    g_origSsLoadMain(scene);
    EnsureOptionAssetsLoaded();
}

void __fastcall HookSsCreateComponents(void* scene) {
    g_origSsCreateComponents(scene);
    void* ifs = kfc7::GetIfsHandle("ver06/option.ifs");
    void* lanePreview = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(scene) + kfc7::g_struct.ssLanePreviewOffset);
    kfc7::LogMsg("SsCreateComponents: ifs=%p, lanePreview=%p", ifs, lanePreview);
    g_skillOptionSelect = std::make_unique<COptionSelect>(1, lanePreview, ifs, &g_texCache);
    kfc7::LogMsg("SsCreateComponents: COptionSelect ready");
}

void __fastcall HookSsRelease(void* scene) {
    g_skillOptionSelect.reset();
    g_texCache.Clear();
    g_origSsRelease(scene);
}

void __fastcall HookSsUpdate(void* scene) {
    if (g_skillOptionSelect) g_skillOptionSelect->Update();
    g_origSsUpdate(scene);
}

void __fastcall HookSsDraw(void* scene) {
    g_origSsDraw(scene);
    if (g_skillOptionSelect) g_skillOptionSelect->Draw();
}

void __fastcall HookSsStateNormal(void* scene) {
    uint8_t* p = reinterpret_cast<uint8_t*>(scene);
    int stateFrame = *reinterpret_cast<int32_t*>(p + SS_OFF_STATE_FRAME);

    if (stateFrame > 0 && g_skillOptionSelect && g_skillOptionSelect->IsIdle() &&
        !kfc7::IsSubmoniSettingPageOpen() && kfc7::IsFxLFxRPressed()) {
        ClearFxHeldFlags();
        g_ssOptionEntered = false;
        TransitionSceneState(scene, reinterpret_cast<void*>(&SsStateOptionSelect), 0);
        return;
    }
    g_origSsStateNormal(scene);
}

bool IsLanePreviewAllowedForOption(void* fnObj, FnBoolPtr orig, const COptionSelect* opt, size_t timerOff, bool checkGlobalBlock) {
    if (orig(fnObj)) return true;
    if (!opt || opt->IsIdle()) return false;
    if (checkGlobalBlock && *kfc7::Addr<int32_t*>(kfc7::g_rva.g_LanePreviewBlockFlag) > 0) return false;
    void* scene = fnObj ? *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(fnObj) + 8) : nullptr;
    if (!scene) return false;
    void* timer = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(scene) + timerOff);
    if (timer && kfc7::IsTimerExpired(timer)) return false;
    return true;
}

bool __fastcall HookMsLanePreviewCanOpen(void* fnObj) {
    return IsLanePreviewAllowedForOption(fnObj, g_origMsLanePreviewCanOpen, g_musicOptionSelect.get(), kfc7::g_struct.msTimerOffset, true);
}

bool __fastcall HookSsLanePreviewCanOpen(void* fnObj) {
    return IsLanePreviewAllowedForOption(fnObj, g_origSsLanePreviewCanOpen, g_skillOptionSelect.get(), kfc7::g_struct.ssTimerOffset, false);
}

template <typename Fn>
bool HookRva(uintptr_t rvaOff, Fn detour, Fn* origOut, const char* name) {
    void* target = kfc7::Addr<void*>(rvaOff);
    if (!hook::InstallHook(target, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(origOut))) {
        kfc7::LogMsg("FAILED to hook %s @ 0x%llX", name, static_cast<unsigned long long>(rvaOff));
        return false;
    }
    kfc7::LogMsg("Hooked %s @ RVA 0x%llX", name, static_cast<unsigned long long>(rvaOff));
    return true;
}

} // namespace

bool InstallSceneHooks() {
    bool ok = true;
    ok &= HookRva(kfc7::g_rva.MusicSelect_LoadMain,           &HookMsLoadMain,           &g_origMsLoadMain,           "CMusicSelectScene::LoadMain");
    ok &= HookRva(kfc7::g_rva.MusicSelect_CreateComponents,   &HookMsCreateComponents,   &g_origMsCreateComponents,   "CMusicSelectScene::CreateComponents");
    ok &= HookRva(kfc7::g_rva.MusicSelect_Release,            &HookMsRelease,            &g_origMsRelease,            "CMusicSelectScene::Release");
    ok &= HookRva(kfc7::g_rva.MusicSelect_Update,             &HookMsUpdate,             &g_origMsUpdate,             "CMusicSelectScene::Update");
    ok &= HookRva(kfc7::g_rva.MusicSelect_Draw,               &HookMsDraw,               &g_origMsDraw,               "CMusicSelectScene::Draw");
    ok &= HookRva(kfc7::g_rva.MusicSelect_StateNormal,        &HookMsStateNormal,        &g_origMsStateNormal,        "CMusicSelectScene::StateNormal");
    ok &= HookRva(kfc7::g_rva.MusicSelect_UpdateLeds,         &HookMsUpdateLeds,         &g_origMsUpdateLeds,         "CMusicSelectScene::UpdateLeds");
    ok &= HookRva(kfc7::g_rva.MusicSelect_LanePreviewCanOpen, &HookMsLanePreviewCanOpen, &g_origMsLanePreviewCanOpen, "CMusicSelectScene::LanePreviewCanOpen");

    ok &= HookRva(kfc7::g_rva.SkillSelect_LoadMain,           &HookSsLoadMain,           &g_origSsLoadMain,           "CSkillLevelSelectScene::LoadMain");
    ok &= HookRva(kfc7::g_rva.SkillSelect_CreateComponents,   &HookSsCreateComponents,   &g_origSsCreateComponents,   "CSkillLevelSelectScene::CreateComponents");
    ok &= HookRva(kfc7::g_rva.SkillSelect_Release,            &HookSsRelease,            &g_origSsRelease,            "CSkillLevelSelectScene::Release");
    ok &= HookRva(kfc7::g_rva.SkillSelect_Update,             &HookSsUpdate,             &g_origSsUpdate,             "CSkillLevelSelectScene::Update");
    ok &= HookRva(kfc7::g_rva.SkillSelect_Draw,               &HookSsDraw,               &g_origSsDraw,               "CSkillLevelSelectScene::Draw");
    ok &= HookRva(kfc7::g_rva.SkillSelect_StateNormal,        &HookSsStateNormal,        &g_origSsStateNormal,        "CSkillLevelSelectScene::StateNormal");
    ok &= HookRva(kfc7::g_rva.SkillSelect_LanePreviewCanOpen, &HookSsLanePreviewCanOpen, &g_origSsLanePreviewCanOpen, "CSkillLevelSelectScene::LanePreviewCanOpen");
    return ok;
}

void UninstallSceneHooks() {
    g_musicOptionSelect.reset();
    g_skillOptionSelect.reset();
    g_texCache.Clear();
    hook::RemoveAllHooks();
}

} // namespace scenes
