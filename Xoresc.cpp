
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
    uint32_t pad2;
    int complexity;
    int bandwidth;
    int signal;
    int vbr;
};

static_assert(offsetof(DynamicConfig, gainL) == 0x08, "cfg layout");
static_assert(offsetof(DynamicConfig, gainR) == 0x0C, "cfg layout");
static_assert(offsetof(DynamicConfig, quality) == 0x64, "cfg layout");
static_assert(offsetof(DynamicConfig, encoder) == 0x48, "cfg layout");
static_assert(offsetof(DynamicConfig, handle) == 0x50, "cfg layout");
static_assert(offsetof(DynamicConfig, ctlResult) == 0x68, "cfg layout");
static_assert(sizeof(DynamicConfig) == 0x80, "cfg size");
static_assert(offsetof(DynamicConfig, complexity) == 0x70, "cfg layout");
static_assert(offsetof(DynamicConfig, vbr) == 0x7C, "cfg layout");
static const uint32_t kCfgVersionMin = 3;

static_assert(offsetof(DynamicConfig, vbr) < 128, "cfg ctl offsets fit a disp8");

static const uint32_t kCfgMagic = 0x31474658;
static const uint32_t kCfgVersion = 4;

static const uint32_t kCtlSetBitrate     = 4002;
static const uint32_t kCtlSetMaxBandwidth = 4004;
static const uint32_t kCtlSetVbr         = 4006;
static const uint32_t kCtlSetComplexity  = 4010;
static const uint32_t kCtlSetSignal      = 4024;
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

    enum { kCopy = 0, kDone, kPass, kMono, kRingCheck, kHold, kNewFrame, kHaveIdx,
           kRingLoop, kHoldLoop, kSaveLoop, kLabelCount };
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
    bool swap = false;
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
    int staleTicks;
    volatile LONG run;
    volatile LONG pkts;
    volatile LONG frames;
    volatile LONG monoFrames;
    volatile LONG failRead;
    volatile LONG failWrite;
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

static bool ReadBalance(HANDLE proc, uint64_t cfg, float* gainL, float* gainR, bool* swap)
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
    return true;
}

static inline float SoftClip(float x)
{
    const float kKnee = 0.8f;
    float ax = fabsf(x);
    if (ax <= kKnee) return x;
    float y = kKnee + (1.0f - kKnee) * tanhf((ax - kKnee) / (1.0f - kKnee));
    return x < 0.0f ? -y : y;
}

static void PublishRing(SourceArgs* a, const float* interleaved, uint32_t pairs)
{
    if (pairs > kFrameSamplesMono) pairs = kFrameSamplesMono;
    uint32_t pad = kFrameSamplesMono - pairs;
    static const uint8_t kZero[256] = {};
    float derived[kFrameSamplesMono * 2];
    bool rightLane = false;
    const bool mono = SourceIsMono(a, interleaved, pairs, &rightLane);
    for (int i = 0; i < a->ringCount; ++i) {
        HANDLE proc = a->ring[i].proc;
        uint64_t ring = a->ring[i].scratch;

        float gl = a->ring[i].gainL, gr = a->ring[i].gainR;
        bool swap = a->ring[i].swap;
        float rl = 0.0f, rr = 0.0f;
        bool rs = false;
        if (ReadBalance(proc, a->ring[i].cfg, &rl, &rr, &rs)) {
            gl = rl;
            gr = rr;
            swap = rs;
            a->ring[i].gainL = gl;
            a->ring[i].gainR = gr;
            a->ring[i].swap = swap;
        }

        const bool place = mono && gl != gr;
        const float* src = interleaved;
        if (place || swap || gl != 1.0f || gr != 1.0f) {
            const bool protect = gl > 1.0f || gr > 1.0f;
            for (uint32_t k = 0; k < pairs; ++k) {
                float l = interleaved[2 * k], r = interleaved[2 * k + 1];
                if (place) {
                    float v = rightLane ? r : l;
                    l = v;
                    r = v;
                } else if (swap) {
                    float t = l;
                    l = r;
                    r = t;
                }
                l *= gl;
                r *= gr;
                derived[2 * k] = protect ? SoftClip(l) : l;
                derived[2 * k + 1] = protect ? SoftClip(r) : r;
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

static int SourceThread(void* raw)
{
    SourceArgs* a = (SourceArgs*)raw;
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* en = nullptr;
    IMMDevice* dev = nullptr;
    IAudioClient* ac = nullptr;
    IAudioCaptureClient* cap = nullptr;
    WAVEFORMATEX* wfx = nullptr;

    HANDLE wake = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    for (;;) {
        hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                              __uuidof(IMMDeviceEnumerator), (void**)&en);
        if (hr != S_OK || !en) break;

        if (!PickDevice(en, a->deviceSub, a->loopback, &dev)) { hr = E_FAIL; break; }
        hr = S_OK;
        hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&ac);
        if (hr != S_OK || !ac) break;
        hr = ac->GetMixFormat(&wfx);
        if (hr != S_OK || !wfx) break;
        DWORD flags = a->loopback ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0;
        if (wake) flags |= AUDCLNT_STREAMFLAGS_EVENTCALLBACK;

        hr = ac->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 1000000, 0, wfx, nullptr);
        if (hr != S_OK || FAILED(hr)) {
            flags &= ~AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
            hr = ac->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 200000, 0, wfx, nullptr);
        }
        if (hr != S_OK || FAILED(hr)) break;
        if (wake && ac->SetEventHandle(wake) != S_OK) { CloseHandle(wake); wake = nullptr; }
        hr = ac->GetService(__uuidof(IAudioCaptureClient), (void**)&cap);
        if (hr != S_OK || !cap) break;
        hr = ac->Start();
        break;
    }

    bool ready = hr == S_OK && cap;
    printf("  [source] %s: %s (%s, %lu Hz, %u ch)\n", ready ? "live" : "failed",
           ready ? DeviceName(dev).c_str() : "endpoint could not be opened",
           a->loopback ? "loopback" : "input",
           ready ? wfx->nSamplesPerSec : 0, ready ? wfx->nChannels : 0);

    Resamp rs;
    double step = ready && wfx->nSamplesPerSec
        ? (double)wfx->nSamplesPerSec / 48000.0 : 1.0;
    float pairs[960 * 2];
    DWORD lastStatus = GetTickCount();
    while (ready && a->run) {
        UINT32 queued = 0;
        if (cap->GetNextPacketSize(&queued) != S_OK) {
            printf("  [source] GetNextPacketSize failed; pump stopped\n");
            break;
        }
        if (!queued) {

            if (wake) WaitForSingleObject(wake, 50);
            else Sleep(4);
        } else {
            InterlockedIncrement(&a->pkts);
            while (queued--) {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                UINT64 devPos = 0, qpc = 0;
                if (cap->GetBuffer(&data, &frames, &flags, &devPos, &qpc) != S_OK) break;
                UINT32 off = 0;
                while (off < frames) {
                    UINT32 n = MixPairs(data + (size_t)off * wfx->nBlockAlign, frames - off,
                                        wfx->nChannels, wfx->nBlockAlign, flags, step,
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
                cap->ReleaseBuffer(frames);
            }
        }
        DWORD now = GetTickCount();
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
            printf("  [source] packets %ld  frames %ld  read-fail %ld  write-fail %ld  "
                   "rings %d  placed %ld  gain %.1f dB%s\n", (long)a->pkts, (long)a->frames,
                   (long)a->failRead, (long)a->failWrite, a->ringCount, (long)a->monoFrames,
                   a->gainSet ? a->gainDb : 0.0f, a->swap ? "  swapped" : "");
        }
    }
    if (ac) ac->Stop();
    if (cap) cap->Release();
    if (ac) ac->Release();
    if (dev) dev->Release();
    if (en) en->Release();
    if (wfx) CoTaskMemFree(wfx);
    if (wake) CloseHandle(wake);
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
    size_t create = 0, bitrate = 0, dtx = 0, fec = 0, mixdown = 0;
    std::vector<size_t> calls;
};

static bool FindAnchors(const Image& im, AnchorSet& a)
{
    bool ok = true;
    struct A { const char* what; const char* sig; size_t* out; };
    A list[] = {
        { "encoder create", kSigEncoderCreate, &a.create },
        { "set_bitrate fn", kSigSetBitrate,    &a.bitrate },
        { "dtx wrapper",    kSigDtx,           &a.dtx },
        { "fec wrapper",    kSigFec,           &a.fec },
        { "mono mixdown",   kSigMixdown,       &a.mixdown },
    };
    for (A& x : list) {
        std::vector<size_t> hits = FindAll(im.text, im.textSize, x.sig);
        bool found = hits.size() == 1;
        if (found) *x.out = im.textRva + hits[0];
        printf("anchor %-16s %s\n", x.what,
               found ? "ok" : (hits.empty() ? "NOT FOUND" : "AMBIGUOUS"));
        if (!found) ok = false;
    }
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
        live[2] == 0 && live[3] == 0 && live[4] == 0 && live[5] == 0)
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
                     int bitrateKbps, const Balance& bal, bool revertOnly)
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
           "  gain <dB>        e.g. gain 20 (soft-clipped above 0.8, no cap)\n"
           "  pan <-100..100>  e.g. pan -40 (towards left), pan 100 (towards right)\n"
           "  swap on|off      exchange L and R\n"
           "  bitrate <kbps>   1..1024; reaches the live encoder when one exists\n"
           "  width <0..2>     side gain: 0 mono, 1 untouched, 2 double\n"
           "  complexity <0..10>              encoder effort, 10 = every tool opus has\n"
           "  bandwidth narrow|medium|wide|superwide|fullband\n"
           "                   ceiling in kHz (4/6/8/12/20) or by name\n"
           "  signal auto|voice|music         what the encoder tunes its model for\n"
           "  vbr on|off       variable bitrate\n"
           "  status           pan/gain/quality/bitrate per process + encoder counters\n"
           "  help             this text\n"
           "  quit             leave the console (the client keeps the patch)\n");
}

static void ConsoleLoop(const std::vector<ConsoleTarget>& targets, bool prompt)
{
    char line[512];
    for (;;) {
        if (prompt) {
            printf("xoresc> ");
            fflush(stdout);
        }
        if (!fgets(line, sizeof(line), stdin)) {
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
            if (db > 120.0f) db = 120.0f;
            if (db < -120.0f) db = -120.0f;
            int n = ApplyBalance(targets, false, 0, true, db, false, false);
            printf("gain %+.1f dB -> %d process(es)\n", db, n);
        } else if (!strcmp(cmd, "pan")) {
            int p = atoi(arg);
            if (p < -100 || p > 100) { printf("pan must be -100..100\n"); continue; }
            int n = ApplyBalance(targets, true, p, false, 0, false, false);
            printf("pan %+d -> %d process(es)\n", p, n);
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
        } else if (!strcmp(cmd, "width")) {
            float w = (float)atof(arg);
            if (w < 0.0f || w > 2.0f) { printf("width must be 0..2\n"); continue; }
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
        } else {
            printf("unknown command '%s', try help\n", cmd);
        }
    }
}

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("Xoresc - Rust\n\n");

    int bitrateKbps = kDefaultBitrateKbps;
    bool revertOnly = false;
    bool listOnly = false;
    bool statsMode = false;
    bool listDevices = false;
    bool debugMode = false;
    const char* sourceName = nullptr;
    bool sourceLoopback = false;
    int panPct = 0;
    float gainDb = 0.0f;
    bool panSet = false, gainSet = false;
    bool swapLanes = false;
    for (int i = 1; i < argc; ++i) {
        if (!_stricmp(argv[i], "--help") || !_stricmp(argv[i], "-h")) {
            printf("usage: Xoresc.exe [options]\n"
                   "\n"
                   "patching (always available):\n"
                   "  --pan <-100..100>   balance law for a mono source / the fallback\n"
                   "  --gain <dB>         boost, soft-clipped above 0.8, no cap\n"
                   "  --swap              exchange L and R on the way out\n"
                   "  --bitrate <1..1024> starting bitrate in kbps (default %d)\n"
                   "  --revert            restore the stock bytes in every patched process\n"
                   "\n"
                   "diagnostics (need --debug-mode):\n"
                   "  --debug-mode        unlocks the flags below\n"
                   "  --source <dev>      pump an endpoint's real L/R into the ring;\n"
                   "                      \"default\" = system default device\n"
                   "  --loopback          with --source: capture what the default render\n"
                   "                      device plays instead of an input\n"
                   "  --list-devices      enumerate render/capture endpoints\n"
                   "  --list              list processes holding discord_media_core.dll\n"
                   "  --stats             print live encoder counters, no patching\n"
                   "\n"
                   "after patching a console opens: gain <dB>, pan <-100..100>, swap on|off,\n"
                   "bitrate <kbps>, width <0..2>, complexity <0..10>,\n"
                   "bandwidth narrow|medium|wide|superwide|fullband, signal auto|voice|music,\n"
                   "vbr on|off, status, help, quit.\n"
                   "\n"
                   "exit code: 0 ok, 1 failure, 2 usage\n",
                   kDefaultBitrateKbps);
            return 0;
        } else if (!_stricmp(argv[i], "--debug-mode")) {
            debugMode = true;
        } else if ((!_stricmp(argv[i], "--source") || !_stricmp(argv[i], "--loopback") ||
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
        if (!PatchOne(im, a, p.pid, bitrateKbps, bal, revertOnly))
            ok = false;
    }

    SourceArgs sa = {};
    HANDLE pumpThread = nullptr;
    if (ok && !listOnly && !revertOnly && !statsMode && sourceName) {

        sa.deviceSub = _stricmp(sourceName, "default") ? sourceName : nullptr;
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
            printf("  [source] no live ring in any patched process; patch again\n");
            ok = false;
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
        if (targets.empty()) {
            printf("\nno live config block found; rejoin voice so the cave allocates one\n");
        } else {
            printf("\nbitrate: %d kbps  channels: 2  pan: %+d  gain: %+.1f dB\n",
                   bitrateKbps, bal.panPct, bal.gainDb);
            if (tty) PrintConsoleHelp();
            ConsoleLoop(targets, tty);
        }
        for (ConsoleTarget& t : targets) CloseHandle(t.proc);
        if (pumpThread) WaitForSingleObject(pumpThread, INFINITE);
        else if (!tty) printf("\nrejoin the voice channel (or restart the client) so a "
                              "stereo encoder is built with the patch in place\n");
    }
    if (pumpThread) CloseHandle(pumpThread);
    for (int i = 0; i < sa.ringCount; ++i) CloseHandle(sa.ring[i].proc);
    return ok ? 0 : 1;
}
#endif
