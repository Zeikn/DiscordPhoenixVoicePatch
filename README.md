# xcon2 — Discord voice patcher for 2.0.101497 (rust media engine)

`ex-patcher/xcon2.cpp` → `ex-patcher/xcon2.exe`. Attach, patch, (optionally) pump:
it targets the running `DiscordDevelopment.exe` processes, rewires the Opus codec
stack inside `discord_media_core.dll` for real stereo voice, optionally feeds the
encoder a real stereo source, and then stays open as a live console.

No process checks, no download, no Electron assumptions: attach, patch.

## Build

```
.rev\build\build_xcon.bat
```

which runs, from `ex-patcher\` after `vcvars64`:

```
cl /nologo /EHsc /std:c++17 /W3 xcon2.cpp /Fe:xcon2.exe /Fo:xcon2.obj /link ole32.lib uuid.lib
```

A plain run with no arguments only scans for the anchors and reports what it
found; it patches nothing unless a client process holds the DLL.

## Command line

```
usage: xcon2.exe [options]

patching (always available):
  --pan <-100..100>   balance law for a mono source / the fallback
  --gain <dB>         boost, soft-clipped above 0.8, no cap
  --swap              exchange L and R on the way out
  --bitrate <1..1024> starting bitrate in kbps (default 1024)
  --revert            restore the stock bytes in every patched process

diagnostics (need --debug-mode):
  --debug-mode        unlocks the flags below
  --source <dev>      pump an endpoint's real L/R into the ring;
                      "default" = system default device
  --loopback          with --source: capture what the default render
                      device plays instead of an input
  --list-devices      enumerate render/capture endpoints
  --list              list processes holding discord_media_core.dll
  --stats             print live encoder counters, no patching
```

Exit codes: `0` ok, `1` failure, `2` usage.

- `--pan` / `--gain` / `--swap` write the same DynamicConfig block the cave and
  the pump read, so they take effect without re-patching or dropping voice.
- `--bitrate` sets the *starting* value; `bitrate <kbps>` in the console changes
  it later, and a rejoin rebuilds the encoder with whatever the block says.
- `--source` / `--loopback` / `--list-devices` / `--list` / `--stats` are refused
  without `--debug-mode`; the patch, the balance flags and the console are not
  gated.

Typical sessions:

```
xcon2.exe --source "CABLE Output"      :: pump + patch + console
xcon2.exe --loopback --source default  :: pump what the system is playing
xcon2.exe --debug-mode --stats         :: read the live counters, patch nothing
xcon2.exe --revert                     :: back to stock bytes
xcon2.exe --debug-mode --list-devices
```

## Live console

After patching, the tool stays in the foreground and reads commands from stdin
(xcon2.cpp:2486 `PrintConsoleHelp`, parser at xcon2.cpp:2520–2613):

| command | effect |
|---|---|
| `gain <dB>` | boost both lanes; soft-clipped above 0.8, no cap |
| `pan <-100..100>` | balance law for a mono source / the fallback |
| `swap on\|off` | exchange L and R on the way out |
| `bitrate <kbps>` | target bitrate, clamped to 1..1024 |
| `width <0..2>` | side gain: 1.0 untouched, 0 mono, 2 double-side |
| `complexity <0..10>` | OPUS_SET_COMPLEXITY |
| `bandwidth narrow\|medium\|wide\|superwide\|fullband` | OPUS_SET_MAX_BANDWIDTH |
| `signal auto\|voice\|music` | OPUS_SET_SIGNAL |
| `vbr on\|off` | OPUS_SET_VBR |
| `status` | print the live counters now |
| `help` / `h` / `?` | command list |
| `quit` / `exit` / `q` | leave the console (the patch stays applied) |

A command rewrites the same DynamicConfig block the cave and the pump read, so
nothing has to be re-patched and no voice session has to be dropped. The
quality commands also reach the encoder that exists *right now*: the stored
`OpusEncoder*` plus the resolved `opus_encoder_ctl` address are called from a
one-instruction stub through `CreateRemoteThread`, and the return value is
reported in `status` (`ctl result 0` = `OPUS_OK`).

## The patch set

Everything is located by signature scan of the DLL on disk and applied to the
loaded module, so a new build either matches or refuses. Anchors (2.0.101497
RVAs; signatures are the `kSig*` constants):

| site | RVA | kind |
|---|---|---|
| encoder create FFI wrapper | 0x16736A0 | signature |
| set_bitrate FFI wrapper (→ encoder ctl) | 0x1673470 | signature |
| encode FFI wrapper entry | 0x16734D0 | hardcoded |
| mono mixdown (capture hook) | 0x7514E4 | signature |
| opus_encode_float call, normal path | 0x751712 (E8) | signature |
| opus_encode_float call, silence path | 0x751905 (E8) | signature |
| dtx / fec ctl wrappers | — | signature |

What is installed (see the comments at the top of `xcon2.cpp` for the byte
level detail):

1. **Stereo encoder.** `opus_encoder_create` is called with 2 channels, the
   encoder object stores `channels-1` as the sample-count shift, the sample
   rate index is forced to 48000 and the application index (`r9b`) is forced to
   0. Without the application patch the wrapper indexes past its three-entry
   table and every join dies with `Opus encoder creation failed: opus: invalid
   argument`.
2. **DTX off / FEC off** on the two bool ctl wrappers.
3. **Encode-call caves** at both `opus_encode_float` call sites. They stay real
   `call`s (the wrapper reads its 5th/6th arguments at `[rsp+0x28]`/`[rsp+0x30]`,
   which only holds if the return address was pushed), but hand the encoder
   1920 interleaved floats instead of 960.
4. **Encoder-ctl replica** replacing the `set_bitrate` FFI body. It records the
   `OpusEncoder*` it is handed and issues OPUS_SET_BITRATE, OPUS_SET_MAX_BANDWIDTH,
   OPUS_SET_COMPLEXITY, OPUS_SET_SIGNAL and OPUS_SET_VBR, every value read from
   the config block. Defaults: 1024 kbps, FULLBAND, complexity 10, MUSIC, VBR on.
5. **Capture hook** at the mixdown entry (15 bytes displaced, replayed after the
   jump). Diagnostics only — that function is not on the voice-send path in this
   build.

Re-running is safe: every site reports `already` if the bytes are the patched
ones, and the config/ring/stats blocks are reused, so an already-patched client
keeps its encoder and its live values.

### Frame math

With the encoder in stereo the FFI wrapper divides the sample count by 2
(`[enc+0x32]` shift). Handing it the stock 960 mono floats makes it encode 480
frames = 10 ms per 20 ms packet — the garbled, half-speed voice. The cave hands
over 1920 interleaved floats instead, so one packet is always 960 stereo frames.
A mono encoder (shift 0) and a zero-sample call keep the stock arguments.

### What the encode cave does per call

- **Ring path (normal):** take exactly one published pump frame, in order, and
  hand it over. When the ring has nothing new the last frame is replayed for up
  to 25 calls (0.5 s); only a pump that stays away longer hands the voice back
  to the host frame.
- **Mono fallback:** `L = in*gainL`, `R = in*gainR` (the balance law from the
  config block). The host frame behind the mono buffer is recorded in the stats
  so the fold can be located instead of guessed at.
- Stats counters (calls, pointers, sizes) are bumped every call; see below.

## Stereo source pump

The client's own voice pipeline is mono before the encoder is reached: the FFI
stub gets 960 floats per 20 ms, produced from mono capture. Nothing inside that
pipeline carries L/R, so the pump captures the same endpoint the client records
from, in shared mode, where WASAPI still delivers the real stereo mix (the
client asking for one channel only affects its own stream).

Behaviour (`SourceThread`, xcon2.cpp:1347):

- event-driven shared-mode capture on the chosen endpoint (`--source` substring,
  `"default"`; `--loopback` captures the default *render* device instead of an
  input), mix format resampled to 48 kHz float;
- the endpoint hands over 10 ms packets, which are staged into 20 ms frames of
  960 interleaved L/R pairs;
- each finished frame is published into the target's scratch ring (below);
- a status block prints every 2 s: ring produced/sent/hold/mirrored counters and
  the live lane peaks;
- if the ring addresses go dead (client restarted), the pump re-resolves them.

Forwarding rules (this is the part that keeps pans intact):

- A source with a real difference between its lanes is forwarded untouched, so a
  pan set in FL Studio goes out exactly as it was made.
- A source with one dead lane, or two identical ones for 200 ms
  (`kMonoRunsFrames = 10`), has no side information of its own — the samples
  cannot tell a hard-panned send from a mono one. It is only *replaced* when the
  run asks for the tool's placement (`--pan`): then the live lane is mirrored
  and placed by the balance law (`place = mono && gl != gr`,
  xcon2.cpp:1153), and the status line counts those frames under "mirrored".
- `--gain` alone is not a placement, so it never mirrors: it scales the lanes as
  they are, which keeps a hard pan the source already carries. (Mirroring under
  gain is what turned a 100% panned send into a centred one, on and off, as the
  source crossed the flat threshold.)
- `--swap` exchanges L and R for a far end that hears the pan the other way
  round; it is folded into the balance law before that law is written, so the
  cave's own mono fallback is turned around exactly like the pump.
- There is no cap on the boost: whatever exceeds the 0.8 knee is bent towards
  1.0 rather than squared off (`SoftClip`, xcon2.cpp:1106), so a heavy boost
  stays loud and compressed instead of rattling with clipping artefacts.

## Memory layout in the target

Everything the cave and the pump share lives in blocks allocated in the client
(`VirtualAllocEx`) and reused across runs via the magic/version handshake
(`ReadExistingConfig`, xcon2.cpp:1736).

### DynamicConfig (0x80 bytes, magic `"XFG1"`, version 4)

| off | field | meaning |
|---|---|---|
| 0x00 | bitrate (int) | kbps, clamp 1..1024 |
| 0x04 | width (float) | side gain, 1.0 untouched / 0 mono / 2 double |
| 0x08 | gainL (float) | balance law, 1.0 = unity (already carries swap) |
| 0x0C | gainR (float) | " |
| 0x10 | half (float) | 0.5, so the cave needs no fld |
| 0x14 | magic | 0x31474658 |
| 0x18 | version | 4 (blocks ≥ 3 can be taken over) |
| 0x20 | scratch | ring/cave block |
| 0x28 | stats | stats page |
| 0x30 | moduleBase / 0x38 moduleSize | recognises the silence table |
| 0x40 | ctl | resolved opus_encoder_ctl |
| 0x48 | encoder | OpusEncoder\* the ctl wrapper was handed |
| 0x50 | handle | FFI self object |
| 0x58 | pan (int) | balance law before folding, -100..100 |
| 0x5C | gainDb (float) | |
| 0x60 | swap | 1 = exchange L and R |
| 0x64 | quality | 1 = creation-time ctls applied |
| 0x68 | ctlResult | last live ctl result (0 = OPUS_OK) |
| 0x70 | complexity | 0..10 |
| 0x74 | bandwidth | 1101..1105 |
| 0x78 | signal | -1000 auto / 3001 voice / 3002 music |
| 0x7C | vbr | 0/1 |

The replica reads every quality value as `[r10+disp8]`, so all ctl fields must
stay below 0x80 (`static_assert`s pin the layout).

### Scratch block (0x20000 bytes)

| off | use |
|---|---|
| 0x100 | u32 frames produced (capture cave) |
| 0x104 | u32 frames consumed |
| 0x108 | u32 frames in this callback |
| 0x10C | u32 capture channels |
| 0x110 | u32 pump frames produced |
| 0x114 | u32 pump frames consumed |
| 0x118 | u32 frames the pump had to mirror |
| 0x11C | u32 calls served by replay |
| 0x4000 | captured interleaved L/R, 960 pairs |
| 0x8000 | frame handed to the encoder |
| 0x18000 | last frame handed over (replay) |

### Stereo source ring (at 0x10000 in the scratch block)

4 slots × 960 interleaved pairs × 8 bytes = 7680 bytes per slot. The pump writes
the samples first and the produced counter last, so the cave can never read a
half-written frame: the counter it saw already covered them.

### Stats page (8-byte slots)

`0x00` calls, `0x08` result, `0x18` sample count, `0x20` chbits, `0x28` packet,
`0x30` capture, `0x38`/`0x40` host in-ptrs, `0x50` mixdown calls, `0x58`–`0x80`
capture channel info, `0x98` pcm ptr, `0xA0` pcm len, `0xA8` host mono buffer,
`0xB0` host stack qwords (×8), `0xF0` frames from the capture hook, `0xF8`
frames from the stereo source, `0x100` replay-served calls.

## Reading `--stats`

```
calls 5994   r9 960   chbits 1            <- patched stereo encoder, being called
config  bitrate 512000  L 1.000  R 1.000 <- unity, not forcing anything
toc fc: config 31, stereo bit 1, code 0  <- genuinely stereo packet
pcm[0..3] -0.102509 -0.097626 ...        <- real audio, non-zero
ring produced / sent / hold / mirrored   <- pump health
```

- `chbits 1` and `toc` stereo bit 1 mean the wire carries stereo; with identical
  L/R it is stereo-flagged mono (no pump, or a mono source).
- `r9 960` = one 20 ms stereo frame per call; a smaller value means the shift
  patch is not in.
- rising `hold` with a stopped `produced` counter means the pump died or its
  endpoint went away.

## Retargeting a new client build

1. `offset_dumper.exe` — see `docs/offset_dumper.md`. Exit 1 + a `moved` /
   `missing` row names the anchor that changed.
2. Update the hardcoded RVA(s) in `xcon2.cpp` / the dumper's site table, or the
   signature strings if the bytes moved.
3. Rebuild both, re-run the dumper until it exits 0, then patch a live client
   and check `--stats` (`chbits 1`, `r9 960`, `ctl result 0`).
