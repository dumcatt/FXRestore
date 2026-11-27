#include "resolver.h"
#include <windows.h>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <vector>

namespace kfc7 {

namespace {

struct PeSection {
    const uint8_t* ptr = nullptr;
    uintptr_t va = 0;
    size_t size = 0;
};

struct PeImageInfo {
    uintptr_t base = 0;
    uintptr_t optBase = 0;
    size_t imageSize = 0;
    PeSection text{};
    PeSection rdata{};
    PeSection data{};
    PeSection pdata{};
};

void EmitLog(ResolverLogFn logFn, const char* msg) {
    if (logFn && msg) logFn(msg);
}

bool ParsePeImage(uintptr_t svBase, PeImageInfo& out) {
    if (!svBase) return false;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(svBase);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(svBase + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    if (nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return false;

    out.base = svBase;
    out.optBase = static_cast<uintptr_t>(nt->OptionalHeader.ImageBase);
    out.imageSize = static_cast<size_t>(nt->OptionalHeader.SizeOfImage);

    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        char name[9]{};
        std::memcpy(name, sec[i].Name, 8);
        const uintptr_t va = static_cast<uintptr_t>(sec[i].VirtualAddress);
        const size_t sz = static_cast<size_t>(
            sec[i].Misc.VirtualSize ? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData);
        PeSection ps{ reinterpret_cast<const uint8_t*>(svBase + va), va, sz };
        if (std::strcmp(name, ".text") == 0) out.text = ps;
        else if (std::strcmp(name, ".rdata") == 0) out.rdata = ps;
        else if (std::strcmp(name, ".data") == 0) out.data = ps;
        else if (std::strcmp(name, ".pdata") == 0) out.pdata = ps;
    }
    return out.text.ptr && out.rdata.ptr && out.data.ptr && out.pdata.ptr;
}

uintptr_t PtrToRva(const PeImageInfo& img, uintptr_t ptrVal) {
    if (ptrVal >= img.base && ptrVal < img.base + img.imageSize) {
        return ptrVal - img.base;
    }
    if (ptrVal >= img.optBase && ptrVal < img.optBase + img.imageSize) {
        return ptrVal - img.optBase;
    }
    return 0;
}

uintptr_t ReadVTableSlot(const PeImageInfo& img, uintptr_t vtRva, size_t slotIdx) {
    if (!vtRva) return 0;
    const uintptr_t ptrVal = *reinterpret_cast<const uintptr_t*>(img.base + vtRva + slotIdx * sizeof(uintptr_t));
    return PtrToRva(img, ptrVal);
}

uintptr_t FindTypeDescriptor(const PeImageInfo& img, const char* mangled) {
    const size_t len = std::strlen(mangled) + 1; // include null terminator
    if (len > img.data.size || img.data.size < 0x10 + len) return 0;
    const uint8_t* buf = img.data.ptr;
    const size_t limit = img.data.size - len;
    for (size_t i = 0x10; i <= limit; ++i) {
        if (buf[i] == static_cast<uint8_t>(mangled[0]) && std::memcmp(buf + i, mangled, len) == 0) {
            return img.data.va + i - 0x10;
        }
    }
    return 0;
}

uintptr_t FindVTableByTD(const PeImageInfo& img, uintptr_t tdRva) {
    if (!tdRva || img.rdata.size < 24) return 0;
    const uint8_t* rd = img.rdata.ptr;
    const uint32_t td32 = static_cast<uint32_t>(tdRva);

    // Search .rdata for MSVC x64 CompleteObjectLocator:
    // +0x00 signature (1), +0x04 offset (0), +0x0C pTypeDescriptor, +0x14 pSelf
    for (size_t i = 0; i + 24 <= img.rdata.size; i += 4) {
        uint32_t sig = 0, off = 0, td = 0, selfRva = 0;
        std::memcpy(&sig, rd + i + 0x00, 4);
        if (sig != 1) continue;
        std::memcpy(&off, rd + i + 0x04, 4);
        std::memcpy(&td, rd + i + 0x0C, 4);
        std::memcpy(&selfRva, rd + i + 0x14, 4);
        const uint32_t colRva = static_cast<uint32_t>(img.rdata.va + i);
        if (off == 0 && td == td32 && selfRva == colRva) {
            const uintptr_t targetLive = img.base + colRva;
            const uintptr_t targetOpt = img.optBase + colRva;
            for (size_t j = 0; j + 8 <= img.rdata.size; j += 8) {
                uintptr_t val = 0;
                std::memcpy(&val, rd + j, sizeof(val));
                if (val == targetLive || val == targetOpt) {
                    return img.rdata.va + j + 8;
                }
            }
        }
    }
    return 0;
}

struct Pattern {
    std::vector<uint8_t> bytes;
    std::vector<uint8_t> mask; // 1 = exact match, 0 = wildcard
    size_t anchorOff = 0;
    size_t anchorLen = 0;
};

int HexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

Pattern CompilePattern(const char* spec) {
    Pattern p{};
    const char* s = spec;
    while (*s) {
        while (*s && std::isspace(static_cast<unsigned char>(*s))) ++s;
        if (!*s) break;
        if (s[0] == '?' && s[1] == '?') {
            p.bytes.push_back(0);
            p.mask.push_back(0);
            s += 2;
        } else {
            int hi = HexVal(s[0]);
            int lo = s[1] ? HexVal(s[1]) : -1;
            if (hi >= 0 && lo >= 0) {
                p.bytes.push_back(static_cast<uint8_t>((hi << 4) | lo));
                p.mask.push_back(1);
            }
            s += (s[1] ? 2 : 1);
        }
    }
    size_t curOff = 0, curLen = 0;
    for (size_t i = 0; i < p.mask.size(); ++i) {
        if (p.mask[i]) {
            if (curLen == 0) curOff = i;
            ++curLen;
            if (curLen > p.anchorLen) {
                p.anchorOff = curOff;
                p.anchorLen = curLen;
            }
        } else {
            curLen = 0;
        }
    }
    return p;
}

std::vector<uintptr_t> ScanRange(const uint8_t* buf, uintptr_t va0, size_t size, const char* spec) {
    std::vector<uintptr_t> hits;
    Pattern p = CompilePattern(spec);
    const size_t plen = p.bytes.size();
    if (plen == 0 || size < plen || p.anchorLen == 0) return hits;

    const uint8_t first = p.bytes[p.anchorOff];
    const uint8_t* anchorBytes = p.bytes.data() + p.anchorOff;
    size_t pos = p.anchorOff;
    const size_t endLimit = size - plen + p.anchorOff;

    while (pos <= endLimit) {
        const void* found = std::memchr(buf + pos, first, endLimit - pos + 1);
        if (!found) break;
        const size_t idx = static_cast<const uint8_t*>(found) - buf;
        const size_t start = idx - p.anchorOff;
        if (std::memcmp(buf + idx, anchorBytes, p.anchorLen) == 0) {
            bool ok = true;
            for (size_t j = 0; j < plen; ++j) {
                if (p.mask[j] && buf[start + j] != p.bytes[j]) {
                    ok = false;
                    break;
                }
            }
            if (ok) hits.push_back(va0 + start);
        }
        pos = idx + 1;
    }
    return hits;
}

uintptr_t ScanTextUnique(const PeImageInfo& img, const char* spec, const char* label, ResolverLogFn logFn) {
    auto hits = ScanRange(img.text.ptr, img.text.va, img.text.size, spec);
    if (hits.size() == 1) return hits[0];
    if (logFn) {
        char buf[192]{};
        std::snprintf(buf, sizeof(buf), "Resolver: %s matched %zu times (expected 1)", label, hits.size());
        logFn(buf);
    }
    return 0;
}

uintptr_t ScanWindowFirst(const PeImageInfo& img, uintptr_t startRva, size_t maxBytes, const char* spec) {
    if (!startRva || startRva < img.text.va) return 0;
    const size_t avail = (img.text.va + img.text.size) - startRva;
    const size_t len = (maxBytes < avail) ? maxBytes : avail;
    auto hits = ScanRange(reinterpret_cast<const uint8_t*>(img.base + startRva), startRva, len, spec);
    return hits.empty() ? 0 : hits[0];
}

uintptr_t DecodeRel32(const PeImageInfo& img, uintptr_t insnRva, size_t dispOff, size_t insnLen) {
    if (!insnRva) return 0;
    int32_t disp = 0;
    std::memcpy(&disp, reinterpret_cast<const void*>(img.base + insnRva + dispOff), sizeof(disp));
    return static_cast<uintptr_t>(static_cast<intptr_t>(insnRva + insnLen) + disp);
}

uint32_t ReadU32(const PeImageInfo& img, uintptr_t rva) {
    uint32_t val = 0;
    std::memcpy(&val, reinterpret_cast<const void*>(img.base + rva), sizeof(val));
    return val;
}

bool FindFunctionRange(const PeImageInfo& img, uintptr_t rvaInFunc, uintptr_t& outBeg, uintptr_t& outEnd) {
    const auto* rt = reinterpret_cast<const IMAGE_RUNTIME_FUNCTION_ENTRY*>(img.pdata.ptr);
    const size_t count = img.pdata.size / sizeof(IMAGE_RUNTIME_FUNCTION_ENTRY);
    const DWORD target = static_cast<DWORD>(rvaInFunc);
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (rt[mid].EndAddress <= target) lo = mid + 1;
        else if (rt[mid].BeginAddress > target) hi = mid;
        else {
            outBeg = rt[mid].BeginAddress;
            outEnd = rt[mid].EndAddress;
            return true;
        }
    }
    return false;
}

uintptr_t FindPrevRealFunctionInPdata(const PeImageInfo& img, uintptr_t funcBeg, size_t nonChainedStepsBack) {
    const auto* rt = reinterpret_cast<const IMAGE_RUNTIME_FUNCTION_ENTRY*>(img.pdata.ptr);
    const size_t count = img.pdata.size / sizeof(IMAGE_RUNTIME_FUNCTION_ENTRY);
    const DWORD target = static_cast<DWORD>(funcBeg);
    size_t idx = 0;
    for (; idx < count; ++idx) {
        if (rt[idx].BeginAddress == target) break;
    }
    if (idx >= count) return 0;

    size_t seen = 0;
    while (idx > 0) {
        --idx;
        const uint8_t unwFlags = (*reinterpret_cast<const uint8_t*>(img.base + rt[idx].UnwindData)) >> 3;
        if (unwFlags & 0x04) continue; // skip UNW_FLAG_CHAININFO shrink-wrap chunks
        ++seen;
        if (seen == nonChainedStepsBack) {
            return rt[idx].BeginAddress;
        }
    }
    return 0;
}

std::vector<uintptr_t> ScanFunc(const PeImageInfo& img, uintptr_t fnRva, const char* spec, size_t maxBytes = 0) {
    uintptr_t beg = 0, end = 0;
    if (!FindFunctionRange(img, fnRva, beg, end)) return {};
    size_t len = end - beg;
    if (maxBytes && maxBytes < len) len = maxBytes;
    return ScanRange(reinterpret_cast<const uint8_t*>(img.base + beg), beg, len, spec);
}

uintptr_t ScanFuncFirst(const PeImageInfo& img, uintptr_t fnRva, const char* spec, size_t maxBytes = 0) {
    auto hits = ScanFunc(img, fnRva, spec, maxBytes);
    return hits.empty() ? 0 : hits[0];
}

bool ContainsCallTo(const PeImageInfo& img, uintptr_t fnRva, uintptr_t targetRva) {
    uintptr_t beg = 0, end = 0;
    if (!FindFunctionRange(img, fnRva, beg, end)) return false;
    const uint8_t* code = reinterpret_cast<const uint8_t*>(img.base + beg);
    const size_t len = end - beg;
    for (size_t i = 0; i + 5 <= len; ++i) {
        if (code[i] == 0xE8 && DecodeRel32(img, beg + i, 1, 5) == targetRva) {
            return true;
        }
    }
    return false;
}

} // namespace

bool ResolveAll(uintptr_t svBase, ResolvedRvas& rva, ResolvedStructOffsets& st, ResolverLogFn logFn) {
    rva = {};
    st = {};

    PeImageInfo img{};
    if (!ParsePeImage(svBase, img)) {
        EmitLog(logFn, "Resolver: failed to parse PE sections on soundvoltex.dll");
        return false;
    }

    // -------------------------------------------------------------------------
    // Layer 1: RTTI TypeDescriptors & VTables
    // -------------------------------------------------------------------------
    rva.TD_BaseGameData          = FindTypeDescriptor(img, ".?AVCBaseGameData@@");
    rva.TD_PlayerSettingGameData = FindTypeDescriptor(img, ".?AVCPlayerSettingGameData@@");
    rva.TD_SaveDataMgr           = FindTypeDescriptor(img, ".?AVCPlayerParamGameData@@");
    rva.TD_PlayerInfoGameData    = FindTypeDescriptor(img, ".?AVCPlayerInfoGameData@@");

    const uintptr_t tdFont = FindTypeDescriptor(img, ".?AVCULKazariFontMcOff@@");
    rva.VT_CULKazariFontMcOff = FindVTableByTD(img, tdFont);
    rva.CULKazariFontMcOff_Update = ReadVTableSlot(img, rva.VT_CULKazariFontMcOff, 0);

    const uintptr_t vtMs = FindVTableByTD(img, FindTypeDescriptor(img, ".?AVCMusicSelectScene@@"));
    rva.MusicSelect_Draw             = ReadVTableSlot(img, vtMs, 16);
    rva.MusicSelect_LoadMain         = ReadVTableSlot(img, vtMs, 22);
    rva.MusicSelect_CreateComponents = ReadVTableSlot(img, vtMs, 24);
    rva.MusicSelect_Update           = ReadVTableSlot(img, vtMs, 25);
    rva.MusicSelect_Release          = ReadVTableSlot(img, vtMs, 26);

    const uintptr_t vtSs = FindVTableByTD(img, FindTypeDescriptor(img, ".?AVCSkillLevelSelectScene@@"));
    rva.SkillSelect_Draw             = ReadVTableSlot(img, vtSs, 16);
    rva.SkillSelect_LoadMain         = ReadVTableSlot(img, vtSs, 22);
    rva.SkillSelect_CreateComponents = ReadVTableSlot(img, vtSs, 24);
    rva.SkillSelect_Update           = ReadVTableSlot(img, vtSs, 25);
    rva.SkillSelect_Release          = ReadVTableSlot(img, vtSs, 26);

    // -------------------------------------------------------------------------
    // Layer 2: Unique masked code signatures
    // -------------------------------------------------------------------------
    rva.MusicSelect_StateNormal = ScanTextUnique(img,
        "48 8B C4 55 41 54 41 55 41 56 41 57 48 8D 68 A1 48 81 EC 90 00 00 00 48 C7 45 ?? FE FF FF FF 48 89 58 10 48 89 70 18 48 89 78 20 0F 29 70 C8 48 8B F9 45 33 E4 44 39 A1 80 01 00 00",
        "MusicSelect_StateNormal", logFn);
    rva.SkillSelect_StateNormal = ScanTextUnique(img,
        "48 8B C4 55 41 54 41 55 41 56 41 57 48 8B EC 48 83 EC ?? 48 C7 45 D8 FE FF FF FF 48 89 58 10 48 89 70 18 48 89 78 20 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 45 F0 4C 8B ?? E8 ?? ?? ?? ?? B9 06 00 00 00",
        "SkillSelect_StateNormal", logFn);
    rva.MusicSelect_UpdateLeds = ScanTextUnique(img,
        "40 57 48 81 EC 90 00 00 00 48 C7 44 24 30 FE FF FF FF 48 89 9C 24 A0 00 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 84 24 80 00 00 00 45 33 C0",
        "MusicSelect_UpdateLeds", logFn);
    rva.MusicSelect_LanePreviewCanOpen = ScanTextUnique(img,
        "48 83 EC 28 83 3D ?? ?? ?? ?? 00 0F 8F ?? ?? ?? ?? 48 8B 41 08 48 8B 88 ?? ?? ?? ?? 80 B9 DD 01 00 00 00",
        "MusicSelect_LanePreviewCanOpen", logFn);
    rva.SkillSelect_LanePreviewCanOpen = ScanTextUnique(img,
        "48 83 EC 28 48 8B 41 08 48 8B 88 ?? ?? ?? ?? 80 B9 DD 01 00 00 00 75 ?? 80 3D ?? ?? ?? ?? 00 75 ?? 83 B9 E4 01 00 00 00",
        "SkillSelect_LanePreviewCanOpen", logFn);

    rva.StdStringDestroy = ScanTextUnique(img,
        "40 53 48 83 EC 20 48 8B 51 18 48 8B D9 48 83 FA 10 72 ??",
        "StdStringDestroy", logFn);
    rva.CreatePackageRequest = ScanTextUnique(img,
        "48 89 4C 24 08 41 56 48 83 EC 30 48 C7 44 24 20 FE FF FF FF 48 89 5C 24 48 48 89 74 24 50 48 89 7C 24 58 41 8B D8 48 8B F9 33 F6 48 89 71 10",
        "CreatePackageRequest", logFn);
    rva.GetIfsHandle = ScanTextUnique(img,
        "48 8B C4 55 41 54 41 55 41 56 41 57 48 8D 68 A1 48 81 EC A0 00 00 00 48 C7 45 B7 FE FF FF FF 48 89 58 08",
        "GetIfsHandle", logFn);
    rva.LoadPngTexture = ScanTextUnique(img,
        "48 89 4C 24 08 53 48 83 EC 30 48 C7 44 24 20 FE FF FF FF 48 8B D9 48 8D 4C 24 50",
        "LoadPngTexture", logFn);
    rva.CreateMovieClip = ScanTextUnique(img,
        "40 57 48 83 EC 50 48 C7 44 24 ?? FE FF FF FF 48 89 5C 24 60 48 89 74 24 68 48 8B F9 8B 84 24 90 00 00 00 89 44 24 20 48 8D 0D ?? ?? ?? ?? E8",
        "CreateMovieClip", logFn);
    rva.FindChildMC = ScanTextUnique(img,
        "48 83 EC 28 48 63 05 ?? ?? ?? ?? 3D FF 07 00 00 77 ??",
        "FindChildMC", logFn);
    rva.SetChildMcVisible = ScanTextUnique(img,
        "40 53 48 83 EC 20 8B 99 00 02 00 00 85 DB 78 ??",
        "SetChildMcVisible", logFn);
    {
        auto sfHits = ScanRange(img.text.ptr, img.text.va, img.text.size,
            "48 83 EC 38 8B 81 00 02 00 00 85 C0 7F 2E 4C 8D 81 00 01 00 00 C7 44 24 20 ?? ?? 00 00 48 8D 0D ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? 48 8D 15 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 83 C4 38 C3 48 8D 0D ?? ?? ?? ?? 48 89 4C 24 20 8B C8 E8");
        if (sfHits.size() == 1 || sfHits.size() == 2) rva.SetFrame = sfHits[0];
        auto sfaHits = ScanRange(img.text.ptr, img.text.va, img.text.size,
            "48 83 EC 38 8B 81 10 02 00 00 85 C0 7F 2E 4C 8D 81 10 01 00 00 C7 44 24 20 ?? ?? 00 00 48 8D 0D ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? 48 8D 15 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 83 C4 38 C3 48 8D 0D ?? ?? ?? ?? 48 89 4C 24 20 8B C8 E8");
        if (sfaHits.size() == 1 || sfaHits.size() == 2) rva.SetFrameAlt = sfaHits[0];
    }
    rva.SetChildVisible = ScanTextUnique(img,
        "48 89 5C 24 08 57 48 83 EC 20 8B 49 08 41 0F B6 F8",
        "SetChildVisible", logFn);
    rva.IsFrameLabelPast = ScanTextUnique(img,
        "48 89 5C 24 10 48 89 6C 24 20 56 57 41 56 48 83 EC 20 41 8B E8 48 8B F2 48 8B D9 4C 8D 44 24 50 8B 89 10 02 00 00 45 33 F6 BA 10 10 00 00 44 89 74 24 50 FF 15 ?? ?? ?? ?? 8B 7C 24 50 4C 8D 4C 24 40 8B 8B 10 02 00 00 85 C0 4C 8B C6 44 89 74 24 40 41 0F 48 FE BA 12 10 00 00 89 7C 24 50 FF 15 ?? ?? ?? ?? 8B 4C 24 40 85 C0 48 8B 5C 24 48 41 0F 48 CE 8D 04 29 48 8B 6C 24 58 3B F8 0F 93 C0 48 83 C4 20 41 5E 5F 5E C3",
        "IsFrameLabelPast", logFn);
    rva.GetFont = ScanTextUnique(img,
        "48 8B C4 55 48 8D 68 A8 48 81 EC 50 01 00 00 48 C7 44 24 20 FE FF FF FF 48 89 58 10",
        "GetFont", logFn);
    rva.CULKazariFontMcOff_ctor = ScanTextUnique(img,
        "48 89 5C 24 08 57 48 83 EC 20 33 FF C7 41 18 00 00 80 3F",
        "CULKazariFontMcOff_ctor", logFn);
    rva.CULKazariFontMcOff_Draw = ScanTextUnique(img,
        "48 8B C4 55 53 48 8D 68 D8 48 81 EC 18 01 00 00 80 79 60 00",
        "CULKazariFontMcOff_Draw", logFn);
    rva.CULKazariFontMcOff_SetText = ScanTextUnique(img,
        "48 89 54 24 10 4C 89 44 24 18 4C 89 4C 24 20 53 48 83 EC 20 48 8B D9 4C 8D 4C 24 40",
        "CULKazariFontMcOff_SetText", logFn);

    rva.SoundCanPlay = ScanTextUnique(img,
        "40 55 56 57 41 54 41 55 41 56 41 57 48 83 EC 40 48 C7 44 24 38 FE FF FF FF 48 89 9C 24 90 00 00 00 4C 63 FA",
        "SoundCanPlay", logFn);
    rva.SoundGetBank = ScanTextUnique(img,
        "40 57 48 83 EC 30 48 C7 44 24 20 FE FF FF FF 48 89 5C 24 40 48 89 74 24 50 48 63 F1",
        "SoundGetBank", logFn);
    rva.SoundSetVol = ScanTextUnique(img,
        "48 89 6C 24 20 57 48 83 EC 30 8B CA 41 8B E8 8B FA",
        "SoundSetVol", logFn);

    rva.GetLang = ScanTextUnique(img,
        "48 83 EC 58 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 44 24 40 8B 05 ?? ?? ?? ?? 83 F8 FF",
        "GetLang", logFn);
    rva.IsPremiumTime = ScanTextUnique(img,
        "48 83 EC 28 E8 ?? ?? ?? ?? 84 C0 75 ?? E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 84 C0 74 ?? 83 3D ?? ?? ?? ?? 07 74 ?? 8B 05 ?? ?? ?? ?? 83 F8 08 77 ?? B9 41 01 00 00 0F A3 C1 72 ?? B0 01",
        "IsPremiumTime", logFn);
    rva.IsArsAllowedMode = ScanTextUnique(img,
        "8B 05 ?? ?? ?? ?? 83 C0 FD A9 FB FF FF FF 74 ?? 80 3D ?? ?? ?? ?? 00 75 ?? 83 F9 0C",
        "IsArsAllowedMode", logFn);
    rva.IsOnlineStandard = ScanTextUnique(img,
        "48 8B C4 57 48 83 EC 60 48 C7 40 C8 FE FF FF FF 48 89 58 18 48 89 70 20 33 FF",
        "IsOnlineStandard", logFn);
    rva.IsOptionFlagOn = ScanTextUnique(img,
        "48 89 5C 24 08 89 54 24 10 57 48 83 EC 20 48 83 3D ?? ?? ?? ?? 00 49 8B F8 8B DA",
        "IsOptionFlagOn", logFn);
    rva.GetInputState = ScanTextUnique(img,
        "48 8B C4 55 48 8D A8 E8 FB FF FF 48 81 EC 10 05 00 00",
        "GetInputState", logFn);
    rva.IsOptionChordTrig = ScanTextUnique(img,
        "40 57 48 83 EC 30 48 C7 44 24 20 FE FF FF FF 48 89 5C 24 40 8B D9 8B 05 ?? ?? ?? ?? A8 01 75 ?? 83 C8 01 89 05 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 90 48 83 3D ?? ?? ?? ?? 00 0F 84 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 85 C0 74 ?? E8 ?? ?? ?? ?? 48 8B 88 E8 00 00 00 48 8D 41 30 33 FF 48 85 C9 48 0F 44 C7 48 85 C0 74 ?? E8 ?? ?? ?? ?? 4C 8B 88 E8 00 00 00 8B CB E8 ?? ?? ?? ?? 4D 8D 41 30 4D 85 C9 4C 0F 44 C7 48 98 48 69 D0 10 02 00 00",
        "IsOptionChordTrig", logFn);
    rva.GetSaveBlock = ScanTextUnique(img,
        "40 57 B8 90 10 00 00 E8 ?? ?? ?? ?? 48 2B E0",
        "GetSaveBlock", logFn);
    rva.GetSaveInt = ScanTextUnique(img,
        "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 30 48 63 F2",
        "GetSaveInt", logFn);
    rva.SetSaveInt = ScanTextUnique(img,
        "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 30 41 8B F8",
        "SetSaveInt", logFn);
    rva.GetRateStyle = ScanTextUnique(img,
        "48 89 5C 24 08 57 48 83 EC 30 48 8B 0D ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? 33 DB 4C 8D 05 ?? ?? ?? ?? 33 D2 89 5C 24 20 E8 ?? ?? ?? ?? 8B 78 10",
        "GetRateStyle", logFn);
    rva.IsKonasuteLinkAllowed = ScanTextUnique(img,
        "48 83 EC 38 48 8B 0D ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? 4C 8D 05 ?? ?? ?? ?? C7 44 24 20 00 00 00 00 33 D2 E8 ?? ?? ?? ?? 8B 88 CC 00 00 00",
        "IsKonasuteLinkAllowed", logFn);
    rva.IsKonasuteLinkMenuAllowed = ScanTextUnique(img,
        "48 83 EC 28 E8 ?? ?? ?? ?? 84 C0 74 ?? 8B 05 ?? ?? ?? ??",
        "IsKonasuteLinkMenuAllowed", logFn);
    rva.SetHiSpeedFavorite = ScanTextUnique(img,
        "48 89 5C 24 08 57 48 83 EC 30 8B F9 E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? F6 D8 C7 44 24 20 00 00 00 00 4C 8D 05 ?? ?? ?? ?? 1B DB 33 D2 E8 ?? ?? ?? ?? 44 8D 43 04 BA 02 00 00 00 48 8B C8",
        "SetHiSpeedFavorite", logFn);
    rva.SetTimingVisualOld = ScanTextUnique(img,
        "48 89 5C 24 08 57 48 83 EC 30 8B F9 E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? F6 D8 C7 44 24 20 00 00 00 00 4C 8D 05 ?? ?? ?? ?? 1B DB 33 D2 83 C3 04 E8 ?? ?? ?? ?? 44 8B C3 BA 02 00 00 00 48 8B C8 E8 ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? C7 44 24 20 00 00 00 00 4C 8D 05 ?? ?? ?? ?? 33 D2 C7 40 10 01 00 00 00 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 44 8B C3 BA 02 00 00 00 48 8B C8 E8 ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? C7 44 24 20 00 00 00 00 4C 8D 05 ?? ?? ?? ?? 33 D2 89 78 1C 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 44 8B C3 BA 02 00 00 00 48 8B C8 E8 ?? ?? ?? ?? 48 8B 5C 24 40 8D 0C BD 00 00 00 00 4C 8B C0 B8 AD 8B DB 68 F7 E9",
        "SetTimingVisualOld", logFn);
    rva.SetTimingVisualNew = ScanTextUnique(img,
        "48 89 5C 24 08 57 48 83 EC 30 8B F9 E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? F6 D8 C7 44 24 20 00 00 00 00 4C 8D 05 ?? ?? ?? ?? 1B DB 33 D2 83 C3 04 E8 ?? ?? ?? ?? 44 8B C3 BA 02 00 00 00 48 8B C8 E8 ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? C7 44 24 20 00 00 00 00 4C 8D 05 ?? ?? ?? ?? 33 D2 C7 40 10 01 00 00 00 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 44 8B C3 BA 02 00 00 00 48 8B C8 E8 ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? C7 44 24 20 00 00 00 00 4C 8D 05 ?? ?? ?? ?? 33 D2 89 78 28 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 44 8B C3 BA 02 00 00 00 48 8B C8 E8 ?? ?? ?? ?? 48 8B 5C 24 40 4C 8B C0 8B C7 99 83 E2 03 03 C2 C1 F8 02",
        "SetTimingVisualNew", logFn);
    rva.SetTimingAudioOld = ScanTextUnique(img,
        "48 89 5C 24 08 57 48 83 EC 30 8B F9 E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? F6 D8 C7 44 24 20 00 00 00 00 4C 8D 05 ?? ?? ?? ?? 1B DB 33 D2 83 C3 04 E8 ?? ?? ?? ?? 44 8B C3 BA 02 00 00 00 48 8B C8 E8 ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? C7 44 24 20 00 00 00 00 4C 8D 05 ?? ?? ?? ?? 33 D2 C7 40 10 01 00 00 00 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 44 8B C3 BA 02 00 00 00 48 8B C8 E8 ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? C7 44 24 20 00 00 00 00 4C 8D 05 ?? ?? ?? ?? 33 D2 89 78 20 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 44 8B C3 BA 02 00 00 00 48 8B C8 E8 ?? ?? ?? ?? 48 8B 5C 24 40 8D 0C BD 00 00 00 00 89 48 2C 48 83 C4 30 5F C3",
        "SetTimingAudioOld", logFn);
    rva.SetTimingAudioNew = ScanTextUnique(img,
        "48 89 5C 24 08 57 48 83 EC 30 8B F9 E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? F6 D8 C7 44 24 20 00 00 00 00 4C 8D 05 ?? ?? ?? ?? 1B DB 33 D2 83 C3 04 E8 ?? ?? ?? ?? 44 8B C3 BA 02 00 00 00 48 8B C8 E8 ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? C7 44 24 20 00 00 00 00 4C 8D 05 ?? ?? ?? ?? 33 D2 C7 40 10 01 00 00 00 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 44 8B C3 BA 02 00 00 00 48 8B C8 E8 ?? ?? ?? ?? 4C 8D 0D ?? ?? ?? ?? C7 44 24 20 00 00 00 00 4C 8D 05 ?? ?? ?? ?? 33 D2 89 78 2C 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 44 8B C3 BA 02 00 00 00 48 8B C8 E8 ?? ?? ?? ?? 48 8B 5C 24 40 48 8B C8 8B C7 99 83 E2 03 03 C2 C1 F8 02 89 41 20",
        "SetTimingAudioNew", logFn);
    rva.IsTimingVisualNew = ScanTextUnique(img,
        "48 83 EC 28 E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? F6 D8 BA 08 00 00 00 1B C9",
        "IsTimingVisualNew", logFn);
    rva.IsTimingAudioNew = ScanTextUnique(img,
        "48 83 EC 28 E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? F6 D8 BA 09 00 00 00 1B C9",
        "IsTimingAudioNew", logFn);
    rva.GetSCrit = ScanTextUnique(img,
        "48 83 EC 28 E8 ?? ?? ?? ?? 84 C0 75 ?? E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 84 C0 74 ?? 83 3D ?? ?? ?? ?? 07 74 ?? 8B 05 ?? ?? ?? ?? 83 F8 08 77 ?? B9 41 01 00 00 0F A3 C1 73 ?? 32 C0",
        "GetSCrit", logFn);
    rva.GetScoreStyle = ScanTextUnique(img,
        "48 83 EC 28 E8 ?? ?? ?? ?? 84 C0 75 ?? E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 84 C0 74 ?? 83 3D ?? ?? ?? ?? 07 74 ?? 8B 05 ?? ?? ?? ?? 83 F8 08 77 ?? B9 41 01 00 00 0F A3 C1 72 ?? E8 ?? ?? ?? ?? 84 C0 74 ?? BA 56 00 00 00 8D 4A AB",
        "GetScoreStyle", logFn);
    rva.SetScoreStyle = ScanTextUnique(img,
        "40 57 48 83 EC 30 8B F9 E8 ?? ?? ?? ?? 84 C0 75 ??",
        "SetScoreStyle", logFn);
    rva.SetHeadphoneVol = ScanTextUnique(img,
        "8B 05 ?? ?? ?? ?? A8 01 75 ?? 83 C8 01 89 05 ?? ?? ?? ?? 33 C0 48 89 05 ?? ?? ?? ?? C6 05 ?? ?? ?? ?? 01",
        "SetHeadphoneVol", logFn);
    rva.SubmoniSetState = ScanTextUnique(img,
        "40 56 48 83 EC 30 48 8B F1 83 FA 05 75 ?? B8 04 00 00 00",
        "SubmoniSetState", logFn);
    rva.IsTimerExpired = ScanTextUnique(img,
        "48 83 EC 28 80 B9 DD 01 00 00 00 75 ?? 80 3D ?? ?? ?? ?? 00",
        "IsTimerExpired", logFn);
    rva.MusicListClearHelp = ScanTextUnique(img,
        "48 8B 41 18 4C 8B C9 4C 8B 51 20 4C 03 D0 49 3B C2 74 ??",
        "MusicListClearHelp", logFn);

    // -------------------------------------------------------------------------
    // Layer 3: Structural extraction from resolved functions
    // -------------------------------------------------------------------------
    if (rva.GetRateStyle) {
        uintptr_t p = ScanFuncFirst(img, rva.GetRateStyle, "E8 ?? ?? ?? ?? 8B 78 10");
        rva.RTDynamicCast = DecodeRel32(img, p, 1, 5);
    }

    if (rva.MusicSelect_LanePreviewCanOpen) {
        uintptr_t p = ScanFuncFirst(img, rva.MusicSelect_LanePreviewCanOpen,
                                    "E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 84 C0 74 ?? E8 ?? ?? ?? ??");
        if (p) {
            rva.GetAppCfg        = DecodeRel32(img, p + 0, 1, 5);
            rva.IsValkModel      = DecodeRel32(img, p + 8, 1, 5);
            rva.GetSubmoniProcess = DecodeRel32(img, p + 17, 1, 5);
        }
    }

    if (rva.CreatePackageRequest) {
        // Scan .text for `call CreatePackageRequest; [nop;] xor edx, edx; mov rcx, rax; call LoadPackageDirect`
        auto candidates = ScanRange(img.text.ptr, img.text.va, img.text.size, "90 33 D2 48 8B C8 E8");
        for (uintptr_t hit : candidates) {
            if (hit >= img.text.va + 5 &&
                ReadU32(img, hit - 5) != 0 &&
                *reinterpret_cast<const uint8_t*>(img.base + hit - 5) == 0xE8 &&
                DecodeRel32(img, hit - 5, 1, 5) == rva.CreatePackageRequest) {
                rva.LoadPackageDirect = DecodeRel32(img, hit + 6, 1, 5);
                break;
            }
        }
    }

    if (rva.SkillSelect_StateNormal) {
        uintptr_t p = ScanFuncFirst(img, rva.SkillSelect_StateNormal, "E8 ?? ?? ?? ?? B9 06 00 00 00", 0x60);
        rva.GetSoundMgr = DecodeRel32(img, p, 1, 5);
    }

    uintptr_t lpUpdate = 0;
    if (rva.SkillSelect_Update) {
        uintptr_t pJmp = ScanFuncFirst(img, rva.SkillSelect_Update,
                                       "48 8B 8F ?? ?? ?? ?? 48 8B 5C 24 40 48 83 C4 30 5F E9 ?? ?? ?? ??");
        if (pJmp) {
            st.ssLanePreviewOffset = ReadU32(img, pJmp + 3);
            lpUpdate = DecodeRel32(img, pJmp + 17, 1, 5);
        } else {
            uintptr_t pCall = ScanFuncFirst(img, rva.SkillSelect_Update,
                                            "48 8B 8F ?? ?? ?? ?? 48 85 C9 74 05 E8 ?? ?? ?? ?? 48 8B 5C 24 40 48 83 C4 30 5F C3");
            if (pCall) {
                st.ssLanePreviewOffset = ReadU32(img, pCall + 3);
                lpUpdate = DecodeRel32(img, pCall + 12, 1, 5);
            }
        }
    }

    if (lpUpdate && rva.MusicSelect_Update) {
        auto calls = ScanFunc(img, rva.MusicSelect_Update, "48 8B 8F ?? ?? ?? ?? 48 85 C9 74 05 E8 ?? ?? ?? ??");
        for (uintptr_t hit : calls) {
            if (DecodeRel32(img, hit + 12, 1, 5) == lpUpdate) {
                st.msLanePreviewOffset = ReadU32(img, hit + 3);
                break;
            }
        }
    }

    uintptr_t lpOpen = 0;
    if (lpUpdate) {
        // lpUpdate has shrink-wrapped chunks beyond its first .pdata entry; scan a bounded 0x1E0 window.
        uintptr_t pOpen = ScanWindowFirst(img, lpUpdate, 0x1E0, "40 84 FF 74 ?? 48 8B CB E8 ?? ?? ?? ??");
        if (pOpen) lpOpen = DecodeRel32(img, pOpen + 8, 1, 5);

        uintptr_t pFx = ScanWindowFirst(img, lpUpdate, 0x1E0, "40 84 FF 74 ?? E8 ?? ?? ?? ?? 84 C0 74");
        if (pFx) rva.IsFxLFxRPressed = DecodeRel32(img, pFx + 5, 1, 5);
    }

    if (rva.IsFxLFxRPressed) {
        uintptr_t pBtn = ScanWindowFirst(img, rva.IsFxLFxRPressed, 0x120, "B9 09 00 00 00 E8 ?? ?? ?? ??");
        rva.IsButtonTrig = DecodeRel32(img, pBtn + 5, 1, 5);
    }

    if (lpOpen && rva.FindChildMC) {
        auto hits = ScanFunc(img, lpOpen, "E8 ?? ?? ?? ?? 48 85 C0 74 ?? 49 8B D6 48 8B C8 E8 ?? ?? ?? ??");
        for (uintptr_t hit : hits) {
            if (DecodeRel32(img, hit, 1, 5) == rva.FindChildMC) {
                rva.SetChildMcTextureByName = DecodeRel32(img, hit + 16, 1, 5);
                break;
            }
        }
    }

    if (rva.SetChildMcVisible) {
        // Skip chained SEH chunks to locate AttachMC (-1) and SetChildMcSubClip (-2).
        const uintptr_t p1 = FindPrevRealFunctionInPdata(img, rva.SetChildMcVisible, 1);
        if (p1 && ScanWindowFirst(img, p1, 0x38, "48 85 D2") && ScanWindowFirst(img, p1, 0x48, "83 BA 14 01 00 00 00")) {
            rva.AttachMC = p1;
        }
        const uintptr_t p2 = FindPrevRealFunctionInPdata(img, rva.SetChildMcVisible, 2);
        if (p2 && ScanWindowFirst(img, p2, 0x50, "00 02 00 00")) {
            rva.SetChildMcSubClip = p2;
        }
    }

    // -------------------------------------------------------------------------
    // Layer 4: Globals & remaining struct offsets
    // -------------------------------------------------------------------------
    if (rva.MusicSelect_LanePreviewCanOpen) {
        rva.g_LanePreviewBlockFlag = DecodeRel32(img, rva.MusicSelect_LanePreviewCanOpen + 4, 2, 7);
        uintptr_t pTimer = ScanFuncFirst(img, rva.MusicSelect_LanePreviewCanOpen, "48 8B 41 08 48 8B 88 ?? ?? ?? ??", 0x30);
        if (pTimer) st.msTimerOffset = ReadU32(img, pTimer + 7);
    }

    if (rva.SkillSelect_LanePreviewCanOpen) {
        uintptr_t pTimer = ScanFuncFirst(img, rva.SkillSelect_LanePreviewCanOpen, "48 8B 41 08 48 8B 88 ?? ?? ?? ??", 0x30);
        if (pTimer) st.ssTimerOffset = ReadU32(img, pTimer + 7);
    }

    if (rva.GetRateStyle) {
        uintptr_t p = ScanFuncFirst(img, rva.GetRateStyle, "48 8B 0D ?? ?? ?? ??", 0x30);
        rva.g_pPlayerSetting = DecodeRel32(img, p, 3, 7);
    }

    if (rva.GetSaveInt) {
        uintptr_t p = ScanFuncFirst(img, rva.GetSaveInt, "48 8B 0D ?? ?? ?? ??", 0x40);
        rva.g_pSaveDataMgr = DecodeRel32(img, p, 3, 7);
    }

    if (rva.IsKonasuteLinkAllowed) {
        uintptr_t p = ScanFuncFirst(img, rva.IsKonasuteLinkAllowed, "48 8B 0D ?? ?? ?? ??", 0x30);
        rva.g_pPlayerInfo = DecodeRel32(img, p, 3, 7);
    }

    if (rva.IsPremiumTime) {
        uintptr_t pSub = ScanFuncFirst(img, rva.IsPremiumTime, "83 3D ?? ?? ?? ?? 07");
        rva.g_SubMode = DecodeRel32(img, pSub, 2, 7);
        uintptr_t pGame = ScanFuncFirst(img, rva.IsPremiumTime, "8B 05 ?? ?? ?? ?? 83 F8 08");
        rva.g_GameMode = DecodeRel32(img, pGame, 2, 6);
    }

    if (rva.GetFont) {
        auto hits = ScanRange(img.text.ptr, img.text.va, img.text.size, "48 8D 0D ?? ?? ?? ?? E8");
        for (uintptr_t hit : hits) {
            if (DecodeRel32(img, hit + 7, 1, 5) == rva.GetFont) {
                // Distinguish main FontMgr by +0xf8 store on CULKazariFontMcOff
                const uint8_t* after = reinterpret_cast<const uint8_t*>(img.base + hit + 12);
                if (after[0] == 0x48 && after[1] == 0x89 &&
                    after[3] == 0xF8 && after[4] == 0x00 && after[5] == 0x00 && after[6] == 0x00) {
                    rva.g_FontMgr = DecodeRel32(img, hit, 3, 7);
                    break;
                }
            }
        }
    }

    if (rva.GetIfsHandle) {
        auto hits = ScanRange(img.text.ptr, img.text.va, img.text.size, "48 8D 0D ?? ?? ?? ?? E8");
        for (uintptr_t hit : hits) {
            if (DecodeRel32(img, hit + 7, 1, 5) == rva.GetIfsHandle) {
                rva.g_ResourceMgr = DecodeRel32(img, hit, 3, 7);
                break;
            }
        }
    }

    if (rva.SetHeadphoneVol) {
        rva.g_HeadphoneVolInit = DecodeRel32(img, rva.SetHeadphoneVol, 2, 6);
        uintptr_t pVol = ScanWindowFirst(img, rva.SetHeadphoneVol, 0x80, "89 05 ?? ?? ?? ?? E9");
        rva.g_HeadphoneVol = DecodeRel32(img, pVol, 2, 6);
    }

    if (rva.MusicSelect_StateNormal) {
        uintptr_t pFx = ScanFuncFirst(img, rva.MusicSelect_StateNormal,
                                      "44 88 25 ?? ?? ?? ?? 44 88 25 ?? ?? ?? ??", 0x200);
        if (pFx) {
            rva.g_bFxRHeld = DecodeRel32(img, pFx, 3, 7);
            rva.g_bFxLHeld = DecodeRel32(img, pFx + 7, 3, 7);
        }
    }

    if (rva.MusicListClearHelp) {
        // Match `mov rcx, [baseReg + disp32]; call MusicListClearHelp`
        for (size_t i = 7; i + 5 <= img.text.size; ++i) {
            if (img.text.ptr[i] == 0xE8 && DecodeRel32(img, img.text.va + i, 1, 5) == rva.MusicListClearHelp) {
                const uint8_t* p = img.text.ptr + i - 7;
                const uint8_t modrm = p[2];
                if (p[0] == 0x48 && p[1] == 0x8B &&
                    (modrm & 0xF8) == 0x88 && modrm != 0x8C && modrm != 0x8D) {
                    const uint32_t disp = ReadU32(img, img.text.va + i - 4);
                    if (disp >= 0x100 && disp <= 0x1000) {
                        st.musicListHelpOffset = disp;
                        break;
                    }
                }
            }
        }
    }

    if (rva.SubmoniSetState) {
        uintptr_t pCmp = ScanWindowFirst(img, rva.SubmoniSetState, 0x80, "83 FA ?? 74 ?? 83 FA ?? 74 ??");
        if (pCmp) {
            const uint8_t firstVal = *reinterpret_cast<const uint8_t*>(img.base + pCmp + 2);
            const uint8_t secondVal = *reinterpret_cast<const uint8_t*>(img.base + pCmp + 7);
            if (secondVal == firstVal + 6) {
                st.submoniOptionState = static_cast<int>(firstVal);
            }
        }
    }

    // -------------------------------------------------------------------------
    // Completeness check
    // -------------------------------------------------------------------------
    struct CheckItem { const char* name; uintptr_t val; };
    const CheckItem checks[] = {
        { "MusicSelect_LoadMain", rva.MusicSelect_LoadMain },
        { "MusicSelect_CreateComponents", rva.MusicSelect_CreateComponents },
        { "MusicSelect_Release", rva.MusicSelect_Release },
        { "MusicSelect_Update", rva.MusicSelect_Update },
        { "MusicSelect_Draw", rva.MusicSelect_Draw },
        { "MusicSelect_StateNormal", rva.MusicSelect_StateNormal },
        { "MusicSelect_UpdateLeds", rva.MusicSelect_UpdateLeds },
        { "MusicSelect_LanePreviewCanOpen", rva.MusicSelect_LanePreviewCanOpen },
        { "SkillSelect_LoadMain", rva.SkillSelect_LoadMain },
        { "SkillSelect_CreateComponents", rva.SkillSelect_CreateComponents },
        { "SkillSelect_Release", rva.SkillSelect_Release },
        { "SkillSelect_Update", rva.SkillSelect_Update },
        { "SkillSelect_Draw", rva.SkillSelect_Draw },
        { "SkillSelect_StateNormal", rva.SkillSelect_StateNormal },
        { "SkillSelect_LanePreviewCanOpen", rva.SkillSelect_LanePreviewCanOpen },
        { "RTDynamicCast", rva.RTDynamicCast },
        { "StdStringDestroy", rva.StdStringDestroy },
        { "TD_BaseGameData", rva.TD_BaseGameData },
        { "TD_PlayerSettingGameData", rva.TD_PlayerSettingGameData },
        { "TD_SaveDataMgr", rva.TD_SaveDataMgr },
        { "TD_PlayerInfoGameData", rva.TD_PlayerInfoGameData },
        { "VT_CULKazariFontMcOff", rva.VT_CULKazariFontMcOff },
        { "g_FontMgr", rva.g_FontMgr },
        { "g_pPlayerInfo", rva.g_pPlayerInfo },
        { "g_pPlayerSetting", rva.g_pPlayerSetting },
        { "g_pSaveDataMgr", rva.g_pSaveDataMgr },
        { "g_GameMode", rva.g_GameMode },
        { "g_SubMode", rva.g_SubMode },
        { "g_LanePreviewBlockFlag", rva.g_LanePreviewBlockFlag },
        { "g_ResourceMgr", rva.g_ResourceMgr },
        { "g_bFxLHeld", rva.g_bFxLHeld },
        { "g_bFxRHeld", rva.g_bFxRHeld },
        { "g_HeadphoneVolInit", rva.g_HeadphoneVolInit },
        { "g_HeadphoneVol", rva.g_HeadphoneVol },
        { "CreatePackageRequest", rva.CreatePackageRequest },
        { "LoadPackageDirect", rva.LoadPackageDirect },
        { "GetIfsHandle", rva.GetIfsHandle },
        { "LoadPngTexture", rva.LoadPngTexture },
        { "CreateMovieClip", rva.CreateMovieClip },
        { "FindChildMC", rva.FindChildMC },
        { "AttachMC", rva.AttachMC },
        { "SetChildMcSubClip", rva.SetChildMcSubClip },
        { "SetChildMcTextureByName", rva.SetChildMcTextureByName },
        { "SetChildMcVisible", rva.SetChildMcVisible },
        { "SetFrame", rva.SetFrame },
        { "SetFrameAlt", rva.SetFrameAlt },
        { "SetChildVisible", rva.SetChildVisible },
        { "IsFrameLabelPast", rva.IsFrameLabelPast },
        { "GetFont", rva.GetFont },
        { "CULKazariFontMcOff_ctor", rva.CULKazariFontMcOff_ctor },
        { "CULKazariFontMcOff_Draw", rva.CULKazariFontMcOff_Draw },
        { "CULKazariFontMcOff_SetText", rva.CULKazariFontMcOff_SetText },
        { "CULKazariFontMcOff_Update", rva.CULKazariFontMcOff_Update },
        { "GetSoundMgr", rva.GetSoundMgr },
        { "SoundCanPlay", rva.SoundCanPlay },
        { "SoundGetBank", rva.SoundGetBank },
        { "SoundSetVol", rva.SoundSetVol },
        { "GetAppCfg", rva.GetAppCfg },
        { "IsValkModel", rva.IsValkModel },
        { "GetLang", rva.GetLang },
        { "IsPremiumTime", rva.IsPremiumTime },
        { "IsArsAllowedMode", rva.IsArsAllowedMode },
        { "IsOnlineStandard", rva.IsOnlineStandard },
        { "IsOptionFlagOn", rva.IsOptionFlagOn },
        { "IsFxLFxRPressed", rva.IsFxLFxRPressed },
        { "GetInputState", rva.GetInputState },
        { "IsButtonTrig", rva.IsButtonTrig },
        { "IsOptionChordTrig", rva.IsOptionChordTrig },
        { "GetSaveBlock", rva.GetSaveBlock },
        { "GetSaveInt", rva.GetSaveInt },
        { "SetSaveInt", rva.SetSaveInt },
        { "GetRateStyle", rva.GetRateStyle },
        { "IsKonasuteLinkAllowed", rva.IsKonasuteLinkAllowed },
        { "IsKonasuteLinkMenuAllowed", rva.IsKonasuteLinkMenuAllowed },
        { "SetHiSpeedFavorite", rva.SetHiSpeedFavorite },
        { "SetTimingVisualOld", rva.SetTimingVisualOld },
        { "SetTimingVisualNew", rva.SetTimingVisualNew },
        { "SetTimingAudioOld", rva.SetTimingAudioOld },
        { "SetTimingAudioNew", rva.SetTimingAudioNew },
        { "IsTimingVisualNew", rva.IsTimingVisualNew },
        { "IsTimingAudioNew", rva.IsTimingAudioNew },
        { "GetSCrit", rva.GetSCrit },
        { "GetScoreStyle", rva.GetScoreStyle },
        { "SetScoreStyle", rva.SetScoreStyle },
        { "SetHeadphoneVol", rva.SetHeadphoneVol },
        { "GetSubmoniProcess", rva.GetSubmoniProcess },
        { "SubmoniSetState", rva.SubmoniSetState },
        { "IsTimerExpired", rva.IsTimerExpired },
        { "MusicListClearHelp", rva.MusicListClearHelp },
        { "st.msTimerOffset", st.msTimerOffset },
        { "st.msLanePreviewOffset", st.msLanePreviewOffset },
        { "st.ssTimerOffset", st.ssTimerOffset },
        { "st.ssLanePreviewOffset", st.ssLanePreviewOffset },
        { "st.musicListHelpOffset", st.musicListHelpOffset },
        { "st.submoniOptionState", static_cast<uintptr_t>(st.submoniOptionState) },
    };

    bool ok = true;
    for (const auto& c : checks) {
        if (c.val == 0) {
            if (logFn) {
                char buf[160]{};
                std::snprintf(buf, sizeof(buf), "Resolver FAILED: %s == 0", c.name);
                logFn(buf);
            }
            ok = false;
        }
    }
    return ok;
}

} // namespace kfc7
