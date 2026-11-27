#pragma once
#include <cstddef>
#include <cstdint>

namespace kfc7 {

struct ResolvedRvas {
    // Scene hooks
    uintptr_t MusicSelect_LoadMain = 0;
    uintptr_t MusicSelect_CreateComponents = 0;
    uintptr_t MusicSelect_Release = 0;
    uintptr_t MusicSelect_Update = 0;
    uintptr_t MusicSelect_Draw = 0;
    uintptr_t MusicSelect_StateNormal = 0;
    uintptr_t MusicSelect_UpdateLeds = 0;
    uintptr_t MusicSelect_LanePreviewCanOpen = 0;

    uintptr_t SkillSelect_LoadMain = 0;
    uintptr_t SkillSelect_CreateComponents = 0;
    uintptr_t SkillSelect_Release = 0;
    uintptr_t SkillSelect_Update = 0;
    uintptr_t SkillSelect_Draw = 0;
    uintptr_t SkillSelect_StateNormal = 0;
    uintptr_t SkillSelect_LanePreviewCanOpen = 0;

    // CRT / RTTI
    uintptr_t RTDynamicCast = 0;
    uintptr_t StdStringDestroy = 0;

    // TypeDescriptors & VTables
    uintptr_t TD_BaseGameData = 0;
    uintptr_t TD_PlayerSettingGameData = 0;
    uintptr_t TD_SaveDataMgr = 0;
    uintptr_t TD_PlayerInfoGameData = 0;
    uintptr_t VT_CULKazariFontMcOff = 0;

    // Globals
    uintptr_t g_FontMgr = 0;
    uintptr_t g_pPlayerInfo = 0;
    uintptr_t g_pPlayerSetting = 0;
    uintptr_t g_pSaveDataMgr = 0;
    uintptr_t g_GameMode = 0;
    uintptr_t g_SubMode = 0;
    uintptr_t g_LanePreviewBlockFlag = 0;
    uintptr_t g_ResourceMgr = 0;
    uintptr_t g_bFxLHeld = 0;
    uintptr_t g_bFxRHeld = 0;
    uintptr_t g_HeadphoneVolInit = 0;
    uintptr_t g_HeadphoneVol = 0;

    // IFS / Texture / MovieClip / Font
    uintptr_t CreatePackageRequest = 0;
    uintptr_t LoadPackageDirect = 0;
    uintptr_t GetIfsHandle = 0;
    uintptr_t LoadPngTexture = 0;
    uintptr_t CreateMovieClip = 0;
    uintptr_t FindChildMC = 0;
    uintptr_t AttachMC = 0;
    uintptr_t SetChildMcSubClip = 0;
    uintptr_t SetChildMcTextureByName = 0;
    uintptr_t SetChildMcVisible = 0;
    uintptr_t SetFrame = 0;
    uintptr_t SetFrameAlt = 0;
    uintptr_t SetChildVisible = 0;
    uintptr_t IsFrameLabelPast = 0;
    uintptr_t GetFont = 0;
    uintptr_t CULKazariFontMcOff_ctor = 0;
    uintptr_t CULKazariFontMcOff_Draw = 0;
    uintptr_t CULKazariFontMcOff_SetText = 0;
    uintptr_t CULKazariFontMcOff_Update = 0;

    // Sound
    uintptr_t GetSoundMgr = 0;
    uintptr_t SoundCanPlay = 0;
    uintptr_t SoundGetBank = 0;
    uintptr_t SoundSetVol = 0;

    // Game State / Input / Settings
    uintptr_t GetAppCfg = 0;
    uintptr_t IsValkModel = 0;
    uintptr_t GetLang = 0;
    uintptr_t IsPremiumTime = 0;
    uintptr_t IsArsAllowedMode = 0;
    uintptr_t IsOnlineStandard = 0;
    uintptr_t IsOptionFlagOn = 0;
    uintptr_t IsFxLFxRPressed = 0;
    uintptr_t GetInputState = 0;
    uintptr_t IsButtonTrig = 0;
    uintptr_t IsOptionChordTrig = 0;
    uintptr_t GetSaveBlock = 0;
    uintptr_t GetSaveInt = 0;
    uintptr_t SetSaveInt = 0;
    uintptr_t GetRateStyle = 0;
    uintptr_t IsKonasuteLinkAllowed = 0;
    uintptr_t IsKonasuteLinkMenuAllowed = 0;
    uintptr_t SetHiSpeedFavorite = 0;
    uintptr_t SetTimingVisualOld = 0;
    uintptr_t SetTimingVisualNew = 0;
    uintptr_t SetTimingAudioOld = 0;
    uintptr_t SetTimingAudioNew = 0;
    uintptr_t IsTimingVisualNew = 0;
    uintptr_t IsTimingAudioNew = 0;
    uintptr_t GetSCrit = 0;
    uintptr_t GetScoreStyle = 0;
    uintptr_t SetScoreStyle = 0;
    uintptr_t SetHeadphoneVol = 0;
    uintptr_t GetSubmoniProcess = 0;
    uintptr_t SubmoniSetState = 0;
    uintptr_t IsTimerExpired = 0;
    uintptr_t MusicListClearHelp = 0;
};

struct ResolvedStructOffsets {
    size_t msTimerOffset = 0;
    size_t msLanePreviewOffset = 0;
    size_t ssTimerOffset = 0;
    size_t ssLanePreviewOffset = 0;
    size_t musicListHelpOffset = 0;
    int submoniOptionState = 0;
};

// Optional diagnostic callback used for logging resolver failures.
using ResolverLogFn = void (*)(const char* msg);

// Resolves all required soundvoltex.dll RVAs and struct offsets at runtime using RTTI,
// masked instruction signatures, .pdata bounds, and operand extraction.
bool ResolveAll(uintptr_t svBase, ResolvedRvas& outRva, ResolvedStructOffsets& outStruct, ResolverLogFn logFn = nullptr);

} // namespace kfc7
