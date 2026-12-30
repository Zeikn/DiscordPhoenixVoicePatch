// Xores - Discord voice patcher
// Copyright (c) 2026 Noxious
// Licensed under the MIT License.
// See LICENSE for details.

#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <cstdio>
#include <cstring>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cmath>
#include <cctype>
#include <string>
#include <vector>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#include <mmsystem.h>
#include <wchar.h>
#include <algorithm>
#include <deque>
#include <initializer_list>
#include <map>
#include <mutex>
#include <thread>

struct DynamicConfig {
    int bitrate;
    float width;
    float gainL;
    float gainR;
    float half;
    uint32_t magic;
    uint32_t version;
    uint32_t pad;
    uint64_t scratch;
    uint64_t stats;
    uint64_t moduleBase;
    uint64_t moduleSize;
    uint64_t ctl;
    uint64_t encoder;
    uint64_t handle;
    int pan;
    float gainDb;
    uint32_t swap;
    uint32_t quality;
    int ctlResult;
    uint32_t reserved6C;
    int complexity;
    int bandwidth;
    int signal;
    int vbr;

    uint32_t reserved[6];
    int pacingPps;
};

static_assert(offsetof(DynamicConfig, gainL) == 0x08, "cfg layout");
static_assert(offsetof(DynamicConfig, gainR) == 0x0C, "cfg layout");
static_assert(offsetof(DynamicConfig, quality) == 0x64, "cfg layout");
static_assert(offsetof(DynamicConfig, encoder) == 0x48, "cfg layout");
static_assert(offsetof(DynamicConfig, reserved6C) == 0x6C, "cfg layout");
static_assert(offsetof(DynamicConfig, handle) == 0x50, "cfg layout");
static_assert(offsetof(DynamicConfig, ctlResult) == 0x68, "cfg layout");
static_assert(offsetof(DynamicConfig, complexity) == 0x70, "cfg layout");
static_assert(offsetof(DynamicConfig, vbr) == 0x7C, "cfg layout");
static_assert(offsetof(DynamicConfig, pacingPps) == 0x98, "cfg layout");
static_assert(sizeof(DynamicConfig) == 0xA0, "cfg size");
static const uint32_t kCfgVersionMin = 3;

static_assert(offsetof(DynamicConfig, vbr) < 128, "cfg ctl offsets fit a disp8");

static const uint32_t kCfgMagic = 0x31474658;
static const uint32_t kCfgVersion = 6;

static const uint32_t kCtlSetBitrate     = 4002;
static const uint32_t kCtlSetMaxBandwidth = 4004;
static const uint32_t kCtlSetVbr         = 4006;
static const uint32_t kCtlSetComplexity  = 4010;
static const uint32_t kCtlSetPacketLoss  = 4014;
static const uint32_t kCtlSetSignal      = 4024;
static const uint32_t kCtlResetState     = 4028;
static const int32_t  kValBandwidthFullband = 1105;
static const int32_t  kValSignalMusic       = 3002;
static const int32_t  kValBandwidthNarrow    = 1101;
static const int32_t  kValBandwidthMedium    = 1102;
static const int32_t  kValBandwidthWide      = 1103;
static const int32_t  kValBandwidthSuperwide = 1104;
static const int32_t  kValSignalAuto         = -1000;
static const int32_t  kValSignalVoice        = 3001;

static const int kDefComplexity = 10;
static const int kDefBandwidth  = kValBandwidthFullband;
static const int kDefSignal     = kValSignalMusic;
static const int kDefVbr        = 1;

static const int kMinBitrateKbps = 1;

static const int kMaxBitrateKbps = 1024;
static const int kDefaultBitrateKbps = kMaxBitrateKbps;
static const int kDefaultBitrate = kDefaultBitrateKbps * 1000;

static const uint32_t kFrameSamplesMono = 960;
static const uint32_t kFrameSamplesStereo = 1920;

static const uint32_t kScratchSize      = 0x20000;
static const uint32_t kScratchSeqOff    = 0x100;
static const uint32_t kScratchConsOff   = 0x104;
static const uint32_t kScratchFramesOff = 0x108;
static const uint32_t kScratchChOff     = 0x10C;
static const uint32_t kScratchProdOff   = 0x110;
static const uint32_t kScratchRingOff   = 0x114;
static const uint32_t kScratchMonoOff   = 0x118;
static const uint32_t kScratchHoldOff   = 0x11C;
static const uint32_t kStereoBufOff     = 0x4000;
static const uint32_t kFrameOutOff      = 0x8000;
static const uint32_t kLastFrameOff     = 0x18000;

static const uint32_t kRingOff       = 0x10000;
static const uint32_t kRingSlotBytes = 960 * 2 * 4;
static const uint32_t kRingSlots     = 4;
static const uint32_t kRingMask      = kRingSlots - 1;

static const uint32_t kStatsCalls      = 0x00;
static const uint32_t kStatsResult     = 0x08;
static const uint32_t kStatsSampleCnt  = 0x18;
static const uint32_t kStatsChBits     = 0x20;
static const uint32_t kStatsPacket     = 0x28;
static const uint32_t kStatsCap        = 0x30;
static const uint32_t kStatsIn0        = 0x38;
static const uint32_t kStatsIn1        = 0x40;
static const uint32_t kStatsMixCalls   = 0x50;
static const uint32_t kStatsCapCh      = 0x58;
static const uint32_t kStatsCapCount   = 0x60;
static const uint32_t kStatsCapPtr     = 0x68;
static const uint32_t kStatsCapFrames  = 0x70;
static const uint32_t kStatsCapL       = 0x78;
static const uint32_t kStatsCapR       = 0x80;
static const uint32_t kStatsPcmPtr     = 0x98;
static const uint32_t kStatsPcmLen     = 0xA0;
static const uint32_t kStatsInPtr      = 0xA8;
static const uint32_t kStatsStack      = 0xB0;
static const int      kStatsStackCount = 8;
static const uint32_t kStatsStackBase  = 0x40;
static const uint32_t kStatsCapUsed    = 0xF0;
static const uint32_t kStatsRingSent   = 0xF8;
static const uint32_t kStatsRingHold   = 0x100;

static const char* kSigEncoderCreate =
    "56 57 53 48 83 EC 30 89 D7 44 89 C3 48 89 CE C7 44 24 2C 00 00 00 00 "
    "0F B6 C2 48 8D 0D ?? ?? ?? ?? 0F B7 0C 41 41 0F B6 D0 FF C2 41 0F B6 C1 4C 8D 05";

static const char* kSigSetBitrate =
    "56 48 83 EC 20 48 89 CE 45 85 C0 74 0E 41 83 F8 01 75 0E "
    "41 B9 FF FF FF FF EB 06 41 B9 18 FC FF FF 48 8B 4A 28 BA A2 0F 00 00";

static const char* kSigDtx =
    "56 48 83 EC 20 48 89 CE 45 0F B6 C0 48 8B 4A 28 BA B0 0F 00 00";
static const char* kSigFec =
    "56 48 83 EC 20 48 89 CE 45 0F B6 C0 48 8B 4A 28 BA AC 0F 00 00";

static const char* kSigMixdown =
    "66 83 BD 38 21 00 00 01 48 8B 8D 88 21 00 00 77 1B";

static const char* kSigSilenceGuard =
    "0F 2F C8 76 08 0F 2E C0 49 8B DC 7B 3C";
static const int kOffSilenceGuardJbe = 3;

static bool gKeepSilenceGuard = false;

static const char* kSigAgcLimiter =
    "C7 84 24 C0 00 00 00 03 00 09 00 C6 84 24 C4 00 00 00 01";
static const int kOffAgcLimiterImm = 18;

static bool gKeepLimiter = false;

static bool gKeepBwe = false;

static const char* kSigEncodeCallFill =
    "48 89 44 24 20 48 C7 44 24 28 A0 0F 00 00 48 8D 8D 10 20 00 00 "
    "48 8D 95 90 1F 00 00 E8 ?? ?? ?? ?? 90";
static const char* kSigEncodeCallSilence =
    "48 89 44 24 20 48 C7 44 24 28 A0 0F 00 00 4C 8D 05 ?? ?? ?? ?? "
    "48 8D 8D 10 20 00 00 48 8D 95 90 1F 00 00 41 B9 C0 03 00 00 "
    "E8 ?? ?? ?? ?? 90";

static const uint32_t kRvaEncodeEntry = 0x16734D0;

static const uint32_t kCaptureDisplace = 15;

static const int kOffEncoderFs       = 0x17;static const int kOffEncoderChannels = 0x25;
static const int kOffEncoderChBits   = 0x09;
static const int kOffEncoderApp      = 0x2B;
static const int kOffSetBitrateCall  = 0x2D;
static const int kOffBoolCtlR8       = 0x08;
static const int kOffMixdownChannels = 0x07;
static const int kOffEncodeCallFill    = 0x1C;
static const int kOffEncodeCallSilence = 0x29;

static std::vector<uint8_t> BuildEncoderCtlBody(uint64_t cfg, uint64_t ctl)
{
    std::vector<uint8_t> c;
    auto u8 = [&](uint8_t v) { c.push_back(v); };
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) c.push_back(uint8_t(v >> (8 * i))); };
    auto u64 = [&](uint64_t v) { for (int i = 0; i < 8; ++i) c.push_back(uint8_t(v >> (8 * i))); };
    auto ctlReg = [&]() {
        u8(0x49); u8(0xB9); u64(ctl);
    };

    auto issue = [&](uint32_t request, int off) {
        u8(0x48); u8(0x8B); u8(0x4B); u8(0x28);
        ctlReg();
        u8(0xBA); u32(request);
        u8(0x45); u8(0x8B); u8(0x42); u8((uint8_t)off);
        u8(0x41); u8(0xFF); u8(0xD1);
    };

    u8(0x49); u8(0xBA); u64(cfg);
    ctlReg();
    u8(0x56);
    u8(0x53);
    u8(0x41); u8(0x54);
    u8(0x48); u8(0x83); u8(0xEC); u8(0x20);
    u8(0x48); u8(0x89); u8(0xCE);
    u8(0x48); u8(0x89); u8(0xD3);
    u8(0x48); u8(0x8B); u8(0x43); u8(0x28);
    u8(0x49); u8(0x89); u8(0x42); u8(0x48);
    u8(0x49); u8(0x89); u8(0x5A); u8(0x50);
    u8(0x41); u8(0xC7); u8(0x42); u8(0x64);
    u32(1);

    issue(kCtlSetBitrate, (int)offsetof(DynamicConfig, bitrate));
    u8(0x41); u8(0x89); u8(0xC4);
    u8(0x41); u8(0x89); u8(0x42); u8(0x68);
    issue(kCtlSetMaxBandwidth, (int)offsetof(DynamicConfig, bandwidth));
    issue(kCtlSetComplexity, (int)offsetof(DynamicConfig, complexity));
    issue(kCtlSetSignal, (int)offsetof(DynamicConfig, signal));
    issue(kCtlSetVbr, (int)offsetof(DynamicConfig, vbr));

    u8(0x44); u8(0x89); u8(0xE0);
    u8(0xB9); u32(0xFFFFFFFF);
    u8(0x85); u8(0xC0);
    u8(0x79); u8(0x10);
    u8(0x83); u8(0xF8); u8(0xF9);
    u8(0xB9); u32(0xFFFFFFF8);
    u8(0x0F); u8(0x43); u8(0xC8);
    u8(0xF7); u8(0xD1);
    u8(0x89); u8(0x46); u8(0x04);
    u8(0x89); u8(0x0E);
    u8(0x48); u8(0x89); u8(0xF0);
    u8(0x48); u8(0x83); u8(0xC4); u8(0x20);
    u8(0x41); u8(0x5C);
    u8(0x5B);
    u8(0x5E);
    u8(0xC3);
    return c;
}

static size_t BuildCtlStub(uint64_t ctl, uint64_t encoder, uint32_t request,
                           int32_t value, uint8_t* out)
{
    size_t n = 0;
    out[n++] = 0x55;
    out[n++] = 0x48; out[n++] = 0x89; out[n++] = 0xE5;
    out[n++] = 0x48; out[n++] = 0x83; out[n++] = 0xE4; out[n++] = 0xF0;
    out[n++] = 0x48; out[n++] = 0x83; out[n++] = 0xEC; out[n++] = 0x20;
    out[n++] = 0x49; out[n++] = 0xBA;
    memcpy(out + n, &encoder, 8); n += 8;
    out[n++] = 0x49; out[n++] = 0xB9;
    memcpy(out + n, &ctl, 8); n += 8;
    out[n++] = 0x4C; out[n++] = 0x89; out[n++] = 0xD1;
    out[n++] = 0xBA;
    memcpy(out + n, &request, 4); n += 4;
    out[n++] = 0x41; out[n++] = 0xB8;
    memcpy(out + n, &value, 4); n += 4;
    out[n++] = 0x41; out[n++] = 0xFF; out[n++] = 0xD1;
    out[n++] = 0x48; out[n++] = 0x89; out[n++] = 0xEC;
    out[n++] = 0x5D;
    out[n++] = 0xC3;
    return n;
}

static std::vector<int> ParsePattern(const char* text)
{
    std::vector<int> out;
    const char* p = text;
    while (*p) {
        while (*p == ' ') ++p;
        if (!*p) break;
        if (p[0] == '?' && p[1] == '?') { out.push_back(-1); p += 2; continue; }
        char hex[3] = { p[0], p[1], 0 };
        out.push_back((int)strtoul(hex, nullptr, 16));
        p += 2;
    }
    return out;
}

static bool MatchAt(const uint8_t* buf, const std::vector<int>& pat)
{
    for (size_t i = 0; i < pat.size(); ++i)
        if (pat[i] >= 0 && buf[i] != (uint8_t)pat[i]) return false;
    return true;
}

static std::vector<size_t> FindAll(const uint8_t* image, size_t size, const char* sig)
{
    std::vector<int> pat = ParsePattern(sig);
    std::vector<size_t> hits;
    if (pat.empty() || size < pat.size()) return hits;
    for (size_t i = 0; i + pat.size() <= size; ++i)
        if (MatchAt(image + i, pat)) hits.push_back(i);
    return hits;
}

static std::vector<uint8_t> Hex(const char* s)
{
    std::vector<int> p = ParsePattern(s);
    std::vector<uint8_t> out;
    for (int v : p) out.push_back((uint8_t)v);
    return out;
}

static bool ReadFileBytes(const char* path, std::vector<uint8_t>& out)
{
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return false; }
    out.resize((size_t)n);
    size_t got = fread(out.data(), 1, out.size(), f);
    fclose(f);
    return got == out.size();
}

struct Section {
    std::string name;
    uint32_t rva = 0;
    uint32_t vsz = 0;
    uint32_t rawOff = 0;
    uint32_t rawSz = 0;
};

struct Image {
    std::vector<uint8_t> data;
    std::vector<Section> secs;
    const uint8_t* text = nullptr;
    size_t textSize = 0;
    uint32_t textRva = 0;

    bool Load(const char* path)
    {
        if (!ReadFileBytes(path, data)) return false;
        if (data.size() < 0x100) return false;
        const uint8_t* d = data.data();
        if (d[0] != 'M' || d[1] != 'Z') return false;
        uint32_t pe = *(const uint32_t*)(d + 0x3C);
        if (pe + 0x40 > data.size() || memcmp(d + pe, "PE\0\0", 4)) return false;
        uint16_t nsec = *(const uint16_t*)(d + pe + 6);
        uint16_t optSize = *(const uint16_t*)(d + pe + 20);
        if (nsec > 96) return false;
        const uint8_t* raw = d + pe + 24 + optSize;
        for (uint16_t i = 0; i < nsec; ++i) {
            const uint8_t* s = raw + i * 40;
            Section sc;
            char name[9] = {};
            memcpy(name, s, 8);
            sc.name = name;
            sc.vsz = *(const uint32_t*)(s + 8);
            sc.rva = *(const uint32_t*)(s + 12);
            sc.rawSz = *(const uint32_t*)(s + 16);
            sc.rawOff = *(const uint32_t*)(s + 20);
            if (sc.rawOff + sc.rawSz > data.size()) return false;
            secs.push_back(sc);
        }
        for (const Section& sc : secs) {
            if (sc.name != ".text") continue;
            size_t size = sc.vsz < sc.rawSz ? sc.vsz : sc.rawSz;
            text = d + sc.rawOff;
            textSize = size;
            textRva = sc.rva;
            return true;
        }
        return false;
    }

    const uint8_t* At(uint32_t rva, size_t len) const
    {
        for (const Section& sc : secs) {
            if (rva < sc.rva) continue;
            uint64_t off = (uint64_t)rva - sc.rva;
            if (off + len > sc.vsz) continue;
            if (off + len > sc.rawSz) return nullptr;
            return data.data() + sc.rawOff + off;
        }
        return nullptr;
    }

    uint32_t RvaOf(size_t fileOff, size_t len) const
    {
        for (const Section& sc : secs) {
            if (fileOff < sc.rawOff) continue;
            uint64_t off = fileOff - sc.rawOff;
            if (off + len > sc.rawSz) continue;
            return (uint32_t)(sc.rva + off);
        }
        return 0;
    }
};

struct ModuleInfo {
    uint64_t base = 0;
    DWORD size = 0;
    std::string path;
};

static bool FindModule(DWORD pid, const char* dll, ModuleInfo* out)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32 me = { sizeof(me) };
    bool found = false;
    for (BOOL ok = Module32First(snap, &me); ok; ok = Module32Next(snap, &me)) {
        if (!_stricmp(me.szModule, dll)) {
            out->base = (uint64_t)me.modBaseAddr;
            out->size = me.modBaseSize;
            out->path = me.szExePath;
            found = true;
            break;
        }
    }
    CloseHandle(snap);
    return found;
}

struct Target {
    DWORD pid = 0;
    HANDLE proc = nullptr;
    uint64_t base = 0;

    bool Read(uint64_t addr, void* buf, size_t size) const
    {
        SIZE_T got = 0;
        return ReadProcessMemory(proc, (LPCVOID)addr, buf, size, &got) && got == size;
    }

    bool Write(uint64_t addr, const void* buf, size_t size) const
    {
        DWORD old = 0;
        if (!VirtualProtectEx(proc, (LPVOID)addr, size, PAGE_EXECUTE_READWRITE, &old))
            return false;
        SIZE_T put = 0;
        BOOL ok = WriteProcessMemory(proc, (LPVOID)addr, buf, size, &put);
        VirtualProtectEx(proc, (LPVOID)addr, size, old, &old);
        FlushInstructionCache(proc, (LPCVOID)addr, size);
        return ok && put == size;
    }
};

static std::vector<uint8_t> BuildCaptureCave(uint64_t scratch, uint64_t stats,
                                             uint64_t resume)
{
    std::vector<uint8_t> c;
    auto u8 = [&](uint8_t v) { c.push_back(v); };
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) c.push_back(uint8_t(v >> (8 * i))); };
    auto u64 = [&](uint64_t v) { for (int i = 0; i < 8; ++i) c.push_back(uint8_t(v >> (8 * i))); };

    u8(0x49); u8(0xBB); u64(stats);
    u8(0x49); u8(0xBA); u64(scratch);
    u8(0x41); u8(0x50);
    u8(0x41); u8(0x51);
    u8(0x56);
    u8(0x57);

    u8(0x49); u8(0xFF); u8(0x43); u8(kStatsMixCalls);
    u8(0x0F); u8(0xB7); u8(0x8D); u32(0x2138);
    u8(0x85); u8(0xC9);
    u8(0x75); u8(0x05);
    u8(0xB9); u32(1);
    u8(0x49); u8(0x89); u8(0x4B); u8(kStatsCapCh);
    u8(0x4D); u8(0x89); u8(0x4B); u8(kStatsCapCount);
    u8(0x4D); u8(0x89); u8(0x43); u8(kStatsCapPtr);
    u8(0x49); u8(0x8B); u8(0x00);
    u8(0x49); u8(0x89); u8(0x43); u8(kStatsCapL);
    u8(0x49); u8(0x8B); u8(0x40); u8(0x04);
    u8(0x49); u8(0x89); u8(0x83); u32(kStatsCapR);
    u8(0x41); u8(0x89); u8(0x8A); u32(kScratchChOff);

    u8(0x4C); u8(0x89); u8(0xC8);
    u8(0x31); u8(0xD2);
    u8(0x48); u8(0xF7); u8(0xF1);
    u8(0x48); u8(0x3D); u32(kFrameSamplesMono);
    u8(0x76); u8(0x05);
    u8(0xB8); u32(kFrameSamplesMono);
    u8(0x41); u8(0x89); u8(0x82); u32(kScratchFramesOff);
    u8(0x48); u8(0x89); u8(0xC6);

    u8(0x49); u8(0x8D); u8(0xBA); u32(kStereoBufOff);
    u8(0x31); u8(0xD2);
    size_t lop = c.size();
    u8(0x81); u8(0xFA); u32(kFrameSamplesMono);
    u8(0x0F); u8(0x83); size_t f_done = c.size(); u32(0);
    u8(0x48); u8(0x39); u8(0xF2);
    u8(0x0F); u8(0x83); size_t f_zero = c.size(); u32(0);
    u8(0x83); u8(0xF9); u8(0x01);
    u8(0x0F); u8(0x84); size_t f_mono = c.size(); u32(0);

    u8(0x48); u8(0x89); u8(0xD0);
    u8(0x48); u8(0x0F); u8(0xAF); u8(0xC1);
    u8(0xF3); u8(0x41); u8(0x0F); u8(0x10); u8(0x04); u8(0x80);
    u8(0xF3); u8(0x41); u8(0x0F); u8(0x10); u8(0x4C); u8(0x80); u8(0x04);
    u8(0xE9); size_t f_store = c.size(); u32(0);

    size_t m_mono = c.size();
    u8(0xF3); u8(0x41); u8(0x0F); u8(0x10); u8(0x04); u8(0x90);
    u8(0x0F); u8(0x28); u8(0xC8);
    u8(0xE9); size_t fm_store = c.size(); u32(0);

    size_t m_zero = c.size();
    u8(0x0F); u8(0x57); u8(0xC0);
    u8(0x0F); u8(0x28); u8(0xC8);

    size_t m_store = c.size();
    u8(0xF3); u8(0x0F); u8(0x11); u8(0x04); u8(0xD7);
    u8(0xF3); u8(0x0F); u8(0x11); u8(0x4C); u8(0xD7); u8(0x04);
    u8(0x48); u8(0xFF); u8(0xC2);
    u8(0xE9); size_t f_loop = c.size(); u32(0);

    size_t done = c.size();
    u8(0x41); u8(0xFF); u8(0x82); u32(kScratchSeqOff);

    u8(0x5F);
    u8(0x5E);
    u8(0x41); u8(0x59);
    u8(0x41); u8(0x58);

    u8(0x66); u8(0x83); u8(0xBD); u32(0x2138); u8(0x01);
    u8(0x48); u8(0x8B); u8(0x8D); u32(0x2188);
    u8(0xFF); u8(0x25); u32(0);
    u64(resume);

    auto rel32 = [&](size_t at, size_t target) {
        uint32_t d = (uint32_t)((int64_t)target - (int64_t)(at + 4));
        memcpy(&c[at], &d, 4);
    };
    rel32(f_done, done);
    rel32(f_zero, m_zero);
    rel32(f_mono, m_mono);
    rel32(f_store, m_store);
    rel32(fm_store, m_store);
    rel32(f_loop, lop);
    return c;
}

static std::vector<uint8_t> BuildStereoCave(uint64_t scratch, uint64_t cfg,
                                            uint64_t stats, uint64_t original)
{
    std::vector<uint8_t> c;
    auto u8 = [&](uint8_t v) { c.push_back(v); };
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) c.push_back(uint8_t(v >> (8 * i))); };
    auto u64 = [&](uint64_t v) { for (int i = 0; i < 8; ++i) c.push_back(uint8_t(v >> (8 * i))); };

    enum { kCopy = 0, kDone, kPass, kMono, kRingCheck, kHold, kHoldReplay,
           kNewFrame, kHaveIdx, kRingLoop, kHoldLoop, kSaveLoop, kLabelCount };
    size_t lbl[kLabelCount] = {};
    std::vector<std::pair<size_t, int>> fix;
    auto jump = [&](int label) {
        u8(0xE9); fix.push_back({ c.size(), label }); u32(0);
    };
    auto jumpCc = [&](uint8_t cc, int label) {
        u8(0x0F); u8(cc);
        fix.push_back({ c.size(), label }); u32(0);
    };

    u8(0x49); u8(0xBB); u64(stats);
    u8(0x49); u8(0xBA); u64(cfg);
    u8(0x49); u8(0xFF); u8(0x03);
    u8(0x49); u8(0x89); u8(0x4B); u8(0x08);
    u8(0x4D); u8(0x89); u8(0x4B); u8(0x18);
    u8(0x48); u8(0x8B); u8(0x44); u8(0x24); u8(0x28);
    u8(0x49); u8(0x89); u8(0x43); u8(0x28);
    u8(0x48); u8(0x8B); u8(0x44); u8(0x24); u8(0x30);
    u8(0x49); u8(0x89); u8(0x43); u8(0x30);
    u8(0x0F); u8(0xB6); u8(0x42); u8(0x32);
    u8(0x41); u8(0x89); u8(0x43); u8(0x20);
    u8(0x49); u8(0x8B); u8(0x00);
    u8(0x49); u8(0x89); u8(0x43); u8(0x38);
    u8(0x49); u8(0x8B); u8(0x40); u8(0x08);
    u8(0x49); u8(0x89); u8(0x43); u8(0x40);

    u8(0x4D); u8(0x89); u8(0x83); u32(kStatsInPtr);
    for (int k = 0; k < kStatsStackCount; ++k) {
        u8(0x48); u8(0x8B); u8(0x84); u8(0x24);
        u32(kStatsStackBase + 8 * k);
        u8(0x49); u8(0x89); u8(0x83);
        u32(kStatsStack + 8 * k);
    }

    const uint8_t kJne = 0x85;
    const uint8_t kJae = 0x83;
    const uint8_t kJe  = 0x84;
    const uint8_t kJbe = 0x86;

    u8(0x80); u8(0x7A); u8(0x32); u8(0x01);
    jumpCc(kJne, kPass);
    u8(0x44); u8(0x89); u8(0xC8);
    u8(0x85); u8(0xC0);
    jumpCc(kJe, kPass);
    u8(0x3D); u32(kFrameSamplesMono);
    u8(0x76); u8(0x05);
    u8(0xB8); u32(kFrameSamplesMono);

    u8(0x53); u8(0x56); u8(0x57); u8(0x51);
    u8(0x41); u8(0x57);
    u8(0x48); u8(0xBE); u64(scratch);
    u8(0x4C); u8(0x8B); u8(0xFA);

    u8(0x8B); u8(0x9E); u32(kScratchSeqOff);
    u8(0x85); u8(0xDB);
    jumpCc(kJe, kRingCheck);
    u8(0x8B); u8(0xBE); u32(kScratchConsOff);
    u8(0x39); u8(0xDF);
    jumpCc(kJe, kRingCheck);
    u8(0x89); u8(0x9E); u32(kScratchConsOff);
    u8(0x49); u8(0xFF); u8(0x83); u32(kStatsCapUsed);
    u8(0x48); u8(0x8D); u8(0xBE); u32(kStereoBufOff);
    u8(0x48); u8(0x8D); u8(0x86); u32(kFrameOutOff);
    u8(0x31); u8(0xC9);
    size_t capLoop = c.size();
    u8(0x81); u8(0xF9); u32(kFrameSamplesMono);
    u8(0x0F); u8(0x83); size_t capDone = c.size(); u32(0);
    u8(0xF3); u8(0x0F); u8(0x10); u8(0x04); u8(0xCF);
    u8(0xF3); u8(0x0F); u8(0x10); u8(0x4C); u8(0xCF); u8(0x04);
    u8(0xF3); u8(0x41); u8(0x0F); u8(0x59); u8(0x42); u8(0x08);
    u8(0xF3); u8(0x41); u8(0x0F); u8(0x59); u8(0x4A); u8(0x0C);
    u8(0xF3); u8(0x0F); u8(0x11); u8(0x04); u8(0xC8);
    u8(0xF3); u8(0x0F); u8(0x11); u8(0x4C); u8(0xC8); u8(0x04);
    u8(0xFF); u8(0xC1);
    u8(0xE9);
    {
        uint32_t d = (uint32_t)((int64_t)capLoop - (int64_t)(c.size() + 4));
        u32(d);
    }
    size_t capAfter = c.size();
    {
        uint32_t d = (uint32_t)((int64_t)capAfter - (int64_t)(capDone + 4));
        memcpy(&c[capDone], &d, 4);
    }
    u8(0x48); u8(0x89); u8(0xC7);
    u8(0xB8); u32(kFrameSamplesMono);
    jump(kDone);

    lbl[kRingCheck] = c.size();

    u8(0x8B); u8(0x9E); u32(kScratchProdOff);
    u8(0x3B); u8(0x9E); u32(kScratchRingOff);
    jumpCc(0x87, kNewFrame);

    lbl[kHold] = c.size();

    u8(0x85); u8(0xDB);
    jumpCc(kJe, kMono);
    u8(0x8B); u8(0x9E); u32(kScratchHoldOff);
    u8(0x83); u8(0xFB); u8(25);
    jumpCc(kJae, kMono);
    lbl[kHoldReplay] = c.size();
    u8(0x83); u8(0xC3); u8(0x01);
    u8(0x89); u8(0x9E); u32(kScratchHoldOff);
    u8(0x4C); u8(0x8D); u8(0xBE); u32(kLastFrameOff);
    u8(0x48); u8(0x8D); u8(0xBE); u32(kFrameOutOff);
    u8(0x31); u8(0xC9);
    lbl[kHoldLoop] = c.size();
    u8(0x49); u8(0x8B); u8(0x04); u8(0xCF);
    u8(0x48); u8(0x89); u8(0x04); u8(0xCF);
    u8(0xFF); u8(0xC1);
    u8(0x81); u8(0xF9); u32(kFrameSamplesMono);
    jumpCc(0x82, kHoldLoop);
    u8(0x49); u8(0xFF); u8(0x83); u32(kStatsRingHold);
    u8(0xB8); u32(kFrameSamplesMono);
    jump(kDone);

    lbl[kNewFrame] = c.size();
    u8(0xC7); u8(0x86); u32(kScratchHoldOff); u32(0);

    u8(0x8B); u8(0x8E); u32(kScratchRingOff);
    u8(0x29); u8(0xCB);
    u8(0x83); u8(0xFB); u8(0x03);
    jumpCc(kJbe, kHaveIdx);
    u8(0x8B); u8(0x9E); u32(kScratchProdOff);
    u8(0x83); u8(0xEB); u8(0x01);
    u8(0x89); u8(0x9E); u32(kScratchRingOff);
    lbl[kHaveIdx] = c.size();
    u8(0x8B); u8(0x9E); u32(kScratchRingOff);
    u8(0x8D); u8(0x43); u8(0x01);
    u8(0x89); u8(0x86); u32(kScratchRingOff);
    u8(0x83); u8(0xE3); u8(0x03);
    u8(0x69); u8(0xDB); u32(kRingSlotBytes);
    u8(0x89); u8(0xD8);
    u8(0x48); u8(0x05); u32(kRingOff);
    u8(0x4C); u8(0x8D); u8(0x3C); u8(0x06);
    u8(0x48); u8(0x8D); u8(0xBE); u32(kFrameOutOff);
    u8(0x31); u8(0xC9);
    lbl[kRingLoop] = c.size();
    u8(0xF3); u8(0x41); u8(0x0F); u8(0x10); u8(0x07);
    u8(0xF3); u8(0x41); u8(0x0F); u8(0x10); u8(0x4F); u8(0x04);
    u8(0xF3); u8(0x0F); u8(0x11); u8(0x04); u8(0xCF);
    u8(0xF3); u8(0x0F); u8(0x11); u8(0x4C); u8(0xCF); u8(0x04);
    u8(0x49); u8(0x83); u8(0xC7); u8(0x08);
    u8(0xFF); u8(0xC1);
    u8(0x81); u8(0xF9); u32(kFrameSamplesMono);
    jumpCc(0x82, kRingLoop);

    u8(0x4C); u8(0x8D); u8(0xBE); u32(kLastFrameOff);
    u8(0x31); u8(0xC9);
    lbl[kSaveLoop] = c.size();
    u8(0x48); u8(0x8B); u8(0x04); u8(0xCF);
    u8(0x49); u8(0x89); u8(0x04); u8(0xCF);
    u8(0xFF); u8(0xC1);
    u8(0x81); u8(0xF9); u32(kFrameSamplesMono);
    jumpCc(0x82, kSaveLoop);
    u8(0x49); u8(0xFF); u8(0x83); u32(kStatsRingSent);
    u8(0xB8); u32(kFrameSamplesMono);
    jump(kDone);

    lbl[kMono] = c.size();
    u8(0x48); u8(0x8D); u8(0xBE); u32(kFrameOutOff);
    u8(0x31); u8(0xC9);
    lbl[kCopy] = c.size();
    u8(0x39); u8(0xC1);
    jumpCc(kJae, kDone);
    u8(0xF3); u8(0x41); u8(0x0F); u8(0x10); u8(0x04); u8(0x88);
    u8(0x0F); u8(0x28); u8(0xC8);
    u8(0xF3); u8(0x41); u8(0x0F); u8(0x59); u8(0x42); u8(0x08);
    u8(0xF3); u8(0x41); u8(0x0F); u8(0x59); u8(0x4A); u8(0x0C);
    u8(0xF3); u8(0x0F); u8(0x11); u8(0x04); u8(0xCF);
    u8(0xF3); u8(0x0F); u8(0x11); u8(0x4C); u8(0xCF); u8(0x04);
    u8(0xFF); u8(0xC1);
    jump(kCopy);

    lbl[kDone] = c.size();

    u8(0x49); u8(0x89); u8(0xBB); u32(kStatsPcmPtr);
    u8(0x41); u8(0x89); u8(0xC1);
    u8(0x45); u8(0x01); u8(0xC9);
    u8(0x45); u8(0x89); u8(0x8B); u32(kStatsPcmLen);
    u8(0x49); u8(0x89); u8(0xF8);
    u8(0x41); u8(0x5F);
    u8(0x59); u8(0x5F); u8(0x5E); u8(0x5B);

    lbl[kPass] = c.size();
    u8(0x41); u8(0x56);
    u8(0x56);
    u8(0x57);
    u8(0x55);
    u8(0x53);
    u8(0x48); u8(0x83); u8(0xEC); u8(0x30);
    u8(0x4C); u8(0x89); u8(0xCB);
    u8(0x48); u8(0x89); u8(0xD7);
    u8(0xFF); u8(0x25); u32(0);
    u64(original);

    for (auto& f : fix) {
        uint32_t disp = (uint32_t)((int64_t)lbl[f.second] - (int64_t)(f.first + 4));
        memcpy(&c[f.first], &disp, 4);
    }
    return c;
}

static std::string WideToUtf8(const wchar_t* w)
{
    if (!w) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, 0);
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    return s;
}

static std::string DeviceName(IMMDevice* dev)
{
    IPropertyStore* ps = nullptr;
    std::string out;
    if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &ps)) && ps) {
        PROPVARIANT v;
        PropVariantInit(&v);
        PROPERTYKEY key = { { 0xA45C254E, 0xDF1C, 0x4EFD,
                              { 0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0 } }, 14 };
        if (SUCCEEDED(ps->GetValue(key, &v)) && v.pwszVal) out = WideToUtf8(v.pwszVal);
        PropVariantClear(&v);
        ps->Release();
    }
    return out;
}

struct RingTarget {
    HANDLE proc;
    uint64_t scratch;
    uint64_t cfg;
    float gainL = 1.0f;
    float gainR = 1.0f;
    float width = 1.0f;
    bool swap = false;
};

static bool ClientCaptureName(const DWORD* pids, int pidCount, std::string& out,
                              bool verbose = false);

struct Biquad {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1[2] = { 0.0, 0.0 }, z2[2] = { 0.0, 0.0 };
};

struct SourceArgs {
    const char* deviceSub;
    bool loopback;
    RingTarget ring[8];
    int ringCount;
    float stage[kFrameSamplesMono * 2];
    uint32_t staged;
    int monoRuns;
    bool panSet;
    bool gainSet;
    float gainDb;
    float lin;
    bool swap;

    float hpHz;
    float presenceDb;
    int pacingPps;
    volatile LONG filtSeq;
    LONG filtApplied;
    int chainLen;
    Biquad chain[4];
    int staleTicks;

    volatile LONG pumpState;
    volatile LONG reconnects;
    volatile LONG lastError;
    char endpoint[192];
    volatile LONG run;
    volatile LONG pkts;
    volatile LONG frames;
    volatile LONG monoFrames;
    volatile LONG failRead;
    volatile LONG failWrite;

    bool debug;
    volatile LONG printedState;
    volatile LONG printedReconnects;
    volatile LONG printedError;
    char printedEndpoint[192];

    char deviceName[64];
    char pendingDevice[64];
    volatile LONG deviceSwitch;

    volatile LONG followClient;
    DWORD clientPids[8];
    int clientPidCount;
    void SetDevice(const char* name)
    {
        size_t n = strlen(name);
        if (n >= sizeof(pendingDevice)) n = sizeof(pendingDevice) - 1;
        memcpy(pendingDevice, name, n);
        pendingDevice[n] = 0;
        InterlockedExchange(&deviceSwitch, 1);
    }
};

static const int kMonoRunsFrames = 10;

static bool SourceIsMono(SourceArgs* a, const float* interleaved, uint32_t pairs,
                         bool* rightLane)
{
    float pl = 0.0f, pr = 0.0f, pd = 0.0f;
    for (uint32_t i = 0; i < pairs; ++i) {
        float l = interleaved[2 * i], r = interleaved[2 * i + 1];
        float al = fabsf(l), ar = fabsf(r), ad = fabsf(l - r);
        if (al > pl) pl = al;
        if (ar > pr) pr = ar;
        if (ad > pd) pd = ad;
    }
    const float peak = pl > pr ? pl : pr;
    const bool flat = peak <= 1e-6f
                   || pr <= pl * 1e-4f
                   || pl <= pr * 1e-4f
                   || pd <= peak * 1e-4f;
    if (flat) {
        if (a->monoRuns < kMonoRunsFrames) ++a->monoRuns;
    } else if (a->monoRuns) {

        --a->monoRuns;
    }
    *rightLane = pr > pl;
    return a->monoRuns >= kMonoRunsFrames;
}

static bool ReadBalance(HANDLE proc, uint64_t cfg, float* gainL, float* gainR, bool* swap,
                        float* width)
{
    if (!cfg) return false;
    DynamicConfig b = {};
    SIZE_T got = 0;
    if (!ReadProcessMemory(proc, (LPCVOID)cfg, &b, sizeof(b), &got) || got != sizeof(b))
        return false;
    if (b.magic != kCfgMagic) return false;
    *gainL = b.gainL;
    *gainR = b.gainR;
    *swap = b.swap != 0;
    *width = b.width;
    return true;
}

static const double kEqPi = 3.14159265358979323846;
static const double kEqRate = 48000.0;

static void BiquadSet(Biquad& f, double b0, double b1, double b2,
                      double a0, double a1, double a2)
{
    f.b0 = b0 / a0; f.b1 = b1 / a0; f.b2 = b2 / a0;
    f.a1 = a1 / a0; f.a2 = a2 / a0;
}

static void MakeHighpass(Biquad& f, double fc)
{
    const double q = 0.70710678118;
    double w = 2.0 * kEqPi * fc / kEqRate;
    double c = cos(w), al = sin(w) / (2.0 * q);
    BiquadSet(f, (1.0 + c) / 2.0, -(1.0 + c), (1.0 + c) / 2.0, 1.0 + al, -2.0 * c, 1.0 - al);
}

static void MakePeak(Biquad& f, double fc, double q, double dB)
{
    double A = pow(10.0, dB / 40.0);
    double w = 2.0 * kEqPi * fc / kEqRate;
    double c = cos(w), al = sin(w) / (2.0 * q);
    BiquadSet(f, 1.0 + al * A, -2.0 * c, 1.0 - al * A, 1.0 + al / A, -2.0 * c, 1.0 - al / A);
}

static void RebuildChain(SourceArgs* a)
{
    const double hp = a->hpHz, pres = a->presenceDb;
    int n = 0;
    if (hp > 0.0) MakeHighpass(a->chain[n++], hp);
    if (pres > 0.0) {
        MakePeak(a->chain[n++], 300.0, 1.0, -3.0);
        MakePeak(a->chain[n++], 3500.0, 0.9, pres);
        if (n < 4) MakePeak(a->chain[n++], 10000.0, 0.7, pres * 0.5);
    }
    a->chainLen = n;
    for (int s = 0; s < n; ++s) {
        a->chain[s].z1[0] = a->chain[s].z1[1] = 0.0;
        a->chain[s].z2[0] = a->chain[s].z2[1] = 0.0;
    }
}

static void RunChain(SourceArgs* a, const float* in, float* out, uint32_t pairs)
{
    for (uint32_t k = 0; k < pairs; ++k) {
        for (int c = 0; c < 2; ++c) {
            double x = in[2 * k + c];
            for (int s = 0; s < a->chainLen; ++s) {
                Biquad& f = a->chain[s];
                double y = f.b0 * x + f.z1[c];
                f.z1[c] = f.b1 * x - f.a1 * y + f.z2[c];
                f.z2[c] = f.b2 * x - f.a2 * y;
                x = y;
            }
            out[2 * k + c] = (float)x;
        }
    }
}

static void PublishRing(SourceArgs* a, const float* interleaved, uint32_t pairs)
{
    if (pairs > kFrameSamplesMono) pairs = kFrameSamplesMono;
    uint32_t pad = kFrameSamplesMono - pairs;
    static const uint8_t kZero[256] = {};
    float derived[kFrameSamplesMono * 2];
    float shaped[kFrameSamplesMono * 2];
    bool rightLane = false;
    const bool mono = SourceIsMono(a, interleaved, pairs, &rightLane);

    const LONG seq = a->filtSeq;
    if (seq != a->filtApplied) {
        a->filtApplied = seq;
        RebuildChain(a);
    }

    const float* in = interleaved;
    if (a->chainLen > 0 && pairs) {
        RunChain(a, interleaved, shaped, pairs);
        in = shaped;
    }
    for (int i = 0; i < a->ringCount; ++i) {
        HANDLE proc = a->ring[i].proc;
        uint64_t ring = a->ring[i].scratch;

        float gl = a->ring[i].gainL, gr = a->ring[i].gainR;
        bool swap = a->ring[i].swap;
        float wd = a->ring[i].width;
        float rl = 0.0f, rr = 0.0f, rw = 1.0f;
        bool rs = false;
        if (ReadBalance(proc, a->ring[i].cfg, &rl, &rr, &rs, &rw)) {
            gl = rl;
            gr = rr;
            swap = rs;
            wd = rw;
            a->ring[i].gainL = gl;
            a->ring[i].gainR = gr;
            a->ring[i].swap = swap;
            a->ring[i].width = wd;
        }

        const bool place = mono && gl != gr;
        const float* src = in;
        if (place || swap || wd != 1.0f || gl != 1.0f || gr != 1.0f || a->chainLen > 0) {
            for (uint32_t k = 0; k < pairs; ++k) {
                float l = in[2 * k], r = in[2 * k + 1];
                if (place) {
                    float v = rightLane ? r : l;
                    l = v;
                    r = v;
                } else if (swap) {
                    float t = l;
                    l = r;
                    r = t;
                }

                if (wd != 1.0f) {
                    float m = (l + r) * 0.5f, s = (l - r) * 0.5f * wd;
                    l = m + s;
                    r = m - s;
                }
                l *= gl;
                r *= gr;
                derived[2 * k] = l;
                derived[2 * k + 1] = r;
            }
            src = derived;
        }
        if (place) InterlockedIncrement(&a->monoFrames);
        uint32_t seq = 0;
        SIZE_T put = 0;
        if (!ReadProcessMemory(proc, (LPCVOID)(ring + kScratchProdOff), &seq, sizeof(seq),
                               nullptr)) {
            InterlockedIncrement(&a->failRead);
            continue;
        }
        uint64_t slot = ring + kRingOff + (uint64_t)(seq & kRingMask) * kRingSlotBytes;
        bool wrote = true;
        if (pairs && !WriteProcessMemory(proc, (LPVOID)slot, src,
                                         (size_t)pairs * 2 * sizeof(float), &put))
            wrote = false;

        uint8_t* dst = (uint8_t*)slot + (size_t)pairs * 2 * sizeof(float);
        size_t left = (size_t)pad * 2 * sizeof(float);
        while (left) {
            size_t n = left < sizeof(kZero) ? left : sizeof(kZero);
            if (!WriteProcessMemory(proc, (LPVOID)dst, kZero, n, &put)) { wrote = false; break; }
            dst += n;
            left -= n;
        }
        uint32_t next = seq + 1;
        if (!WriteProcessMemory(proc, (LPVOID)(ring + kScratchProdOff), &next, sizeof(next),
                                &put))
            wrote = false;
        if (wrote) InterlockedIncrement(&a->frames);
        else InterlockedIncrement(&a->failWrite);
        uint32_t monoCount = (uint32_t)a->monoFrames;
        WriteProcessMemory(proc, (LPVOID)(ring + kScratchMonoOff), &monoCount, sizeof(monoCount),
                           &put);
    }
}

static uint64_t FindScratch(DWORD pid, const ModuleInfo& mi);
static uint64_t FindCfg(DWORD pid, const ModuleInfo& mi, HANDLE proc);

static void RefreshRings(SourceArgs* a)
{
    struct Live { HANDLE h; uint64_t scratch; uint64_t cfg; };
    std::vector<Live> live;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32 pe = { sizeof(pe) };
    for (BOOL ok = Process32First(snap, &pe); ok; ok = Process32Next(snap, &pe)) {
        ModuleInfo mi;
        if (!FindModule(pe.th32ProcessID, "discord_media_core.dll", &mi)) continue;
        HANDLE h = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
                               FALSE, pe.th32ProcessID);
        if (!h) continue;
        uint64_t scratch = FindScratch(pe.th32ProcessID, mi);
        uint64_t cfg = FindCfg(pe.th32ProcessID, mi, h);
        if (!scratch || !cfg) { CloseHandle(h); continue; }
        live.push_back({ h, scratch, cfg });
    }
    CloseHandle(snap);

    bool same = (int)live.size() == a->ringCount;
    for (size_t i = 0; same && i < live.size(); ++i) {
        bool hit = false;
        for (int j = 0; j < a->ringCount && !hit; ++j)
            if (a->ring[j].scratch == live[i].scratch) hit = true;
        if (!hit) same = false;
    }
    if (same) {
        for (Live& l : live) CloseHandle(l.h);
        return;
    }
    for (int i = 0; i < a->ringCount; ++i) CloseHandle(a->ring[i].proc);
    a->ringCount = 0;
    for (size_t i = 0; i < live.size() && a->ringCount < 8; ++i) {
        RingTarget& r = a->ring[a->ringCount];
        r.proc = live[i].h;
        r.scratch = live[i].scratch;
        r.cfg = live[i].cfg;

        r.gainL = r.gainR = a->lin;
        r.swap = a->swap;
        ++a->ringCount;
    }
    for (int i = 0; i < a->ringCount; ++i)
        printf("  [source] ring now %llx  config %llx\n",
               (unsigned long long)a->ring[i].scratch,
               (unsigned long long)a->ring[i].cfg);
}

struct Resamp {
    double pos = 0;
    float pl = 0, pr = 0;
    int carried = 0;
};

static uint32_t MixPairs(const BYTE* data, UINT32 frames, UINT32 ch, UINT32 align,
                         DWORD flags, double step, Resamp* rs, float* out)
{
    if (!ch) ch = 1;
    if (!align) align = ch * 4;
    UINT32 n = 0;
    if (step == 1.0) {
        UINT32 c = frames < kFrameSamplesMono ? frames : kFrameSamplesMono;
        for (UINT32 i = 0; i < c; ++i) {
            const float* s = (const float*)(data + (size_t)i * align);
            float l = ch >= 2 ? s[0] : s[0];
            float r = ch >= 2 ? s[1] : s[0];
            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) l = r = 0.0f;
            out[2 * i] = l;
            out[2 * i + 1] = r;
        }
        return c;
    }
    while (n < kFrameSamplesMono) {
        UINT32 i = (UINT32)rs->pos;
        if (i >= frames) break;
        double t = rs->pos - i;
        const float* s = (const float*)(data + (size_t)i * align);
        float l = ch >= 2 ? s[0] : s[0];
        float r = ch >= 2 ? s[1] : s[0];
        if (flags & AUDCLNT_BUFFERFLAGS_SILENT) l = r = 0.0f;
        if (rs->carried && i == 0) {
            l = (float)(rs->pl + (l - rs->pl) * t);
            r = (float)(rs->pr + (r - rs->pr) * t);
        }
        out[2 * n] = l;
        out[2 * n + 1] = r;
        rs->pl = l;
        rs->pr = r;
        rs->carried = 1;
        ++n;
        rs->pos += step;
    }
    rs->pos -= frames;
    if (rs->pos < 0) rs->pos = 0;
    return n;
}

static bool PickDevice(IMMDeviceEnumerator* en, const char* sub, bool loopback,
                       IMMDevice** out)
{
    if (!sub)
        return en->GetDefaultAudioEndpoint(loopback ? eRender : eCapture,
                                           eConsole, out) == S_OK;
    for (int pass = 0; pass < 2; ++pass) {
        EDataFlow flow = loopback ? eRender : (pass == 0 ? eCapture : eRender);
        IMMDeviceCollection* col = nullptr;
        if (en->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &col) != S_OK || !col)
            continue;
        UINT n = 0;
        col->GetCount(&n);
        for (UINT i = 0; i < n; ++i) {
            IMMDevice* dev = nullptr;
            if (col->Item(i, &dev) != S_OK || !dev) continue;
            std::string name = DeviceName(dev);
            if (name.find(sub) != std::string::npos) {
                col->Release();
                *out = dev;
                return true;
            }
            dev->Release();
        }
        col->Release();
    }
    return false;
}

enum PumpState {
    kPumpStarting = 0,
    kPumpLive = 1,
    kPumpReopening = 2,
    kPumpStopped = 3,
};

static const HRESULT kHrNoEndpoint = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);

struct SourceEndpoint {
    IMMDeviceEnumerator* en = nullptr;
    IMMDevice* dev = nullptr;
    IAudioClient* ac = nullptr;
    IAudioCaptureClient* cap = nullptr;
    WAVEFORMATEX* wfx = nullptr;
    HANDLE wake = nullptr;
    double step = 1.0;
    std::wstring id;
};

static const char* PumpErrorName(HRESULT hr)
{
    switch ((unsigned long)hr) {
    case (unsigned long)AUDCLNT_E_DEVICE_INVALIDATED:     return "device invalidated";
    case (unsigned long)AUDCLNT_E_RESOURCES_INVALIDATED:  return "resources invalidated";
    case (unsigned long)AUDCLNT_E_SERVICE_NOT_RUNNING:    return "audio service not running";
    case (unsigned long)AUDCLNT_E_ENDPOINT_CREATE_FAILED: return "endpoint could not be opened";
    case (unsigned long)AUDCLNT_E_DEVICE_IN_USE:          return "device in use";
    case (unsigned long)AUDCLNT_E_UNSUPPORTED_FORMAT:     return "format not supported";
    case (unsigned long)AUDCLNT_E_BUFFER_ERROR:           return "buffer error";
    case (unsigned long)kHrNoEndpoint:                    return "no endpoint matched";
    }
    return "capture error";
}

static bool EndpointLost(HRESULT hr)
{
    return hr == AUDCLNT_E_DEVICE_INVALIDATED ||
           hr == AUDCLNT_E_RESOURCES_INVALIDATED ||
           hr == AUDCLNT_E_SERVICE_NOT_RUNNING ||
           hr == AUDCLNT_E_ENDPOINT_CREATE_FAILED;
}

static void CloseEndpoint(SourceEndpoint* ep)
{
    if (ep->ac) ep->ac->Stop();
    if (ep->cap) ep->cap->Release();
    if (ep->ac) ep->ac->Release();
    if (ep->dev) ep->dev->Release();
    if (ep->en) ep->en->Release();
    if (ep->wfx) CoTaskMemFree(ep->wfx);
    if (ep->wake) CloseHandle(ep->wake);
    *ep = SourceEndpoint();
}

static bool EndpointId(IMMDevice* dev, std::wstring* out)
{
    out->clear();
    LPWSTR id = nullptr;
    if (dev->GetId(&id) != S_OK || !id) return false;
    *out = id;
    CoTaskMemFree(id);
    return !out->empty();
}

static bool DefaultEndpointId(IMMDeviceEnumerator* en, bool loopback, std::wstring* out)
{
    out->clear();
    if (!en) return false;
    IMMDevice* dev = nullptr;
    if (en->GetDefaultAudioEndpoint(loopback ? eRender : eCapture, eConsole, &dev) != S_OK ||
        !dev)
        return false;
    bool ok = EndpointId(dev, out);
    dev->Release();
    return ok;
}

static HRESULT OpenEndpoint(SourceEndpoint* ep, const SourceArgs* a)
{
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), (void**)&ep->en);
    if (hr != S_OK || !ep->en) { ep->en = nullptr; return hr == S_OK ? E_FAIL : hr; }

    if (!PickDevice(ep->en, a->deviceSub, a->loopback, &ep->dev) || !ep->dev) {
        ep->dev = nullptr;
        return kHrNoEndpoint;
    }
    hr = ep->dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&ep->ac);
    if (hr != S_OK || !ep->ac) { ep->ac = nullptr; return hr == S_OK ? E_FAIL : hr; }
    hr = ep->ac->GetMixFormat(&ep->wfx);
    if (hr != S_OK || !ep->wfx) { ep->wfx = nullptr; return hr == S_OK ? E_FAIL : hr; }

    ep->wake = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    DWORD flags = a->loopback ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0;
    if (ep->wake) flags |= AUDCLNT_STREAMFLAGS_EVENTCALLBACK;

    hr = ep->ac->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 1000000, 0, ep->wfx, nullptr);
    if (hr != S_OK || FAILED(hr)) {
        flags &= ~AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
        hr = ep->ac->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 200000, 0, ep->wfx, nullptr);
    }
    if (hr != S_OK || FAILED(hr)) return hr;
    if (ep->wake && ep->ac->SetEventHandle(ep->wake) != S_OK) {
        CloseHandle(ep->wake);
        ep->wake = nullptr;
    }
    hr = ep->ac->GetService(__uuidof(IAudioCaptureClient), (void**)&ep->cap);
    if (hr != S_OK || !ep->cap) { ep->cap = nullptr; return hr == S_OK ? E_FAIL : hr; }
    hr = ep->ac->Start();
    if (hr != S_OK) return hr;
    ep->step = ep->wfx->nSamplesPerSec
        ? (double)ep->wfx->nSamplesPerSec / 48000.0 : 1.0;
    EndpointId(ep->dev, &ep->id);
    return S_OK;
}

static void PrintPumpStatus(SourceArgs* a, const char* prefix, bool force)
{
    char ep[sizeof(a->endpoint)];
    memcpy(ep, a->endpoint, sizeof(ep));
    const LONG st = a->pumpState;
    ep[sizeof(ep) - 1] = 0;
    if (st != kPumpLive) ep[0] = 0;
    const LONG err = a->lastError;
    const LONG rcs = a->reconnects;
    if (!force && !a->debug &&
        st == a->printedState && err == a->printedError &&
        rcs == a->printedReconnects && !strcmp(ep, a->printedEndpoint))
        return;
    memcpy(a->printedEndpoint, ep, sizeof(a->printedEndpoint));
    a->printedState = st;
    a->printedError = err;
    a->printedReconnects = rcs;
    const char* state = st == kPumpLive ? "live" :
                        st == kPumpReopening ? "reopening" :
                        st == kPumpStopped ? "stopped" : "starting";
    printf("%s %s", prefix, state);
    if (ep[0]) printf(" on \"%s\"", ep);
    printf("%s", a->followClient ? " (following the client input)" : "");
    printf("  reconnects %ld  last error %s\n", (long)a->reconnects,
           err ? PumpErrorName((HRESULT)err) : "none");
    printf("%s   packets %ld  frames %ld  read-fail %ld  write-fail %ld  rings %d  "
           "placed %ld  gain %.1f dB%s\n", prefix, (long)a->pkts, (long)a->frames,
           (long)a->failRead, (long)a->failWrite, a->ringCount, (long)a->monoFrames,
           a->gainSet ? a->gainDb : 0.0f, a->swap ? "  swapped" : "");
}

static int SourceThread(void* raw)
{
    SourceArgs* a = (SourceArgs*)raw;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    SourceEndpoint ep;
    Resamp rs;
    float pairs[960 * 2];
    DWORD lastStatus = GetTickCount();
    DWORD lastPoll = 0;
    DWORD lastFollow = 0;
    DWORD backoffMs = 0;
    int drainFailures = 0;
    bool opened = false;

    while (a->run) {
        DWORD now = GetTickCount();

        if (InterlockedExchange(&a->deviceSwitch, 0)) {
            char next[sizeof(a->deviceName)];
            memcpy(next, a->pendingDevice, sizeof(next));
            next[sizeof(next) - 1] = 0;
            if (_stricmp(next, a->deviceName)) {
                memcpy(a->deviceName, next, sizeof(a->deviceName));
                a->deviceSub = _stricmp(a->deviceName, "default") ? a->deviceName : nullptr;
                if (ep.cap) {
                    printf("  [source] device -> %s; reopening\n", a->deviceName);
                    InterlockedExchange(&a->pumpState, kPumpReopening);
                    a->endpoint[0] = 0;
                    CloseEndpoint(&ep);
                    a->staged = 0;
                    rs = Resamp();
                }
            }
        }

        if (a->followClient && now - lastFollow >= 2000) {
            lastFollow = now;
            std::string want;
            if (ClientCaptureName(a->clientPids, a->clientPidCount, want) &&
                _stricmp(want.c_str(), a->deviceName))
                a->SetDevice(want.c_str());
        }

        if (ep.cap && !a->deviceSub && now - lastPoll >= 2000) {
            lastPoll = now;
            std::wstring cur;
            if (DefaultEndpointId(ep.en, a->loopback, &cur) && cur != ep.id) {
                printf("  [source] default endpoint changed; reopening\n");
                InterlockedExchange(&a->pumpState, kPumpReopening);
                a->endpoint[0] = 0;
                CloseEndpoint(&ep);
                a->staged = 0;
                rs = Resamp();
            }
        }

        if (!ep.cap) {

            InterlockedExchange(&a->pumpState, opened ? kPumpReopening : kPumpStarting);
            HRESULT oh = OpenEndpoint(&ep, a);
            if (oh != S_OK) {
                InterlockedExchange(&a->lastError, (LONG)oh);

                InterlockedExchange(&a->pumpState, kPumpReopening);
                CloseEndpoint(&ep);
                a->endpoint[0] = 0;
                if (!backoffMs)
                    printf("  [source] %s (0x%08lx); retrying\n",
                           PumpErrorName(oh), (unsigned long)oh);

                DWORD waitMs = backoffMs ? backoffMs : 250;
                backoffMs = waitMs >= 2000 ? 2000 : waitMs * 2;
                for (DWORD t = 0; t < waitMs && a->run; t += 50) Sleep(50);
                continue;
            }
            backoffMs = 0;
            drainFailures = 0;
            a->staged = 0;
            rs = Resamp();
            std::string name = DeviceName(ep.dev);
            if (name.size() >= sizeof(a->endpoint)) name.resize(sizeof(a->endpoint) - 1);
            memcpy(a->endpoint, name.c_str(), name.size() + 1);
            InterlockedExchange(&a->lastError, 0);
            if (opened) InterlockedIncrement(&a->reconnects);
            opened = true;
            InterlockedExchange(&a->pumpState, kPumpLive);
            printf("  [source] %s: live (%s, %lu Hz, %u ch)\n",
                   a->reconnects ? "reconnected" : "locked on", name.c_str(),
                   (unsigned long)ep.wfx->nSamplesPerSec, ep.wfx->nChannels);
        }

        bool rebuild = false;
        UINT32 queued = 0;
        HRESULT hr = ep.cap->GetNextPacketSize(&queued);
        if (hr != S_OK) {

            if (EndpointLost(hr) || ++drainFailures >= 3) {
                printf("  [source] %s (0x%08lx); reopening\n",
                       PumpErrorName(hr), (unsigned long)hr);
                InterlockedExchange(&a->lastError, (LONG)hr);
                rebuild = true;
            } else {
                Sleep(10);
            }
        } else if (!queued) {
            drainFailures = 0;

            if (ep.wake) WaitForSingleObject(ep.wake, 50);
            else Sleep(4);
        } else {
            drainFailures = 0;
            InterlockedIncrement(&a->pkts);
            while (queued-- && !rebuild) {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                UINT64 devPos = 0, qpc = 0;
                HRESULT hb = ep.cap->GetBuffer(&data, &frames, &flags, &devPos, &qpc);
                if (hb != S_OK) {
                    if (EndpointLost(hb) || ++drainFailures >= 3) {
                        printf("  [source] %s (0x%08lx); reopening\n",
                               PumpErrorName(hb), (unsigned long)hb);
                        InterlockedExchange(&a->lastError, (LONG)hb);
                        rebuild = true;
                    }
                    break;
                }
                UINT32 off = 0;
                while (off < frames) {
                    UINT32 n = MixPairs(data + (size_t)off * ep.wfx->nBlockAlign, frames - off,
                                        ep.wfx->nChannels, ep.wfx->nBlockAlign, flags, ep.step,
                                        &rs, pairs);
                    if (!n) break;

                    for (UINT32 i = 0; i < n; ) {
                        UINT32 take = n - i;
                        if (take > kFrameSamplesMono - a->staged) take = kFrameSamplesMono - a->staged;
                        memcpy(a->stage + a->staged * 2, pairs + i * 2,
                               (size_t)take * 2 * sizeof(float));
                        a->staged += take;
                        i += take;
                        if (a->staged == kFrameSamplesMono) {
                            PublishRing(a, a->stage, a->staged);
                            a->staged = 0;
                        }
                    }
                    off += n;
                }
                ep.cap->ReleaseBuffer(frames);
            }
        }

        if (rebuild) {

            InterlockedExchange(&a->pumpState, kPumpReopening);
            a->endpoint[0] = 0;
            CloseEndpoint(&ep);
            a->staged = 0;
            rs = Resamp();
            lastPoll = GetTickCount();
            continue;
        }

        now = GetTickCount();
        if (now - lastStatus >= 2000) {
            lastStatus = now;

            bool dead = true;
            for (int i = 0; i < a->ringCount; ++i) {
                uint32_t prod = 0, ring = 0;
                SIZE_T got = 0;
                if (!ReadProcessMemory(a->ring[i].proc,
                                       (LPCVOID)(a->ring[i].scratch + kScratchProdOff),
                                       &prod, sizeof(prod), &got) ||
                    !ReadProcessMemory(a->ring[i].proc,
                                       (LPCVOID)(a->ring[i].scratch + kScratchRingOff),
                                       &ring, sizeof(ring), &got)) {
                    dead = true;
                    continue;
                }
                if (ring != prod) dead = false;
            }
            if (!dead) {
                a->staleTicks = 0;
            } else if (++a->staleTicks >= 3) {
                a->staleTicks = 0;
                RefreshRings(a);
            }
            PrintPumpStatus(a, "  [source]", false);
        }
    }
    InterlockedExchange(&a->pumpState, kPumpStopped);
    a->endpoint[0] = 0;
    CloseEndpoint(&ep);
    CoUninitialize();
    return 0;
}

struct Site {
    const char* name;
    uint32_t rva;
    std::vector<uint8_t> orig;
    std::vector<uint8_t> patch;
};

static bool FitsRel32(uint64_t from, uint64_t to)
{
    int64_t d = (int64_t)to - (int64_t)from;
    return d >= INT32_MIN && d <= INT32_MAX;
}

struct AnchorSet {
    size_t create = 0, bitrate = 0, dtx = 0, fec = 0, mixdown = 0, guard = 0, limiter = 0;
    std::vector<size_t> calls;
};

static bool FindAnchors(const Image& im, AnchorSet& a)
{
    bool ok = true;
    struct A { const char* what; const char* sig; size_t* out; bool required; };
    A list[] = {
        { "encoder create", kSigEncoderCreate, &a.create,   true  },
        { "set_bitrate fn", kSigSetBitrate,    &a.bitrate,  true  },
        { "dtx wrapper",    kSigDtx,           &a.dtx,       true  },
        { "fec wrapper",    kSigFec,           &a.fec,       true  },
        { "mono mixdown",   kSigMixdown,       &a.mixdown,   true  },
    };
    for (A& x : list) {
        std::vector<size_t> hits = FindAll(im.text, im.textSize, x.sig);
        bool found = hits.size() == 1;
        if (found) *x.out = im.textRva + hits[0];
        printf("anchor %-16s %s\n", x.what,
               found ? "ok" : (hits.empty() ? "NOT FOUND" : "AMBIGUOUS"));
        if (!found && x.required) ok = false;
    }

    std::vector<size_t> guard = FindAll(im.text, im.textSize, kSigSilenceGuard);
    a.guard = guard.size() == 1 ? im.textRva + guard[0] + kOffSilenceGuardJbe : 0;
    printf("anchor %-16s %s\n", "silence guard",
           a.guard ? "ok" : "not found (skipped)");
    std::vector<size_t> lim = FindAll(im.text, im.textSize, kSigAgcLimiter);
    a.limiter = lim.size() == 1 ? im.textRva + lim[0] + kOffAgcLimiterImm : 0;
    printf("anchor %-16s %s\n", "agc limiter",
           a.limiter ? "ok" : "not found (skipped)");
    std::vector<size_t> fill = FindAll(im.text, im.textSize, kSigEncodeCallFill);
    std::vector<size_t> sil = FindAll(im.text, im.textSize, kSigEncodeCallSilence);
    a.calls.clear();
    if (fill.size() == 1) a.calls.push_back(im.textRva + fill[0] + kOffEncodeCallFill);
    if (sil.size() == 1) a.calls.push_back(im.textRva + sil[0] + kOffEncodeCallSilence);
    printf("anchor %-16s %s (%zu)\n", "encode calls",
           a.calls.size() == 2 ? "ok" : "BAD", a.calls.size());
    if (a.calls.size() != 2) ok = false;
    return ok;
}

static bool ApplySite(const Target& t, const Image& im, Site& s, bool* changed)
{
    const uint8_t* file = im.At(s.rva, s.orig.size());
    if (!file) return false;

    std::vector<uint8_t> live(s.orig.size());
    if (!t.Read(t.base + s.rva, live.data(), live.size())) {
        printf("  [!] %-16s read failed\n", s.name);
        return false;
    }

    bool isOrig = live == s.orig;
    bool isPatch = live == s.patch;

    if (!isPatch && live.size() >= 6 && live[0] == 0xFF && live[1] == 0x25 &&
        (live[2] == 0 && live[3] == 0 && live[4] == 0 && live[5] == 0 ||
         live[2] == 0x90 && live[3] == 0x90 && live[4] == 0x90 && live[5] == 0x90))
        isPatch = true;

    if (!isPatch && live.size() == 6 && live[0] == 0xE8 && live[5] == 0x90)
        isPatch = true;
    if (!isOrig && !isPatch) {
        printf("  [!] %-16s unexpected bytes\n", s.name);
        return false;
    }
    if (isOrig && !s.patch.empty() && s.patch != s.orig) {
        if (!t.Write(t.base + s.rva, s.patch.data(), s.patch.size())) {
            printf("  [!] %-16s write failed\n", s.name);
            return false;
        }
        *changed = true;
        printf("  [+] %-16s %08x\n", s.name, s.rva);
    } else if (isPatch && live != s.patch) {
        if (!t.Write(t.base + s.rva, s.patch.data(), s.patch.size())) {
            printf("  [!] %-16s rewrite failed\n", s.name);
            return false;
        }
        printf("  [~] %-16s %08x\n", s.name, s.rva);
    } else if (isPatch) {
        printf("  [=] %-16s already\n", s.name);
    }
    return true;
}

struct Balance {
    int panPct = 0;
    float gainDb = 0.0f;
    bool swap = false;
    float gainL = 1.0f;
    float gainR = 1.0f;
};

static Balance MakeBalance(int panPct, float gainDb, bool swap)
{
    Balance b;
    b.panPct = panPct;
    b.gainDb = gainDb;
    b.swap = swap;
    float lin = powf(10.0f, gainDb / 20.0f);

    b.gainL = panPct > 0 ? 1.0f - panPct / 100.0f : 1.0f;
    b.gainR = panPct < 0 ? 1.0f + panPct / 100.0f : 1.0f;
    b.gainL *= lin;
    b.gainR *= lin;
    if (swap) { float t = b.gainL; b.gainL = b.gainR; b.gainR = t; }
    return b;
}

struct RunState {
    std::vector<Site> sites;
    uint32_t caveRva = 0;
};

static void AddTextSite(const Image& im, RunState& rs, const char* name,
                        const char* oldText, const char* newText)
{
    const size_t n = strlen(oldText);
    if (strlen(newText) != n) return;
    const uint8_t* base = im.data.data();
    const size_t size = im.data.size();
    size_t found = 0;
    int count = 0;
    for (size_t i = 0; i + n <= size; ++i) {
        if (base[i] != (uint8_t)oldText[0] || memcmp(base + i, oldText, n)) continue;
        if (++count == 1) found = i; else break;
    }
    if (count != 1) return;
    const uint32_t rva = im.RvaOf(found, n);
    if (!rva) return;
    Site s;
    s.name = name;
    s.rva = rva;
    s.orig.assign(oldText, oldText + n);
    s.patch.assign(newText, newText + n);
    rs.sites.push_back(s);
}

static bool PrepareSites(const Image& im, const AnchorSet& a, RunState& rs)
{
    auto add = [&](const char* name, size_t rva, const char* orig, const char* patch) {
        Site s;
        s.name = name;
        s.rva = (uint32_t)rva;
        s.orig = Hex(orig);
        s.patch = Hex(patch);
        rs.sites.push_back(s);
    };

    add("channels", a.create + kOffEncoderChannels, "41 0F B6 D0 FF C2", "BA 02 00 00 00 90");
    add("channel bits", a.create + kOffEncoderChBits, "44 89 C3", "B3 01 90");
    add("48 kHz", a.create + kOffEncoderFs, "0F B6 C2", "6A 04 58");
    add("application", a.create + kOffEncoderApp, "41 0F B6 C1", "31 C0 90 90");
    add("dtx off", a.dtx + kOffBoolCtlR8, "45 0F B6 C0", "45 31 C0 90");
    add("fec off", a.fec + kOffBoolCtlR8, "45 0F B6 C0", "45 31 C0 90");

    for (size_t c : a.calls) {
        Site s;
        s.name = "encode call";
        s.rva = (uint32_t)c;
        const uint8_t* p = im.At(s.rva, 6);
        if (!p) return false;
        s.orig.assign(p, p + 6);
        s.patch = s.orig;
        rs.sites.push_back(s);
    }

    {
        static const std::vector<uint8_t> kEntryPrologue =
            Hex("41 56 56 57 55 53 48 83 EC 30 4C 89 CB 48 89 D7");
        Site s;
        s.name = "encode entry";
        s.rva = kRvaEncodeEntry;
        const uint8_t* p = im.At(s.rva, kEntryPrologue.size());
        if (!p || memcmp(p, kEntryPrologue.data(), kEntryPrologue.size())) {
            printf("encode entry prologue mismatch\n");
            return false;
        }
        s.orig.assign(p, p + kEntryPrologue.size());
        s.patch.resize(kEntryPrologue.size());
        rs.sites.push_back(s);
    }

    {
        Site s;
        s.name = "encoder ctl";
        s.rva = (uint32_t)a.bitrate;
        const uint8_t* p = im.At(s.rva, 14);
        if (!p) return false;
        s.orig.assign(p, p + 14);
        s.patch = std::vector<uint8_t>(14);
        rs.sites.push_back(s);
    }

    {
        Site s;
        s.name = "capture";
        s.rva = (uint32_t)a.mixdown;
        const uint8_t* p = im.At(s.rva, kCaptureDisplace);
        if (!p) return false;
        s.orig.assign(p, p + kCaptureDisplace);
        s.patch.resize(kCaptureDisplace);
        rs.sites.push_back(s);
    }

    if (a.guard && !gKeepSilenceGuard) {
        Site s;
        s.name = "silence guard";
        s.rva = (uint32_t)a.guard;
        const uint8_t* p = im.At(s.rva, 2);
        if (!p) return false;
        s.orig.assign(p, p + 2);
        s.patch = Hex("EB 00");
        rs.sites.push_back(s);
    }

    if (a.limiter && !gKeepLimiter) {
        Site s;
        s.name = "agc limiter";
        s.rva = (uint32_t)a.limiter;
        const uint8_t* p = im.At(s.rva, 1);
        if (!p) return false;
        s.orig.assign(p, p + 1);
        s.patch = Hex("00");
        rs.sites.push_back(s);
    }

    if (!gKeepBwe) {

        AddTextSite(im, rs, "bwe rtt limit",
                    "MaxRttLimit/limit:1500ms,floor:100kbps/",
                    "MaxRttLimit/limit:9999ms,floor:900kbps/");

        AddTextSite(im, rs, "bwe loss ramp",
                    "BwRampupUpperBoundFactor:1.5/",
                    "BwRampupUpperBoundFactor:3.0/");

        AddTextSite(im, rs, "bwe probe step",
                    "ExponentialProbing/step_size:3/",
                    "ExponentialProbing/step_size:6/");
        AddTextSite(im, rs, "bwe probe first",
                    "InitialProbing/p1:6,p2:0/",
                    "InitialProbing/p1:9,p2:0/");

        AddTextSite(im, rs, "bwe alr growth",
                    "WebRTC-DontIncreaseDelayBasedBweInAlr/Enabled/",
                    "WebRTC-DontIncreaseDelayBasedBweInAlx/Enabled/");
    }

    return true;
}

static uint32_t FindPadRun(const Image& im, size_t need)
{
    size_t run = 0, start = 0;
    for (size_t i = 0; i < im.textSize; ++i) {
        if (im.text[i] == 0xCC) {
            if (!run) start = i;
            ++run;
            if (run >= need) {

                return im.textRva + (uint32_t)start;
            }
        } else {
            run = 0;
        }
    }
    return 0;
}

static bool ReadExistingConfig(const Target& t, DynamicConfig* out,
                               uint64_t* cfgAddrOut = nullptr)
{
    uint8_t entry[16] = {};
    if (!t.Read(t.base + kRvaEncodeEntry, entry, sizeof(entry))) return false;
    if (entry[0] != 0xFF || entry[1] != 0x25) return false;
    uint64_t cave = 0;
    memcpy(&cave, entry + 6, 8);
    if (!cave) return false;
    uint8_t head[20] = {};
    if (!t.Read(cave, head, sizeof(head))) return false;
    if (head[0] != 0x49 || head[1] != 0xBB || head[10] != 0x49 || head[11] != 0xBA) {
        printf("  [!] entry jumps to %llx, no cave header there\n",
               (unsigned long long)cave);
        return false;
    }
    uint64_t cfgAddr = 0;
    memcpy(&cfgAddr, head + 12, 8);
    DynamicConfig c = {};
    if (!t.Read(cfgAddr, &c, sizeof(c))) return false;

    if (c.magic != kCfgMagic || c.version < kCfgVersionMin || c.version > kCfgVersion) {
        printf("  [!] config %llx magic %08x v%u, expected %08x v%u..%u\n",
               (unsigned long long)cfgAddr, c.magic, c.version,
               kCfgMagic, kCfgVersionMin, kCfgVersion);
        return false;
    }
    if (c.version < kCfgVersion) {
        c.complexity = kDefComplexity;
        c.bandwidth = kDefBandwidth;
        c.signal = kDefSignal;
        c.vbr = kDefVbr;
        c.version = kCfgVersion;
    }
    *out = c;
    if (cfgAddrOut) *cfgAddrOut = cfgAddr;
    return true;
}

static bool PatchOne(const Image& im, const AnchorSet& a, DWORD pid,
                     int bitrateKbps, const Balance& bal, int pacingPps, bool revertOnly)
{
    ModuleInfo mi;
    if (!FindModule(pid, "discord_media_core.dll", &mi)) {
        printf("pid %lu: module not loaded\n", pid);
        return false;
    }
    printf("pid %lu: module @ %llx\n", pid, (unsigned long long)mi.base);

    Target t;
    t.pid = pid;
    t.base = mi.base;
    t.proc = OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION |
                         PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!t.proc) {
        printf("  OpenProcess failed (%lu)\n", GetLastError());
        return false;
    }

    RunState rs;
    if (!PrepareSites(im, a, rs)) {
        CloseHandle(t.proc);
        return false;
    }

    if (revertOnly) {
        int n = 0;
        for (Site& s : rs.sites) {
            std::vector<uint8_t> live(s.orig.size());
            if (!t.Read(t.base + s.rva, live.data(), live.size())) continue;
            if (live == s.orig) continue;
            if (t.Write(t.base + s.rva, s.orig.data(), s.orig.size())) {
                printf("  [-] %-16s %08x\n", s.name, s.rva);
                ++n;
            }
        }
        printf("reverted %d site(s)\n", n);
        CloseHandle(t.proc);
        return true;
    }

    DynamicConfig prev = {};
    uint64_t prevCfg = 0;
    bool havePrev = ReadExistingConfig(t, &prev, &prevCfg);
    if (havePrev && prev.bitrate > 0)
        bitrateKbps = prev.bitrate / 1000;

    uint8_t* scratch = (havePrev && prev.scratch) ? (uint8_t*)prev.scratch
        : (uint8_t*)VirtualAllocEx(t.proc, nullptr, kScratchSize,
                                   MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!scratch) {
        printf("  scratch alloc failed (%lu)\n", GetLastError());
        CloseHandle(t.proc);
        return false;
    }

    uint8_t* stats = (havePrev && prev.stats) ? (uint8_t*)prev.stats
        : (uint8_t*)VirtualAllocEx(t.proc, nullptr, 0x1000,
                                   MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!stats) {
        printf("  stats alloc failed (%lu)\n", GetLastError());
        CloseHandle(t.proc);
        return false;
    }

    DynamicConfig* cfg = (havePrev && prevCfg) ? (DynamicConfig*)prevCfg
        : (DynamicConfig*)VirtualAllocEx(t.proc, nullptr, 0x1000,
                                         MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!cfg) {
        printf("  config alloc failed (%lu)\n", GetLastError());
        CloseHandle(t.proc);
        return false;
    }
    if (havePrev)
        printf("  reusing live config @ %llx  ring @ %llx\n",
               (unsigned long long)cfg, (unsigned long long)scratch);

    int32_t cdisp = 0;
    const uint8_t* cp = im.At((uint32_t)(a.bitrate + kOffSetBitrateCall + 1), 4);
    if (!cp) {
        printf("  ctl call site unreadable\n");
        CloseHandle(t.proc);
        return false;
    }
    memcpy(&cdisp, cp, 4);
    uint64_t ctlAddr = t.base + a.bitrate + kOffSetBitrateCall + 5 + cdisp;

    DynamicConfig v = {};
    v.bitrate = bitrateKbps * 1000;
    v.width = havePrev ? prev.width : 1.0f;
    v.gainL = bal.gainL;
    v.gainR = bal.gainR;
    v.half = 0.5f;
    v.magic = kCfgMagic;
    v.version = kCfgVersion;
    v.scratch = (uint64_t)scratch;
    v.stats = (uint64_t)stats;
    v.moduleBase = mi.base;
    v.moduleSize = mi.size;
    v.ctl = ctlAddr;

    v.encoder = havePrev ? prev.encoder : 0;
    v.handle = havePrev ? prev.handle : 0;
    v.quality = havePrev ? prev.quality : 0;
    v.pan = bal.panPct;
    v.gainDb = bal.gainDb;
    v.swap = bal.swap ? 1u : 0u;

    v.complexity = havePrev ? prev.complexity : kDefComplexity;
    v.bandwidth = havePrev ? prev.bandwidth : kDefBandwidth;
    v.signal = havePrev ? prev.signal : kDefSignal;
    v.vbr = havePrev ? prev.vbr : kDefVbr;
    v.reserved6C = 0u;
    v.pacingPps = havePrev ? prev.pacingPps : pacingPps;
    if (!t.Write((uint64_t)cfg, &v, sizeof(v))) {
        printf("  config write failed\n");
        CloseHandle(t.proc);
        return false;
    }

    auto allocCave = [&](const std::vector<uint8_t>& code, uint8_t** out) -> bool {
        *out = (uint8_t*)VirtualAllocEx(t.proc, nullptr, 0x1000,
                                        MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!*out) {
            printf("  cave alloc failed (%lu)\n", GetLastError());
            return false;
        }
        if (!t.Write((uint64_t)*out, code.data(), code.size())) {
            printf("  cave write failed\n");
            return false;
        }
        std::vector<uint8_t> back(code.size());
        if (!t.Read((uint64_t)*out, back.data(), back.size()) || back != code) {
            printf("  cave verify failed\n");
            return false;
        }
        return true;
    };

    uint8_t* padAbs = nullptr;
    uint8_t* capAbs = nullptr;
    std::vector<uint8_t> cave = BuildStereoCave((uint64_t)scratch, (uint64_t)cfg,
                                                (uint64_t)stats,
                                                t.base + kRvaEncodeEntry + 16);
    if (!allocCave(cave, &padAbs)) {
        CloseHandle(t.proc);
        return false;
    }
    std::vector<uint8_t> capCave = BuildCaptureCave((uint64_t)scratch, (uint64_t)stats,
                                                    t.base + a.mixdown + kCaptureDisplace);
    if (!allocCave(capCave, &capAbs)) {
        CloseHandle(t.proc);
        return false;
    }

    for (Site& s : rs.sites) {
        if (!strcmp(s.name, "encode entry")) {
            s.patch[0] = 0xFF;
            s.patch[1] = 0x25;
            memset(&s.patch[2], 0, 4);
            memcpy(&s.patch[6], &padAbs, 8);
            s.patch[14] = 0x90;
            s.patch[15] = 0x90;
        } else if (!strcmp(s.name, "capture")) {
            s.patch[0] = 0xFF;
            s.patch[1] = 0x25;
            memset(&s.patch[2], 0, 4);
            memcpy(&s.patch[6], &capAbs, 8);
            s.patch[14] = 0x90;
        }
    }

    {
        std::vector<uint8_t> body = BuildEncoderCtlBody((uint64_t)cfg, ctlAddr);
        uint8_t* bodyMem = (uint8_t*)VirtualAllocEx(t.proc, nullptr, 0x1000,
                                                    MEM_COMMIT | MEM_RESERVE,
                                                    PAGE_EXECUTE_READWRITE);
        if (!bodyMem || !t.Write((uint64_t)bodyMem, body.data(), body.size())) {
            printf("  encoder ctl cave failed\n");
            CloseHandle(t.proc);
            return false;
        }
        uint8_t jmp[14] = { 0xFF, 0x25, 0, 0, 0, 0 };
        uint64_t bodyAddr = (uint64_t)bodyMem;
        memcpy(jmp + 6, &bodyAddr, 8);
        for (Site& s : rs.sites)
            if (!strcmp(s.name, "encoder ctl"))
                s.patch.assign(jmp, jmp + sizeof(jmp));
    }
    printf("  config @ %llx  pan %+d  gain %+.1f dB%s  bitrate %d kbps\n",
           (unsigned long long)cfg, bal.panPct, bal.gainDb,
           bal.swap ? "  swapped" : "", bitrateKbps);

    printf("\npatching:\n");
    bool ok = true;
    bool changed = false;
    for (Site& s : rs.sites) {
        bool c = false;
        if (!ApplySite(t, im, s, &c)) ok = false;
        changed = changed || c;
    }
    if (changed) {

        printf("\nrejoin voice (or restart the client) so a new encoder is built\n");
    }
    CloseHandle(t.proc);
    return ok;
}

struct ModRange {
    uint64_t base;
    uint64_t size;
    std::string name;
};

static void LoadModules(DWORD pid, std::vector<ModRange>& out)
{
    out.clear();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return;
    MODULEENTRY32 me = { sizeof(me) };
    for (BOOL ok = Module32First(snap, &me); ok; ok = Module32Next(snap, &me))
        out.push_back({ (uint64_t)me.modBaseAddr, (uint64_t)me.modBaseSize, me.szModule });
    CloseHandle(snap);
}

static bool ResolveAddr(DWORD pid, uint64_t addr, char* name, size_t cap, uint64_t* rva)
{
    static DWORD cachedPid = 0;
    static std::vector<ModRange> mods;
    if (cachedPid != pid) {
        LoadModules(pid, mods);
        cachedPid = pid;
    }
    for (size_t i = 0; i < mods.size(); ++i) {
        if (addr >= mods[i].base && addr < mods[i].base + mods[i].size) {
            strncpy(name, mods[i].name.c_str(), cap - 1);
            name[cap - 1] = 0;
            *rva = addr - mods[i].base;
            return true;
        }
    }
    return false;
}

static bool PrintStats(const Image& im, const AnchorSet& a, DWORD pid)
{
    ModuleInfo mi;
    if (!FindModule(pid, "discord_media_core.dll", &mi)) return false;
    Target t;
    t.pid = pid;
    t.base = mi.base;
    t.proc = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!t.proc) {
        printf("  OpenProcess failed (%lu)\n", GetLastError());
        return false;
    }

    uint8_t ent[14] = {};
    if (!t.Read(t.base + kRvaEncodeEntry, ent, sizeof(ent)) ||
        ent[0] != 0xFF || ent[1] != 0x25) {
        printf("  encode entry not patched\n");
        CloseHandle(t.proc);
        return false;
    }
    uint64_t padAbs = 0;
    memcpy(&padAbs, ent + 6, 8);
    uint8_t head[20] = {};
    if (!t.Read(padAbs, head, sizeof(head)) || head[0] != 0x49 || head[1] != 0xBB) {
        printf("  cave not present at %llx\n", (unsigned long long)padAbs);
        CloseHandle(t.proc);
        return false;
    }
    uint64_t stats = 0;
    memcpy(&stats, head + 2, 8);
    uint64_t cfg = 0;
    memcpy(&cfg, head + 12, 8);

    uint64_t capCave = 0, scratch = 0;
    {
        uint8_t site[14] = {};
        if (t.Read(t.base + a.mixdown, site, sizeof(site)) &&
            site[0] == 0xFF && site[1] == 0x25) {
            memcpy(&capCave, site + 6, 8);
            uint8_t capHead[20] = {};
            if (t.Read(capCave, capHead, sizeof(capHead)) &&
                capHead[0] == 0x49 && capHead[1] == 0xBB)
                memcpy(&scratch, capHead + 12, 8);
        }
    }

    uint64_t v[40] = {};
    if (!t.Read(stats, v, sizeof(v))) {
        printf("  stats read failed at %llx\n", (unsigned long long)stats);
        CloseHandle(t.proc);
        return false;
    }
    printf("  cave  @ %llx  stats @ %llx\n", (unsigned long long)padAbs,
           (unsigned long long)stats);
    printf("  calls %llu  result %llx  r9 %llu  chbits %llu\n",
           (unsigned long long)v[0], (unsigned long long)v[1],
           (unsigned long long)v[3], (unsigned long long)v[4]);
    printf("  packet %llx  cap %llu\n",
           (unsigned long long)v[5], (unsigned long long)v[6]);

    if (cfg) {
        DynamicConfig c = {};
        if (t.Read(cfg, &c, sizeof(c)))
            printf("  config @ %llx  bitrate %d  L %.3f  R %.3f\n",
                   (unsigned long long)cfg, c.bitrate, c.gainL, c.gainR);
    }
    if (capCave) {
        float L = 0.0f, R = 0.0f;
        memcpy(&L, &v[kStatsCapL / 8], 4);
        memcpy(&R, &v[kStatsCapR / 8], 4);
        printf("  capture @ %llx  scratch @ %llx\n", (unsigned long long)capCave,
               (unsigned long long)scratch);
        printf("  mixdown calls %llu  capture ch %llu  samples %llu  ptr %llx\n",
               (unsigned long long)v[kStatsMixCalls / 8],
               (unsigned long long)v[kStatsCapCh / 8],
               (unsigned long long)v[kStatsCapCount / 8],
               (unsigned long long)v[kStatsCapPtr / 8]);
        printf("  sent from capture %llu frame(s)\n",
               (unsigned long long)v[kStatsCapUsed / 8]);
        printf("  sent from source  %llu frame(s)   replayed %llu\n",
               (unsigned long long)v[kStatsRingSent / 8],
               (unsigned long long)v[kStatsRingHold / 8]);
        printf("  capture frames %llu  L %+.6f  R %+.6f  %s\n",
               (unsigned long long)v[kStatsCapFrames / 8], (double)L, (double)R,
               (L != R) ? "real stereo" : "channels identical");
        if (scratch) {
            uint32_t sc[8] = {};
            if (t.Read(scratch + kScratchSeqOff, sc, sizeof(sc)))
                printf("  scratch seq %u  consumed %u  frames %u  ch %u  ring %u/%u  "
                       "mono %u  hold %u\n",
                       sc[0], sc[1], sc[2], sc[3], sc[4], sc[5], sc[6], sc[7]);
            float lr[6] = {};
            if (t.Read(scratch + kStereoBufOff, lr, sizeof(lr)))
                printf("  captured L/R %+.6f/%+.6f  %+.6f/%+.6f  %+.6f/%+.6f\n",
                       lr[0], lr[1], lr[2], lr[3], lr[4], lr[5]);
            static float slot[kRingSlotBytes / 4] = {};
            if (sc[4] && t.Read(scratch + kRingOff +
                                (uint64_t)((sc[4] - 1) & kRingMask) * kRingSlotBytes,
                                slot, sizeof(slot))) {
                float pl = 0.0f, pr = 0.0f;
                for (int i = 0; i < int(kRingSlotBytes / 8); ++i) {
                    float al = fabsf(slot[2 * i]), ar = fabsf(slot[2 * i + 1]);
                    if (al > pl) pl = al;
                    if (ar > pr) pr = ar;
                }
                printf("  ring    L/R %+.6f/%+.6f  %+.6f/%+.6f  peak L %.4f R %.4f\n",
                       slot[0], slot[1], slot[2], slot[3], pl, pr);

                const float peak = pl > pr ? pl : pr;
                const char* what;
                if (peak <= 1e-6f) what = "silent (both lanes digital zero)";
                else if (pr <= pl * 1e-4f) what = "right lane dead, mono on the left";
                else if (pl <= pr * 1e-4f) what = "left lane dead, mono on the right";
                else if (fabsf(pl - pr) <= peak * 1e-4f) what = "both lanes identical (mono)";
                else what = "real stereo, forwarded untouched";
                printf("  source: %s\n", what);
            }
        }
    }

    if (v[0]) {
        uint32_t res[4] = {};
        if (t.Read(v[1], res, sizeof(res)))
            printf("  result[0] %08x  result[1] %08x  result[2] %08x  result[3] %08x\n",
                   res[0], res[1], res[2], res[3]);
        else
            printf("  result read failed at %llx\n", (unsigned long long)v[1]);
    }

    if (v[5]) {
        uint8_t pkt[16] = {};
        if (t.Read(v[5], pkt, sizeof(pkt))) {
            printf("  pkt bytes");
            for (int i = 0; i < 16; ++i) printf(" %02x", pkt[i]);
            printf("\n  toc %02x: config %d, %s, code %d\n",
                   pkt[0], pkt[0] >> 3, (pkt[0] & 4) ? "stereo" : "mono",
                   pkt[0] & 3);
        }
    }
    {
        float in[4] = {};
        if (t.Read(stats + 0x38, in, sizeof(in)))
            printf("  pcm[0..3] %+.6f %+.6f %+.6f %+.6f\n",
                   in[0], in[1], in[2], in[3]);
    }

    {
        char name[64] = {};
        uint64_t rva = 0;
        uint64_t inPtr = v[kStatsInPtr / 8];
        printf("  mono in %llx", (unsigned long long)inPtr);
        if (inPtr && ResolveAddr(pid, inPtr, name, sizeof(name), &rva))
            printf("  (%s+%llx, heap)", name, (unsigned long long)rva);
        printf("\n  host stack from rsp+%02x\n", kStatsStackBase);
        for (int k = 0; k < kStatsStackCount; ++k) {
            uint64_t val = v[(kStatsStack + 8 * k) / 8];
            if (!val) continue;
            printf("    +%02x %016llx", kStatsStackBase + 8 * k, (unsigned long long)val);
            if (ResolveAddr(pid, val, name, sizeof(name), &rva))
                printf("  %s+%llx", name, (unsigned long long)rva);
            printf("\n");
        }
    }

    {
        uint64_t fp = v[kStatsPcmPtr / 8];
        uint32_t n = (uint32_t)v[kStatsPcmLen / 8];
        if (fp && n >= 4) {
            float fr[4] = {};
            if (t.Read(fp, fr, sizeof(fr)))
                printf("  encoder frame %u floats  L0 %+.6f  R0 %+.6f  L1 %+.6f  R1 %+.6f  %s\n",
                       n, fr[0], fr[1], fr[2], fr[3],
                       (fr[0] != fr[1] || fr[2] != fr[3]) ? "L/R differ"
                                                          : "L/R identical");
        }
    }

    {
        const uint64_t calls0 = v[0];
        const uint64_t sent0 = v[kStatsRingSent / 8];
        const uint64_t hold0 = v[kStatsRingHold / 8];
        uint32_t prod0 = 0, prod1 = 0;
        if (scratch) t.Read(scratch + kScratchProdOff, &prod0, sizeof(prod0));
        Sleep(1000);
        uint64_t v2[40] = {};
        if (t.Read(stats, v2, sizeof(v2))) {
            if (scratch) t.Read(scratch + kScratchProdOff, &prod1, sizeof(prod1));
            const long dc = (long)(v2[0] - calls0);
            const long ds = (long)(v2[kStatsRingSent / 8] - sent0);
            const long dh = (long)(v2[kStatsRingHold / 8] - hold0);
            printf("  per s   calls %+ld  from pump %+ld  replayed %+ld  host frame %+ld  "
                   "pump wrote %+ld (50/s = in step)\n", dc, ds, dh, dc - ds - dh,
                   (long)(prod1 - prod0));
        }
    }
    CloseHandle(t.proc);
    return true;
}

static uint64_t FindScratch(DWORD pid, const ModuleInfo& mi)
{
    Target t;
    t.pid = pid;
    t.base = mi.base;
    t.proc = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ, FALSE, pid);
    if (!t.proc) return 0;
    DynamicConfig c = {};
    bool ok = ReadExistingConfig(t, &c) && c.scratch;
    CloseHandle(t.proc);
    return ok ? c.scratch : 0;
}

static uint64_t FindCfg(DWORD pid, const ModuleInfo& mi, HANDLE proc)
{
    Target t;
    t.pid = pid;
    t.base = mi.base;
    t.proc = proc;
    uint8_t entry[16] = {};
    if (!t.Read(t.base + kRvaEncodeEntry, entry, sizeof(entry))) return 0;
    if (entry[0] != 0xFF || entry[1] != 0x25) return 0;
    uint64_t cave = 0;
    memcpy(&cave, entry + 6, 8);
    uint8_t head[20] = {};
    if (!cave || !t.Read(cave, head, sizeof(head))) return 0;
    if (head[0] != 0x49 || head[1] != 0xBB || head[10] != 0x49 || head[11] != 0xBA) return 0;
    uint64_t cfg = 0;
    memcpy(&cfg, head + 12, 8);
    return cfg;
}

struct SrcDev {
    std::string name;
    bool render;
};

static bool ListDevices(std::vector<SrcDev>& out);

static bool ClientCaptureName(const DWORD* pids, int pidCount, std::string& out,
                              bool verbose)
{
    if (!pids || pidCount <= 0) return false;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* en = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator), (void**)&en)) || !en)
        return false;
    bool found = false;
    std::string idle;
    IMMDeviceCollection* col = nullptr;
    if (SUCCEEDED(en->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &col)) && col) {
        UINT n = 0;
        col->GetCount(&n);
        for (UINT i = 0; i < n && !found; ++i) {
            IMMDevice* dev = nullptr;
            if (col->Item(i, &dev) != S_OK || !dev) continue;
            IAudioSessionManager2* mgr = nullptr;
            if (SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL,
                                        nullptr, (void**)&mgr)) && mgr) {
                IAudioSessionEnumerator* ses = nullptr;
                if (SUCCEEDED(mgr->GetSessionEnumerator(&ses)) && ses) {
                    int count = 0;
                    ses->GetCount(&count);
                    for (int s = 0; s < count && !found; ++s) {
                        IAudioSessionControl* ctl = nullptr;
                        if (ses->GetSession(s, &ctl) != S_OK || !ctl) continue;
                        IAudioSessionControl2* ctl2 = nullptr;
                        if (SUCCEEDED(ctl->QueryInterface(__uuidof(IAudioSessionControl2),
                                                          (void**)&ctl2)) && ctl2) {
                            DWORD pid = 0;
                            AudioSessionState state = AudioSessionStateInactive;
                            ctl2->GetProcessId(&pid);
                            ctl2->GetState(&state);
                            if (pid)
                                for (int k = 0; k < pidCount; ++k)
                                    if (pid == pids[k]) {
                                        const std::string name = DeviceName(dev);

                                        if (!name.empty() && state == AudioSessionStateActive) {
                                            out = name;
                                            found = true;
                                            if (verbose)
                                                printf("  [source] client capture session: "
                                                       "pid %lu active on \"%s\"\n",
                                                       (unsigned long)pid, name.c_str());
                                        } else if (!name.empty() && idle.empty()) {
                                            idle = name;
                                        }
                                        break;
                                    }
                            ctl2->Release();
                        }
                        ctl->Release();
                    }
                    ses->Release();
                }
                mgr->Release();
            }
            dev->Release();
        }
        col->Release();
    }
    en->Release();
    CoUninitialize();
    if (!found && !idle.empty()) {
        out = idle;
        found = true;
        if (verbose)
            printf("  [source] client capture session idle on \"%s\"\n", idle.c_str());
    }
    return found;
}

static void DumpSessions()
{
    IMMDeviceEnumerator* en = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator), (void**)&en)) || !en) {
        printf("MMDeviceEnumerator failed\n");
        return;
    }
    IMMDeviceCollection* col = nullptr;
    if (SUCCEEDED(en->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &col)) && col) {
        UINT n = 0;
        col->GetCount(&n);
        for (UINT i = 0; i < n; ++i) {
            IMMDevice* dev = nullptr;
            if (col->Item(i, &dev) != S_OK || !dev) continue;
            printf("capture \"%s\"\n", DeviceName(dev).c_str());
            IAudioSessionManager2* mgr = nullptr;
            if (SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL,
                                        nullptr, (void**)&mgr)) && mgr) {
                IAudioSessionEnumerator* ses = nullptr;
                if (SUCCEEDED(mgr->GetSessionEnumerator(&ses)) && ses) {
                    int count = 0;
                    ses->GetCount(&count);
                    if (!count) printf("  no sessions\n");
                    for (int s = 0; s < count; ++s) {
                        IAudioSessionControl* ctl = nullptr;
                        if (ses->GetSession(s, &ctl) != S_OK || !ctl) continue;
                        IAudioSessionControl2* ctl2 = nullptr;
                        DWORD pid = 0;
                        AudioSessionState st = AudioSessionStateInactive;
                        if (SUCCEEDED(ctl->QueryInterface(__uuidof(IAudioSessionControl2),
                                                          (void**)&ctl2)) && ctl2) {
                            ctl2->GetProcessId(&pid);
                            ctl2->GetState(&st);
                            ctl2->Release();
                        }
                        printf("  pid %-6lu %s\n", (unsigned long)pid,
                               st == AudioSessionStateActive ? "active" :
                               st == AudioSessionStateInactive ? "inactive" : "expired");
                        ctl->Release();
                    }
                    ses->Release();
                }
                mgr->Release();
            }
            dev->Release();
        }
        col->Release();
    }
    en->Release();
}

static const char* AutoSourceName(const DWORD* pids, int pidCount)
{
    static std::string chosen;
    if (ClientCaptureName(pids, pidCount, chosen, true)) return chosen.c_str();
    std::vector<SrcDev> devs;
    if (ListDevices(devs)) {
        for (const SrcDev& d : devs) {
            if (!d.render && d.name.find("CABLE Output") != std::string::npos) {
                chosen = d.name;
                return chosen.c_str();
            }
        }
    }
    chosen = "default";
    return chosen.c_str();
}

static bool ListDevices(std::vector<SrcDev>& out)
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* en = nullptr;
    bool ok = false;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), (void**)&en);
    if (hr == S_OK && en) {
        for (int pass = 0; pass < 2; ++pass) {
            IMMDeviceCollection* col = nullptr;
            hr = en->EnumAudioEndpoints(pass == 0 ? eRender : eCapture,
                                        DEVICE_STATE_ACTIVE, &col);
            if (hr == S_OK && col) {
                UINT n = 0;
                col->GetCount(&n);
                for (UINT i = 0; i < n; ++i) {
                    IMMDevice* dev = nullptr;
                    if (col->Item(i, &dev) == S_OK && dev) {
                        SrcDev d;
                        d.name = DeviceName(dev);
                        d.render = pass == 0;
                        out.push_back(d);
                        dev->Release();
                    }
                }
                col->Release();
                ok = true;
            } else {
                printf("  enum %s failed: hr 0x%08lX\n",
                       pass == 0 ? "render" : "capture", (unsigned long)hr);
            }
        }
        en->Release();
    } else {
        printf("  MMDeviceEnumerator failed: hr 0x%08lX\n", (unsigned long)hr);
    }
    CoUninitialize();
    return ok;
}

#ifndef XCON_CAVES_ONLY

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")

namespace xdb {

static const uint32_t kEntryRva = 0x2c2e530;
static const uint8_t kPrologue[17] = {
    0x40, 0x55,
    0x41, 0x54,
    0x41, 0x55,
    0x41, 0x56,
    0x41, 0x57,
    0x48, 0x81, 0xEC, 0xF0, 0x00, 0x00, 0x00
};
static const size_t kPatchLen = 13;

static const uint32_t kCounterOff = 0x0;
static const uint32_t kRingOff    = 0x100;
static const uint32_t kRingSlots  = 256;
static const uint32_t kSlotBytes  = 64;
static const uint32_t kCodeOff    = 0x8000;
static const uint32_t kPcmOff     = 0x10000;
static const uint32_t kPcmSlot    = 0x4000;
static const uint32_t kPcmMaxFloats = 0x1000;
static const SIZE_T kAllocSize    = kPcmOff + (SIZE_T)kRingSlots * kPcmSlot;

struct Slot {
    uint64_t st;
    uint64_t pcm;
    uint64_t frame;
    uint64_t len;
    uint64_t ret;
    uint8_t ready;
    uint8_t pad[7];
};

struct Tap {
    DWORD pid = 0;
    HANDLE proc = nullptr;
    uint8_t* base = nullptr;
    uint8_t* cave = nullptr;
    uint8_t orig[kPatchLen] = {};
    uint32_t lastSeq = 0;
    DWORD stuckAt = 0;
    bool patched = false;
    uint64_t skipped = 0;
};

static volatile LONG gRun = 1;

struct Emit {
    std::vector<uint8_t> c;
    void u8(uint8_t v) { c.push_back(v); }
    void u32(uint32_t v) { for (int i = 0; i < 4; ++i) c.push_back(uint8_t(v >> (8 * i))); }
    void u64(uint64_t v) { for (int i = 0; i < 8; ++i) c.push_back(uint8_t(v >> (8 * i))); }
    void bytes(std::initializer_list<uint8_t> b) { for (uint8_t x : b) c.push_back(x); }
};

static std::vector<uint8_t> BuildEntryCave(uint64_t recBase, uint64_t postAddr, uint64_t backAddr)
{
    Emit e;
    e.bytes({0x65, 0x8B, 0x04, 0x25, 0x48, 0x00, 0x00, 0x00});
    e.bytes({0x83, 0xE0, 0x3F});
    e.bytes({0xC1, 0xE0, 0x07});
    e.bytes({0x49, 0xBA}); e.u64(recBase);
    e.bytes({0x49, 0x01, 0xC2});
    e.bytes({0x4C, 0x8B, 0x1C, 0x24});
    e.bytes({0x4D, 0x89, 0x1A});
    e.bytes({0x49, 0x89, 0x4A, 0x08});
    e.bytes({0x4D, 0x89, 0x4A, 0x10});
    e.bytes({0x4C, 0x8B, 0x5C, 0x24, 0x28});
    e.bytes({0x4D, 0x89, 0x5A, 0x18});
    e.bytes({0x4D, 0x89, 0x42, 0x20});
    e.bytes({0x49, 0xBB}); e.u64(postAddr);
    e.bytes({0x4C, 0x89, 0x1C, 0x24});

    e.bytes({0x40, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57});
    e.bytes({0x48, 0x81, 0xEC, 0xF0, 0x00, 0x00, 0x00});
    e.bytes({0x49, 0xBB}); e.u64(backAddr);
    e.bytes({0x41, 0xFF, 0xE3});
    return e.c;
}

static std::vector<uint8_t> BuildReturnCave(uint64_t counterAddr, uint64_t ringAddr, uint64_t recBase)
{
    Emit e;
    e.bytes({0x65, 0x8B, 0x14, 0x25, 0x48, 0x00, 0x00, 0x00});
    e.bytes({0x83, 0xE2, 0x3F});
    e.bytes({0xC1, 0xE2, 0x07});
    e.bytes({0x49, 0xBA}); e.u64(recBase);
    e.bytes({0x49, 0x01, 0xD2});
    e.bytes({0x49, 0xBB}); e.u64(counterAddr);
    e.bytes({0x41, 0x8B, 0x0B});
    e.bytes({0x83, 0xC1, 0x01});
    e.bytes({0x41, 0x89, 0x0B});
    e.bytes({0x81, 0xE1}); e.u32(kRingSlots - 1);
    e.bytes({0x48, 0xC1, 0xE1, 0x06});
    e.bytes({0x48, 0xBA}); e.u64(ringAddr);
    e.bytes({0x48, 0x01, 0xCA});
    e.bytes({0x49, 0x8B, 0x4A, 0x08});
    e.bytes({0x48, 0x89, 0x0A});
    e.bytes({0x49, 0x8B, 0x4A, 0x10});
    e.bytes({0x48, 0x89, 0x4A, 0x08});
    e.bytes({0x49, 0x8B, 0x4A, 0x18});
    e.bytes({0x48, 0x89, 0x4A, 0x10});
    e.bytes({0x49, 0x8B, 0x4A, 0x20});
    e.bytes({0x48, 0x89, 0x4A, 0x18});
    e.bytes({0x48, 0x89, 0x42, 0x20});
    e.bytes({0x4D, 0x8B, 0x1A});
    e.bytes({0x41, 0xFF, 0xE3});
    return e.c;
}

static std::vector<uint8_t> BuildWrapperCave(uint64_t counterAddr, uint64_t ringAddr, uint64_t pcmAddr,
                                             uint64_t resumeAddr)
{
    Emit e;
    auto patch32 = [&](size_t at, int32_t v) {
        for (int i = 0; i < 4; ++i) e.c[at + i] = uint8_t((uint32_t)v >> (8 * i));
    };

    e.bytes({0x53});
    e.bytes({0x56});
    e.bytes({0x57});
    e.bytes({0x41, 0x54});
    e.bytes({0x41, 0x55});
    e.bytes({0x41, 0x56});
    e.bytes({0x48, 0x83, 0xEC, 0x38});
    e.bytes({0x48, 0x89, 0xCB});
    e.bytes({0x4C, 0x89, 0xCE});
    e.bytes({0x4D, 0x89, 0xC4});

    e.bytes({0xB8, 0x00, 0x01, 0x00, 0x00});
    e.bytes({0x48, 0x85, 0xD2});
    e.bytes({0x74, 0x03});
    e.bytes({0x0F, 0xB6, 0x02});
    e.bytes({0x41, 0x89, 0xC5});

    e.bytes({0x48, 0x8B, 0x84, 0x24}); e.u32(0x90);
    e.bytes({0x48, 0x89, 0x44, 0x24, 0x20});
    e.bytes({0x48, 0x8B, 0x84, 0x24}); e.u32(0x98);
    e.bytes({0x48, 0x89, 0x44, 0x24, 0x28});

    e.bytes({0xE8});
    const size_t callRel = e.c.size();
    e.u32(0);
    e.bytes({0x41, 0x89, 0xC6});
    e.bytes({0x85, 0xC0});
    e.bytes({0x0F, 0x8E});
    const size_t jleRel = e.c.size();
    e.u32(0);

    e.bytes({0x49, 0xBA}); e.u64(counterAddr);
    e.bytes({0xB8, 0x01, 0x00, 0x00, 0x00});
    e.bytes({0xF0, 0x41, 0x0F, 0xC1, 0x02});
    e.bytes({0x25}); e.u32(kRingSlots - 1);
    e.bytes({0x89, 0xC1});
    e.bytes({0x48, 0xC1, 0xE0, 0x06});
    e.bytes({0x49, 0xBB}); e.u64(ringAddr);
    e.bytes({0x49, 0x01, 0xC3});
    e.bytes({0x48, 0xC1, 0xE1, 0x0E});
    e.bytes({0x48, 0xBF}); e.u64(pcmAddr);
    e.bytes({0x48, 0x01, 0xCF});
    e.bytes({0x49, 0x89, 0xFA});
    e.bytes({0x8B, 0x4B, 0x08});
    e.bytes({0x83, 0xF9, 0x02});
    e.bytes({0x7E, 0x05});
    e.bytes({0xB9, 0x02, 0x00, 0x00, 0x00});
    e.bytes({0x41, 0x0F, 0xAF, 0xCE});
    e.bytes({0x81, 0xF9}); e.u32(kPcmMaxFloats);
    e.bytes({0x7E, 0x05});
    e.bytes({0xB9}); e.u32(kPcmMaxFloats);
    e.bytes({0xF3, 0xA5});

    e.bytes({0x49, 0x89, 0x1B});
    e.bytes({0x4D, 0x89, 0x53, 0x08});
    e.bytes({0x4D, 0x89, 0x6B, 0x10});
    e.bytes({0x4D, 0x89, 0x63, 0x18});
    e.bytes({0x4D, 0x89, 0x73, 0x20});
    e.bytes({0x41, 0xC6, 0x43, 0x28, 0x01});
    const size_t doneAt = e.c.size();
    e.bytes({0x44, 0x89, 0xF0});
    e.bytes({0x48, 0x83, 0xC4, 0x38});
    e.bytes({0x41, 0x5E});
    e.bytes({0x41, 0x5D});
    e.bytes({0x41, 0x5C});
    e.bytes({0x5F});
    e.bytes({0x5E});
    e.bytes({0x5B});
    e.bytes({0xC3});

    while (e.c.size() % 16) e.u8(0xCC);
    const size_t relocAt = e.c.size();
    for (size_t i = 0; i < sizeof(kPrologue); ++i) e.u8(kPrologue[i]);
    e.bytes({0x49, 0xBB}); e.u64(resumeAddr);
    e.bytes({0x41, 0xFF, 0xE3});

    patch32(callRel, (int32_t)((int64_t)relocAt - (int64_t)(callRel + 4)));
    patch32(jleRel, (int32_t)((int64_t)doneAt - (int64_t)(jleRel + 4)));
    return e.c;
}

static bool FindProcesses(std::vector<DWORD>& pids)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{}; pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"DiscordDevelopment.exe") == 0 ||
                _wcsicmp(pe.szExeFile, L"Discord.exe") == 0)
                pids.push_back(pe.th32ProcessID);
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return true;
}

static uint8_t* FindModule(DWORD pid, const wchar_t* name)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return nullptr;
    MODULEENTRY32W me{}; me.dwSize = sizeof(me);
    uint8_t* base = nullptr;
    if (Module32FirstW(snap, &me)) {
        do {
            if (_wcsicmp(me.szModule, name) == 0) { base = me.modBaseAddr; break; }
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
    return base;
}

static void LogDebug(const std::string& s);

static bool InstallTap(Tap& t)
{
    t.proc = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_QUERY_INFORMATION, FALSE, t.pid);
    if (!t.proc) { printf("  pid %lu: open failed (%lu)\n", t.pid, GetLastError()); return false; }

    uint8_t* entry = t.base + kEntryRva;
    uint8_t live[sizeof(kPrologue)];
    SIZE_T got = 0;
    if (!ReadProcessMemory(t.proc, entry, live, sizeof(live), &got) || got != sizeof(live)) {
        printf("  pid %lu: read failed\n", t.pid); return false;
    }
    if (memcmp(live, kPrologue, sizeof(kPrologue)) != 0) {

        const bool ours = live[0] == 0x49 && live[1] == 0xBB &&
                          live[10] == 0x41 && live[11] == 0xFF && live[12] == 0xE3 &&
                          memcmp(live + kPatchLen, kPrologue + kPatchLen, sizeof(kPrologue) - kPatchLen) == 0;
        if (!ours) {
            printf("  pid %lu: prologue mismatch at %p, not patching\n", t.pid, (void*)entry);
            return false;
        }
        DWORD oldProt = 0, tmp = 0;
        VirtualProtectEx(t.proc, entry, kPatchLen, PAGE_EXECUTE_READWRITE, &oldProt);
        WriteProcessMemory(t.proc, entry, kPrologue, kPatchLen, nullptr);
        VirtualProtectEx(t.proc, entry, kPatchLen, oldProt, &tmp);
        FlushInstructionCache(t.proc, entry, kPatchLen);
        LogDebug("[db] pid " + std::to_string(t.pid) + ": cleared a leftover hook from an earlier run");
    }
    if (!ReadProcessMemory(t.proc, entry, t.orig, kPatchLen, &got) || got != kPatchLen) return false;

    t.cave = (uint8_t*)VirtualAllocEx(t.proc, nullptr, kAllocSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!t.cave) { printf("  pid %lu: VirtualAllocEx failed\n", t.pid); return false; }

    std::vector<uint8_t> zero(kAllocSize, 0);
    WriteProcessMemory(t.proc, t.cave, zero.data(), zero.size(), nullptr);

    uint64_t counter = (uint64_t)(t.cave + kCounterOff);
    uint64_t ring = (uint64_t)(t.cave + kRingOff);
    uint64_t pcmArea = (uint64_t)(t.cave + kPcmOff);
    uint8_t* entryCodeAt = t.cave + kCodeOff;
    std::vector<uint8_t> entryCode = BuildWrapperCave(counter, ring, pcmArea, (uint64_t)(entry + sizeof(kPrologue)));
    if (!WriteProcessMemory(t.proc, entryCodeAt, entryCode.data(), entryCode.size(), nullptr)) return false;

    uint8_t jump[kPatchLen];
    jump[0] = 0x49; jump[1] = 0xBB;
    uint64_t target = (uint64_t)entryCodeAt;
    for (int i = 0; i < 8; ++i) jump[2 + i] = uint8_t(target >> (8 * i));
    jump[10] = 0x41; jump[11] = 0xFF; jump[12] = 0xE3;

    DWORD oldProt = 0;
    if (!VirtualProtectEx(t.proc, entry, kPatchLen, PAGE_EXECUTE_READWRITE, &oldProt)) return false;
    bool ok = WriteProcessMemory(t.proc, entry, jump, kPatchLen, nullptr) != 0;
    DWORD tmp = 0;
    VirtualProtectEx(t.proc, entry, kPatchLen, oldProt, &tmp);
    FlushInstructionCache(t.proc, entry, kPatchLen);
    t.patched = ok;
    return ok;
}

static void RemoveTap(Tap& t)
{
    if (!t.patched) return;
    uint8_t* entry = t.base + kEntryRva;
    DWORD oldProt = 0, tmp = 0;
    VirtualProtectEx(t.proc, entry, kPatchLen, PAGE_EXECUTE_READWRITE, &oldProt);
    WriteProcessMemory(t.proc, entry, t.orig, kPatchLen, nullptr);
    VirtualProtectEx(t.proc, entry, kPatchLen, oldProt, &tmp);
    FlushInstructionCache(t.proc, entry, kPatchLen);
    t.patched = false;
}

static double DbfsOf(double v) { return v <= 1e-12 ? -120.0 : 20.0 * std::log10(v); }

struct KState {
    double s1x1[2] = {0, 0}, s1x2[2] = {0, 0}, s1y1[2] = {0, 0}, s1y2[2] = {0, 0};
    double s2x1[2] = {0, 0}, s2x2[2] = {0, 0}, s2y1[2] = {0, 0}, s2y2[2] = {0, 0};
    double ring[20] = {0};
    int head = 0, filled = 0;
};
static const double kS1b0 = 1.53512485958697, kS1b1 = -2.69169618940638, kS1b2 = 1.19839281085285;
static const double kS1a1 = -1.69065929318241, kS1a2 = 0.73248077421585;
static const double kS2b0 = 1.0, kS2b1 = -2.0, kS2b2 = 1.0;
static const double kS2a1 = -1.99004745483398, kS2a2 = 0.99007225036621;

static void KUpdate(KState& k, const std::vector<float>& pcm, uint32_t frames, uint32_t channels)
{
    double frameSum = 0;
    for (uint32_t c = 0; c < channels && c < 2; ++c) {
        double acc = 0;
        for (uint32_t i = 0; i < frames; ++i) {
            double x = pcm[(size_t)i * channels + c];
            double y1 = kS1b0 * x + kS1b1 * k.s1x1[c] + kS1b2 * k.s1x2[c] - kS1a1 * k.s1y1[c] - kS1a2 * k.s1y2[c];
            k.s1x2[c] = k.s1x1[c]; k.s1x1[c] = x; k.s1y2[c] = k.s1y1[c]; k.s1y1[c] = y1;
            double y2 = kS2b0 * y1 + kS2b1 * k.s2x1[c] + kS2b2 * k.s2x2[c] - kS2a1 * k.s2y1[c] - kS2a2 * k.s2y2[c];
            k.s2x2[c] = k.s2x1[c]; k.s2x1[c] = y1; k.s2y2[c] = k.s2y1[c]; k.s2y1[c] = y2;
            acc += y2 * y2;
        }
        frameSum += acc / frames;
    }
    k.ring[k.head] = frameSum;
    k.head = (k.head + 1) % 20;
    if (k.filled < 20) k.filled++;
}

static double MomentaryLufs(const KState& k)
{
    double sum = 0;
    for (int i = 0; i < k.filled; ++i) sum += k.ring[i];
    double ms = k.filled ? sum / k.filled : 0;
    return ms <= 1e-12 ? -120.0 : -0.691 + 10.0 * std::log10(ms);
}

static std::map<uint64_t, KState> gK;
static std::vector<std::pair<uint64_t, std::string>> gMap;
static std::vector<HANDLE> gProcs;
static bool gMapDebug = false;
static void ProbeDecoder(HANDLE proc, uint64_t dec);
static std::mutex gMu;
static std::string gFilter;
static std::string gStatus = "ready";

struct LiveRow {
    DWORD pid = 0;
    uint64_t dec = 0;
    double lufs = -120, rms = -120, peak = -120;
    uint64_t frames = 0, skipped = 0;
    DWORD seen = 0;
};
static std::map<std::string, LiveRow> gRows;
static std::map<std::string, DWORD> gLastPrint;

static std::mutex gViewMu;
static std::map<std::string, FILE*> gViewFiles;

static std::string ViewKey(const std::string& s)
{
    std::string k;
    for (char c : s) k += (isalnum((unsigned char)c) || c == '_' || c == '-') ? c : '_';
    return k.empty() ? std::string("none") : k;
}

static void ViewWrite(const std::string& key, const char* text)
{
    std::lock_guard<std::mutex> g(gViewMu);
    FILE*& f = gViewFiles[key];
    if (!f) {
        CreateDirectoryA("views", nullptr);
        f = fopen(("views\\" + key + ".log").c_str(), "a");
    }
    if (f) { fputs(text, f); fflush(f); }
}

static void OpenViewer(const std::string& key, const std::string& title, bool detail = false)
{
    CreateDirectoryA("views", nullptr);
    FILE* touch = fopen(("views\\" + key + ".log").c_str(), "a");
    if (touch) fclose(touch);
    char cwd[MAX_PATH] = {0};
    GetCurrentDirectoryA(MAX_PATH, cwd);
    char self[MAX_PATH] = {0};
    GetModuleFileNameA(nullptr, self, MAX_PATH);
    std::string full = std::string(cwd) + "\\views\\" + key + ".log";

    std::string cmd = std::string("\"") + self + "\" --view \"" + full + "\"" + (detail ? " --detail" : "");
    std::vector<char> mutableCmd(cmd.begin(), cmd.end());
    mutableCmd.push_back('\0');
    std::string t = title;
    std::vector<char> mutableTitle(t.begin(), t.end());
    mutableTitle.push_back('\0');
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.lpTitle = mutableTitle.data();
    PROCESS_INFORMATION pi{};
    if (CreateProcessA(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, cwd, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

static const double kPeakAlertDb = 3.5;

int ViewerMain(const char* path, bool detail)
{
    const std::string pathStr = path;
    const bool allUsers = pathStr.size() >= 7 && pathStr.compare(pathStr.size() - 7, 7, "all.log") == 0;
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return 1;
    LARGE_INTEGER size{};
    GetFileSizeEx(h, &size);
    bool skipPartial = false;
    if (size.QuadPart > 32768) {
        LARGE_INTEGER pos;
        pos.QuadPart = size.QuadPart - 32768;
        SetFilePointerEx(h, pos, nullptr, FILE_BEGIN);
        skipPartial = true;
    }
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    {
        DWORD mode = 0;
        if (GetConsoleMode(out, &mode)) SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }

    struct Who {
        std::string name;
        double winMax = -200;
        uint64_t lastAbove = 0;
    };
    std::map<std::string, Who> who;
    double highest = -200;
    std::string oneName;
    uint64_t lastTitleAt = 0;
    std::string lastTitle;

    std::vector<char> buf(1 << 16);
    std::string pending;
    for (;;) {
        DWORD n = 0;
        const bool got = ReadFile(h, buf.data(), (DWORD)buf.size(), &n, nullptr) && n > 0;
        uint64_t now = GetTickCount64();
        if (got) {
            pending.append(buf.data(), n);
            if (skipPartial) {
                size_t nl = pending.find('\n');
                if (nl == std::string::npos) continue;
                pending.erase(0, nl + 1);
                skipPartial = false;
            }
            std::string show;
            size_t start = 0, nl;
            while ((nl = pending.find('\n', start)) != std::string::npos) {
                std::string line = pending.substr(start, nl - start);
                start = nl + 1;
                size_t pk = line.rfind(" peak:");
                double peak = -200;
                if (pk != std::string::npos) {
                    peak = atof(line.c_str() + pk + 6);
                    line.erase(pk);
                }
                if (!detail) {

                    size_t sep = 0;
                    for (int i = 0; i < 5 && sep != std::string::npos; ++i)
                        sep = line.find(" | ", i == 0 ? 0 : sep + 3);
                    if (sep != std::string::npos) line.erase(sep), line += " |";
                }
                size_t b1 = line.find(" | ");
                std::string id, name;
                if (b1 != std::string::npos) {
                    id = line.substr(0, b1);
                    size_t b2 = line.find(" | ", b1 + 3);
                    name = line.substr(b1 + 3, (b2 == std::string::npos ? line.size() : b2) - (b1 + 3));
                }
                if (pk != std::string::npos) {
                    if (allUsers) {
                        Who& w = who[id];
                        w.name = name;
                        if (peak >= kPeakAlertDb) {
                            w.winMax = (w.lastAbove == 0 || now - w.lastAbove > 2000) ? peak
                                       : (peak > w.winMax ? peak : w.winMax);
                            w.lastAbove = now;
                        }
                    } else {
                        oneName = name;
                        if (peak > highest) highest = peak;
                    }
                }
                if (pk != std::string::npos && peak >= kPeakAlertDb) {
                    show += "\x1b[91m";
                    show += line;
                    show += "\x1b[0m\n";
                } else {
                    show += line;
                    show += '\n';
                }
            }
            pending.erase(0, start);
            DWORD w = 0;
            if (!show.empty()) WriteFile(out, show.data(), (DWORD)show.size(), &w, nullptr);
        } else {
            Sleep(2);
        }

        if (now - lastTitleAt >= 100) {
            lastTitleAt = now;
            std::string title;
            char num[48];
            if (allUsers) {
                std::vector<std::pair<double, std::string>> hot;
                for (auto& kv : who)
                    if (kv.second.lastAbove && now - kv.second.lastAbove <= 2000)
                        hot.push_back({kv.second.winMax, kv.second.name});
                std::sort(hot.rbegin(), hot.rend());
                if (hot.empty()) {
                    title = "dB Checker - all users";
                } else {
                    for (auto& u : hot) {
                        snprintf(num, sizeof(num), "%.1f", u.first);
                        title += "| " + u.second + " : (Peak: " + num + " dB) ";
                    }
                    title += "|";
                }
            } else if (oneName.empty()) {
                title = "dB Checker - waiting for audio";
            } else {
                snprintf(num, sizeof(num), "%.2f", highest);
                title = "| " + oneName + " : (Highest Peak: " + num + " dB) |";
            }
            if (title != lastTitle) {
                SetConsoleTitleA(title.c_str());
                lastTitle = title;
            }
        }
    }
    return 0;
}

static void LogLine(const std::string& s);

static volatile LONG gPromptUp = 0;

static void Say(const std::string& s)
{
    printf("%s\n", s.c_str());
    fflush(stdout);
}

static void LogDebug(const std::string& s)
{
    if (gMapDebug) LogLine(s);
}

void PrintHelp()
{
    Say("decoder checker commands:");
    Say("  dbchecker              open a window with every user's id, name, dB, LUFS, kbps");
    Say("  dbchecker --detail     the same plus Opus mode, clip % and crest");
    Say("  dbcheck <userid> [--detail]   a separate window with one user's lines");
    Say("  dbstatus               list the people currently mapped");
    Say("  dbmap <decoder>=<id>|<name>   set a label by hand");
    Say("  dbdebug                show the checker's background status lines (off by default)");
    Say("  dbprobe <decoder>      memory diagnostic for a decoder");
    Say("  dbhelp                 show this list");
}

static bool RunCommand(const std::string& rawLine)
{
    std::string line = rawLine;
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || line.back() == ' ')) line.pop_back();
    bool quiet = false;
    {
        if (line == "dbhelp") {
            quiet = true;
            PrintHelp();
        } else if (line == "dbstatus") {
            quiet = true;
            std::vector<std::string> rows;
            {
                std::lock_guard<std::mutex> g(gMu);
                DWORD now = GetTickCount();
                for (auto& kv : gRows) {
                    const LiveRow& r = kv.second;
                    std::string label = "unmapped:" + std::to_string(r.dec);
                    for (auto& m : gMap) if (m.first == r.dec) label = m.second;
                    char b[240];
                    snprintf(b, sizeof(b), "  %-44s %-6s  M %7.2f LUFS  rms %7.2f dB  frames %llu",
                             label.c_str(), (now - r.seen < 1000) ? "live" : "idle",
                             r.lufs, r.rms, (unsigned long long)r.frames);
                    rows.push_back(b);
                }
            }
            if (rows.empty()) Say("  no decoders yet (start a call)");
            for (auto& r : rows) Say(r);
        } else if (line == "dbchecker" || line == "dbchecker --detail") {
            const bool detail = line != "dbchecker";
            OpenViewer("all", "dB Checker - all users", detail);
            gStatus = detail ? "opened the all-users window (detail)" : "opened the all-users window";
        } else if (line.rfind("dbcheck ", 0) == 0) {
            std::string who = line.substr(8);
            bool detail = false;
            size_t d = who.find(" --detail");
            if (d != std::string::npos && who.find_first_not_of(' ', d + 9) == std::string::npos) {
                detail = true;
                who.erase(d);
            }
            while (!who.empty() && who.back() == ' ') who.pop_back();
            if (who.empty()) {
                gStatus = "usage: dbcheck <userid> [--detail]";
            } else {
                OpenViewer(ViewKey(who), "dB Checker - " + who, detail);
                gStatus = "opened a window for " + who + (detail ? " (detail)" : "");
            }
        } else if (line == "dbcheck") {
            gStatus = "usage: dbcheck <userid>";
        } else if (line.rfind("dbmap ", 0) == 0) {
            std::string spec = line.substr(6);
            size_t eq = spec.find('=');
            if (eq != std::string::npos) {
                uint64_t dec = strtoull(spec.substr(0, eq).c_str(), nullptr, 0);
                std::lock_guard<std::mutex> g(gMu);
                gMap.push_back({dec, spec.substr(eq + 1)});
                gStatus = "mapped " + spec;
            } else {
                gStatus = "usage: dbmap <decoder>=<id>|<name>";
            }
        } else if (line == "dbdebug") {
            std::lock_guard<std::mutex> g(gMu);
            gMapDebug = !gMapDebug;
            gStatus = gMapDebug ? "mapper status lines on" : "mapper status lines off";
        } else if (line.rfind("dbprobe ", 0) == 0) {
            uint64_t dec = strtoull(line.substr(8).c_str(), nullptr, 0);
            for (HANDLE p : gProcs) std::thread([p, dec]() { ProbeDecoder(p, dec); }).detach();
            gStatus = "probing " + std::to_string(dec);
        } else {
            return false;
        }
    }
    if (!quiet) {
        std::string s;
        {
            std::lock_guard<std::mutex> g(gMu);
            s = gStatus;
        }
        Say("[db] " + s);
    }
    return true;
}

static uint32_t SamplesFromToc(uint8_t toc)
{
    const uint32_t cfg = toc >> 3;
    uint32_t dur48;
    if (cfg < 12)       dur48 = (cfg & 3) == 0 ? 480 : (cfg & 3) == 1 ? 960 : (cfg & 3) == 2 ? 1920 : 2880;
    else if (cfg < 16)  dur48 = (cfg & 1) == 0 ? 480 : 960;
    else                dur48 = (cfg & 3) == 0 ? 120 : (cfg & 3) == 1 ? 240 : (cfg & 3) == 2 ? 480 : 960;
    const uint32_t code = toc & 3;
    const uint32_t count = (code == 0 || code == 3) ? 1 : 2;
    return dur48 * count;
}

static std::string gOut;
static std::mutex gOutMu;
static std::vector<std::pair<uint64_t, std::string>> gRoster;
static std::map<uint64_t, bool> gTried;

static void ProbeDecoder(HANDLE proc, uint64_t dec)
{
    std::map<uint64_t, int> votes;
    int hits = 0;
    uint8_t pat[8];
    memcpy(pat, &dec, 8);
    uint64_t addr = 0;
    MEMORY_BASIC_INFORMATION mbi{};
    while (VirtualQueryEx(proc, (LPCVOID)addr, &mbi, sizeof(mbi))) {
        uint64_t base = (uint64_t)mbi.BaseAddress, size = mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && size <= (64u << 20) &&
            (mbi.Protect == PAGE_READWRITE || mbi.Protect == PAGE_WRITECOPY)) {
            std::vector<uint8_t> buf((size_t)size);
            SIZE_T got = 0;
            if (ReadProcessMemory(proc, (LPCVOID)base, buf.data(), (SIZE_T)size, &got) && got >= 8) {
                for (size_t i = 0; i + 8 <= got; i += 8) {
                    if (memcmp(&buf[i], pat, 8) != 0) continue;
                    hits++;
                    std::vector<uint8_t> win(2048);
                    SIZE_T g2 = 0;
                    if (!ReadProcessMemory(proc, (LPCVOID)(base + i - 1024), win.data(), win.size(), &g2) || g2 < win.size()) continue;
                    for (size_t k = 0; k + 8 <= win.size(); k += 8) {
                        uint64_t v;
                        memcpy(&v, win.data() + k, 8);
                        if (v >= 100000000000000000ULL && v <= 2000000000000000000ULL && v != dec) votes[v]++;
                    }
                }
            }
        }
        if (base + size <= addr) break;
        addr = base + size;
    }
    std::string out = "[probe] decoder " + std::to_string(dec) + ": exact pointer hits " + std::to_string(hits) + "\n";
    for (auto& r : gRoster) {
        auto it = votes.find(r.first);
        out += "  roster " + r.second + " : " + std::to_string(it == votes.end() ? 0 : it->second) + "\n";
    }
    std::vector<std::pair<int, uint64_t>> top;
    for (auto& v : votes) top.push_back({v.second, v.first});
    std::sort(top.rbegin(), top.rend());
    for (size_t i = 0; i < top.size() && i < 8; ++i)
        out += "  near " + std::to_string(top[i].second) + " : " + std::to_string(top[i].first) + "\n";
    std::lock_guard<std::mutex> o(gOutMu);
    gOut += out;
}

static void WriterThread()
{
    for (;;) {
        std::string chunk;
        {
            std::lock_guard<std::mutex> g(gOutMu);
            chunk.swap(gOut);
        }
        if (chunk.empty()) { Sleep(2); continue; }
        if (gPromptUp) {

            chunk = "\r" + std::string(79, ' ') + "\r" + chunk + "Xores> ";
        }
        fwrite(chunk.data(), 1, chunk.size(), stdout);
        fflush(stdout);
    }
}

static void LoadRoster(const char* path)
{
    FILE* f = fopen(path, "r");
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        std::string s = line;
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        size_t bar = s.find('|');
        if (bar == std::string::npos) continue;
        gRoster.push_back({strtoull(s.substr(0, bar).c_str(), nullptr, 10), s});
    }
    fclose(f);
}

static std::string AutoMapUser(HANDLE proc, uint64_t dec)
{
    std::map<uint64_t, int> votes;
    uint8_t pat[8];
    memcpy(pat, &dec, 8);
    uint64_t addr = 0;
    MEMORY_BASIC_INFORMATION mbi{};
    while (VirtualQueryEx(proc, (LPCVOID)addr, &mbi, sizeof(mbi))) {
        uint64_t base = (uint64_t)mbi.BaseAddress, size = mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && size <= (64u << 20) &&
            (mbi.Protect == PAGE_READWRITE || mbi.Protect == PAGE_WRITECOPY)) {
            std::vector<uint8_t> buf((size_t)size);
            SIZE_T got = 0;
            if (ReadProcessMemory(proc, (LPCVOID)base, buf.data(), (SIZE_T)size, &got) && got >= 8) {
                for (size_t i = 0; i + 8 <= got; i += 8) {
                    if (memcmp(&buf[i], pat, 8) != 0) continue;
                    uint8_t win[256];
                    SIZE_T g2 = 0;
                    if (!ReadProcessMemory(proc, (LPCVOID)(base + i - 128), win, sizeof(win), &g2) || g2 < sizeof(win)) continue;
                    for (size_t k = 0; k + 8 <= sizeof(win); k += 8) {
                        uint64_t v;
                        memcpy(&v, win + k, 8);
                        if (v != dec) votes[v]++;
                    }
                }
            }
        }
        if (base + size <= addr) break;
        addr = base + size;
    }
    std::string best;
    int bestVotes = 0;
    for (auto& r : gRoster) {
        auto it = votes.find(r.first);
        if (it != votes.end() && it->second > bestVotes) { bestVotes = it->second; best = r.second; }
    }
    return best;
}

static std::mutex gWireMu;
static std::map<uint32_t, std::deque<uint64_t>> gWire;
static std::mutex gPkMu;
static std::map<uint64_t, std::deque<uint64_t>> gDecPk;

static std::map<uint64_t, std::deque<std::pair<uint64_t, uint32_t>>> gDecLen;
static std::map<uint32_t, std::deque<std::pair<uint64_t, uint32_t>>> gWireSz;
static std::map<uint32_t, std::vector<int32_t>> gSeenSeq;
static std::map<uint32_t, std::string> gSsrcUser;
static std::map<uint32_t, int> gSsrcTries;
static std::map<uint32_t, std::map<uint64_t, int>> gSsrcVotes;
static int gOverhead = 35;
static const int kUserIdBeforeSsrc = 316;

static void LogLine(const std::string& s)
{
    std::lock_guard<std::mutex> o(gOutMu);
    gOut += s + "\n";
}

static void SnifferThread()
{
    WSADATA w;
    if (WSAStartup(MAKEWORD(2, 2), &w) != 0) { LogLine("[sniffer] WSAStartup failed"); return; }
    SOCKET u = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in rem{};
    rem.sin_family = AF_INET;
    rem.sin_port = htons(80);
    inet_pton(AF_INET, "8.8.8.8", &rem.sin_addr);
    connect(u, (sockaddr*)&rem, sizeof(rem));
    sockaddr_in loc{};
    int ll = sizeof(loc);
    getsockname(u, (sockaddr*)&loc, &ll);
    closesocket(u);
    loc.sin_port = 0;

    SOCKET s = socket(AF_INET, SOCK_RAW, IPPROTO_IP);
    if (s == INVALID_SOCKET) { LogLine("[sniffer] raw socket failed, error " + std::to_string(WSAGetLastError()) + " (needs admin)"); return; }
    if (bind(s, (sockaddr*)&loc, sizeof(loc)) != 0) { LogLine("[sniffer] bind failed, error " + std::to_string(WSAGetLastError())); closesocket(s); return; }
    int on = 1;
    setsockopt(s, IPPROTO_IP, IP_HDRINCL, (const char*)&on, sizeof(on));
    DWORD inb = RCVALL_ON, ret = 0;
    if (WSAIoctl(s, SIO_RCVALL, &inb, sizeof(inb), nullptr, 0, &ret, nullptr, nullptr) != 0) { LogLine("[sniffer] SIO_RCVALL failed, error " + std::to_string(WSAGetLastError())); closesocket(s); return; }
    char ipText[64];
    inet_ntop(AF_INET, &loc.sin_addr, ipText, sizeof(ipText));
    LogDebug(std::string("[sniffer] listening on ") + ipText);

    std::vector<uint8_t> buf(65536);
    while (gRun) {
        int n = recv(s, (char*)buf.data(), (int)buf.size(), 0);
        if (n < 40 || (buf[0] >> 4) != 4 || buf[9] != 17) continue;
        size_t ihl = (buf[0] & 0x0F) * 4;
        if ((size_t)n < ihl + 8 + 12) continue;
        if (memcmp(&buf[16], &loc.sin_addr, 4) != 0) continue;
        const uint8_t* rtp = &buf[ihl + 8];
        if ((rtp[0] >> 6) != 2 || (rtp[1] & 0x7F) != 120) continue;
        uint32_t ssrc = ((uint32_t)rtp[8] << 24) | ((uint32_t)rtp[9] << 16) | ((uint32_t)rtp[10] << 8) | rtp[11];
        uint64_t now = GetTickCount64();

        size_t hdr = 12 + 4 * (size_t)(rtp[0] & 0x0F);
        size_t udpPayload = (size_t)n - ihl - 8;
        if (rtp[0] & 0x10) {
            if (udpPayload < hdr + 4) continue;
            hdr += 4 + 4 * (((size_t)rtp[hdr + 2] << 8) | rtp[hdr + 3]);
        }
        uint32_t payloadBytes = udpPayload > hdr ? (uint32_t)(udpPayload - hdr) : 0;
        const uint16_t rtpSeq = (uint16_t)(((uint16_t)rtp[2] << 8) | rtp[3]);
        std::lock_guard<std::mutex> g(gWireMu);

        auto& seen = gSeenSeq[ssrc];
        if (seen.empty()) seen.assign(256, -1);
        if (seen[rtpSeq & 255] == (int32_t)rtpSeq) continue;
        seen[rtpSeq & 255] = (int32_t)rtpSeq;
        auto& dq = gWire[ssrc];
        dq.push_back(now);
        while (!dq.empty() && now - dq.front() > 15000) dq.pop_front();
        auto& sz = gWireSz[ssrc];
        sz.push_back({now, payloadBytes});
        while (!sz.empty() && now - sz.front().first > 15000) sz.pop_front();
    }
    closesocket(s);
}

static std::map<uint64_t, int> UserVotesForSsrc(HANDLE proc, uint32_t ssrc)
{
    std::map<uint64_t, int> votes;
    uint8_t pat[4];
    memcpy(pat, &ssrc, 4);
    uint64_t addr = 0;
    MEMORY_BASIC_INFORMATION mbi{};
    while (VirtualQueryEx(proc, (LPCVOID)addr, &mbi, sizeof(mbi))) {
        uint64_t base = (uint64_t)mbi.BaseAddress, size = mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && size <= (64u << 20) &&
            (mbi.Protect == PAGE_READWRITE || mbi.Protect == PAGE_WRITECOPY)) {
            std::vector<uint8_t> buf((size_t)size);
            SIZE_T got = 0;
            if (ReadProcessMemory(proc, (LPCVOID)base, buf.data(), (SIZE_T)size, &got) && got > 8) {
                for (size_t i = kUserIdBeforeSsrc; i + 4 <= got; i += 4) {
                    if (memcmp(&buf[i], pat, 4) != 0) continue;
                    uint64_t v;
                    memcpy(&v, &buf[i - kUserIdBeforeSsrc], 8);
                    if (v >= 100000000000000000ULL && v <= 2000000000000000000ULL) votes[v]++;
                }
            }
        }
        if (base + size <= addr) break;
        addr = base + size;
    }
    return votes;
}

static std::map<std::string, std::string> gNameCache;

static std::string UsernameForId(HANDLE proc, const std::string& id)
{
    std::map<std::string, int> votes;
    const std::string key = "username\":\"";
    uint64_t addr = 0;
    MEMORY_BASIC_INFORMATION mbi{};
    while (VirtualQueryEx(proc, (LPCVOID)addr, &mbi, sizeof(mbi))) {
        uint64_t base = (uint64_t)mbi.BaseAddress, size = mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && size <= (128u << 20) && (mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_READONLY))) {
            std::vector<char> buf((size_t)size);
            SIZE_T got = 0;
            if (ReadProcessMemory(proc, (LPCVOID)base, buf.data(), (SIZE_T)size, &got) && got > id.size()) {
                const char* b = buf.data();
                const char* end = b + got;
                const char* p = b;
                int seen = 0;
                while (seen < 400 && (p = (const char*)memchr(p, id[0], (size_t)(end - p))) != nullptr) {
                    if ((size_t)(end - p) >= id.size() && memcmp(p, id.data(), id.size()) == 0) {
                        seen++;
                        const char* lo = p - 300 < b ? b : p - 300;
                        const char* hi = p + 500 > end ? end : p + 500;
                        std::string win(lo, hi);
                        size_t k = 0;
                        while ((k = win.find(key, k)) != std::string::npos) {
                            size_t s = k + key.size();
                            size_t e = win.find('"', s);
                            if (e != std::string::npos && e > s && e - s <= 40) {
                                std::string nm = win.substr(s, e - s);
                                bool printable = true;
                                for (unsigned char ch : nm) if (ch < 32) printable = false;
                                if (printable) votes[nm]++;
                            }
                            k = s;
                        }
                        p += id.size();
                    } else {
                        p++;
                    }
                }
            }
        }
        if (base + size <= addr) break;
        addr = base + size;
    }
    std::string best;
    int bestVotes = 0;
    for (auto& v : votes) if (v.second > bestVotes) { bestVotes = v.second; best = v.first; }
    return bestVotes >= 2 ? best : std::string();
}

static double SizeSequenceMatch(const std::vector<uint32_t>& D, const std::vector<uint32_t>& W, int* bestC)
{
    double best = 0;
    for (int c = 4; c <= 90; ++c) {
        for (int k = -120; k <= 120; ++k) {
            int matches = 0, tried = 0;
            for (size_t i = 0; i < D.size(); ++i) {
                long j = (long)i + k;
                if (j < 0 || j >= (long)W.size()) continue;
                tried++;
                if (D[i] + (uint32_t)c == W[(size_t)j]) matches++;
            }
            if (tried < 15) continue;
            double r = (double)matches / (double)D.size();
            if (r > best) { best = r; if (bestC) *bestC = c; }
        }
    }
    return best;
}

static void MapperThread()
{
    const int NB = 20;
    const uint64_t BW = 300;
    while (gRun) {
        Sleep(500);
        uint64_t now = GetTickCount64();
        std::map<uint32_t, std::vector<int>> wireB;
        std::map<uint64_t, std::vector<int>> decB;
        {
            std::lock_guard<std::mutex> g(gWireMu);
            for (auto& kv : gWire) {
                std::vector<int> b(NB, 0);
                for (uint64_t t : kv.second) {
                    uint64_t age = now - t;
                    if (age < NB * BW) b[NB - 1 - (int)(age / BW)]++;
                }
                wireB[kv.first] = b;
            }
        }
        {
            std::lock_guard<std::mutex> g(gPkMu);
            for (auto& kv : gDecPk) {
                auto& dq = kv.second;
                while (!dq.empty() && now - dq.front() > 15000) dq.pop_front();
                std::vector<int> b(NB, 0);
                for (uint64_t t : dq) {
                    uint64_t age = now - t;
                    if (age < NB * BW) b[NB - 1 - (int)(age / BW)]++;
                }
                decB[kv.first] = b;
            }
        }

        static uint64_t lastDump = 0;
        if (gMapDebug && now - lastDump > 20000) {
            lastDump = now;
            FILE* f = fopen("seq_dump.txt", "w");
            if (f) {
                {
                    std::lock_guard<std::mutex> g(gPkMu);
                    for (auto& kv : gDecLen)
                        for (auto& e : kv.second)
                            if (now - e.first < 10000)
                                fprintf(f, "D %llu %lld %u\n", (unsigned long long)kv.first, (long long)e.first - (long long)now, e.second);
                }
                {
                    std::lock_guard<std::mutex> g(gWireMu);
                    for (auto& kv : gWireSz)
                        for (auto& e : kv.second)
                            if (now - e.first < 10000)
                                fprintf(f, "W %u %lld %u\n", kv.first, (long long)e.first - (long long)now, e.second);
                }
                fclose(f);
            }
        }

        static uint64_t lastReport = 0;
        if (gMapDebug && now - lastReport > 3000) {
            lastReport = now;
            std::string rep = "[map] wire:";
            for (auto& w : wireB) {
                int sum = 0;
                for (int x : w.second) sum += x;
                if (sum >= 3) { char b[64]; snprintf(b, sizeof(b), " ssrc %#x=%d", w.first, sum); rep += b; }
            }

            auto stat = [](const std::deque<std::pair<uint64_t, uint32_t>>& q, uint64_t nowMs, char* out, size_t cap) {
                double sum = 0; int n = 0; uint32_t mn = 0xFFFFFFFF, mx = 0;
                for (auto& e : q) {
                    if (nowMs - e.first > 6000) continue;
                    sum += e.second; n++;
                    if (e.second < mn) mn = e.second;
                    if (e.second > mx) mx = e.second;
                }
                if (n) snprintf(out, cap, "n%d mean%.0f [%u..%u]", n, sum / n, mn, mx);
                else snprintf(out, cap, "n0");
            };
            {
                std::lock_guard<std::mutex> g(gWireMu);
                for (auto& kv : gWireSz) {
                    char b[96]; stat(kv.second, now, b, sizeof(b));
                    char l[128]; snprintf(l, sizeof(l), " | wire-size ssrc %#x: %s", kv.first, b);
                    rep += l;
                }
            }
            {
                std::lock_guard<std::mutex> g(gPkMu);
                for (auto& kv : gDecLen) {
                    char b[96]; stat(kv.second, now, b, sizeof(b));
                    char l[128]; snprintf(l, sizeof(l), " | dec-len %llu: %s", (unsigned long long)kv.first, b);
                    rep += l;
                }
            }
            rep += " | decoders (all decodes):";
            for (auto& d : decB) {
                int sum = 0;
                for (int x : d.second) sum += x;
                char b[96]; snprintf(b, sizeof(b), " %llu=%d", (unsigned long long)d.first, sum);
                rep += b;
            }
            LogLine(rep);
        }
        for (auto& d : decB) {
            int dsum = 0;
            for (int x : d.second) dsum += x;
            if (dsum < 10) continue;
            {
                std::lock_guard<std::mutex> g(gMu);
                bool mapped = false;
                for (auto& m : gMap) if (m.first == d.first) mapped = true;
                if (mapped) continue;
            }

            std::vector<uint32_t> D;
            {
                std::lock_guard<std::mutex> g(gPkMu);
                auto it = gDecLen.find(d.first);
                if (it != gDecLen.end())
                    for (auto& e : it->second) if (now - e.first <= 6000) D.push_back(e.second);
            }
            if (D.size() < 20) continue;
            double decBytes = 0;
            for (uint32_t x : D) decBytes += x;

            uint32_t bestSsrc = 0;
            double bestRatio = 0, secondRatio = 0;
            int bestC = 0;
            struct RateFit { uint32_t ssrc; double err; };
            std::vector<RateFit> rates;
            {
                std::lock_guard<std::mutex> g(gWireMu);
                for (auto& kv : gWireSz) {
                    std::vector<uint32_t> W;
                    double w6 = 0;
                    int n6 = 0;
                    for (auto& e : kv.second) {
                        if (now - e.first <= 8000) W.push_back(e.second);
                        if (now - e.first <= 6000) { w6 += e.second; n6++; }
                    }
                    if (W.size() < 10) continue;
                    int c = 0;
                    double r = SizeSequenceMatch(D, W, &c);
                    if (r > bestRatio) { secondRatio = bestRatio; bestRatio = r; bestSsrc = kv.first; bestC = c; }
                    else if (r > secondRatio) secondRatio = r;
                    double wireBytes = w6 - (double)gOverhead * n6;
                    rates.push_back({kv.first, std::fabs(decBytes - wireBytes) / decBytes});
                }
            }

            bool matched = bestSsrc && bestRatio >= 0.5 && bestRatio - secondRatio >= 0.2;
            double fit = 1.0 - bestRatio;
            if (matched) {
                gOverhead = bestC;
            } else {

                std::sort(rates.begin(), rates.end(), [](const RateFit& a, const RateFit& b) { return a.err < b.err; });
                if (!rates.empty() && rates[0].err < 0.12 && (rates.size() == 1 || rates[1].err - rates[0].err > 0.15)) {
                    bestSsrc = rates[0].ssrc;
                    fit = rates[0].err;
                    matched = true;
                }
            }
            const double bestErr = fit;
            if (!matched) {
                char b[220];
                snprintf(b, sizeof(b), "[map] decoder %llu: no clear SSRC (size match %.2f vs %.2f, byte-rate error %.2f)",
                         (unsigned long long)d.first, bestRatio, secondRatio, rates.empty() ? 9.99 : rates[0].err);
                if (gMapDebug) LogLine(b);
                continue;
            }

            std::string id;
            {
                std::lock_guard<std::mutex> g(gMu);
                auto it = gSsrcUser.find(bestSsrc);
                if (it != gSsrcUser.end()) id = it->second;
            }
            if (id.empty()) {
                if (gSsrcTries[bestSsrc]++ >= 6) continue;
                auto votesFor = [&](uint32_t ssrc) -> std::map<uint64_t, int>& {
                    auto it = gSsrcVotes.find(ssrc);
                    if (it == gSsrcVotes.end()) {
                        std::map<uint64_t, int> merged;
                        for (HANDLE p : gProcs)
                            for (auto& kv : UserVotesForSsrc(p, ssrc)) merged[kv.first] += kv.second;
                        it = gSsrcVotes.emplace(ssrc, std::move(merged)).first;
                    }
                    return it->second;
                };
                std::map<uint64_t, int>& mine = votesFor(bestSsrc);

                if (id.empty()) {
                    std::vector<uint32_t> others;
                    for (auto& w : wireB) {
                        int sum = 0;
                        for (int x : w.second) sum += x;
                        if (w.first != bestSsrc && sum >= 3) others.push_back(w.first);
                    }
                    for (uint32_t o : others) votesFor(o);
                    std::vector<std::pair<int, uint64_t>> cands;
                    for (auto& kv : mine) {
                        bool shared = false;
                        for (uint32_t o : others) if (gSsrcVotes[o].count(kv.first)) shared = true;
                        if (!shared) cands.push_back({kv.second, kv.first});
                    }
                    std::sort(cands.rbegin(), cands.rend());
                    for (size_t i = 0; i < cands.size() && i < 6 && id.empty(); ++i) {
                        std::string cid = std::to_string(cands[i].second);
                        auto nc = gNameCache.find(cid);
                        std::string name = nc != gNameCache.end() ? nc->second : std::string();
                        if (name.empty()) {
                            for (HANDLE p : gProcs) {
                                name = UsernameForId(p, cid);
                                if (!name.empty()) break;
                            }
                            if (!name.empty()) gNameCache[cid] = name;
                        }
                        if (!name.empty()) id = cid;
                    }
                }
                if (id.empty()) {
                    if (gMapDebug) {
                        std::vector<std::pair<int, uint64_t>> top;
                        for (auto& kv : mine) top.push_back({kv.second, kv.first});
                        std::sort(top.rbegin(), top.rend());
                        std::string s = "[map] ssrc " + std::to_string(bestSsrc) + " (decoder " + std::to_string(d.first) +
                                        ") has no trustworthy user; numbers 316 bytes before it:";
                        if (top.empty()) s += " none";
                        for (size_t i = 0; i < top.size() && i < 5; ++i)
                            s += " " + std::to_string(top[i].second) + "x" + std::to_string(top[i].first);
                        LogLine(s);
                    }
                    gSsrcVotes.erase(bestSsrc);
                    continue;
                }
                std::lock_guard<std::mutex> g(gMu);
                gSsrcUser[bestSsrc] = id;
            }

            std::string label = id + "|-";
            {
                auto nc = gNameCache.find(id);
                if (nc == gNameCache.end()) {
                    std::string name;
                    for (HANDLE p : gProcs) {
                        name = UsernameForId(p, id);
                        if (!name.empty()) break;
                    }
                    if (!name.empty()) nc = gNameCache.emplace(id, name).first;
                }
                if (nc != gNameCache.end()) label = id + "|" + nc->second;
            }
            {
                std::lock_guard<std::mutex> g(gMu);
                gMap.push_back({d.first, label});
            }
            char note[400];
            snprintf(note, sizeof(note), "[auto] decoder %llu = ssrc %#x -> %s (fit %.2f)\n",
                     (unsigned long long)d.first, bestSsrc, label.c_str(), bestErr);
            if (gMapDebug) {
                std::lock_guard<std::mutex> o(gOutMu);
                gOut += note;
            }
        }
    }
}

struct FrameMetrics {
    double clipPct;
    double crestDb;
};

static FrameMetrics ComputeFrameMetrics(const std::vector<float>& pcm)
{
    FrameMetrics m{0.0, 0.0};
    if (pcm.empty()) return m;
    size_t clipped = 0;
    float peakAbs = 0.0f;
    double sq = 0.0;
    for (float f : pcm) {
        const float a = fabsf(f);
        if (a >= 1.0f) ++clipped;
        peakAbs = fmaxf(peakAbs, a);
        sq += (double)f * (double)f;
    }
    m.clipPct = 100.0 * (double)clipped / (double)pcm.size();
    const double rms = std::sqrt(sq / (double)pcm.size());
    m.crestDb = (rms > 1e-9 && peakAbs > 0.0f) ? 20.0 * std::log10((double)peakAbs / rms) : 0.0;
    return m;
}

static std::string OpusModeText(uint8_t toc)
{
    const unsigned cfg = toc >> 3;
    const bool stereo = ((toc >> 2) & 1) != 0;
    const char* mode;
    const char* bw;
    const char* dur;
    if (cfg < 12) {
        static const char* kBw[3] = {"NB", "MB", "WB"};
        static const char* kDur[4] = {"10ms", "20ms", "40ms", "60ms"};
        mode = "SILK"; bw = kBw[cfg / 4]; dur = kDur[cfg % 4];
    } else if (cfg < 16) {
        mode = "HYB"; bw = cfg < 14 ? "SWB" : "FB"; dur = (cfg & 1) ? "20ms" : "10ms";
    } else {
        static const char* kBw[4] = {"NB", "WB", "SWB", "FB"};
        static const char* kDur[4] = {"2.5ms", "5ms", "10ms", "20ms"};
        mode = "CELT"; bw = kBw[(cfg - 16) / 4]; dur = kDur[cfg % 4];
    }
    return std::string(mode) + " " + bw + " " + dur + (stereo ? " ST" : " MONO");
}

struct BitrateWindow {
    std::deque<std::pair<uint32_t, uint32_t>> frames;
    uint64_t bytes = 0, samples = 0;
};

static double PushBitrate(BitrateWindow& w, uint32_t bytes, uint32_t samplesPerChannel)
{
    w.frames.push_back({bytes, samplesPerChannel});
    w.bytes += bytes;
    w.samples += samplesPerChannel;
    while (w.frames.size() > 50) {
        w.bytes -= w.frames.front().first;
        w.samples -= w.frames.front().second;
        w.frames.pop_front();
    }
    return w.samples ? (double)w.bytes * 8.0 * 48.0 / (double)w.samples : 0.0;
}

static std::map<uint64_t, BitrateWindow> gBitrate;

static void Poll(Tap& t)
{
    uint32_t count = 0;
    SIZE_T got = 0;
    if (!ReadProcessMemory(t.proc, t.cave + kCounterOff, &count, 4, &got)) return;
    if (count == t.lastSeq) return;
    if (count - t.lastSeq > kRingSlots) t.lastSeq = count - kRingSlots;

    struct Agg { double sumSq = 0; double peak = 0; uint64_t n = 0; uint32_t calls = 0; uint32_t channels = 0; };
    std::map<uint64_t, Agg> batch;
    while (t.lastSeq != count) {
        uint32_t idx = t.lastSeq & (kRingSlots - 1);
        Slot s{};
        if (!ReadProcessMemory(t.proc, t.cave + kRingOff + idx * kSlotBytes, &s, sizeof(s), &got)) break;
        if (!s.ready) {

            if (t.stuckAt == 0) t.stuckAt = GetTickCount();
            if (GetTickCount() - t.stuckAt < 50) break;
        }
        t.stuckAt = 0;
        t.lastSeq++;
        uint8_t zero = 0;
        WriteProcessMemory(t.proc, t.cave + kRingOff + idx * kSlotBytes + 40, &zero, 1, nullptr);
        if (!s.ready) continue;
        if (!s.st || !s.pcm) continue;
        {

            std::lock_guard<std::mutex> pk(gPkMu);
            uint64_t tnow = GetTickCount64();
            gDecPk[s.st].push_back(tnow);
            if (s.len > 0 && s.len < 4000) {
                auto& dl = gDecLen[s.st];
                dl.push_back({tnow, (uint32_t)s.len});
                while (!dl.empty() && tnow - dl.front().first > 15000) dl.pop_front();
            }
        }
        uint32_t channels = 0;
        ReadProcessMemory(t.proc, (uint8_t*)s.st + 8, &channels, 4, &got);
        if (channels < 1 || channels > 2) continue;

        if (s.frame & 0x100) continue;

        const uint32_t frames = (uint32_t)s.ret;
        if (frames == 0 || (size_t)frames * channels > kPcmMaxFloats) continue;

        size_t nfloats = (size_t)frames * channels;
        std::vector<float> pcm(nfloats);

        if (!ReadProcessMemory(t.proc, (void*)s.pcm, pcm.data(), nfloats * 4, &got) || got != nfloats * 4) continue;

        bool clean = true;

        for (float f : pcm) if (!std::isfinite(f)) { clean = false; break; }
        if (!clean) { t.skipped++; continue; }

        KUpdate(gK[s.st], pcm, frames, channels);

        {

            float maxAmp = 0.0f;
            for (float f : pcm) maxAmp = fmaxf(maxAmp, f);
            const double frameDb = maxAmp > 0.0f ? (double)(log10f(maxAmp) * 10.0f) : -120.0;
            const double framePeak = frameDb;
            double frameLufs = MomentaryLufs(gK[s.st]);
            std::string id = "unmapped:" + std::to_string(s.st), name = "-";
            bool show = true;
            {
                std::lock_guard<std::mutex> g(gMu);
                for (auto& m : gMap) {
                    if (m.first != s.st) continue;
                    size_t bar = m.second.find('|');
                    id = bar == std::string::npos ? m.second : m.second.substr(0, bar);
                    name = bar == std::string::npos ? "-" : m.second.substr(bar + 1);
                }
                show = true;
            }
            if (show) {
                const FrameMetrics fm = ComputeFrameMetrics(pcm);
                const double kbps = PushBitrate(gBitrate[s.st], (uint32_t)s.len, frames);
                const std::string mode = OpusModeText((uint8_t)s.frame);
                char line[480];

                snprintf(line, sizeof(line), "%s | %s | %.2f dB | %.2f LUFS | %.0f kbps | %s | clip %.1f%% | crest %.1f dB | peak:%.2f\n",
                         id.c_str(), name.c_str(), frameDb, frameLufs, kbps, mode.c_str(), fm.clipPct, fm.crestDb, framePeak);

                ViewWrite("all", line);
                if (id.rfind("unmapped:", 0) != 0) ViewWrite(ViewKey(id), line);
            }
        }
        Agg& a = batch[s.st];
        a.channels = channels;
        a.calls++;
        for (float f : pcm) {
            a.sumSq += (double)f * f;
            double af = std::fabs(f);
            if (af > a.peak) a.peak = af;
        }
        a.n += nfloats;
    }

    DWORD now = GetTickCount();
    std::lock_guard<std::mutex> g(gMu);
    for (auto& kv : batch) {
        const Agg& a = kv.second;
        if (a.n == 0) continue;
        std::string key = std::to_string(t.pid) + ":" + std::to_string(kv.first);
        LiveRow& lr = gRows[key];
        lr.pid = t.pid;
        lr.dec = kv.first;
        lr.lufs = MomentaryLufs(gK[kv.first]);
        lr.rms = DbfsOf(std::sqrt(a.sumSq / (double)a.n));
        lr.peak = DbfsOf(a.peak);
        lr.frames += a.calls;
        lr.skipped = t.skipped;
        lr.seen = now;

        std::string id = "unmapped:" + std::to_string(kv.first);
        std::string name = "-";
        for (auto& m : gMap) {
            if (m.first != kv.first) continue;
            size_t bar = m.second.find('|');
            id = bar == std::string::npos ? m.second : m.second.substr(0, bar);
            name = bar == std::string::npos ? "-" : m.second.substr(bar + 1);
        }
    }
}

static void Redraw()
{
    std::lock_guard<std::mutex> g(gMu);
    DWORD now = GetTickCount();
    std::string out = "\x1b[H";
    char buf[320];
    snprintf(buf, sizeof(buf), "dB Checker  live decoder levels   [%s]\x1b[K\n",
             gFilter.empty() ? "all users" : gFilter.c_str());
    out += buf;
    snprintf(buf, sizeof(buf), "%-6s %-18s %-20s %9s %9s %9s %8s %7s  %s\x1b[K\n",
             "PID", "DECODER", "USER", "M LUFS", "RMS dBFS", "PEAK dBFS", "FRAMES", "SKIP", "STATE");
    out += buf;
    for (auto& kv : gRows) {
        const LiveRow& r = kv.second;
        std::string label = "-";
        for (auto& m : gMap) if (m.first == r.dec) label = m.second;
        if (!gFilter.empty() && label != gFilter) continue;
        const char* state = (now - r.seen < 1000) ? "live" : "idle";
        snprintf(buf, sizeof(buf), "%-6lu %#-18llx %-20s %9.2f %9.2f %9.2f %8llu %7llu  %s\x1b[K\n",
                 (unsigned long)r.pid, (unsigned long long)r.dec, label.c_str(),
                 r.lufs, r.rms, r.peak, (unsigned long long)r.frames,
                 (unsigned long long)r.skipped, state);
        out += buf;
    }
    out += "\n" + gStatus + "\x1b[K\n";
    out += "commands: dbchecker | dbcheck <userid> | map <decoder>=<userid> | quit\x1b[K\n> \x1b[K\x1b[J";
    fwrite(out.data(), 1, out.size(), stdout);
    fflush(stdout);
}

int Restore()
{
    std::vector<DWORD> pids;
    FindProcesses(pids);
    int fixed = 0;
    for (DWORD pid : pids) {
        uint8_t* base = FindModule(pid, L"discord_media_core.dll");
        if (!base) continue;
        HANDLE proc = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_QUERY_INFORMATION, FALSE, pid);
        if (!proc) continue;
        uint8_t* entry = base + kEntryRva;
        uint8_t cur[kPatchLen];
        SIZE_T got = 0;
        bool ours = ReadProcessMemory(proc, entry, cur, kPatchLen, &got) && got == kPatchLen &&
                    cur[0] == 0x49 && cur[1] == 0xBB && cur[10] == 0x41 && cur[11] == 0xFF && cur[12] == 0xE3;
        if (ours) {
            DWORD oldProt = 0, tmp = 0;
            VirtualProtectEx(proc, entry, kPatchLen, PAGE_EXECUTE_READWRITE, &oldProt);
            WriteProcessMemory(proc, entry, kPrologue, kPatchLen, nullptr);
            VirtualProtectEx(proc, entry, kPatchLen, oldProt, &tmp);
            FlushInstructionCache(proc, entry, kPatchLen);
            printf("  pid %lu: leftover tap restored\n", pid);
            fixed++;
        } else {
            printf("  pid %lu: no leftover tap\n", pid);
        }
        CloseHandle(proc);
    }
    return fixed;
}

static std::vector<Tap> gTaps;
static std::thread gPollThread;
static bool gStarted = false;

bool Start()
{
    if (gStarted) return true;
    InterlockedExchange(&gRun, 1);
    timeBeginPeriod(1);
    std::thread(WriterThread).detach();

    std::vector<DWORD> pids;
    FindProcesses(pids);
    for (DWORD pid : pids) {
        uint8_t* base = FindModule(pid, L"discord_media_core.dll");
        if (!base) continue;
        Tap t;
        t.pid = pid;
        t.base = base;
        if (InstallTap(t)) gTaps.push_back(t);
    }
    for (Tap& t : gTaps) gProcs.push_back(t.proc);
    if (gTaps.empty()) {
        Say("[db] no Discord process with a matching discord_media_core.dll: the decoder checker is off");
        return false;
    }

    std::thread(SnifferThread).detach();
    std::thread(MapperThread).detach();
    gPollThread = std::thread([]() {
        while (gRun) {
            for (Tap& t : gTaps) Poll(t);
            Sleep(1);
        }
    });
    gStarted = true;
    LogDebug("[db] decoder checker running; dbhelp lists its commands");
    return true;
}

void Stop()
{
    if (!gStarted) return;
    InterlockedExchange(&gRun, 0);
    if (gPollThread.joinable()) gPollThread.join();
    for (Tap& t : gTaps) {
        RemoveTap(t);
        CloseHandle(t.proc);
    }
    gTaps.clear();
    gProcs.clear();
    gStarted = false;
    timeEndPeriod(1);
}

bool HandleCommand(const std::string& line)
{
    if (line.compare(0, 2, "db") != 0) return false;
    return RunCommand(line);
}

}

struct ConsoleTarget {
    DWORD pid = 0;
    HANDLE proc = nullptr;
    uint64_t cfg = 0;
};

static bool CfgRead(HANDLE proc, uint64_t cfgAddr, DynamicConfig* out)
{
    SIZE_T got = 0;
    return cfgAddr &&
           ReadProcessMemory(proc, (LPCVOID)cfgAddr, out, sizeof(*out), &got) &&
           got == sizeof(*out) && out->magic == kCfgMagic;
}

static bool CfgWrite(HANDLE proc, uint64_t cfgAddr, const DynamicConfig* v)
{
    SIZE_T put = 0;
    return cfgAddr &&
           WriteProcessMemory(proc, (LPVOID)cfgAddr, v, sizeof(*v), &put) &&
           put == sizeof(*v);
}

static int SendLiveCtl(HANDLE proc, uint64_t ctlFn, uint64_t encoder,
                       uint32_t request, int32_t value)
{
    if (!ctlFn || !encoder) return -1000;
    uint8_t stub[64] = {};
    size_t n = BuildCtlStub(ctlFn, encoder, request, value, stub);

    void* mem = VirtualAllocEx(proc, nullptr, sizeof(stub), MEM_COMMIT | MEM_RESERVE,
                               PAGE_EXECUTE_READWRITE);
    if (!mem) return -1001;
    SIZE_T put = 0;
    if (!WriteProcessMemory(proc, mem, stub, n, &put) || put != n) {
        VirtualFreeEx(proc, mem, 0, MEM_RELEASE);
        return -1002;
    }
    HANDLE th = CreateRemoteThread(proc, nullptr, 0, (LPTHREAD_START_ROUTINE)mem,
                                   nullptr, 0, nullptr);
    if (!th) {
        VirtualFreeEx(proc, mem, 0, MEM_RELEASE);
        return -1003;
    }
    WaitForSingleObject(th, 2000);
    DWORD code = (DWORD)-1004;
    GetExitCodeThread(th, &code);
    CloseHandle(th);
    VirtualFreeEx(proc, mem, 0, MEM_RELEASE);
    return (int32_t)code;
}

static int ApplyBalance(const std::vector<ConsoleTarget>& targets,
                        bool setPan, int pan, bool setDb, float db,
                        bool setSwap, bool swap)
{
    int n = 0;
    for (const ConsoleTarget& t : targets) {
        DynamicConfig v;
        if (!CfgRead(t.proc, t.cfg, &v)) continue;
        Balance b = MakeBalance(setPan ? pan : v.pan,
                                setDb ? db : v.gainDb,
                                setSwap ? swap : v.swap != 0);
        v.pan = b.panPct;
        v.gainDb = b.gainDb;
        v.swap = b.swap ? 1u : 0u;
        v.gainL = b.gainL;
        v.gainR = b.gainR;
        if (CfgWrite(t.proc, t.cfg, &v)) ++n;
    }
    return n;
}

static void ApplyBitrate(const std::vector<ConsoleTarget>& targets, int kbps)
{
    for (const ConsoleTarget& t : targets) {
        DynamicConfig v;
        if (!CfgRead(t.proc, t.cfg, &v)) continue;
        v.bitrate = kbps * 1000;
        if (!CfgWrite(t.proc, t.cfg, &v)) continue;
        if (v.encoder && v.ctl) {
            int r = SendLiveCtl(t.proc, v.ctl, v.encoder, kCtlSetBitrate, v.bitrate);
            v.ctlResult = r;
            CfgWrite(t.proc, t.cfg, &v);
            printf("  pid %lu: config %d kbps, live encoder %s (%d)\n",
                   (unsigned long)t.pid, kbps, r == 0 ? "ok" : "refused", r);
        } else {
            printf("  pid %lu: config %d kbps, live encoder not seen yet (rejoin voice)\n",
                   (unsigned long)t.pid, kbps);
        }
    }
}

static void ApplyPacing(const std::vector<ConsoleTarget>& targets, int pps)
{
    int n = 0;
    for (const ConsoleTarget& t : targets) {
        DynamicConfig v;
        if (!CfgRead(t.proc, t.cfg, &v)) continue;
        v.pacingPps = pps;
        if (!CfgWrite(t.proc, t.cfg, &v)) continue;
        ++n;
    }
    if (pps > 0) printf("pacing %d pps -> %d process(es)\n", pps, n);
    else printf("pacing no limit -> %d process(es)\n", n);
}

static void ApplyQuality(const std::vector<ConsoleTarget>& targets, const char* shown,
                         int DynamicConfig::*field, uint32_t request, int value)
{
    for (const ConsoleTarget& t : targets) {
        DynamicConfig v;
        if (!CfgRead(t.proc, t.cfg, &v)) continue;
        v.*field = value;
        if (!CfgWrite(t.proc, t.cfg, &v)) continue;
        if (v.encoder && v.ctl) {
            int r = SendLiveCtl(t.proc, v.ctl, v.encoder, request, value);
            v.ctlResult = r;
            CfgWrite(t.proc, t.cfg, &v);
            printf("  pid %lu: %s, live encoder %s (%d)\n", (unsigned long)t.pid, shown,
                   r == 0 ? "ok" : "refused", r);
        } else {
            printf("  pid %lu: %s, applies to the next encoder (rejoin voice)\n",
                   (unsigned long)t.pid, shown);
        }
    }
}

static void ApplyLiveOnly(const std::vector<ConsoleTarget>& targets, const char* shown,
                          uint32_t request, int value)
{
    for (const ConsoleTarget& t : targets) {
        DynamicConfig v;
        if (!CfgRead(t.proc, t.cfg, &v)) continue;
        if (!v.encoder || !v.ctl) {
            printf("  pid %lu: no live encoder yet (join voice first)\n",
                   (unsigned long)t.pid);
            continue;
        }
        int r = SendLiveCtl(t.proc, v.ctl, v.encoder, request, value);
        v.ctlResult = r;
        CfgWrite(t.proc, t.cfg, &v);
        printf("  pid %lu: %s, live encoder %s (%d)\n", (unsigned long)t.pid, shown,
               r == 0 ? "ok" : "refused", r);
    }
}

static const char* BandwidthName(int v)
{
    if (v == kValBandwidthNarrow) return "narrow";
    if (v == kValBandwidthMedium) return "medium";
    if (v == kValBandwidthWide) return "wide";
    if (v == kValBandwidthSuperwide) return "superwide";
    if (v == kValBandwidthFullband) return "fullband";
    return "unknown";
}

static const char* SignalName(int v)
{
    if (v == kValSignalVoice) return "voice";
    if (v == kValSignalMusic) return "music";
    return "auto";
}

static bool ParseBandwidth(const char* a, int* out)
{
    if (!_stricmp(a, "narrow") || !strcmp(a, "4")) *out = kValBandwidthNarrow;
    else if (!_stricmp(a, "medium") || !strcmp(a, "6")) *out = kValBandwidthMedium;
    else if (!_stricmp(a, "wide") || !strcmp(a, "8")) *out = kValBandwidthWide;
    else if (!_stricmp(a, "superwide") || !strcmp(a, "12")) *out = kValBandwidthSuperwide;
    else if (!_stricmp(a, "fullband") || !_stricmp(a, "full") ||
             !strcmp(a, "20") || !strcmp(a, "24")) *out = kValBandwidthFullband;
    else return false;
    return true;
}

static void PrintConsoleHelp()
{
    printf("commands:\n"
           "  gain <dB>        e.g. gain 20 (linear boost, no cap, no limiter)\n"
           "  pan <-100..100>  e.g. pan -40 (towards left), pan 100 (towards right)\n"
           "  swap on|off      exchange L and R\n"
           "  bitrate <kbps>   1..1024; reaches the live encoder when one exists\n"
           "  width <0..4>     side gain on the pumped send: 0 mono, 1 untouched, 2 double\n"
           "  complexity <0..10>              encoder effort, 10 = every tool opus has\n"
           "  bandwidth narrow|medium|wide|superwide|fullband\n"
           "                   ceiling in kHz (4/6/8/12/20) or by name\n"
           "  signal auto|voice|music         what the encoder tunes its model for\n"
           "  highpass <hz|off> cut below this, 20..1000 Hz\n"
           "  presence <0..12|off> clarity + bite EQ, dB of 3.5 kHz boost\n"
           "  pacing <1..1000|0> packets per second (0 = no limit, dll default 100)\n"
           "  vbr on|off       variable bitrate\n"
           "  loss <0..100>    packet-loss hint, percent (live encoder only)\n"
           "  reset            OPUS_RESET_STATE on the live encoder\n"
           "  devices          list capture and render endpoints\n"
           "  device <name>    point the pump at another endpoint (substring or\n"
           "                   \"default\"); also stops following the client input\n"
           "  follow on|off    follow the client's input device as it changes\n"
           "  dbchecker        open a window with every user's decoded dB / LUFS / kbps\n"
           "  dbchecker --detail  the same plus Opus mode, clip % and crest factor\n"
           "  dbcheck <userid> [--detail]  open a separate window for one user\n"
           "  dbstatus         who is mapped; also dbdebug, dbprobe <dec>, dbmap <dec>=<id>|<name>, dbhelp\n"
           "  status           pan/gain/quality/bitrate per process, plus the pump\n"
           "  help             this text\n"
           "  quit             leave the console (the client keeps the patch)\n");
}

static void ConsoleLoop(const std::vector<ConsoleTarget>& targets, bool prompt,
                        SourceArgs* pump)
{
    char line[512];
    for (;;) {
        if (prompt) {
            printf("Xores> ");
            fflush(stdout);
            InterlockedExchange(&xdb::gPromptUp, 1);
        }
        char* gotLine = fgets(line, sizeof(line), stdin);
        InterlockedExchange(&xdb::gPromptUp, 0);
        if (!gotLine) {
            if (prompt) printf("\n(stdin closed) leaving the console; the client keeps the patch\n");
            return;
        }
        char cmd[64] = "", arg[256] = "";
        if (!sscanf(line, " %63s %255s", cmd, arg) || !cmd[0]) continue;
        for (char* c = cmd; *c; ++c) *c = (char)tolower(*c);

        if (!strcmp(cmd, "quit") || !strcmp(cmd, "exit") || !strcmp(cmd, "q")) return;
        if (!strcmp(cmd, "help") || !strcmp(cmd, "h") || !strcmp(cmd, "?")) {
            PrintConsoleHelp();
        } else if (!strcmp(cmd, "gain")) {
            float db = (float)atof(arg);
            if (db > 300.0f) db = 300.0f;
            if (db < -300.0f) db = -300.0f;
            int n = ApplyBalance(targets, false, 0, true, db, false, false);
            printf("gain %+.1f dB -> %d process(es)\n", db, n);
        } else if (!strcmp(cmd, "pan")) {
            int p = atoi(arg);
            if (p < -100 || p > 100) { printf("pan must be -100..100\n"); continue; }
            int n = ApplyBalance(targets, true, p, false, 0, false, false);
            printf("pan %+d -> %d process(es)\n", p, n);
        } else if (!strcmp(cmd, "highpass") || !strcmp(cmd, "presence")) {
            if (!pump) { printf("no source pump running; the EQ applies to the pumped send\n"); continue; }
            const bool isHp = !strcmp(cmd, "highpass");
            float hz = pump->hpHz, pres = pump->presenceDb;
            if (!strcmp(arg, "off")) {
                if (isHp) hz = 0.0f; else pres = 0.0f;
            } else {
                float v = (float)atof(arg);
                if (isHp) {
                    if (v < 20.0f || v > 1000.0f) { printf("highpass must be 20..1000 Hz, or off\n"); continue; }
                    hz = v;
                } else {
                    if (v < 0.0f || v > 12.0f) { printf("presence must be 0..12 dB, or off\n"); continue; }
                    pres = v;
                }
            }
            pump->hpHz = hz;
            pump->presenceDb = pres;
            InterlockedIncrement(&pump->filtSeq);
            if (isHp) {
                if (hz > 0.0f) printf("highpass %.0f Hz\n", hz); else printf("highpass off\n");
            } else {
                if (pres > 0.0f) printf("presence +%.1f dB\n", pres); else printf("presence off\n");
            }
        } else if (!strcmp(cmd, "swap")) {
            bool on = !strcmp(arg, "on") || !strcmp(arg, "1") || !strcmp(arg, "true");
            bool off = !strcmp(arg, "off") || !strcmp(arg, "0") || !strcmp(arg, "false");
            if (!on && !off) { printf("swap on|off\n"); continue; }
            int n = ApplyBalance(targets, false, 0, false, 0, true, on);
            printf("swap %s -> %d process(es)\n", on ? "on" : "off", n);
        } else if (!strcmp(cmd, "bitrate")) {
            int kb = atoi(arg);
            if (kb < kMinBitrateKbps || kb > kMaxBitrateKbps) {
                printf("bitrate must be %d..%d kbps\n", kMinBitrateKbps, kMaxBitrateKbps);
                continue;
            }
            ApplyBitrate(targets, kb);
        } else if (!strcmp(cmd, "pacing")) {
            int pps = atoi(arg);
            if (pps != 0 && (pps < 1 || pps > 1000)) {
                printf("pacing must be 1..1000 pps, or 0 for no limit\n");
                continue;
            }
            ApplyPacing(targets, pps);
        } else if (!strcmp(cmd, "width")) {
            float w = (float)atof(arg);
            if (w < 0.0f || w > 4.0f) { printf("width must be 0..4\n"); continue; }
            int n = 0;
            for (const ConsoleTarget& t : targets) {
                DynamicConfig v;
                if (!CfgRead(t.proc, t.cfg, &v)) continue;
                v.width = w;
                if (CfgWrite(t.proc, t.cfg, &v)) ++n;
            }
            printf("width %.2f -> %d process(es)\n", w, n);
        } else if (!strcmp(cmd, "complexity")) {
            int c = atoi(arg);
            if (c < 0 || c > 10) { printf("complexity must be 0..10\n"); continue; }
            ApplyQuality(targets, "complexity set", &DynamicConfig::complexity,
                         kCtlSetComplexity, c);
        } else if (!strcmp(cmd, "bandwidth")) {
            int bw = 0;
            if (!ParseBandwidth(arg, &bw)) {
                printf("bandwidth: narrow|medium|wide|superwide|fullband (or 4/6/8/12/20 kHz)\n");
                continue;
            }
            ApplyQuality(targets, "bandwidth set", &DynamicConfig::bandwidth,
                         kCtlSetMaxBandwidth, bw);
        } else if (!strcmp(cmd, "devices")) {
            if (!pump) { printf("no pump this run (--no-source)\n"); continue; }
            std::vector<SrcDev> devs;
            if (!ListDevices(devs)) { printf("endpoint enumeration failed\n"); continue; }
            printf("capture devices:\n");
            for (const SrcDev& d : devs)
                if (!d.render)
                    printf("  %s%s\n", d.name.c_str(),
                           pump->deviceSub && !strncmp(pump->deviceSub, d.name.c_str(),
                                                       strlen(pump->deviceSub))
                               ? "   <- pump" : "");
            if (!pump->deviceSub) printf("  (default endpoint)   <- pump\n");
            printf("render devices (use with --loopback):\n");
            for (const SrcDev& d : devs)
                if (d.render) printf("  %s\n", d.name.c_str());
        } else if (!strcmp(cmd, "device")) {
            if (!pump) { printf("no pump this run (--no-source)\n"); continue; }

            const char* rest = line;
            while (*rest && *rest != ' ' && *rest != '\t') ++rest;
            while (*rest == ' ' || *rest == '\t') ++rest;
            size_t n = strlen(rest);
            while (n && (rest[n - 1] == '\n' || rest[n - 1] == '\r' || rest[n - 1] == ' ')) --n;
            if (!n) { printf("device <name substring or \"default\">\n"); continue; }
            char name[64];
            if (n > sizeof(name) - 1) n = sizeof(name) - 1;
            memcpy(name, rest, n);
            name[n] = 0;
            pump->SetDevice(name);
            pump->followClient = 0;
            printf("device -> %s\n", name);
        } else if (!strcmp(cmd, "follow")) {
            if (!pump) { printf("no pump this run (--no-source)\n"); continue; }
            const bool on = !_stricmp(arg, "on") || !_stricmp(arg, "1");
            const bool off = !_stricmp(arg, "off") || !_stricmp(arg, "0");
            if (!on && !off) {
                printf("follow %s\n", pump->followClient ? "on" : "off");
                continue;
            }
            pump->followClient = on ? 1 : 0;
            printf("follow %s%s\n", on ? "on" : "off",
                   on ? ": pump moves with the client's input device" : "");
        } else if (!strcmp(cmd, "sessions")) {
            DumpSessions();
        } else if (!strcmp(cmd, "signal")) {
            int sig = 0;
            if (!_stricmp(arg, "music")) sig = kValSignalMusic;
            else if (!_stricmp(arg, "voice")) sig = kValSignalVoice;
            else if (!_stricmp(arg, "auto")) sig = kValSignalAuto;
            else { printf("signal auto|voice|music\n"); continue; }
            ApplyQuality(targets, "signal set", &DynamicConfig::signal, kCtlSetSignal, sig);
        } else if (!strcmp(cmd, "vbr")) {
            bool on = !strcmp(arg, "on") || !strcmp(arg, "1") || !strcmp(arg, "true");
            bool off = !strcmp(arg, "off") || !strcmp(arg, "0") || !strcmp(arg, "false");
            if (!on && !off) { printf("vbr on|off\n"); continue; }
            ApplyQuality(targets, "vbr set", &DynamicConfig::vbr, kCtlSetVbr, on ? 1 : 0);
        } else if (!strcmp(cmd, "loss")) {
            if (!arg[0]) { printf("loss <0..100>: packet-loss hint in percent\n"); continue; }
            int pct = atoi(arg);
            if (pct < 0 || pct > 100) { printf("loss must be 0..100\n"); continue; }
            ApplyLiveOnly(targets, "loss hint set", kCtlSetPacketLoss, pct);
        } else if (!strcmp(cmd, "reset")) {
            ApplyLiveOnly(targets, "encoder reset", kCtlResetState, 0);
        } else if (!strcmp(cmd, "status")) {
            for (const ConsoleTarget& t : targets) {
                DynamicConfig v;
                if (!CfgRead(t.proc, t.cfg, &v)) {
                    printf("  pid %lu: config unreadable\n", (unsigned long)t.pid);
                    continue;
                }
                uint64_t calls = 0, sent = 0, hold = 0;
                SIZE_T got = 0;
                uint8_t raw[0x108];
                if (v.stats &&
                    ReadProcessMemory(t.proc, (LPCVOID)v.stats, raw, sizeof(raw), &got) &&
                    got == sizeof(raw)) {
                    memcpy(&calls, raw + kStatsCalls, 8);
                    memcpy(&sent, raw + kStatsRingSent, 8);
                    memcpy(&hold, raw + kStatsRingHold, 8);
                }
                printf("  pid %lu: pan %+d  gain %+.1f dB  swap %s  width %.2f  "
                       "bitrate %d kbps\n",
                       (unsigned long)t.pid, v.pan, v.gainDb,
                       v.swap ? "on" : "off", v.width, v.bitrate / 1000);
                printf("    quality complexity %d  bandwidth %s  signal %s  vbr %d\n",
                       v.complexity, BandwidthName(v.bandwidth), SignalName(v.signal), v.vbr);
                printf("    quality ctls %s   calls %llu  from pump %llu  replayed %llu"
                       "  last ctl %d\n",
                       v.quality ? "applied" : "waiting for a new encoder",
                       (unsigned long long)calls, (unsigned long long)sent,
                       (unsigned long long)hold, v.ctlResult);
            }
            if (pump) PrintPumpStatus(pump, "  pump:", true);
        } else if (xdb::HandleCommand(line)) {

        } else {
            printf("unknown command '%s', try help\n", cmd);
        }
    }
}

int main(int argc, char** argv)
{

    if (argc >= 3 && !strcmp(argv[1], "--view")) return xdb::ViewerMain(argv[2], argc >= 4 && !strcmp(argv[3], "--detail"));
    setvbuf(stdout, nullptr, _IONBF, 0);
    SetConsoleTitleA("Xores - Rust | Noxious");
    printf("Xores - Rust\n\n");

    int bitrateKbps = kDefaultBitrateKbps;
    bool revertOnly = false;
    bool listOnly = false;
    bool statsMode = false;
    bool listDevices = false;
    bool debugMode = false;
    const char* sourceName = nullptr;
    bool sourceExplicit = false;
    bool noSource = false;
    bool sourceLoopback = false;
    int panPct = 0;
    float gainDb = 0.0f;
    bool panSet = false, gainSet = false;
    bool swapLanes = false;
    bool noDb = false;
    float highpassHz = 0.0f;
    float presenceDb = 0.0f;
    int pacingPps = 0;
    for (int i = 1; i < argc; ++i) {
        if (!_stricmp(argv[i], "--help") || !_stricmp(argv[i], "-h")) {
            printf("usage: Xores.exe [options]\n"
                   "\n"
                   "patching (always available):\n"
                   "  --pan <-100..100>   balance law for a mono source / the fallback\n"
                   "  --gain <dB>         linear boost, no cap, no limiter\n"
                   "  --swap              exchange L and R on the way out\n"
                   "  --highpass <hz>     cut everything below this, 20..1000 Hz (0 = off)\n"
                   "  --presence <dB>     clarity + bite: cut 300 Hz mud, boost 3.5 kHz and\n"
                   "                      10 kHz air, 0..12 dB (0 = off)\n"
                   "  --pacing <1..1000>  packets per second, granularity of transmission\n"
                   "                      (0 = no limit, uses dll default of 100 pps)\n"
                   "  --bitrate <1..1024> starting bitrate in kbps (default %d)\n"
                   "  --keep-silence-guard  leave the encoder's energy guard stock: a frame\n"
                   "                      at or above 1e9 energy is zeroed (patched by default,\n"
                   "                      so a heavy boost is not muted; NaN is still cleared)\n"
                   "  --keep-limiter      leave the capture AGC limiter (enable_limiter) stock;\n"
                   "                      it is turned off by default and applies on the next join\n"
                   "  --keep-bwe          leave the congestion-control field trials stock (RTT\n"
                   "                      limit, loss ramp-up, probing, ALR growth); patched by\n"
                   "                      default, applies from the next voice join\n"
                   "  --no-db             leave the decoder checker (dbchecker / dbcheck) off\n"
                   "  --dbrestore         restore Discord's decoder entry after a killed run\n"
                   "  --revert            restore the stock bytes in every patched process\n"
                   "\n"
                   "stereo source (on by default):\n"
                   "  a plain run pumps the endpoint the client itself records from\n"
                   "  (its capture session names it), and follows that input as it\n"
                   "  changes; without a live session it prefers CABLE Output, then\n"
                   "  the system default capture device\n"
                   "  --source <dev>      pump this endpoint's real L/R into the ring\n"
                   "                      (a name substring, or \"default\")\n"
                   "  --no-source         no pump: the cave mirrors the client's own mono\n"
                   "                      frame (no real L/R, no stereo)\n"
                   "\n"
                   "diagnostics (need --debug-mode):\n"
                   "  --debug-mode        unlocks the flags below, and keeps the pump\n"
                   "                      status block on its every-2 s beat\n"
                   "  --loopback          with --source: capture what the default render\n"
                   "                      device plays instead of an input\n"
                   "  --list-devices      enumerate render/capture endpoints\n"
                   "  --list              list processes holding discord_media_core.dll\n"
                   "  --stats             print live encoder counters, no patching\n"
                   "\n"
                   "after patching a console opens: gain <dB>, pan <-100..100>, swap on|off,\n"
                   "highpass <hz|off>, presence <0..12|off>,\n"
                   "bitrate <kbps>, width <0..4>, complexity <0..10>,\n"
                   "bandwidth narrow|medium|wide|superwide|fullband, signal auto|voice|music,\n"
                   "vbr on|off, devices, device <name>, follow on|off,\n"
                   "status, help, quit.\n"
                   "\n"
                   "exit code: 0 ok, 1 failure, 2 usage\n",
                   kDefaultBitrateKbps);
            return 0;
        } else if (!_stricmp(argv[i], "--debug-mode")) {
            debugMode = true;
        } else if ((!_stricmp(argv[i], "--loopback") ||
                    !_stricmp(argv[i], "--list-devices") || !_stricmp(argv[i], "--list") ||
                    !_stricmp(argv[i], "--stats")) && !debugMode) {
            printf("%s needs --debug-mode\n", argv[i]);
            return 2;
        } else if (!_stricmp(argv[i], "--bitrate") && i + 1 < argc) {
            bitrateKbps = atoi(argv[++i]);
            if (bitrateKbps < kMinBitrateKbps || bitrateKbps > kMaxBitrateKbps) {
                printf("--bitrate %d out of range (%d-%d kbps)\n", bitrateKbps,
                       kMinBitrateKbps, kMaxBitrateKbps);
                return 2;
            }
        } else if (!_stricmp(argv[i], "--pan") && i + 1 < argc) {
            panPct = atoi(argv[++i]);
            panSet = true;
            if (panPct < -100 || panPct > 100) {
                printf("--pan %d out of range (-100..100)\n", panPct);
                return 2;
            }
        } else if (!_stricmp(argv[i], "--gain") && i + 1 < argc) {
            gainDb = (float)atof(argv[++i]);
            gainSet = true;

            if (gainDb > 120.0f) gainDb = 120.0f;
            if (gainDb < -120.0f) gainDb = -120.0f;
        } else if (!_stricmp(argv[i], "--highpass") && i + 1 < argc) {
            highpassHz = (float)atof(argv[++i]);
            if (highpassHz != 0.0f && (highpassHz < 20.0f || highpassHz > 1000.0f)) {
                printf("--highpass %g out of range (20..1000 Hz, 0 = off)\n", highpassHz);
                return 2;
            }
        } else if (!_stricmp(argv[i], "--presence") && i + 1 < argc) {
            presenceDb = (float)atof(argv[++i]);
            if (presenceDb < 0.0f || presenceDb > 12.0f) {
                printf("--presence %g out of range (0..12 dB, 0 = off)\n", presenceDb);
                return 2;
            }
        } else if (!_stricmp(argv[i], "--pacing") && i + 1 < argc) {
            pacingPps = (int)atoi(argv[++i]);
            if (pacingPps != 0 && (pacingPps < 1 || pacingPps > 1000)) {
                printf("--pacing %d out of range (1..1000 pps, 0 = no limit)\n", pacingPps);
                return 2;
            }
        } else if (!_stricmp(argv[i], "--keep-silence-guard")) {
            gKeepSilenceGuard = true;
        } else if (!_stricmp(argv[i], "--keep-limiter")) {
            gKeepLimiter = true;
        } else if (!_stricmp(argv[i], "--keep-bwe")) {
            gKeepBwe = true;
        } else if (!_stricmp(argv[i], "--no-db")) {
            noDb = true;
        } else if (!_stricmp(argv[i], "--dbrestore")) {

            return xdb::Restore() >= 0 ? 0 : 1;
        } else if (!_stricmp(argv[i], "--swap")) {
            swapLanes = true;
        } else if (!_stricmp(argv[i], "--revert")) {
            revertOnly = true;
        } else if (!_stricmp(argv[i], "--list")) {
            listOnly = true;
        } else if (!_stricmp(argv[i], "--stats")) {
            statsMode = true;
        } else if (!_stricmp(argv[i], "--list-devices")) {
            listDevices = true;
        } else if (!_stricmp(argv[i], "--source")) {
            if (i + 1 >= argc) {
                printf("--source needs a device name substring, or \"default\"\n");
                return 2;
            }
            sourceName = argv[++i];
            sourceExplicit = true;
        } else if (!_stricmp(argv[i], "--no-source")) {
            noSource = true;
        } else if (!_stricmp(argv[i], "--loopback")) {
            sourceLoopback = true;
        } else {

            printf("unknown argument: %s (try --help)\n", argv[i]);
            return 2;
        }
    }

    if (listDevices) {
        std::vector<SrcDev> devs;
        if (!ListDevices(devs)) {
            printf("could not enumerate audio endpoints\n");
            return 1;
        }
        printf("render (playback, usable with --loopback):\n");
        for (SrcDev& d : devs) if (d.render)  printf("  %s\n", d.name.c_str());
        printf("capture (inputs, the --source default):\n");
        for (SrcDev& d : devs) if (!d.render) printf("  %s\n", d.name.c_str());
        return 0;
    }

    if (!sourceName && sourceLoopback) sourceName = "default";

    Balance bal = MakeBalance(panPct, gainDb, swapLanes);
    float lin = powf(10.0f, gainDb / 20.0f);

    struct Proc { DWORD pid; std::string exe; };
    std::vector<Proc> procs;
    {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) {
            printf("snapshot failed (%lu)\n", GetLastError());
            return 1;
        }
        PROCESSENTRY32 pe = { sizeof(pe) };
        for (BOOL ok = Process32First(snap, &pe); ok; ok = Process32Next(snap, &pe)) {
            ModuleInfo mi;
            if (FindModule(pe.th32ProcessID, "discord_media_core.dll", &mi))
                procs.push_back({ pe.th32ProcessID, pe.szExeFile });
        }
        CloseHandle(snap);
    }
    if (procs.empty()) {
        printf("media_core not found\n");
        return 1;
    }

    if (!sourceName && !noSource && !listDevices && !listOnly && !statsMode && !revertOnly) {
        DWORD pids[8];
        int np = 0;
        for (const Proc& p : procs)
            if (np < 8) pids[np++] = p.pid;
        sourceName = AutoSourceName(pids, np);
        printf("source:  %s (the input the client is on)\n", sourceName);
    }

    ModuleInfo first;
    FindModule(procs[0].pid, "discord_media_core.dll", &first);
    if (first.path.empty()) {
        printf("could not resolve module path\n");
        return 1;
    }

    Image im;
    if (!im.Load(first.path.c_str())) {
        printf("could not read %s\n", first.path.c_str());
        return 1;
    }
    printf("image:   %s\n", first.path.c_str());

    AnchorSet a;
    if (!FindAnchors(im, a)) {
        printf("\ninvalid build\n");
        return 2;
    }

    bool ok = true;
    for (Proc& p : procs) {
        printf("\n%s (pid %lu)\n", p.exe.c_str(), p.pid);
        if (listOnly) continue;
        if (statsMode) { PrintStats(im, a, p.pid); continue; }
        if (!PatchOne(im, a, p.pid, bitrateKbps, bal, pacingPps, revertOnly))
            ok = false;
    }

    SourceArgs sa = {};
    sa.debug = debugMode;
    sa.printedState = -1;
    sa.hpHz = highpassHz;
    sa.presenceDb = presenceDb;
    sa.pacingPps = pacingPps;
    sa.filtSeq = 1;
    HANDLE pumpThread = nullptr;
    if (ok && !listOnly && !revertOnly && !statsMode && sourceName) {

        sa.deviceSub = _stricmp(sourceName, "default") ? sourceName : nullptr;

        strncpy(sa.deviceName, _stricmp(sourceName, "default") ? sourceName
                              : "default", sizeof(sa.deviceName) - 1);
        sa.deviceName[sizeof(sa.deviceName) - 1] = 0;

        sa.followClient = sourceExplicit ? 0 : 1;
        sa.clientPidCount = 0;
        for (const Proc& p : procs)
            if (sa.clientPidCount < 8) sa.clientPids[sa.clientPidCount++] = p.pid;
        sa.loopback = sourceLoopback;
        sa.panSet = panSet;
        sa.gainSet = gainSet;
        sa.gainDb = gainDb;
        sa.lin = lin;
        sa.swap = swapLanes;
        for (size_t i = 0; i < procs.size() && sa.ringCount < 8; ++i) {
            ModuleInfo mi;
            if (!FindModule(procs[i].pid, "discord_media_core.dll", &mi)) continue;
            uint64_t ring = FindScratch(procs[i].pid, mi);
            if (!ring) continue;
            HANDLE h = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
                                   FALSE, procs[i].pid);
            if (!h) {
                printf("  [source] open pid %lu failed (%lu)\n",
                       (unsigned long)procs[i].pid, GetLastError());
                continue;
            }
            sa.ring[sa.ringCount].proc = h;
            sa.ring[sa.ringCount].scratch = ring;
            sa.ring[sa.ringCount].cfg = FindCfg(procs[i].pid, mi, h);
            ++sa.ringCount;
            printf("  [source] feeding pid %lu  ring %llx  config %llx\n",
                   (unsigned long)procs[i].pid, (unsigned long long)ring,
                   (unsigned long long)sa.ring[sa.ringCount - 1].cfg);
        }
        if (!sa.ringCount) {

            if (sourceExplicit) {
                printf("  [source] no live ring in any patched process; patch again\n");
                ok = false;
            } else {
                printf("  [source] no live ring yet, so no pump this run\n"
                       "  [source] join voice, then run again for real L/R\n");
            }
        } else {
            sa.run = 1;
            pumpThread = CreateThread(nullptr, 0, (LPTHREAD_START_ROUTINE)SourceThread,
                                      &sa, 0, nullptr);
            if (pumpThread) {
                printf("\nsource pump running; commands below act on the frames it sends\n");
            } else {
                printf("  [source] thread failed (%lu)\n", GetLastError());
                ok = false;
            }
        }
    }

    if (ok && !listOnly && !revertOnly && !statsMode) {

        const bool tty = GetFileType(GetStdHandle(STD_INPUT_HANDLE)) == FILE_TYPE_CHAR;
        std::vector<ConsoleTarget> targets;
        for (Proc& p : procs) {
            ModuleInfo mi;
            if (!FindModule(p.pid, "discord_media_core.dll", &mi)) continue;
            HANDLE h = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_WRITE |
                                   PROCESS_VM_READ, FALSE, p.pid);
            if (!h) continue;
            ConsoleTarget ct;
            ct.pid = p.pid;
            ct.proc = h;
            ct.cfg = FindCfg(p.pid, mi, h);
            if (ct.cfg) targets.push_back(ct); else CloseHandle(h);
        }

        const bool dbOn = !noDb && xdb::Start();
        if (targets.empty() && !dbOn) {
            printf("\nno live config block found; rejoin voice so the cave allocates one\n");
        } else {
            if (targets.empty())
                printf("\nno live config block yet (the Xores commands act once you rejoin voice); "
                       "the decoder checker is running\n");
            else
                printf("\nbitrate: %d kbps  channels: 2  pan: %+d  gain: %+.1f dB\n",
                       bitrateKbps, bal.panPct, bal.gainDb);
            if (tty) PrintConsoleHelp();
            ConsoleLoop(targets, tty, pumpThread ? &sa : nullptr);
        }
        if (dbOn) xdb::Stop();
        for (ConsoleTarget& t : targets) CloseHandle(t.proc);
        if (pumpThread) {

            sa.run = 0;
            WaitForSingleObject(pumpThread, 5000);
        }
        else if (!tty) printf("\nrejoin the voice channel (or restart the client) so a "
                              "stereo encoder is built with the patch in place\n");
    }
    if (pumpThread) CloseHandle(pumpThread);
    for (int i = 0; i < sa.ringCount; ++i) CloseHandle(sa.ring[i].proc);
    return ok ? 0 : 1;
}
#endif
