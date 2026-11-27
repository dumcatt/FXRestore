#include "kfc7_api.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace kfc7 {

uintptr_t g_svBase = 0;
ResolvedRvas g_rva{};
ResolvedStructOffsets g_struct{};

namespace {

// afp-core ordinals
using FnAfpIsValid        = int(__fastcall*)(int type, int handle);
using FnAfpSetAlpha       = void(__fastcall*)(int handle, float alpha);
using FnAfpPlay           = void(__fastcall*)(int handle, int mode, int loop);
using FnAfpFindChild      = int(__fastcall*)(int handle, const char* name);
using FnAfpNextSibling    = int(__fastcall*)(int handle, int type);
using FnAfpSetPropStr     = void(__fastcall*)(int handle, int prop, const char* val);
using FnAfpSetPropInt     = void(__fastcall*)(int handle, int prop, int val);
using FnAfpGetPropStrInt  = int(__fastcall*)(int handle, int prop, const char* key, int* outVal);
using FnAfpGetPropInt     = int(__fastcall*)(int handle, int prop, int* outVal);
using FnAfpGetPropPtr     = int(__fastcall*)(int handle, int prop, void* outBuf);
using FnAfpSetTexture     = void(__fastcall*)(int handle, void* tex, int zero);

FnAfpIsValid       g_afpIsValid       = nullptr;
FnAfpSetAlpha      g_afpSetAlpha      = nullptr;
FnAfpPlay          g_afpPlay          = nullptr;
FnAfpFindChild     g_afpFindChild     = nullptr;
FnAfpNextSibling   g_afpNextSibling   = nullptr;
FnAfpSetPropStr    g_afpSetPropStr    = nullptr;
FnAfpSetPropInt    g_afpSetPropInt    = nullptr;
FnAfpGetPropStrInt g_afpGetPropStrInt = nullptr;
FnAfpGetPropInt    g_afpGetPropInt    = nullptr;
FnAfpGetPropPtr    g_afpGetPropPtr    = nullptr;
FnAfpSetTexture    g_afpSetTexture    = nullptr;
FnAfpSetTexture    g_afpSetTextureObj = nullptr;

// std::string_view binary layout (16 bytes) passed to CreatePackageRequest
struct GameStringView {
    const char* data;
    size_t len;
};

// CreatePackageRequest output buffer (0x48 bytes)
struct PackageRequest {
    uint8_t raw[0x48];
};

// Direct RVA wrappers
void* DynCast(void* obj, uintptr_t srcTdRva, uintptr_t dstTdRva) {
    if (!obj) return nullptr;
    using Fn = void*(__fastcall*)(void*, uint32_t, void*, void*, uint32_t);
    return Addr<Fn>(g_rva.RTDynamicCast)(
        obj, 0, Addr<void*>(srcTdRva), Addr<void*>(dstTdRva), 0);
}

void* GetPlayerSetting() {
    void* raw = *Addr<void**>(g_rva.g_pPlayerSetting);
    return DynCast(raw, g_rva.TD_BaseGameData, g_rva.TD_PlayerSettingGameData);
}

void* GetPlayerInfo() {
    void* raw = *Addr<void**>(g_rva.g_pPlayerInfo);
    return DynCast(raw, g_rva.TD_BaseGameData, g_rva.TD_PlayerInfoGameData);
}

void* GetSaveBlock(int idx) {
    void* mgrRaw = *Addr<void**>(g_rva.g_pSaveDataMgr);
    void* mgr = DynCast(mgrRaw, g_rva.TD_BaseGameData, g_rva.TD_SaveDataMgr);
    if (!mgr) return nullptr;
    using Fn = void*(__fastcall*)(void*, int, int);
    return Addr<Fn>(g_rva.GetSaveBlock)(mgr, 2, idx);
}

int GetSaveIntVal(int blockIdx, int fieldIdx) {
    using Fn = int(__fastcall*)(int, int);
    return Addr<Fn>(g_rva.GetSaveInt)(blockIdx, fieldIdx);
}

int TimingSubIdx() {
    return IsValkyrieModel() ? 3 : 4;
}

// Local shadow of headphone volume in case game hasn't initialized g_HeadphoneVolInit yet.
int g_cachedHeadphoneVol = 1;

void LogResolverMsg(const char* msg) {
    LogMsg("%s", msg);
}

} // namespace

void LogMsg(const char* fmt, ...) {
    static CRITICAL_SECTION cs{};
    static bool csInit = false;
    if (!csInit) {
        InitializeCriticalSection(&cs);
        csInit = true;
    }
    EnterCriticalSection(&cs);
    FILE* f = nullptr;
    fopen_s(&f, "fxrestore.log", "a");
    if (f) {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        std::fprintf(f, "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
        va_list ap;
        va_start(ap, fmt);
        std::vfprintf(f, fmt, ap);
        va_end(ap);
        std::fputc('\n', f);
        std::fclose(f);
    }
    LeaveCriticalSection(&cs);
}

void GameSharedPtr::Reset() {
    if (ctrl) {
        volatile LONG* refs = reinterpret_cast<volatile LONG*>(ctrl);
        if (InterlockedExchangeAdd(&refs[2], -1) == 1) {
            void** vtbl = *reinterpret_cast<void***>(ctrl);
            using FnDestroy = void(__fastcall*)(void*);
            reinterpret_cast<FnDestroy>(vtbl[0])(ctrl);
            if (InterlockedExchangeAdd(&refs[3], -1) == 1) {
                reinterpret_cast<FnDestroy>(vtbl[1])(ctrl);
            }
        }
    }
    ptr = nullptr;
    ctrl = nullptr;
}

void GameSharedPtr::AssignCopy(const GameSharedPtr& other) {
    if (this == &other) return;
    if (other.ctrl) {
        volatile LONG* refs = reinterpret_cast<volatile LONG*>(other.ctrl);
        InterlockedIncrement(&refs[2]);
    }
    Reset();
    ptr = other.ptr;
    ctrl = other.ctrl;
}

bool InitApi(uintptr_t svBase) {
    g_svBase = svBase;

    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(svBase);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        LogMsg("Invalid DOS signature on soundvoltex.dll");
        return false;
    }
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(svBase + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        LogMsg("Invalid NT64 signature on soundvoltex.dll");
        return false;
    }

    LogMsg("soundvoltex.dll @ 0x%llX (TimeDateStamp=0x%08X, SizeOfImage=0x%X)",
           static_cast<unsigned long long>(svBase),
           nt->FileHeader.TimeDateStamp,
           nt->OptionalHeader.SizeOfImage);

    if (!ResolveAll(svBase, g_rva, g_struct, &LogResolverMsg)) {
        LogMsg("Failed to resolve soundvoltex.dll RVAs/offsets dynamically");
        return false;
    }

    LogMsg("Resolved RVAs/offsets: MS_StateNormal=0x%llX SS_StateNormal=0x%llX msLP=0x%zX mlHelp=0x%zX submoniOpt=%d",
           static_cast<unsigned long long>(g_rva.MusicSelect_StateNormal),
           static_cast<unsigned long long>(g_rva.SkillSelect_StateNormal),
           g_struct.msLanePreviewOffset,
           g_struct.musicListHelpOffset,
           g_struct.submoniOptionState);

    HMODULE afp = GetModuleHandleA("afp-core.dll");
    if (!afp) {
        LogMsg("afp-core.dll not loaded");
        return false;
    }

    auto getOrd = [afp](int ord) -> void* {
        return reinterpret_cast<void*>(GetProcAddress(afp, MAKEINTRESOURCEA(ord)));
    };

    g_afpIsValid       = reinterpret_cast<FnAfpIsValid>(getOrd(22));
    g_afpSetAlpha      = reinterpret_cast<FnAfpSetAlpha>(getOrd(43));
    g_afpPlay          = reinterpret_cast<FnAfpPlay>(getOrd(56));
    g_afpFindChild     = reinterpret_cast<FnAfpFindChild>(getOrd(103));
    g_afpNextSibling   = reinterpret_cast<FnAfpNextSibling>(getOrd(106));
    g_afpSetTexture    = reinterpret_cast<FnAfpSetTexture>(getOrd(111));
    g_afpSetPropStr    = reinterpret_cast<FnAfpSetPropStr>(getOrd(114));
    g_afpSetPropInt    = reinterpret_cast<FnAfpSetPropInt>(getOrd(116));
    g_afpGetPropStrInt = reinterpret_cast<FnAfpGetPropStrInt>(getOrd(115));
    g_afpGetPropInt    = reinterpret_cast<FnAfpGetPropInt>(getOrd(115));
    g_afpGetPropPtr    = reinterpret_cast<FnAfpGetPropPtr>(getOrd(115));
    g_afpSetTextureObj = reinterpret_cast<FnAfpSetTexture>(getOrd(137));

    if (!g_afpIsValid || !g_afpSetAlpha || !g_afpPlay || !g_afpFindChild ||
        !g_afpNextSibling || !g_afpSetTexture || !g_afpSetPropStr ||
        !g_afpSetPropInt || !g_afpGetPropStrInt || !g_afpGetPropPtr ||
        !g_afpSetTextureObj) {
        LogMsg("Failed to resolve afp-core.dll ordinals");
        return false;
    }

    LogMsg("InitApi succeeded: soundvoltex.dll @ 0x%llX", static_cast<unsigned long long>(svBase));
    return true;
}

bool LoadIfsPackage(const char* relPath) {
    if (!relPath) return false;
    GameStringView sv{ relPath, std::strlen(relPath) };
    GameSharedPtr dummyCb{};
    PackageRequest req{};
    std::memset(&req, 0, sizeof(req));

    using FnCreateReq = PackageRequest*(__fastcall*)(
        PackageRequest*, const GameStringView*, int, int, int, GameSharedPtr*, int);
    Addr<FnCreateReq>(g_rva.CreatePackageRequest)(&req, &sv, 6, 0, 0x7fffffff, &dummyCb, 1);

    using FnLoadDir = void*(__fastcall*)(PackageRequest*, bool);
    void* pkg = Addr<FnLoadDir>(g_rva.LoadPackageDirect)(&req, false);

    // Release control block inside PackageRequest (+0x30 / +0x38) and destroy string (+0x00).
    GameSharedPtr reqCb{};
    std::memcpy(&reqCb, req.raw + 0x30, sizeof(GameSharedPtr));
    reqCb.Reset();
    dummyCb.Reset();
    using FnDestroyStr = void(__fastcall*)(void*);
    Addr<FnDestroyStr>(g_rva.StdStringDestroy)(&req);

    return pkg != nullptr;
}

void* GetIfsHandle(const char* relPath) {
    using Fn = void*(__fastcall*)(void*, const char*);
    return Addr<Fn>(g_rva.GetIfsHandle)(Addr<void*>(g_rva.g_ResourceMgr), relPath);
}

bool LoadPngTexture(GameSharedPtr& outTex, const char* path) {
    outTex.Reset();
    if (!path) return false;
    using Fn = GameSharedPtr*(__fastcall*)(GameSharedPtr*, const char*);
    Addr<Fn>(g_rva.LoadPngTexture)(&outTex, path);
    return outTex.ptr != nullptr;
}

void CreateMovieClip(GameSharedPtr& outMc, void* ifsHandle, const char* name, int priority, bool visible, bool play) {
    outMc.Reset();
    if (!ifsHandle || !name) return;
    using Fn = GameSharedPtr*(__fastcall*)(GameSharedPtr*, void*, const char*, int, uint8_t, uint8_t, int, int);
    Addr<Fn>(g_rva.CreateMovieClip)(
        &outMc, ifsHandle, name, priority,
        static_cast<uint8_t>(visible ? 1 : 0),
        static_cast<uint8_t>(play ? 1 : 0),
        1, 0);
}

void* FindChildMC(void* mc, const char* childName) {
    if (!mc || !childName) return nullptr;
    using Fn = void*(__fastcall*)(void*, const char*);
    return Addr<Fn>(g_rva.FindChildMC)(mc, childName);
}

void AttachMC(void* childMc, void* ifsHandle, const char* mcName) {
    if (!childMc || !ifsHandle || !mcName) return;
    using Fn = void(__fastcall*)(void*, void*, const char*);
    Addr<Fn>(g_rva.AttachMC)(childMc, ifsHandle, mcName);
}

void SetChildMcSubClip(void* childMc, const char* subClipName) {
    if (!childMc || !subClipName) return;
    using Fn = bool(__fastcall*)(void*, const char*);
    Addr<Fn>(g_rva.SetChildMcSubClip)(childMc, subClipName);
}

void SetChildMcTextureByName(void* childMc, const char* texName) {
    if (!childMc || !texName) return;
    using Fn = bool(__fastcall*)(void*, const char*);
    Addr<Fn>(g_rva.SetChildMcTextureByName)(childMc, texName);
}

void SetVisible(void* rootMc, bool visible) {
    if (!rootMc) return;
    int rootH = GetMcRootHandle(rootMc);
    if (rootH > 0) {
        AfpSetAlpha(rootH, visible ? 1.0f : 0.0f);
    }
    void** vtbl = *reinterpret_cast<void***>(rootMc);
    if (!vtbl) return;
    using FnSetVis = void(__fastcall*)(void*, uint8_t);
    reinterpret_cast<FnSetVis>(vtbl[0x28 / 8])(rootMc, static_cast<uint8_t>(visible ? 1 : 0));
}

void SetChildMcVisible(void* childMc, bool visible) {
    if (!childMc) return;
    using Fn = void(__fastcall*)(void*, uint8_t);
    Addr<Fn>(g_rva.SetChildMcVisible)(childMc, static_cast<uint8_t>(visible ? 1 : 0));
}

void SetFrame(void* mc, int frame) {
    if (!mc) return;
    using Fn = void(__fastcall*)(void*, int, uint8_t, uint8_t);
    Addr<Fn>(g_rva.SetFrame)(mc, frame, 0, 0);
}

void SetFrameAlt(void* mc, int frame) {
    if (!mc) return;
    using Fn = void(__fastcall*)(void*, int, uint8_t, uint8_t);
    Addr<Fn>(g_rva.SetFrameAlt)(mc, frame, 0, 0);
}

void SetChildVisible(void* mc, const char* childName, bool visible) {
    if (!mc || !childName) return;
    using Fn = void(__fastcall*)(void*, const char*, uint8_t);
    Addr<Fn>(g_rva.SetChildVisible)(mc, childName, static_cast<uint8_t>(visible ? 1 : 0));
}

bool IsFrameLabelPast(void* mc, const char* label, int offsetFrames) {
    if (!mc || !label) return true;
    using Fn = bool(__fastcall*)(void*, const char*, int);
    return Addr<Fn>(g_rva.IsFrameLabelPast)(mc, label, offsetFrames);
}

int GetMcHandle(void* rootMc) {
    if (!rootMc) return -1;
    return *reinterpret_cast<int*>(reinterpret_cast<uint8_t*>(rootMc) + 0x210);
}

int GetMcRootHandle(void* rootMc) {
    if (!rootMc) return -1;
    return *reinterpret_cast<int*>(reinterpret_cast<uint8_t*>(rootMc) + 0x08);
}

int GetChildMcHandle(void* childMc) {
    if (!childMc) return -1;
    return *reinterpret_cast<int*>(reinterpret_cast<uint8_t*>(childMc) + 0x200);
}

bool AfpIsValidMc(int handle) {
    if (handle <= 0) return false;
    return g_afpIsValid(6, handle) >= 0;
}

int AfpFindChild(int handle, const char* name) {
    if (handle < 0 || !name) return -1;
    return g_afpFindChild(handle, name);
}

int AfpNextSibling(int handle, int type) {
    if (handle < 0) return -1;
    return g_afpNextSibling(handle, type);
}

void AfpSetFrameLabel(int handle, const char* label) {
    if (!AfpIsValidMc(handle) || !label) return;
    g_afpSetPropStr(handle, 0xf05, label);
}

void AfpGotoAndPlay(int handle, const char* label) {
    if (!AfpIsValidMc(handle) || !label) return;
    g_afpSetPropStr(handle, 0xf03, label);
}

void AfpGotoAndPlayLoop(int handle, const char* label) {
    if (!AfpIsValidMc(handle) || !label) return;
    g_afpSetPropStr(handle, 0xf09, label);
}

void AfpResetPlay(int handle) {
    if (!AfpIsValidMc(handle)) return;
    g_afpSetPropStr(handle, 0xf08, nullptr);
}

void AfpSetVisible(int handle, bool visible) {
    if (handle < 0) return;
    g_afpSetPropInt(handle, 0x1007, visible ? 1 : 0);
    g_afpSetPropInt(handle, 0x101e, 1);
}

bool AfpGetLabelFrame(int handle, const char* label, int* outFrame) {
    if (handle < 0 || !label || !outFrame) return false;
    *outFrame = 0;
    return g_afpGetPropStrInt(handle, 0x1012, label, outFrame) >= 0;
}

bool AfpGetCurrentFrame(int handle, int* outFrame) {
    if (handle < 0 || !outFrame) return false;
    *outFrame = 0;
    return g_afpGetPropInt(handle, 0x1010, outFrame) >= 0;
}

bool AfpGetPos(int handle, float* outX, float* outY) {
    if (handle < 0 || !outX || !outY) return false;
    float buf[4]{};
    if (g_afpGetPropPtr(handle, 0x1008, buf) != 0) return false;
    *outX = buf[0];
    *outY = buf[1];
    return true;
}

bool AfpGetScale(int handle, float* outScale4) {
    if (handle < 0 || !outScale4) return false;
    return g_afpGetPropPtr(handle, 0x100a, outScale4) == 0;
}

void AfpSetAlpha(int handle, float alpha) {
    if (handle <= 0) return;
    g_afpSetAlpha(handle, alpha);
}

void AfpPlay(int handle, int mode, int loop) {
    if (handle <= 0) return;
    g_afpPlay(handle, mode, loop);
}

void AfpSetTextureByPath(void* rootMc, const char* childPath, const GameSharedPtr& tex) {
    if (!rootMc || !childPath || !tex.ptr || !g_afpSetTextureObj) return;
    int rootH = *reinterpret_cast<int*>(reinterpret_cast<uint8_t*>(rootMc) + 8);
    if (rootH < 0) return;
    void* afpTex = reinterpret_cast<uint8_t*>(tex.ptr) + 0x18;
    int childH = AfpFindChild(rootH, childPath);
    while (childH >= 0) {
        g_afpSetTextureObj(childH, afpTex, 0);
        childH = AfpNextSibling(childH, 6);
    }
}

void InitKazariFont(KazariFontBuffer& buf, void* parentMc, const char* targetName, int depth) {
    std::memset(buf.raw, 0, sizeof(buf.raw));
    using FnCtor = void*(__fastcall*)(void*);
    Addr<FnCtor>(g_rva.CULKazariFontMcOff_ctor)(buf.raw);

    // Install CULKazariFontMcOff vtable
    *reinterpret_cast<uintptr_t*>(buf.raw) = g_svBase + g_rva.VT_CULKazariFontMcOff;

    using FnGetFont = void*(__fastcall*)(void*);
    void* font = Addr<FnGetFont>(g_rva.GetFont)(Addr<void*>(g_rva.g_FontMgr));

    *reinterpret_cast<void**>(buf.raw + 0xf8) = font;
    *reinterpret_cast<int32_t*>(buf.raw + 0x24) = depth;
    *reinterpret_cast<uint64_t*>(buf.raw + 0x08) = 0;
    *reinterpret_cast<float*>(buf.raw + 0x28) = 1.0f;
    *reinterpret_cast<float*>(buf.raw + 0x2c) = 1.0f;
    *reinterpret_cast<float*>(buf.raw + 0x30) = 1.0f;
    *reinterpret_cast<float*>(buf.raw + 0x34) = 1.0f;
    *reinterpret_cast<uint8_t*>(buf.raw + 0x51c) = 0;
    *reinterpret_cast<uint64_t*>(buf.raw + 0x524) = 0;
    *reinterpret_cast<uint64_t*>(buf.raw + 0x52c) = 0;
    *reinterpret_cast<void**>(buf.raw + 0x68) = parentMc;
    if (targetName) {
        strncpy_s(reinterpret_cast<char*>(buf.raw + 0x78), 0x80, targetName, 0x7f);
    }
    *reinterpret_cast<uint8_t*>(buf.raw + 0x100) = 0;
    *reinterpret_cast<uint64_t*>(buf.raw + 0x10) = 0;
    *reinterpret_cast<float*>(buf.raw + 0x14) = -5.0f; // matches KFC6 0x21da66: 0xc0a00000
}

void SetKazariText(KazariFontBuffer& buf, const char* text) {
    if (!text) return;
    using Fn = void(__fastcall*)(void*, const char*);
    Addr<Fn>(g_rva.CULKazariFontMcOff_SetText)(buf.raw, text);
}

bool UpdateKazariFont(KazariFontBuffer& buf) {
    using Fn = bool(__fastcall*)(void*);
    return Addr<Fn>(g_rva.CULKazariFontMcOff_Update)(buf.raw);
}

void DrawKazariFont(KazariFontBuffer& buf) {
    using Fn = void(__fastcall*)(void*);
    Addr<Fn>(g_rva.CULKazariFontMcOff_Draw)(buf.raw);
}

void PlaySE(int bank, int seId) {
    using FnGetMgr = void*(__fastcall*)();
    Addr<FnGetMgr>(g_rva.GetSoundMgr)();
    using FnCanPlay = bool(__fastcall*)(int, int);
    if (!Addr<FnCanPlay>(g_rva.SoundCanPlay)(bank, seId)) return;

    struct VecSpan { GameSharedPtr* begin; GameSharedPtr* end; };
    using FnGetBank = VecSpan*(__fastcall*)(int);
    VecSpan* span = Addr<FnGetBank>(g_rva.SoundGetBank)(bank);
    if (!span || !span->begin) return;
    size_t count = static_cast<size_t>(span->end - span->begin);
    if (static_cast<size_t>(seId) >= count) return;
    void* seObj = span->begin[seId].ptr;
    if (!seObj) return;
    void** vtbl = *reinterpret_cast<void***>(seObj);
    using FnPlay = void(__fastcall*)(void*, int);
    reinterpret_cast<FnPlay>(vtbl[2])(seObj, 0);
}

void SetSystemVoiceMuted(bool muted) {
    using FnGetMgr = void*(__fastcall*)();
    void* mgr = Addr<FnGetMgr>(g_rva.GetSoundMgr)();
    if (!mgr) return;
    // Tree at [mgr + 0x90] (rb-tree of voice channels, matches KFC6 0x1cecb0/0x1ced40).
    struct RbNode {
        RbNode* left;
        RbNode* parent;
        RbNode* right;
        uint8_t color;
        uint8_t isNil;
        uint16_t pad;
        int channelId;
    };
    RbNode* head = *reinterpret_cast<RbNode**>(reinterpret_cast<uint8_t*>(mgr) + 0x90);
    if (!head) return;
    RbNode* cur = head->left;
    int vol = muted ? 0x7f : 0;
    using FnSetVol = void(__fastcall*)(void*, int, int);
    auto fnSetVol = Addr<FnSetVol>(g_rva.SoundSetVol);
    int safety = 0;
    while (cur && cur != head && !cur->isNil && safety++ < 256) {
        fnSetVol(mgr, cur->channelId, vol);
        if (!cur->right->isNil) {
            cur = cur->right;
            while (!cur->left->isNil) cur = cur->left;
        } else {
            RbNode* p = cur->parent;
            while (!p->isNil && cur == p->right) {
                cur = p;
                p = p->parent;
            }
            cur = p;
        }
    }
}

bool IsFxLFxRPressed() {
    using Fn = bool(__fastcall*)();
    return Addr<Fn>(g_rva.IsFxLFxRPressed)();
}

bool IsButtonTrig(int btnId) {
    using Fn = bool(__fastcall*)(int);
    return Addr<Fn>(g_rva.IsButtonTrig)(btnId);
}

bool IsOptionChordTrig(int btnId) {
    using Fn = bool(__fastcall*)(int);
    return Addr<Fn>(g_rva.IsOptionChordTrig)(btnId);
}

int GetTurntableDelta() {
    using Fn = uint8_t*(__fastcall*)();
    uint8_t* inp = Addr<Fn>(g_rva.GetInputState)();
    if (!inp) return 0;
    return *reinterpret_cast<int32_t*>(inp + 0x190);
}

int GetValueDelta(int stepMode) {
    using Fn = uint8_t*(__fastcall*)();
    uint8_t* inp = Addr<Fn>(g_rva.GetInputState)();
    if (!inp) return 0;
    if (stepMode == 0) return *reinterpret_cast<int32_t*>(inp + 0x328);
    if (stepMode == 1) return *reinterpret_cast<int32_t*>(inp + 0x3b0);
    if (stepMode == 2) return *reinterpret_cast<int32_t*>(inp + 0x438);
    return 0;
}

bool IsValkyrieModel() {
    using FnCfg = void*(__fastcall*)();
    void* cfg = Addr<FnCfg>(g_rva.GetAppCfg)();
    using FnValk = bool(__fastcall*)(void*);
    return cfg && Addr<FnValk>(g_rva.IsValkModel)(cfg);
}

uint32_t GetGameMode() {
    return *Addr<uint32_t*>(g_rva.g_GameMode);
}

uint32_t GetSubMode() {
    return *Addr<uint32_t*>(g_rva.g_SubMode);
}

int GetLangIndex() {
    using Fn = int(__fastcall*)();
    return Addr<Fn>(g_rva.GetLang)();
}

const char* GetLangCode() {
    int lang = GetLangIndex();
    if (lang == 1) return "ko";
    if (lang >= 2 && lang <= 4) return "en";
    return "ja";
}

bool IsPremiumTime() {
    using Fn = bool(__fastcall*)();
    return Addr<Fn>(g_rva.IsPremiumTime)();
}

bool IsOnlineStandard() {
    using Fn = bool(__fastcall*)();
    return Addr<Fn>(g_rva.IsOnlineStandard)();
}

bool IsSCriticalMenuAllowed() {
    if (!IsPremiumTime()) return false;
    if (IsOnlineStandard()) return false;
    uint8_t* pi = static_cast<uint8_t*>(GetPlayerInfo());
    if (!pi) return false;
    return *reinterpret_cast<int32_t*>(pi + 0xf0) == 0;
}

bool IsArsAllowed() {
    using Fn = bool(__fastcall*)(int);
    uint32_t gameMode = GetGameMode();
    return Addr<Fn>(g_rva.IsArsAllowedMode)(static_cast<int>(gameMode));
}

bool IsKonasuteLinkAllowed() {
    using Fn = bool(__fastcall*)();
    return Addr<Fn>(g_rva.IsKonasuteLinkAllowed)();
}

bool IsKonasuteLinkMenuAllowed() {
    using Fn = bool(__fastcall*)();
    return Addr<Fn>(g_rva.IsKonasuteLinkMenuAllowed)();
}

bool IsOptionFlag26() {
    void* pi = GetPlayerInfo();
    if (!pi) return false;
    uint32_t val = *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(pi) + 0xcc);
    if (val != 1 && val != 3) return false;
    using Fn = bool(__fastcall*)(void*, int, int);
    return Addr<Fn>(g_rva.IsOptionFlagOn)(reinterpret_cast<uint8_t*>(pi) + 8, 0x1a, 0);
}

bool IsTimerExpired(void* timerObj) {
    if (!timerObj) return false;
    using Fn = bool(__fastcall*)(void*);
    return Addr<Fn>(g_rva.IsTimerExpired)(timerObj);
}

void ClearMusicListHelp(void* musicList) {
    if (!musicList) return;
    void* helpVec = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(musicList) + g_struct.musicListHelpOffset);
    if (!helpVec) return;
    *reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(helpVec) + 0x40) = 0;
    using Fn = void(__fastcall*)(void*);
    Addr<Fn>(g_rva.MusicListClearHelp)(helpVec);
}

void NotifySubmoniOptionState(int state) {
    using FnGet = void*(__fastcall*)();
    void* sub = Addr<FnGet>(g_rva.GetSubmoniProcess)();
    if (!sub) return;
    using FnSet = void(__fastcall*)(void*, int);
    Addr<FnSet>(g_rva.SubmoniSetState)(sub, state);
}

bool IsSubmoniSettingPageOpen() {
    using FnGet = void*(__fastcall*)();
    void* sub = Addr<FnGet>(g_rva.GetSubmoniProcess)();
    if (!sub) return false;
    void* page = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(sub) + 0x100);
    if (!page) return false;
    void** vtbl = *reinterpret_cast<void***>(page);
    using FnIsOpen = bool(__fastcall*)(void*);
    return reinterpret_cast<FnIsOpen>(vtbl[5])(page);
}

bool IsLanePreviewActive(void* lanePreview) {
    if (!lanePreview) return false;
    void** vtbl = *reinterpret_cast<void***>(lanePreview);
    if (!vtbl) return false;
    using Fn = bool(__fastcall*)(void*);
    return reinterpret_cast<Fn>(vtbl[1])(lanePreview);
}

void OpenLanePreview(void* lanePreview) {
    if (!lanePreview) return;
    void** vtbl = *reinterpret_cast<void***>(lanePreview);
    if (!vtbl) return;
    using Fn = void(__fastcall*)(void*);
    reinterpret_cast<Fn>(vtbl[2])(lanePreview);
}

int GetHeadphoneVol() {
    uint32_t initFlag = *Addr<uint32_t*>(g_rva.g_HeadphoneVolInit);
    if (initFlag & 1) {
        int v = *Addr<int32_t*>(g_rva.g_HeadphoneVol);
        if (v >= 1 && v <= 10) return v;
    }
    return g_cachedHeadphoneVol;
}

void SetHeadphoneVol(int vol) {
    if (vol < 1) vol = 1;
    if (vol > 10) vol = 10;
    g_cachedHeadphoneVol = vol;
    using Fn = void(__fastcall*)(int);
    Addr<Fn>(g_rva.SetHeadphoneVol)(vol);
}

bool IsTimingVisualNew() {
    using Fn = bool(__fastcall*)();
    return Addr<Fn>(g_rva.IsTimingVisualNew)();
}

bool IsTimingAudioNew() {
    using Fn = bool(__fastcall*)();
    return Addr<Fn>(g_rva.IsTimingAudioNew)();
}

int GetRateStyleEffective() {
    using Fn = int(__fastcall*)();
    int r = Addr<Fn>(g_rva.GetRateStyle)();
    if (r == 2 && (!IsPremiumTime() || GetOptionValue(16) != 0)) {
        r = 1;
    }
    return r;
}

int GetHiSpeedFavorite() {
    return GetSaveIntVal(TimingSubIdx(), 2);
}

void ToggleHiSpeedFavorite(int curHiSpeed) {
    int fav = GetHiSpeedFavorite();
    int next = (fav != 0 && fav == curHiSpeed) ? 0 : curHiSpeed;
    using FnSet = void(__fastcall*)(int);
    Addr<FnSet>(g_rva.SetHiSpeedFavorite)(next);
}

int GetSavedCursorPanelId() {
    uint8_t* blk = static_cast<uint8_t*>(GetSaveBlock(1));
    if (!blk) return 2;
    return *reinterpret_cast<int32_t*>(blk + 0x124);
}

void SetSavedCursorPanelId(int panelId) {
    uint8_t* blk = static_cast<uint8_t*>(GetSaveBlock(1));
    if (!blk) return;
    *reinterpret_cast<int32_t*>(blk + 0x124) = panelId;
}

int GetOptionValue(int optId) {
    static const int kEarlyLateStyleInv[3] = {1, 0, 2};
    static const int kMsStyleInv[4]        = {2, 1, 0, 3};
    static const int kPremChallengeMap[4]  = {0, 6, 5, 4};
    static const int kEarlyLatePosInv[5]   = {2, 1, 0, 4, 3};

    uint8_t* ps = static_cast<uint8_t*>(GetPlayerSetting());
    uint8_t* sb1 = static_cast<uint8_t*>(GetSaveBlock(1));

    switch (optId) {
    case 0: { // rate_style
        using Fn = int(__fastcall*)();
        return Addr<Fn>(g_rva.GetRateStyle)();
    }
    case 1: // headphone_volume
        return GetHeadphoneVol();
    case 2: { // lane_speed (x100: 50..1000)
        using FnGet = void*(__fastcall*)();
        void* sub = Addr<FnGet>(g_rva.GetSubmoniProcess)();
        if (sub) {
            void* page = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(sub) + 0x100);
            if (page) {
                void** vtbl = *reinterpret_cast<void***>(page);
                using FnSpeed = int(__fastcall*)(void*);
                return reinterpret_cast<FnSpeed>(vtbl[1])(page);
            }
        }
        return 100;
    }
    case 3: { // timing_sound
        if (IsTimingAudioNew()) {
            return GetSaveIntVal(TimingSubIdx(), 7);
        }
        return GetSaveIntVal(TimingSubIdx(), 4);
    }
    case 4: { // timing_graphs
        if (IsTimingVisualNew()) {
            return GetSaveIntVal(TimingSubIdx(), 6);
        }
        return GetSaveIntVal(TimingSubIdx(), 3) / 2500;
    }
    case 5: { // early_late_style
        int raw = sb1 ? *reinterpret_cast<int32_t*>(sb1 + 0xf0) : 0;
        if (raw >= 0 && raw < 3) return kEarlyLateStyleInv[raw];
        return 0;
    }
    case 6: { // ms_style
        int raw = sb1 ? *reinterpret_cast<int32_t*>(sb1 + 0xf4) : 0;
        if (raw >= 0 && raw < 4) return kMsStyleInv[raw];
        return 0;
    }
    case 7: { // early_late_position
        int raw = ps ? *reinterpret_cast<int32_t*>(ps + 0x1c) : 0;
        for (int i = 0; i < 5; ++i) {
            if (kEarlyLatePosInv[i] == raw) return i;
        }
        return 0;
    }
    case 8: // lane_preview
        return 0;
    case 9: // system_voice (0=on, 1=off in panel)
        return (GetSaveIntVal(1, 0x43) == 1) ? 1 : 0;
    case 10: // link_konasute (0=on, 1=off in panel)
        return IsKonasuteLinkAllowed() ? 0 : 1;
    case 11: // valkyrie_effect (0=on, 1=off in panel)
        return (GetSaveIntVal(1, 0x41) == 1) ? 1 : 0;
    case 12: // line_color_left
        return ps ? *reinterpret_cast<int32_t*>(ps + 0x24) : 0;
    case 13: // line_color_right
        return ps ? *reinterpret_cast<int32_t*>(ps + 0x28) : 0;
    case 14: // random_mirror
        return ps ? *reinterpret_cast<int32_t*>(ps + 0x18) : 0;
    case 15: { // premium_challenge
        int raw = sb1 ? *reinterpret_cast<int32_t*>(sb1 + 0xe4) : 0;
        for (int i = 0; i < 4; ++i) {
            if (kPremChallengeMap[i] == raw) return i;
        }
        return 0;
    }
    case 16: { // s_critical (0=on, 1=off in panel)
        using Fn = bool(__fastcall*)();
        return Addr<Fn>(g_rva.GetSCrit)() ? 0 : 1;
    }
    case 17: { // early_late_color
        int raw = sb1 ? *reinterpret_cast<int32_t*>(sb1 + 0x14c) : 2;
        if (raw == 0) raw = 2;
        return (raw != 2) ? 1 : 0;
    }
    case 18: // bg
        return sb1 ? *reinterpret_cast<int32_t*>(sb1 + 0x154) : 0;
    case 19: { // rank (0=on, 1=off in panel)
        int raw = sb1 ? *reinterpret_cast<int32_t*>(sb1 + 0x164) : 0;
        int disp = (raw > 0) ? (raw - 1) : raw;
        return (disp != 0) ? 0 : 1;
    }
    case 20: { // score_style
        using Fn = int(__fastcall*)();
        return Addr<Fn>(g_rva.GetScoreStyle)();
    }
    case 21: // target
        return GetSaveIntVal(1, 0x67);
    case 22: // rate_style_ars (stored 1=normal, 2=ARS; panel 0=normal, 1=ARS)
        return (ps && *reinterpret_cast<int32_t*>(ps + 0x14) != 1) ? 1 : 0;
    default:
        return 0;
    }
}

void SetOptionValue(int optId, int value) {
    static const int kEarlyLateStyleFwd[4] = {1, 0, 2, 0};
    static const int kMsStyleFwd[4]        = {2, 1, 0, 3};
    static const int kPremChallengeFwd[4]  = {0, 6, 5, 4};
    static const int kEarlyLatePosFwd[5]   = {2, 1, 0, 4, 3};

    uint8_t* ps = static_cast<uint8_t*>(GetPlayerSetting());
    uint8_t* sb1 = static_cast<uint8_t*>(GetSaveBlock(1));

    switch (optId) {
    case 0: // rate_style -> PlayerSettingGameData + 0x10
        if (ps) *reinterpret_cast<int32_t*>(ps + 0x10) = value;
        break;
    case 1: // headphone_volume
        SetHeadphoneVol(value);
        PlaySE(10, 7);
        break;
    case 2: { // lane_speed
        using FnGet = void*(__fastcall*)();
        void* sub = Addr<FnGet>(g_rva.GetSubmoniProcess)();
        if (sub) {
            void* page = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(sub) + 0x100);
            if (page) {
                void** vtbl = *reinterpret_cast<void***>(page);
                using FnSetSpeed = void(__fastcall*)(void*, int);
                reinterpret_cast<FnSetSpeed>(vtbl[2])(page, value);
            }
        }
        break;
    }
    case 3: { // timing_sound
        if (IsTimingAudioNew()) {
            using Fn = void(__fastcall*)(int);
            Addr<Fn>(g_rva.SetTimingAudioNew)(value);
        } else {
            using Fn = void(__fastcall*)(int);
            Addr<Fn>(g_rva.SetTimingAudioOld)(value);
        }
        break;
    }
    case 4: { // timing_graphs
        if (IsTimingVisualNew()) {
            using Fn = void(__fastcall*)(int);
            Addr<Fn>(g_rva.SetTimingVisualNew)(value);
        } else {
            using Fn = void(__fastcall*)(int);
            Addr<Fn>(g_rva.SetTimingVisualOld)(value * 2500);
        }
        break;
    }
    case 5: { // early_late_style
        if (sb1 && value >= 0 && value < 4) {
            *reinterpret_cast<int32_t*>(sb1 + 0xf0) = kEarlyLateStyleFwd[value];
        }
        break;
    }
    case 6: { // ms_style
        if (sb1 && value >= 0 && value < 4) {
            *reinterpret_cast<int32_t*>(sb1 + 0xf4) = kMsStyleFwd[value];
        }
        break;
    }
    case 7: { // early_late_position
        if (ps && value >= 0 && value < 5) {
            *reinterpret_cast<int32_t*>(ps + 0x1c) = kEarlyLatePosFwd[value];
        }
        break;
    }
    case 8: // lane_preview
        break;
    case 9: { // system_voice (panel 0=on -> stored 2; panel 1=off -> stored 1)
        if (sb1) *reinterpret_cast<int32_t*>(sb1 + 0x11c) = (value != 0) ? 1 : 2;
        SetSystemVoiceMuted(value != 0);
        break;
    }
    case 10: { // link_konasute
        if (sb1) *reinterpret_cast<int32_t*>(sb1 + 0xa8) = (value == 0) ? 0 : 1;
        break;
    }
    case 11: { // valkyrie_effect (panel 0=on -> stored 2; panel 1=off -> stored 1)
        if (sb1) *reinterpret_cast<int32_t*>(sb1 + 0x114) = (value != 0) ? 1 : 2;
        break;
    }
    case 12: // line_color_left
        if (ps) *reinterpret_cast<int32_t*>(ps + 0x24) = value;
        break;
    case 13: // line_color_right
        if (ps) *reinterpret_cast<int32_t*>(ps + 0x28) = value;
        break;
    case 14: // random_mirror
        if (ps) *reinterpret_cast<int32_t*>(ps + 0x18) = value;
        break;
    case 15: { // premium_challenge
        if (sb1 && value >= 0 && value < 4) {
            int mapped = kPremChallengeFwd[value];
            if (mapped - 1 > 2) *reinterpret_cast<int32_t*>(sb1 + 0xe4) = mapped;
        }
        break;
    }
    case 16: { // s_critical (panel 0=on -> SetSCrit(true); panel 1=off -> SetSCrit(false))
        if (sb1) *reinterpret_cast<int32_t*>(sb1 + 0x110) = (value == 0) ? 2 : 1;
        break;
    }
    case 17: { // early_late_color
        if (sb1) {
            int v = (value != 0) ? 1 : 2;
            *reinterpret_cast<int32_t*>(sb1 + 0x14c) = v;
            *reinterpret_cast<int32_t*>(sb1 + 0x150) = v;
        }
        break;
    }
    case 18: // bg
        if (sb1) *reinterpret_cast<int32_t*>(sb1 + 0x154) = value;
        break;
    case 19: { // rank (panel 0=on -> 2, panel 1=off -> 1)
        if (sb1) *reinterpret_cast<int32_t*>(sb1 + 0x164) = (value != 0) ? 1 : 2;
        break;
    }
    case 20: { // score_style
        using Fn = void(__fastcall*)(int);
        Addr<Fn>(g_rva.SetScoreStyle)(value);
        break;
    }
    case 21: // target
        if (sb1) *reinterpret_cast<int32_t*>(sb1 + 0x1ac) = value;
        break;
    case 22: // rate_style_ars
        if (ps) *reinterpret_cast<int32_t*>(ps + 0x14) = (value != 0) ? 2 : 1;
        break;
    default:
        break;
    }
}

} // namespace kfc7
