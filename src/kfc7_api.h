#pragma once
#include "resolver.h"
#include <cstdint>
#include <cstddef>

namespace kfc7 {

extern ResolvedRvas g_rva;
extern ResolvedStructOffsets g_struct;

// MSVC std::shared_ptr binary-compatible handle (uses game's own refcount control block).
struct GameSharedPtr {
    void* ptr = nullptr;
    void* ctrl = nullptr;

    void Reset();
    void AssignCopy(const GameSharedPtr& other);
};

// Embedded CULKazariFontMcOff binary layout (0x540 bytes).
struct KazariFontBuffer {
    uint8_t raw[0x540];
};

extern uintptr_t g_svBase;

void LogMsg(const char* fmt, ...);
bool InitApi(uintptr_t svBase);

template <typename T>
inline T Addr(uintptr_t rvaOff) {
    return reinterpret_cast<T>(g_svBase + rvaOff);
}

// Engine wrappers
bool LoadIfsPackage(const char* relPath);
void* GetIfsHandle(const char* relPath);
bool LoadPngTexture(GameSharedPtr& outTex, const char* path);
void CreateMovieClip(GameSharedPtr& outMc, void* ifsHandle, const char* name, int priority, bool visible, bool play);
void* FindChildMC(void* mc, const char* childName);
void AttachMC(void* childMc, void* ifsHandle, const char* mcName);
void SetChildMcSubClip(void* childMc, const char* subClipName);
void SetChildMcTextureByName(void* childMc, const char* texName);
void SetVisible(void* rootMc, bool visible);
void SetChildMcVisible(void* childMc, bool visible);
void SetFrame(void* mc, int frame);
void SetFrameAlt(void* mc, int frame);
void SetChildVisible(void* mc, const char* childName, bool visible);
bool IsFrameLabelPast(void* mc, const char* label, int offsetFrames);

// Direct afp-core wrappers operating on BM2D::CMovieClip* and BM2D::CChildMovieClip*
int GetMcHandle(void* rootMc);      // rootMc + 0x210
int GetMcRootHandle(void* rootMc);  // rootMc + 0x08
int GetChildMcHandle(void* childMc);// childMc + 0x200
bool AfpIsValidMc(int handle);
int AfpFindChild(int handle, const char* name);
int AfpNextSibling(int handle, int type = 6);
void AfpSetFrameLabel(int handle, const char* label);
void AfpGotoAndPlay(int handle, const char* label);
void AfpGotoAndPlayLoop(int handle, const char* label);
void AfpResetPlay(int handle);
void AfpSetVisible(int handle, bool visible);
bool AfpGetLabelFrame(int handle, const char* label, int* outFrame);
bool AfpGetCurrentFrame(int handle, int* outFrame);
bool AfpGetPos(int handle, float* outX, float* outY);
bool AfpGetScale(int handle, float* outScale4);
void AfpSetAlpha(int handle, float alpha);
void AfpPlay(int handle, int mode = 1, int loop = 1);
void AfpSetTextureByPath(void* rootMc, const char* childPath, const GameSharedPtr& tex);

// Kazari font wrappers
void InitKazariFont(KazariFontBuffer& buf, void* parentMc, const char* targetName, int depth);
void SetKazariText(KazariFontBuffer& buf, const char* text);
bool UpdateKazariFont(KazariFontBuffer& buf);
void DrawKazariFont(KazariFontBuffer& buf);

// Sound & Input
void PlaySE(int bank, int seId);
void SetSystemVoiceMuted(bool muted);
bool IsFxLFxRPressed();
bool IsButtonTrig(int btnId);
bool IsOptionChordTrig(int btnId);
int GetTurntableDelta();
int GetValueDelta(int stepMode); // 0=normal, 1=fast/fine? Matches KFC6 +0x328/+0x3b0/+0x438

// Game state & Settings
bool IsValkyrieModel();
uint32_t GetGameMode();
uint32_t GetSubMode();
int GetLangIndex(); // 0=ja, 1=en, 2=ko (or 4=en? checked via GetLang)
const char* GetLangCode();
bool IsPremiumTime();
bool IsOnlineStandard();
bool IsSCriticalMenuAllowed();
bool IsArsAllowed();
bool IsKonasuteLinkAllowed();
bool IsKonasuteLinkMenuAllowed();
bool IsOptionFlag26();
bool IsTimerExpired(void* timerObj);
void ClearMusicListHelp(void* musicList);
void NotifySubmoniOptionState(int state);
bool IsSubmoniSettingPageOpen();
bool IsLanePreviewActive(void* lanePreview);
void OpenLanePreview(void* lanePreview);

// All 23 Option IDs
int GetOptionValue(int optId);
void SetOptionValue(int optId, int value);
int GetSavedCursorPanelId();
void SetSavedCursorPanelId(int panelId);
int GetHiSpeedFavorite();
void ToggleHiSpeedFavorite(int curHiSpeed);
int GetHeadphoneVol();
void SetHeadphoneVol(int vol);
bool IsTimingVisualNew();
bool IsTimingAudioNew();
int GetRateStyleEffective();

} // namespace kfc7
