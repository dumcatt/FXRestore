#include "../src/resolver.h"
#include <windows.h>
#include <cstdio>

namespace {

void PrintLog(const char* msg) {
    std::printf("  [LOG] %s\n", msg);
}

int CheckEq(const char* name, uintptr_t got, uintptr_t expected, int& failures) {
    if (got != expected) {
        std::printf("  MISMATCH %-32s: got 0x%llX, expected 0x%llX\n",
                    name, static_cast<unsigned long long>(got), static_cast<unsigned long long>(expected));
        ++failures;
        return 0;
    }
    return 1;
}

bool TestBinary(const char* label, const char* dllPath, uint32_t expectedTimestamp,
                const kfc7::ResolvedRvas* expectedRva, const kfc7::ResolvedStructOffsets& expectedSt) {
    std::printf("\n=== Testing %s (%s) ===\n", label, dllPath);
    HMODULE mod = LoadLibraryExA(dllPath, nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (!mod) {
        std::printf("  FAILED to LoadLibraryExA (err=%lu)\n", GetLastError());
        return false;
    }

    uintptr_t base = reinterpret_cast<uintptr_t>(mod);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    std::printf("  TimeDateStamp=0x%08X (expected 0x%08X), SizeOfImage=0x%X\n",
                nt->FileHeader.TimeDateStamp, expectedTimestamp, nt->OptionalHeader.SizeOfImage);

    kfc7::ResolvedRvas rva{};
    kfc7::ResolvedStructOffsets st{};
    bool ok = kfc7::ResolveAll(base, rva, st, &PrintLog);
    std::printf("  ResolveAll -> %s\n", ok ? "OK" : "FAILED");

    int failures = ok ? 0 : 1;
    CheckEq("st.msTimerOffset", st.msTimerOffset, expectedSt.msTimerOffset, failures);
    CheckEq("st.msLanePreviewOffset", st.msLanePreviewOffset, expectedSt.msLanePreviewOffset, failures);
    CheckEq("st.ssTimerOffset", st.ssTimerOffset, expectedSt.ssTimerOffset, failures);
    CheckEq("st.ssLanePreviewOffset", st.ssLanePreviewOffset, expectedSt.ssLanePreviewOffset, failures);
    CheckEq("st.musicListHelpOffset", st.musicListHelpOffset, expectedSt.musicListHelpOffset, failures);
    CheckEq("st.submoniOptionState", static_cast<uintptr_t>(st.submoniOptionState), static_cast<uintptr_t>(expectedSt.submoniOptionState), failures);

    if (expectedRva) {
        const auto& e = *expectedRva;
        CheckEq("MusicSelect_LoadMain", rva.MusicSelect_LoadMain, e.MusicSelect_LoadMain, failures);
        CheckEq("MusicSelect_CreateComponents", rva.MusicSelect_CreateComponents, e.MusicSelect_CreateComponents, failures);
        CheckEq("MusicSelect_Release", rva.MusicSelect_Release, e.MusicSelect_Release, failures);
        CheckEq("MusicSelect_Update", rva.MusicSelect_Update, e.MusicSelect_Update, failures);
        CheckEq("MusicSelect_Draw", rva.MusicSelect_Draw, e.MusicSelect_Draw, failures);
        CheckEq("MusicSelect_StateNormal", rva.MusicSelect_StateNormal, e.MusicSelect_StateNormal, failures);
        CheckEq("MusicSelect_UpdateLeds", rva.MusicSelect_UpdateLeds, e.MusicSelect_UpdateLeds, failures);
        CheckEq("MusicSelect_LanePreviewCanOpen", rva.MusicSelect_LanePreviewCanOpen, e.MusicSelect_LanePreviewCanOpen, failures);

        CheckEq("SkillSelect_LoadMain", rva.SkillSelect_LoadMain, e.SkillSelect_LoadMain, failures);
        CheckEq("SkillSelect_CreateComponents", rva.SkillSelect_CreateComponents, e.SkillSelect_CreateComponents, failures);
        CheckEq("SkillSelect_Release", rva.SkillSelect_Release, e.SkillSelect_Release, failures);
        CheckEq("SkillSelect_Update", rva.SkillSelect_Update, e.SkillSelect_Update, failures);
        CheckEq("SkillSelect_Draw", rva.SkillSelect_Draw, e.SkillSelect_Draw, failures);
        CheckEq("SkillSelect_StateNormal", rva.SkillSelect_StateNormal, e.SkillSelect_StateNormal, failures);
        CheckEq("SkillSelect_LanePreviewCanOpen", rva.SkillSelect_LanePreviewCanOpen, e.SkillSelect_LanePreviewCanOpen, failures);

        CheckEq("RTDynamicCast", rva.RTDynamicCast, e.RTDynamicCast, failures);
        CheckEq("StdStringDestroy", rva.StdStringDestroy, e.StdStringDestroy, failures);
        CheckEq("TD_BaseGameData", rva.TD_BaseGameData, e.TD_BaseGameData, failures);
        CheckEq("TD_PlayerSettingGameData", rva.TD_PlayerSettingGameData, e.TD_PlayerSettingGameData, failures);
        CheckEq("TD_SaveDataMgr", rva.TD_SaveDataMgr, e.TD_SaveDataMgr, failures);
        CheckEq("TD_PlayerInfoGameData", rva.TD_PlayerInfoGameData, e.TD_PlayerInfoGameData, failures);
        CheckEq("VT_CULKazariFontMcOff", rva.VT_CULKazariFontMcOff, e.VT_CULKazariFontMcOff, failures);

        CheckEq("g_FontMgr", rva.g_FontMgr, e.g_FontMgr, failures);
        CheckEq("g_pPlayerInfo", rva.g_pPlayerInfo, e.g_pPlayerInfo, failures);
        CheckEq("g_pPlayerSetting", rva.g_pPlayerSetting, e.g_pPlayerSetting, failures);
        CheckEq("g_pSaveDataMgr", rva.g_pSaveDataMgr, e.g_pSaveDataMgr, failures);
        CheckEq("g_GameMode", rva.g_GameMode, e.g_GameMode, failures);
        CheckEq("g_SubMode", rva.g_SubMode, e.g_SubMode, failures);
        CheckEq("g_LanePreviewBlockFlag", rva.g_LanePreviewBlockFlag, e.g_LanePreviewBlockFlag, failures);
        CheckEq("g_ResourceMgr", rva.g_ResourceMgr, e.g_ResourceMgr, failures);
        CheckEq("g_bFxLHeld", rva.g_bFxLHeld, e.g_bFxLHeld, failures);
        CheckEq("g_bFxRHeld", rva.g_bFxRHeld, e.g_bFxRHeld, failures);
        CheckEq("g_HeadphoneVolInit", rva.g_HeadphoneVolInit, e.g_HeadphoneVolInit, failures);
        CheckEq("g_HeadphoneVol", rva.g_HeadphoneVol, e.g_HeadphoneVol, failures);

        CheckEq("CreatePackageRequest", rva.CreatePackageRequest, e.CreatePackageRequest, failures);
        CheckEq("LoadPackageDirect", rva.LoadPackageDirect, e.LoadPackageDirect, failures);
        CheckEq("GetIfsHandle", rva.GetIfsHandle, e.GetIfsHandle, failures);
        CheckEq("LoadPngTexture", rva.LoadPngTexture, e.LoadPngTexture, failures);
        CheckEq("CreateMovieClip", rva.CreateMovieClip, e.CreateMovieClip, failures);
        CheckEq("FindChildMC", rva.FindChildMC, e.FindChildMC, failures);
        CheckEq("AttachMC", rva.AttachMC, e.AttachMC, failures);
        CheckEq("SetChildMcSubClip", rva.SetChildMcSubClip, e.SetChildMcSubClip, failures);
        CheckEq("SetChildMcTextureByName", rva.SetChildMcTextureByName, e.SetChildMcTextureByName, failures);
        CheckEq("SetChildMcVisible", rva.SetChildMcVisible, e.SetChildMcVisible, failures);
        CheckEq("SetFrame", rva.SetFrame, e.SetFrame, failures);
        CheckEq("SetFrameAlt", rva.SetFrameAlt, e.SetFrameAlt, failures);
        CheckEq("SetChildVisible", rva.SetChildVisible, e.SetChildVisible, failures);
        CheckEq("IsFrameLabelPast", rva.IsFrameLabelPast, e.IsFrameLabelPast, failures);
        CheckEq("GetFont", rva.GetFont, e.GetFont, failures);
        CheckEq("CULKazariFontMcOff_ctor", rva.CULKazariFontMcOff_ctor, e.CULKazariFontMcOff_ctor, failures);
        CheckEq("CULKazariFontMcOff_Draw", rva.CULKazariFontMcOff_Draw, e.CULKazariFontMcOff_Draw, failures);
        CheckEq("CULKazariFontMcOff_SetText", rva.CULKazariFontMcOff_SetText, e.CULKazariFontMcOff_SetText, failures);
        CheckEq("CULKazariFontMcOff_Update", rva.CULKazariFontMcOff_Update, e.CULKazariFontMcOff_Update, failures);

        CheckEq("GetSoundMgr", rva.GetSoundMgr, e.GetSoundMgr, failures);
        CheckEq("SoundCanPlay", rva.SoundCanPlay, e.SoundCanPlay, failures);
        CheckEq("SoundGetBank", rva.SoundGetBank, e.SoundGetBank, failures);
        CheckEq("SoundSetVol", rva.SoundSetVol, e.SoundSetVol, failures);

        CheckEq("GetAppCfg", rva.GetAppCfg, e.GetAppCfg, failures);
        CheckEq("IsValkModel", rva.IsValkModel, e.IsValkModel, failures);
        CheckEq("GetLang", rva.GetLang, e.GetLang, failures);
        CheckEq("IsPremiumTime", rva.IsPremiumTime, e.IsPremiumTime, failures);
        CheckEq("IsArsAllowedMode", rva.IsArsAllowedMode, e.IsArsAllowedMode, failures);
        CheckEq("IsOnlineStandard", rva.IsOnlineStandard, e.IsOnlineStandard, failures);
        CheckEq("IsOptionFlagOn", rva.IsOptionFlagOn, e.IsOptionFlagOn, failures);
        CheckEq("IsFxLFxRPressed", rva.IsFxLFxRPressed, e.IsFxLFxRPressed, failures);
        CheckEq("GetInputState", rva.GetInputState, e.GetInputState, failures);
        CheckEq("IsButtonTrig", rva.IsButtonTrig, e.IsButtonTrig, failures);
        CheckEq("IsOptionChordTrig", rva.IsOptionChordTrig, e.IsOptionChordTrig, failures);
        CheckEq("GetSaveBlock", rva.GetSaveBlock, e.GetSaveBlock, failures);
        CheckEq("GetSaveInt", rva.GetSaveInt, e.GetSaveInt, failures);
        CheckEq("SetSaveInt", rva.SetSaveInt, e.SetSaveInt, failures);
        CheckEq("GetRateStyle", rva.GetRateStyle, e.GetRateStyle, failures);
        CheckEq("IsKonasuteLinkAllowed", rva.IsKonasuteLinkAllowed, e.IsKonasuteLinkAllowed, failures);
        CheckEq("IsKonasuteLinkMenuAllowed", rva.IsKonasuteLinkMenuAllowed, e.IsKonasuteLinkMenuAllowed, failures);
        CheckEq("SetHiSpeedFavorite", rva.SetHiSpeedFavorite, e.SetHiSpeedFavorite, failures);
        CheckEq("SetTimingVisualOld", rva.SetTimingVisualOld, e.SetTimingVisualOld, failures);
        CheckEq("SetTimingVisualNew", rva.SetTimingVisualNew, e.SetTimingVisualNew, failures);
        CheckEq("SetTimingAudioOld", rva.SetTimingAudioOld, e.SetTimingAudioOld, failures);
        CheckEq("SetTimingAudioNew", rva.SetTimingAudioNew, e.SetTimingAudioNew, failures);
        CheckEq("IsTimingVisualNew", rva.IsTimingVisualNew, e.IsTimingVisualNew, failures);
        CheckEq("IsTimingAudioNew", rva.IsTimingAudioNew, e.IsTimingAudioNew, failures);
        CheckEq("GetSCrit", rva.GetSCrit, e.GetSCrit, failures);
        CheckEq("GetScoreStyle", rva.GetScoreStyle, e.GetScoreStyle, failures);
        CheckEq("SetScoreStyle", rva.SetScoreStyle, e.SetScoreStyle, failures);
        CheckEq("SetHeadphoneVol", rva.SetHeadphoneVol, e.SetHeadphoneVol, failures);
        CheckEq("GetSubmoniProcess", rva.GetSubmoniProcess, e.GetSubmoniProcess, failures);
        CheckEq("SubmoniSetState", rva.SubmoniSetState, e.SubmoniSetState, failures);
        CheckEq("IsTimerExpired", rva.IsTimerExpired, e.IsTimerExpired, failures);
        CheckEq("MusicListClearHelp", rva.MusicListClearHelp, e.MusicListClearHelp, failures);
    }

    std::printf("  Summary for %s: MS_LoadMain=0x%llX MS_StateNormal=0x%llX SS_StateNormal=0x%llX msLP=0x%zX mlHelp=0x%zX failures=%d\n",
                label,
                static_cast<unsigned long long>(rva.MusicSelect_LoadMain),
                static_cast<unsigned long long>(rva.MusicSelect_StateNormal),
                static_cast<unsigned long long>(rva.SkillSelect_StateNormal),
                st.msLanePreviewOffset,
                st.musicListHelpOffset,
                failures);

    FreeLibrary(mod);
    return failures == 0;
}

} // namespace

int main() {
    kfc7::ResolvedRvas origExpected{};
    origExpected.MusicSelect_LoadMain = 0x4910d0;
    origExpected.MusicSelect_CreateComponents = 0x4915d0;
    origExpected.MusicSelect_Release = 0x492ec0;
    origExpected.MusicSelect_Update = 0x493330;
    origExpected.MusicSelect_Draw = 0x493e20;
    origExpected.MusicSelect_StateNormal = 0x4955a0;
    origExpected.MusicSelect_UpdateLeds = 0x49cc80;
    origExpected.MusicSelect_LanePreviewCanOpen = 0x49e510;
    origExpected.SkillSelect_LoadMain = 0x4de630;
    origExpected.SkillSelect_CreateComponents = 0x4de8c0;
    origExpected.SkillSelect_Release = 0x4df230;
    origExpected.SkillSelect_Update = 0x4df3f0;
    origExpected.SkillSelect_Draw = 0x4df610;
    origExpected.SkillSelect_StateNormal = 0x4dfde0;
    origExpected.SkillSelect_LanePreviewCanOpen = 0x4e1390;
    origExpected.RTDynamicCast = 0x772e20;
    origExpected.StdStringDestroy = 0x0b1880;
    origExpected.TD_BaseGameData = 0xab9578;
    origExpected.TD_PlayerSettingGameData = 0xac8848;
    origExpected.TD_SaveDataMgr = 0xac87c0;
    origExpected.TD_PlayerInfoGameData = 0xac8790;
    origExpected.VT_CULKazariFontMcOff = 0x85e170;
    origExpected.g_FontMgr = 0xaaf300;
    origExpected.g_pPlayerInfo = 0xaf3140;
    origExpected.g_pPlayerSetting = 0xaf3148;
    origExpected.g_pSaveDataMgr = 0xaf3128;
    origExpected.g_GameMode = 0xaf34e8;
    origExpected.g_SubMode = 0xaf34ec;
    origExpected.g_LanePreviewBlockFlag = 0xaa0b40;
    origExpected.g_ResourceMgr = 0xbb72c0;
    origExpected.g_bFxLHeld = 0x11b2d5d;
    origExpected.g_bFxRHeld = 0x11b2d5e;
    origExpected.g_HeadphoneVolInit = 0x11c8490;
    origExpected.g_HeadphoneVol = 0x11c84a0;
    origExpected.CreatePackageRequest = 0x5e5bf0;
    origExpected.LoadPackageDirect = 0x5e5d10;
    origExpected.GetIfsHandle = 0x60f830;
    origExpected.LoadPngTexture = 0x0c8580;
    origExpected.CreateMovieClip = 0x0b63b0;
    origExpected.FindChildMC = 0x605a90;
    origExpected.AttachMC = 0x6040b0;
    origExpected.SetChildMcSubClip = 0x603ff0;
    origExpected.SetChildMcTextureByName = 0x603c10;
    origExpected.SetChildMcVisible = 0x6041a0;
    origExpected.SetFrame = 0x604ee0;
    origExpected.SetFrameAlt = 0x6056e0;
    origExpected.SetChildVisible = 0x605860;
    origExpected.IsFrameLabelPast = 0x605c10;
    origExpected.GetFont = 0x59ee00;
    origExpected.CULKazariFontMcOff_ctor = 0x5a1a00;
    origExpected.CULKazariFontMcOff_Draw = 0x5a1d00;
    origExpected.CULKazariFontMcOff_SetText = 0x5a24a0;
    origExpected.CULKazariFontMcOff_Update = 0x5a24e0;
    origExpected.GetSoundMgr = 0x0b16d0;
    origExpected.SoundCanPlay = 0x5c7170;
    origExpected.SoundGetBank = 0x5c74c0;
    origExpected.SoundSetVol = 0x5c8b30;
    origExpected.GetAppCfg = 0x5dd230;
    origExpected.IsValkModel = 0x1a9630;
    origExpected.GetLang = 0x569780;
    origExpected.IsPremiumTime = 0x56b040;
    origExpected.IsArsAllowedMode = 0x56afd0;
    origExpected.IsOnlineStandard = 0x56b090;
    origExpected.IsOptionFlagOn = 0x566e60;
    origExpected.IsFxLFxRPressed = 0x2226e0;
    origExpected.GetInputState = 0x2229d0;
    origExpected.IsButtonTrig = 0x5b35d0;
    origExpected.IsOptionChordTrig = 0x223280;
    origExpected.GetSaveBlock = 0x2eb520;
    origExpected.GetSaveInt = 0x578d50;
    origExpected.SetSaveInt = 0x578dd0;
    origExpected.GetRateStyle = 0x578b20;
    origExpected.IsKonasuteLinkAllowed = 0x578c00;
    origExpected.IsKonasuteLinkMenuAllowed = 0x578c60;
    origExpected.SetHiSpeedFavorite = 0x5793d0;
    origExpected.SetTimingVisualOld = 0x579560;
    origExpected.SetTimingVisualNew = 0x579650;
    origExpected.SetTimingAudioOld = 0x579740;
    origExpected.SetTimingAudioNew = 0x579820;
    origExpected.IsTimingVisualNew = 0x579910;
    origExpected.IsTimingAudioNew = 0x579940;
    origExpected.GetSCrit = 0x15e410;
    origExpected.GetScoreStyle = 0x15e520;
    origExpected.SetScoreStyle = 0x15e590;
    origExpected.SetHeadphoneVol = 0x224230;
    origExpected.GetSubmoniProcess = 0x4edd80;
    origExpected.SubmoniSetState = 0x4ef0a0;
    origExpected.IsTimerExpired = 0x20d6c0;
    origExpected.MusicListClearHelp = 0x0de300;

    kfc7::ResolvedStructOffsets origSt{ 0x1c0, 0x340, 0x1c8, 0x208, 0x420, 8 };
    kfc7::ResolvedStructOffsets updSt{ 0x1c0, 0x350, 0x1c8, 0x208, 0x428, 9 };

    kfc7::ResolvedRvas updExpected{};
    updExpected.MusicSelect_LoadMain = 0x503240;
    updExpected.MusicSelect_CreateComponents = 0x503740;
    updExpected.MusicSelect_Release = 0x504ed0;
    updExpected.MusicSelect_Update = 0x505410;
    updExpected.MusicSelect_Draw = 0x5060c0;
    updExpected.MusicSelect_StateNormal = 0x5078f0;
    updExpected.MusicSelect_UpdateLeds = 0x50ec80;
    updExpected.MusicSelect_LanePreviewCanOpen = 0x510410;
    updExpected.SkillSelect_LoadMain = 0x54ff40;
    updExpected.SkillSelect_CreateComponents = 0x5501d0;
    updExpected.SkillSelect_Release = 0x550d20;
    updExpected.SkillSelect_Update = 0x550ee0;
    updExpected.SkillSelect_Draw = 0x551100;
    updExpected.SkillSelect_StateNormal = 0x551950;
    updExpected.SkillSelect_LanePreviewCanOpen = 0x552f40;
    updExpected.RTDynamicCast = 0x7f41f0;
    updExpected.StdStringDestroy = 0x0bca80;
    updExpected.TD_BaseGameData = 0xb7c510;
    updExpected.TD_PlayerSettingGameData = 0xb8fea8;
    updExpected.TD_SaveDataMgr = 0xb8fdf0;
    updExpected.TD_PlayerInfoGameData = 0xb8fe78;
    updExpected.VT_CULKazariFontMcOff = 0x8e7fc8;
    updExpected.g_FontMgr = 0xb71890;
    updExpected.g_pPlayerInfo = 0xb8fe78; // Wait: verify actual UPD global RVA
    updExpected.g_pPlayerSetting = 0xbc1138;
    updExpected.g_pSaveDataMgr = 0xbc1118;
    updExpected.g_GameMode = 0xbc14e0;
    updExpected.g_SubMode = 0xbc14d4;
    updExpected.g_LanePreviewBlockFlag = 0xb62ed0;
    updExpected.g_ResourceMgr = 0xc851e0;
    updExpected.g_bFxLHeld = 0x1280d46;
    updExpected.g_bFxRHeld = 0x1280d47;
    updExpected.g_HeadphoneVolInit = 0x1296dd0;
    updExpected.g_HeadphoneVol = 0x1296de0;
    updExpected.CreatePackageRequest = 0x65fe50;
    updExpected.LoadPackageDirect = 0x65ff70;
    updExpected.GetIfsHandle = 0x687e40;
    updExpected.LoadPngTexture = 0x0d3cd0;
    updExpected.CreateMovieClip = 0x0c1ca0;
    updExpected.FindChildMC = 0x67f750;
    updExpected.AttachMC = 0x67da80;
    updExpected.SetChildMcSubClip = 0x67d640;
    updExpected.SetChildMcTextureByName = 0x67d2d0;
    updExpected.SetChildMcVisible = 0x67de40;
    updExpected.SetFrame = 0x67eba0;
    updExpected.SetFrameAlt = 0x67f3a0;
    updExpected.SetChildVisible = 0x67f520;
    updExpected.IsFrameLabelPast = 0x67f8d0;
    updExpected.GetFont = 0x619100;
    updExpected.CULKazariFontMcOff_ctor = 0x61c5c0;
    updExpected.CULKazariFontMcOff_Draw = 0x61c8c0;
    updExpected.CULKazariFontMcOff_SetText = 0x61d050;
    updExpected.CULKazariFontMcOff_Update = 0x61d090;
    updExpected.GetSoundMgr = 0x0bc8e0;
    updExpected.SoundCanPlay = 0x6422c0;
    updExpected.SoundGetBank = 0x642610;
    updExpected.SoundSetVol = 0x643c90;
    updExpected.GetAppCfg = 0x657440;
    updExpected.IsValkModel = 0x1e14a0;
    updExpected.GetLang = 0x5e1700;
    updExpected.IsPremiumTime = 0x5e3090;
    updExpected.IsArsAllowedMode = 0x5e3020;
    updExpected.IsOnlineStandard = 0x5e30e0;
    updExpected.IsOptionFlagOn = 0x5ded90;
    updExpected.IsFxLFxRPressed = 0x275df0;
    updExpected.GetInputState = 0x2761a0;
    updExpected.IsButtonTrig = 0x62e040;
    updExpected.IsOptionChordTrig = 0x276a50;
    updExpected.GetSaveBlock = 0x33e970;
    updExpected.GetSaveInt = 0x5f1410;
    updExpected.SetSaveInt = 0x5f1490;
    updExpected.GetRateStyle = 0x5f1190;
    updExpected.IsKonasuteLinkAllowed = 0x5f1270;
    updExpected.IsKonasuteLinkMenuAllowed = 0x5f12d0;
    updExpected.SetHiSpeedFavorite = 0x5f1a90;
    updExpected.SetTimingVisualOld = 0x5f1c50;
    updExpected.SetTimingVisualNew = 0x5f1d40;
    updExpected.SetTimingAudioOld = 0x5f1e30;
    updExpected.SetTimingAudioNew = 0x5f1f10;
    updExpected.IsTimingVisualNew = 0x5f2000;
    updExpected.IsTimingAudioNew = 0x5f2030;
    updExpected.GetSCrit = 0x195bb0;
    updExpected.GetScoreStyle = 0x195cc0;
    updExpected.SetScoreStyle = 0x195d30;
    updExpected.SetHeadphoneVol = 0x278050;
    updExpected.GetSubmoniProcess = 0x55fbf0;
    updExpected.SubmoniSetState = 0x5612e0;
    updExpected.IsTimerExpired = 0x260370;
    updExpected.MusicListClearHelp = 0x0f1800;

    // Fix exact g_pPlayerInfo from IsKonasuteLinkAllowed (0x5f1274 + 7 + 0x5cfeb5 = 0xbc1130)
    updExpected.g_pPlayerInfo = 0xbc1130;

    bool ok1 = TestBinary("KFC7_orig", R"(I:\FXrestore\KFC7\contents\modules\soundvoltex.dll)", 0x694cd6fa, &origExpected, origSt);
    bool ok2 = TestBinary("KFC7_upd",  R"(I:\FXrestore\Update\modules\soundvoltex.dll)", 0x6adae954, &updExpected, updSt);
    return (ok1 && ok2) ? 0 : 1;
}
