//   offset_dumper.exe [--dll <path>] [--out <dir>] [--quiet]
// old references of xcon2.cpp are basically Xores.cpp, xcon2.cpp was the old name of the patcher

#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>


// opus encoder create FFI wrapper (RVA 0x16736A0 in 2.0.101497).
static const char* kSigEncoderCreate =
    "56 57 53 48 83 EC 30 89 D7 44 89 C3 48 89 CE C7 44 24 2C 00 00 00 00 "
    "0F B6 C2 48 8D 0D ?? ?? ?? ?? 0F B7 0C 41 41 0F B6 D0 FF C2 41 0F B6 C1 4C 8D 05";

// OpusEncoder::set_bitrate FFI wrapper (RVA 0x1673470).
static const char* kSigSetBitrate =
    "56 48 83 EC 20 48 89 CE 45 85 C0 74 0E 41 83 F8 01 75 0E "
    "41 B9 FF FF FF FF EB 06 41 B9 18 FC FF FF 48 8B 4A 28 BA A2 0F 00 00";

// bool ctl wrappers: byte 8 is movzx r8d, r8b
static const char* kSigDtx =
    "56 48 83 EC 20 48 89 CE 45 0F B6 C0 48 8B 4A 28 BA B0 0F 00 00";
static const char* kSigFec =
    "56 48 83 EC 20 48 89 CE 45 0F B6 C0 48 8B 4A 28 BA AC 0F 00 00";

// mono mixdown in the send path (RVA 0x7514E4)
static const char* kSigMixdown =
    "66 83 BD 38 21 00 00 01 48 8B 8D 88 21 00 00 77 1B";

// opus_encode_float call sites; both end in call+nop
static const char* kSigEncodeCallFill =
    "48 89 44 24 20 48 C7 44 24 28 A0 0F 00 00 48 8D 8D 10 20 00 00 "
    "48 8D 95 90 1F 00 00 E8 ?? ?? ?? ?? 90";
static const char* kSigEncodeCallSilence =
    "48 89 44 24 20 48 C7 44 24 28 A0 0F 00 00 4C 8D 05 ?? ?? ?? ?? "
    "48 8D 8D 10 20 00 00 48 8D 95 90 1F 00 00 41 B9 C0 03 00 00 "
    "E8 ?? ?? ?? ?? 90";

static const uint32_t kRvaEncodeEntry = 0x16734D0;  // encode FFI wrapper entry

static const int kOffEncoderFs          = 0x17;
static const int kOffEncoderChannels    = 0x25;
static const int kOffEncoderChBits      = 0x09;
static const int kOffSetBitrateCall     = 0x2D;
static const int kOffBoolCtlR8          = 0x08;
static const int kOffMixdownChannels    = 0x07;
static const int kOffEncodeCallFill     = 0x1C;   // E8 inside the fill pattern
static const int kOffEncodeCallSilence  = 0x29;   // E8 inside the silence pattern

// byte helpers (copied from xcon2.cpp)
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

enum SiteKind { kSignature, kHardcoded, kDerivedBytes, kDerivedCall, kString };

struct SiteDef {
    const char* name;
    SiteKind kind;
    const char* sig;        // kSignature
    const char* parent;     // kDerivedBytes / kDerivedCall
    uint32_t rva;           // hardcoded RVA in 2.0.101497 (0 = unknown)
    int off;                // kDerivedBytes: first byte inside the parent
    int len;                // kDerivedBytes: how many bytes to expect
    int callOff;            // kDerivedCall: offset of the E8 inside the parent
    const char* text;       // kString: substring to scan the whole file for
    const char* note;
    bool used;              // true: patcher installs it; false: reference only
};
static const char* kSigDumpVbr =
    "56 48 83 EC 20 48 89 CE 45 0F B6 C0 48 8B 4A 28 BA A6 0F 00 00";
static const char* kSigDumpComplexity =
    "56 48 83 EC 20 48 89 CE 48 8B 4A 28 BA AA 0F 00 00";
static const char* kSigDumpLoss =
    "56 48 83 EC 20 48 89 CE 48 8B 4A 28 BA AE 0F 00 00";
static const char* kSigDumpReset =
    "56 48 83 EC 20 48 89 CE 48 8B 4A 28 BA BC 0F 00 00";
static const char* kSigVidShareInit =
    "48 8D 05 ?? ?? ?? ?? 48 8D 4D B0 48 89 01 48 C7 41 08 0C 00 00 00 4C 8D 45 A0 49 89 08 48 8D";
static const char* kSigVidShareState =
    "48 8D 05 ?? ?? ?? ?? 48 8D 8D 50 02 00 00 48 89 01 48 C7 41 08 0C 00 00 00 4C 8D 85 E0 00 00";
static const char* kSigVidExpA =
    "48 8D 05 ?? ?? ?? ?? 48 8D 8D C0 08 00 00 48 89 01 48 C7 41 08 19 00 00 00 4C 8D 85 90 08 00";
static const char* kSigVidSsFrames =
    "48 8D 15 ?? ?? ?? ?? 41 B8 11 00 00 00 EB 53 48 83 C4 30 5B 5F 5E 41 5E 41 5F C3 48 89 F9 B2";
static const char* kSigVidNetEq =
    "48 8D 05 ?? ?? ?? ?? 66 48 0F 6E F8 66 0F C6 35 1B 0D A2 02 02 66 0F C6 3D 32 5D 9F 02 02 E9";
static const SiteDef kSites[] = {
    { "encoder create", kSignature, kSigEncoderCreate, nullptr, 0x16736A0, 0, 0, 0, nullptr,
      "opus encoder create FFI wrapper; the stereo, channel-bits and sample-rate bytes live in it",
      true },
    { "channels byte", kDerivedBytes, nullptr, "encoder create", 0, kOffEncoderChannels, 6, 0, nullptr,
      "41 0F B6 D0 FF C2 -> BA 02 00 00 00 90 (channels handed to opus_encoder_create)", true },
    { "channel bits byte", kDerivedBytes, nullptr, "encoder create", 0, kOffEncoderChBits, 3, 0, nullptr,
      "44 89 C3 -> B3 01 90 (channels-1 stored as the sample shift)", true },
    { "sample rate byte", kDerivedBytes, nullptr, "encoder create", 0, kOffEncoderFs, 3, 0, nullptr,
      "0F B6 C2 -> 6A 04 58 (48 kHz)", true },
    { "encoder ctl", kSignature, kSigSetBitrate, nullptr, 0x1673470, 0, 0, 0, nullptr,
      "set_bitrate FFI wrapper; replaced by the quality-ctl replica", true },
    { "opus_encoder_ctl", kDerivedCall, nullptr, "encoder ctl", 0, 0, 0, kOffSetBitrateCall, nullptr,
      "call inside the wrapper; the replica and the live console call it", true },
    { "dtx wrapper", kSignature, kSigDtx, nullptr, 0, 0, 0, 0, nullptr,
      "opus_encoder_ctl(..., OPUS_SET_DTX) wrapper", true },
    { "dtx bool byte", kDerivedBytes, nullptr, "dtx wrapper", 0, kOffBoolCtlR8, 4, 0, nullptr,
      "45 0F B6 C0 -> forces the dtx flag off", true },
    { "fec wrapper", kSignature, kSigFec, nullptr, 0, 0, 0, 0, nullptr,
      "opus_encoder_ctl(..., OPUS_SET_INBAND_FEC) wrapper", true },
    { "fec bool byte", kDerivedBytes, nullptr, "fec wrapper", 0, kOffBoolCtlR8, 4, 0, nullptr,
      "45 0F B6 C0 -> forces inband FEC off", true },
    { "capture site", kSignature, kSigMixdown, nullptr, 0x7514E4, 0, 0, 0, nullptr,
      "mixdown entry the capture cave hooks; not on the send path in this build", true },
    { "capture channels", kDerivedBytes, nullptr, "capture site", 0, kOffMixdownChannels, 1, 0, nullptr,
      "the cmp immediate the capture cave changes to 2", true },
    { "encode call fill", kSignature, kSigEncodeCallFill, nullptr, 0x7516F6, 0, 0, 0, nullptr,
      "normal-path opus_encode_float call site; the E8 inside it sits at 0x751712", true },
    { "encode call fill target", kDerivedCall, nullptr, "encode call fill", 0, 0, 0,
      kOffEncodeCallFill, nullptr, "must equal the encode FFI entry below", true },
    { "encode call silence", kSignature, kSigEncodeCallSilence, nullptr, 0x7518DC, 0, 0, 0, nullptr,
      "silence-path opus_encode_float call site; the E8 inside it sits at 0x751905", true },
    { "encode call silence target", kDerivedCall, nullptr, "encode call silence", 0, 0, 0,
      kOffEncodeCallSilence, nullptr, "must equal the encode FFI entry below", true },
    { "encode ffi entry", kHardcoded, nullptr, nullptr, kRvaEncodeEntry, 0, 0, 0, nullptr,
      "no signature in this build; hardcoded, the stereo cave jumps here", true },
    { "libopus version string", kString, nullptr, nullptr, 0, 0, 0, 0, "libopus 1.",
      "embedded libopus version string (matches 1.x); identifies the codec core in this DLL", false },
    { "opus_encoder string", kString, nullptr, nullptr, 0, 0, 0, 0, "opus_encoder",
      "encoder type name in the static libopus; first hit is inside opus_encoder_init", false },
    { "opus_decoder string", kString, nullptr, nullptr, 0, 0, 0, 0, "opus_decoder",
      "decoder type name in the static libopus; first hit is inside opus_decoder_init", false },
    { "vbr wrapper", kSignature, kSigDumpVbr, nullptr, 0x1673800, 0, 0, 0, nullptr,
      "opus_encoder_ctl(..., OPUS_SET_VBR) wrapper; bool byte in r8b like dtx/fec", false },
    { "complexity wrapper", kSignature, kSigDumpComplexity, nullptr, 0x16735E0, 0, 0, 0, nullptr,
      "opus_encoder_ctl(..., OPUS_SET_COMPLEXITY) wrapper; value passed as int in r8d", false },
    { "loss wrapper", kSignature, kSigDumpLoss, nullptr, 0x1673660, 0, 0, 0, nullptr,
      "opus_encoder_ctl(..., OPUS_SET_PACKET_LOSS_PERC) wrapper", false },
    { "encoder reset wrapper", kSignature, kSigDumpReset, nullptr, 0x1673430, 0, 0, 0, nullptr,
      "opus_encoder_ctl(..., OPUS_RESET_STATE = 4028) wrapper", false },
    { "opus_decoder.c string", kString, nullptr, nullptr, 0, 0, 0, 0, "opus_decoder.c",
      "rust opus-sys crate path naming opus_decoder.c; marks the decode-side code", false },
    { "celt assert string", kString, nullptr, nullptr, 0, 0, 0, 0, "celt_enc != NULL",
      "celt-mode assertion inside the static libopus; the celt encoder internals are near it", false },
    { "silk assert string", kString, nullptr, nullptr, 0, 0, 0, 0, "internalSampleRate",
      "silk-mode assertion inside the static libopus; the silk internals are near it", false },
    { "libvpx string", kString, nullptr, nullptr, 0, 0, 0, 0, "libvpx",
      "VP8/VP9 decoder family marker (29 hits, in the codec-name table)", false },
    { "dav1d string", kString, nullptr, nullptr, 0, 0, 0, 0, "dav1d",
      "AV1 decoder marker, same codec-name table as libvpx", false },
    { "openh264 string", kString, nullptr, nullptr, 0, 0, 0, 0, "openh264",
      "H.264 encoder marker, in a symbol-name blob", false },
    { "screen_share key", kString, nullptr, nullptr, 0, 0, 0, 0, "screen_share",
      "screenshare preference/feature key (7 hits: capture + share settings)", false },
    { "screenshare capture string", kString, nullptr, nullptr, 0, 0, 0, 0, "screenshareFrames",
      "screenshare capture path string (CaptureKit/pipewire/x11 Frames table)", false },
    { "video_encoder key", kString, nullptr, nullptr, 0, 0, 0, 0, "video_encoder",
      "video encoder experiment/settings key (24 hits)", false },
    { "video_decoder key", kString, nullptr, nullptr, 0, 0, 0, 0, "video_decoder",
      "video decoder fallback/settings key", false },
    { "webrtc vad string", kString, nullptr, nullptr, 0, 0, 0, 0, "WebRTC VAD",
      "voice-activity log string of the overuse gate", false },
    { "neteq string", kString, nullptr, nullptr, 0, 0, 0, 0, "NetEq",
      "NetEq jitter-buffer marker (6 hits)", false },
    { "screen_share settings", kSignature, kSigVidShareInit, nullptr, 0xE2448, 0, 0, 0, nullptr,
      "screen_share key -> settings object init (capture/share path)", false },
    { "screen_share state", kSignature, kSigVidShareState, nullptr, 0xE2B0F, 0, 0, 0, nullptr,
      "second screen_share reader: share-state settings object", false },
    { "video_encoder_experiments", kSignature, kSigVidExpA, nullptr, 0xCEB8E, 0, 0, 0, nullptr,
      "lea loading the video_encoder_experiments key into the video encoder settings object", false },
    { "screenshareFrames site", kSignature, kSigVidSsFrames, nullptr, 0x17318EF, 0, 0, 0, nullptr,
      "screenshare capture path: the struct filled with the screenshareFrames key", false },
    { "neteq report site", kSignature, kSigVidNetEq, nullptr, 0xA3A4F0, 0, 0, 0, nullptr,
      "NetEq lost/refused-packet report; foothold for per-stream RX stats", false },
    { "opus ctl switch", kHardcoded, nullptr, nullptr, 0x2C2D771, 0, 0, 0, nullptr,
      "inside the static opus_encoder_ctl dispatch (ctl immediates 4000..4036 cluster 0x2C2D000..0x2C36000); reference only", false },
};

struct DumpEntry {
    const char* name = "";
    const char* how = "";
    const char* sig = "";
    const char* note = "";
    const char* parent = "";
    bool used = true;
    uint64_t rva = 0;
    uint32_t hits = 0;
    std::string expected;
    std::string actual;
    const char* status = "missing";
};

static std::string HexString(const std::vector<uint8_t>& v)
{
    std::string out;
    char buf[4];
    for (size_t i = 0; i < v.size(); ++i) {
        snprintf(buf, sizeof(buf), i ? " %02x" : "%02x", v[i]);
        out += buf;
    }
    return out;
}

static std::string HexAt(const Image& im, uint64_t rva, int len)
{
    const uint8_t* p = im.At((uint32_t)rva, (size_t)len);
    if (!p) return "";
    return HexString(std::vector<uint8_t>(p, p + len));
}

static std::string JsonEscape(const std::string& s)
{
    std::string out;
    for (char c : s) {
        if (c == '\\' || c == '"') { out += '\\'; out += c; }
        else if (c == '\n') out += "\\n";
        else out += c;
    }
    return out;
}

static std::string HexU64(uint64_t v)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "0x%llx", (unsigned long long)v);
    return buf;
}

// all offsets of a substring in the file (case-sensitive, like the strings in
// the binary)
static std::vector<size_t> FindStringAll(const std::vector<uint8_t>& data, const char* str)
{
    std::vector<size_t> hits;
    size_t n = strlen(str);
    if (!n || data.size() < n) return hits;
    for (size_t i = 0; i + n <= data.size(); ++i)
        if (!memcmp(data.data() + i, str, n)) hits.push_back(i);
    return hits;
}

// printable text at a string hit, for the table/json "bytes" column
static std::string TextAt(const Image& im, uint64_t rva, size_t maxLen)
{
    const uint8_t* p = im.At((uint32_t)rva, (uint32_t)maxLen);
    if (!p) return "";
    std::string out;
    for (size_t i = 0; i < maxLen && p[i]; ++i) {
        uint8_t c = p[i];
        if (c >= 0x20 && c < 0x7f) out += (char)c;
        else { break; }
    }
    return out;
}

static int Usage()
{
    printf("usage: offset_dumper.exe [--dll <path>] [--out <dir>] [--quiet]\n"
           "\n"
           "  --dll <path>  discord_media_core.dll to read (default: ./discord_media_core.dll)\n"
           "  --out <dir>   where offset-dump.txt and offset-dump.json go (default: .)\n"
           "  --quiet       do not print the tables to stdout\n"
           "\n"
           "  section 1  Xcon used offsets - the sites the patcher installs\n"
           "  section 2  reference offsets - everything else that resolves here\n"
           "\n"
           "  signature sites are scanned for; the rest come from the hardcoded RVA of\n"
           "  the build the patcher targets (2.0.101497) and are marked as such.\n"
           "\n"
           "exit code: 0 all sites matched, 1 a site is missing or mismatched, 2 usage\n");
    return 2;
}

static void Resolve(const Image& im, const std::vector<DumpEntry>& entries,
                    const SiteDef& def, DumpEntry& e)
{
    const DumpEntry* parent = nullptr;
    for (const DumpEntry& p : entries)
        if (def.parent && !strcmp(p.name, def.parent)) { parent = &p; break; }

    switch (def.kind) {
    case kSignature: {
        e.how = "signature";
        std::vector<size_t> hits = FindAll(im.text, im.textSize, def.sig);
        e.hits = (uint32_t)hits.size();
        if (hits.size() == 1) {
            e.rva = im.textRva + hits[0];
            e.status = "ok";
            if (def.rva && def.rva != e.rva) {
                e.status = "moved";
                e.note = "signature found at a different RVA than the hardcoded one";
            }
        } else if (hits.empty()) {
            e.status = "missing";
            if (def.rva) {
                e.rva = def.rva;
                e.note = "signature gone; the hardcoded RVA is reported, unverified";
            }
        } else {
            e.status = "ambiguous";
        }
        break;
    }
    case kHardcoded:
        e.how = "hardcoded";
        e.rva = def.rva;
        e.status = "hardcoded";
        break;
    case kDerivedBytes:
        e.how = "derived";
        if (!parent || !parent->rva) { e.status = "parent missing"; break; }
        e.rva = parent->rva + def.off;
        e.expected = HexAt(im, parent->rva + def.off, def.len);
        e.status = "ok";
        break;
    case kDerivedCall:
        e.how = "derived";
        if (!parent || !parent->rva) { e.status = "parent missing"; break; }
        {
            const uint8_t* p = im.At((uint32_t)(parent->rva + def.callOff), 5);
            if (!p) { e.status = "parent unreadable"; break; }
            int32_t disp = 0;
            memcpy(&disp, p + 1, 4);
            e.rva = parent->rva + def.callOff + 5 + (int64_t)disp;
            e.expected = HexString(std::vector<uint8_t>(p, p + 5));
            e.status = "ok";
        }
        break;
    case kString: {
        e.how = "string";
        std::vector<size_t> hits = FindStringAll(im.data, def.text);
        e.hits = (uint32_t)hits.size();
        e.expected = def.text;
        if (!hits.empty()) {
            e.rva = im.RvaOf(hits[0], strlen(def.text));
            e.actual = TextAt(im, e.rva, 64);
            e.status = "ok";
        } else {
            e.status = "missing";
        }
        break;
    }
    }
}

static void EmitEntry(std::string& json, const DumpEntry& e, uint64_t base, size_t index,
                      size_t count)
{
    char line[512];
    std::string va = (base && e.rva) ? HexU64(base + e.rva) : "null";
    json += "    {\n";
    snprintf(line, sizeof(line), "      \"name\": \"%s\",\n", JsonEscape(e.name).c_str());
    json += line;
    snprintf(line, sizeof(line), "      \"rva\": \"%s\",\n",
             e.rva ? HexU64(e.rva).c_str() : "null");
    json += line;
    snprintf(line, sizeof(line), "      \"va\": \"%s\",\n", va.c_str());
    json += line;
    snprintf(line, sizeof(line), "      \"how\": \"%s\",\n", e.how);
    json += line;
    snprintf(line, sizeof(line), "      \"signature\": \"%s\",\n", JsonEscape(e.sig).c_str());
    json += line;
    snprintf(line, sizeof(line), "      \"hits\": %u,\n", e.hits);
    json += line;
    snprintf(line, sizeof(line), "      \"expected\": \"%s\",\n", JsonEscape(e.expected).c_str());
    json += line;
    snprintf(line, sizeof(line), "      \"bytes\": \"%s\",\n", JsonEscape(e.actual).c_str());
    json += line;
    snprintf(line, sizeof(line), "      \"status\": \"%s\",\n", e.status);
    json += line;
    snprintf(line, sizeof(line), "      \"parent\": \"%s\",\n", JsonEscape(e.parent).c_str());
    json += line;
    snprintf(line, sizeof(line), "      \"note\": \"%s\"\n", JsonEscape(e.note).c_str());
    json += line;
    json += index + 1 == count ? "    }\n" : "    },\n";
}

int main(int argc, char** argv)
{
    std::string dll = "discord_media_core.dll";
    std::string outDir = ".";
    bool quiet = false;
    for (int i = 1; i < argc; ++i) {
        if (!_stricmp(argv[i], "--help") || !_stricmp(argv[i], "-h")) {
            Usage();
            return 0;
        } else if (!_stricmp(argv[i], "--dll") && i + 1 < argc) {
            dll = argv[++i];
        } else if (!_stricmp(argv[i], "--out") && i + 1 < argc) {
            outDir = argv[++i];
        } else if (!_stricmp(argv[i], "--quiet")) {
            quiet = true;
        } else {
            printf("unknown argument: %s\n", argv[i]);
            return Usage();
        }
    }

    Image im;
    if (!im.Load(dll.c_str())) {
        printf("cannot read %s\n", dll.c_str());
        return 1;
    }

    // a live holder gives the module base, so RVAs become the VAs the patcher writes
    uint64_t base = 0;
    DWORD holderPid = 0;
    {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32 pe = { sizeof(pe) };
            for (BOOL ok = Process32First(snap, &pe); ok; ok = Process32Next(snap, &pe)) {
                ModuleInfo mi;
                if (FindModule(pe.th32ProcessID, "discord_media_core.dll", &mi)) {
                    base = mi.base;
                    holderPid = pe.th32ProcessID;
                    break;
                }
            }
            CloseHandle(snap);
        }
    }

    std::vector<DumpEntry> entries;
    for (const SiteDef& def : kSites) {
        DumpEntry e;
        e.name = def.name;
        e.note = def.note;
        e.parent = def.parent ? def.parent : "";
        e.sig = def.sig ? def.sig : "";
        e.used = def.used;
        Resolve(im, entries, def, e);
        if (e.rva && def.kind != kString) {
            if (e.expected.empty() && def.kind != kHardcoded && def.kind != kDerivedCall)
                e.expected = HexAt(im, e.rva, 8);
            e.actual = HexAt(im, e.rva, 8);
        }
        entries.push_back(e);
    }

    // a derived call target that does not land on the expected entry is a real
    // problem: the patcher would jump somewhere else
    for (DumpEntry& e : entries) {
        if (strstr(e.name, "target")) {
            const DumpEntry* enc = nullptr;
            for (const DumpEntry& o : entries)
                if (!strcmp(o.name, "encode ffi entry")) enc = &o;
            if (enc && enc->rva && e.rva && e.rva != enc->rva) {
                e.status = "wrong target";
                e.note = "call does not land on the encode FFI entry";
            }
        }
    }

    size_t usedCount = 0, refCount = 0;
    int bad = 0, sigCount = 0, hardCount = 0, strCount = 0;
    for (const DumpEntry& e : entries) {
        e.used ? ++usedCount : ++refCount;
        if (!strcmp(e.how, "signature")) ++sigCount;
        if (!strcmp(e.how, "hardcoded")) ++hardCount;
        if (!strcmp(e.how, "string")) ++strCount;
        if (strcmp(e.status, "ok") && strcmp(e.status, "hardcoded") && strcmp(e.status, "moved"))
            ++bad;
    }

    char stamp[64] = "";
    {
        time_t now = time(nullptr);
        struct tm lt;
        localtime_s(&lt, &now);
        strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &lt);
    }

    // emit one section of the txt table; returns the rows written
    auto EmitTxtSection = [&](std::string& txt, const char* title,
                              const std::vector<const DumpEntry*>& rows) {
        char line[512];
        txt += title;
        txt += "\n";
        snprintf(line, sizeof(line), "%-26s %-11s %-11s %-10s %-4s %-20s %s\n",
                 "site", "rva", "va", "how", "hits", "bytes", "status");
        txt += line;
        txt += std::string(110, '-') + "\n";
        for (const DumpEntry* e : rows) {
            std::string va = (base && e->rva) ? HexU64(base + e->rva) : "-";
            std::string rva = e->rva ? HexU64(e->rva) : "-";
            snprintf(line, sizeof(line), "%-26s %-11s %-11s %-10s %-4u %-20s %s\n",
                     e->name, rva.c_str(), va.c_str(), e->how, e->hits,
                     e->actual.empty() ? "-" : e->actual.c_str(), e->status);
            txt += line;
        }
        txt += "\n";
        for (const DumpEntry* e : rows) {
            if (!e->note || !e->note[0]) continue;
            snprintf(line, sizeof(line), "%-26s %s\n", e->name, e->note);
            txt += line;
        }
        txt += "\n";
    };

    std::vector<const DumpEntry*> usedRows, refRows;
    for (const DumpEntry& e : entries)
        (e.used ? usedRows : refRows).push_back(&e);

    std::string txt;
    {
        char line[512];
        txt += "xcon2 offset dump\n";
        snprintf(line, sizeof(line), "dll      : %s\n", dll.c_str()); txt += line;
        snprintf(line, sizeof(line), "size     : %zu bytes\n", im.data.size()); txt += line;
        snprintf(line, sizeof(line), ".text    : rva 0x%x  %zu bytes\n", im.textRva, im.textSize);
        txt += line;
        if (base) {
            snprintf(line, sizeof(line), "module   : base 0x%llx (pid %lu)\n",
                     (unsigned long long)base, (unsigned long)holderPid);
        } else {
            snprintf(line, sizeof(line), "module   : not loaded in any live process\n");
        }
        txt += line;
        snprintf(line, sizeof(line), "generated: %s\n", stamp); txt += line;
        txt += "\n";
        EmitTxtSection(txt, "section 1: Xcon used offsets", usedRows);
        EmitTxtSection(txt, "section 2: reference offsets (resolved but not patched by xcon2)",
                       refRows);
        snprintf(line, sizeof(line),
                 "summary: %zu sites (%zu used + %zu reference), %d by signature, %d hardcoded, "
                 "%d by string scan, %d failed\n",
                 entries.size(), usedCount, refCount, sigCount, hardCount, strCount, bad);
        txt += line;
    }

    std::string json;
    {
        char line[512];
        json += "{\n";
        json += "  \"meta\": {\n";
        json += "    \"tool\": \"offset_dumper\",\n";
        json += "    \"target\": \"discord_media_core.dll 2.0.101497\",\n";
        snprintf(line, sizeof(line), "    \"dll\": \"%s\",\n", JsonEscape(dll).c_str()); json += line;
        snprintf(line, sizeof(line), "    \"size\": %zu,\n", im.data.size()); json += line;
        snprintf(line, sizeof(line), "    \"text_rva\": \"0x%x\",\n", im.textRva); json += line;
        snprintf(line, sizeof(line), "    \"text_size\": %zu,\n", im.textSize); json += line;
        if (base) {
            snprintf(line, sizeof(line), "    \"module_base\": \"0x%llx\",\n",
                     (unsigned long long)base);
            json += line;
            snprintf(line, sizeof(line), "    \"holder_pid\": %lu,\n", (unsigned long)holderPid);
            json += line;
        } else {
            json += "    \"module_base\": null,\n";
            json += "    \"holder_pid\": null,\n";
        }
        snprintf(line, sizeof(line), "    \"generated\": \"%s\"\n", stamp); json += line;
        json += "  },\n";

        json += "  \"xcon_offsets\": [\n";
        for (size_t i = 0; i < usedRows.size(); ++i)
            EmitEntry(json, *usedRows[i], base, i, usedRows.size());
        json += "  ],\n";

        json += "  \"reference_offsets\": [\n";
        for (size_t i = 0; i < refRows.size(); ++i)
            EmitEntry(json, *refRows[i], base, i, refRows.size());
        json += "  ],\n";

        json += "  \"summary\": {\n";
        snprintf(line, sizeof(line), "    \"sites\": %zu,\n", entries.size()); json += line;
        snprintf(line, sizeof(line), "    \"used\": %zu,\n", usedCount); json += line;
        snprintf(line, sizeof(line), "    \"reference\": %zu,\n", refCount); json += line;
        snprintf(line, sizeof(line), "    \"by_signature\": %d,\n", sigCount); json += line;
        snprintf(line, sizeof(line), "    \"hardcoded\": %d,\n", hardCount); json += line;
        snprintf(line, sizeof(line), "    \"by_string\": %d,\n", strCount); json += line;
        snprintf(line, sizeof(line), "    \"failed\": %d\n", bad); json += line;
        json += "  }\n";
        json += "}\n";
    }

    std::string txtPath = outDir + "/offset-dump.txt";
    std::string jsonPath = outDir + "/offset-dump.json";
    FILE* f = fopen(txtPath.c_str(), "wb");
    if (!f) { printf("cannot write %s\n", txtPath.c_str()); return 1; }
    fwrite(txt.data(), 1, txt.size(), f);
    fclose(f);
    f = fopen(jsonPath.c_str(), "wb");
    if (!f) { printf("cannot write %s\n", jsonPath.c_str()); return 1; }
    fwrite(json.data(), 1, json.size(), f);
    fclose(f);

    if (!quiet) fwrite(txt.data(), 1, txt.size(), stdout);
    printf("\nwrote %s\nwrote %s\n", txtPath.c_str(), jsonPath.c_str());
    return bad ? 1 : 0;
}
