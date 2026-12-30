# offset_dumper — resolve every offset xcon2 patches

`offset_dumper.cpp` → `offset_dumper.exe`. It resolves every site `Xores.cpp` patches — by signature where one exists, from the hardcoded RVA where it does not — byte-checks each one against the DLL on disk, and writes `offset-dump.txt` plus `offset-dump.json`. If a live process holds the module, the dump also reports the module base, so an RVA can be turned into the runtime VA the patcher works with.

The cave bytes and signatures are compiled from `Xores.cpp` itself (`#define XCON_CAVES_ONLY` drops its `main` before the include), so a dump can never describe a signature the patcher does not actually carry.

**Standalone variant:** `standalone_dumper.cpp` → `standalone_dumper.exe` (`build_dumper_standalone.bat`) produces the identical dump without including `Xores.cpp`: the image loader, signatures and derived offsets are copied into it under a "copied from xcon2.cpp (2.0.101497)" block. Use it to carry the dumper to a machine that has only the DLL; use the include-based build as the authoritative one, since the copies in the standalone file only move when someone edits them.

## Build

```
cl /nologo /EHsc /std:c++17 /W3 offset_dumper.cpp /Fe:offset_dumper.exe /Fo:offset_dumper.obj /link ole32.lib uuid.lib
```

## Usage

```
usage: offset_dumper.exe [--dll <path>] [--out <dir>] [--quiet]

  --dll <path>  discord_media_core.dll to read (default: ./discord_media_core.dll)
  --out <dir>   where offset-dump.txt and offset-dump.json go (default: .)
  --quiet       do not print the tables to stdout

  section 1  Xores used offsets - the sites the patcher installs
  section 2  reference offsets - everything else that resolves here

  signature sites are scanned for; the rest come from the hardcoded RVA of
  the build the patcher targets (2.0.101497) and are marked as such.

exit code: 0 all sites matched, 1 a site is missing or mismatched, 2 usage
```

It is read-only: the DLL file is scanned, no process is patched.

## What it resolves

**Section 1 — the 17 sites Xores installs** (`kSites` in offset_dumper.cpp:51):

| name | kind | RVA (2.0.101497) | note |
|---|---|---|---|
| encoder create | signature | 0x16736A0 | opus encoder create FFI wrapper; the stereo, channel-bits and sample-rate bytes live in it |
| channels byte | derived | +0x25 | `41 0F B6 D0 FF C2` → `BA 02 00 00 00 90` |
| channel bits byte | derived | +0x09 | `44 89 C3` → `B3 01 90` |
| sample rate byte | derived | +0x17 | `0F B6 C2` → `6A 04 58` (48 kHz) |
| encoder ctl | signature | 0x1673470 | set_bitrate FFI wrapper, replaced by the quality-ctl replica |
| opus_encoder_ctl | derived call | call at +0x2D | the replica and the live console call it |
| dtx wrapper | signature | — | OPUS_SET_DTX wrapper |
| dtx bool byte | derived | +0x08 | forces the dtx flag off |
| fec wrapper | signature | — | OPUS_SET_INBAND_FEC wrapper |
| fec bool byte | derived | +0x08 | forces inband FEC off |
| capture site | signature | 0x7514E4 | mixdown entry the capture cave hooks (not on the send path) |
| capture channels | derived | +0x07 | the channel count the capture cave reads |
| encode call fill | signature | 0x7516F6 | normal-path call site; E8 at 0x751712 |
| encode call fill target | derived call | +0x1C | must equal the encode FFI entry |
| encode call silence | signature | 0x7518DC | silence-path call site; E8 at 0x751905 |
| encode call silence target | derived call | +0x29 | must equal the encode FFI entry |
| encode ffi entry | hardcoded | 0x16734D0 | no signature in this build; the stereo cave jumps here |

**Section 2 — reference only, nothing patched:**

Signature family (all six sit together at 0x1673430..0x1673810, each unique in
`.text`): `vbr wrapper` (0x1673800, OPUS_SET_VBR), `complexity wrapper`
(0x16735E0, OPUS_SET_COMPLEXITY), `loss wrapper` (0x1673660,
OPUS_SET_PACKET_LOSS_PERC), `encoder reset wrapper` (0x1673430,
OPUS_RESET_STATE). `opus ctl switch` (hardcoded 0x2C2D771) is inside the static
`opus_encoder_ctl` dispatch, where the ctl immediates 4000..4036 cluster
(0x2C2D000..0x2C36000).

Opus internals by string: `libopus version string` (`libopus 1.`),
`opus_encoder string`, `opus_decoder string`, `opus_decoder.c string` (rust
opus-sys path), `celt assert string` (`celt_enc != NULL`), `silk assert string`
(`internalSampleRate`).

Video / screenshare by string: `libvpx` (VP8/VP9 decoders), `dav1d` (AV1),
`openh264` (H.264 encoder), `screen_share key` (share preference), 
`screenshare capture string` (`screenshareFrames`), `video_encoder key`,
`video_decoder key`, `webrtc vad string`, `neteq string` (jitter buffer).

Video / screenshare / NetEq code sites (signature = the `lea` that loads the
key string with its disp32 masked, plus the following instruction run; all five
unique in `.text` of 2.0.101497): `screen_share settings` (0xE2448),
`screen_share state` (0xE2B0F), `video_encoder_experiments` (0xCEB8E, the video
encoder settings object), `screenshareFrames site` (0x17318EF, capture path),
`neteq report site` (0xA3A4F0, lost/refused-packet report — foothold for
per-stream RX stats).

Engine FFI command surface (2.0.101497): command names live in a table at
~0x3405xxx (`set_user_volume`, `set_user_pan`, `set_user_position`,
`set_keyframe_interval`, `set_capture_overrides`, `set_soundshare_source`,
`set_qos`, `set_video_encoder_denylist`, `set_vad`, `set_ptt_mode`,
`voice_monitor`, all resolved by string), and three dispatch arms resolve by
signature: `ffi set_attenuation` (0x3C1736), `ffi set_video_codec_denylist`
(0x3C1339), `ffi set_bandwidth_estimation_experiments` (0x3C149F).

Voice processing chain, settings readers by signature: `vp vad_threshold_db`
(0x3326CC), `vp vad_auto_threshold` (0x33270E), `vp ptt_release_delay_ms`
(0x33274D), `vp noise_suppression` (0x33225C), `vp echo_cancellation`
(0x3321DB), `vp automatic_gain_control` (0x33229B), `vp krisp_vad_agc`
(0x3391D3), `vp mono_output` (0x3AD6F4).

The first hit of each string is reported with the printable text around it.

## Resolution kinds and statuses

| kind | how it lands |
|---|---|
| signature | scan `.text` for the byte pattern (`??` = wildcard); exactly one hit must remain |
| hardcoded | the recorded RVA of the build, no check possible |
| derived | parent site's RVA plus a byte offset (bytes) or an `E8` call target resolved through its rel32 (derived call) |
| string | all occurrences of a substring in the file; first hit becomes the RVA |

Statuses you can see in the `status` column:

- `ok` — resolved and (for signatures) at the expected RVA
- `moved` — signature found, but at a different RVA than the hardcoded one; the
  hardcoded constant in the source needs updating
- `missing` — signature gone; if a hardcoded RVA exists it is reported
  *unverified*
- `ambiguous` — the pattern matched more than once
- `parent missing` / `parent unreadable` — the site this one derives from did
  not resolve
- `wrong target` — a derived call target does not land on `encode ffi entry`;
  the patcher would jump somewhere else. This is treated as a failure (exit 1).
- `hardcoded` — reported from the recorded RVA, unverified

Any site whose status is not `ok` / `hardcoded` / `moved` makes the exit code 1,
so a build gate can just run the dumper and check the exit.

## Output

`offset-dump.txt`:

```
xcon2 offset dump
dll      : discord_media_core.dll
size     : 87055288 bytes
.text    : rva 0x1000  54341958 bytes
module   : base 0x7ffcf2750000 (pid 20796)     <- or: not loaded in any live process
generated: 2026-12-13 17:17:44

section 1: Xcon used offsets
site                       rva         va          how        hits bytes     ...   status
...
summary: 66 sites (17 used + 49 reference), 29 by signature, 2 hardcoded, 26 by string scan, 0 failed
```

`offset-dump.json` mirrors it for scripts:

```
meta            tool, target, dll, size, text_rva, text_size,
                module_base + holder_pid (or null), generated
xcon_offsets[]  name, rva, va, how, signature, hits, expected, bytes,
                status, parent, note
reference_offsets[]
summary         sites, used, reference, by_signature, hardcoded, by_string, failed
```

`va` is `module_base + rva` when a live holder was found, else `null`.
`expected` / `bytes` are the first 8 bytes at the resolved RVA (the original
stock bytes before patching), so a later run of the patcher can be diffed
against them.

## Retargeting a new DLL build

1. Build and run the dumper against the new `discord_media_core.dll`:
   `offset_dumper.exe --dll <path> --out <dir>`.
2. Read the failures by status:
   - `moved` — the signature still matches; copy the new RVA into the hardcoded
     constant in `Xores.cpp` (and the dumper's `kSites` entry).
   - `missing` / `ambiguous` — the bytes changed; disassemble around the
     hardcoded RVA, write a new signature, and put it in both `Xores.cpp`
     (the `kSig*` constant) and the dumper. Because the dumper compiles its
     tables from `Xores.cpp`, fixing the patcher fixes the dump.
   - `wrong target` — a call site no longer reaches the encode FFI entry; the
     encode-call caves must be re-derived before patching anything.
3. Rebuild `Xores.exe` and `offset_dumper.exe`, re-run the dumper until it exits
   0, then patch a live client and check `--stats` (`chbits 1`, `r9 960`,
   `ctl result 0`).
