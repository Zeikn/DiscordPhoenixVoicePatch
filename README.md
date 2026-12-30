# Xores — Discord voice patcher for 2.0.101497 (rust media engine)

`ex-patcher/Xores.cpp` → `ex-patcher/Xores.exe`. Attach, patch, (optionally) pump:
it targets the running `DiscordDevelopment.exe` processes, rewires the Opus codec
stack inside `discord_media_core.dll` for real stereo voice, optionally feeds the
encoder a real stereo source, and then stays open as a live console. The same
console also runs the decoder checker (`dbchecker` / `dbcheck`), which measures what
the other people in a call are actually sending.

If you want to use it on other discord variants just use ai or whatever, not that hard

No process checks, no download, no Electron assumptions: attach, patch.

`Xores.cpp` is one self-contained file: the decoder checker is compiled into it
(inside `namespace xdb`), there is no extra header or source.

## Build

```
cl /nologo /EHsc /std:c++17 /W3 Xores.cpp /Fe:Xores.exe /Fo:Xores.obj /link ole32.lib uuid.lib
```

`ws2_32` and `winmm` (used by the decoder checker) are pulled in by
`#pragma comment(lib, ...)`, so the command line does not change. A running
`Xores.exe` cannot be overwritten (the linker fails): quit it first, and note that
every `dbchecker` / `dbcheck` window is another `Xores.exe` process.

A plain run with no arguments only scans for the anchors and reports what it
found; it patches nothing unless a client process holds the DLL.

## Command line

```
usage: Xores.exe [options]

patching (always available):
  --pan <-100..100>   balance law for a mono source / the fallback
  --gain <dB>         linear boost, no cap, no limiter
  --swap              exchange L and R on the way out
  --highpass <hz>     cut everything below this, 20..1000 Hz (0 = off)
  --presence <dB>     clarity + bite: cut 300 Hz mud, boost 3.5 kHz and
                      10 kHz air, 0..12 dB (0 = off)
  --pacing <1..1000>  packets per second, granularity of transmission
                      (0 = no limit, uses dll default of 100 pps)
  --bitrate <1..1024> starting bitrate in kbps (default 1024)
  --keep-silence-guard  leave the encoder's energy guard stock: a frame
                      at or above 1e9 energy is zeroed (patched by default,
                      so a heavy boost is not muted; NaN is still cleared)
  --keep-limiter      leave the capture AGC limiter (enable_limiter) stock;
                      it is turned off by default and applies on the next join
  --keep-bwe          leave the congestion-control field trials stock (RTT
                      limit, loss ramp-up, probing, ALR growth); patched by
                      default, applies from the next voice join
  --no-db             leave the decoder checker (dbchecker / dbcheck) off
  --dbrestore         restore Discord's decoder entry after a killed run
  --revert            restore the stock bytes in every patched process

stereo source (on by default):
  a plain run pumps the endpoint the client itself records from
  (its capture session names it), and follows that input as it
  changes; without a live session it prefers CABLE Output, then
  the system default capture device
  --source <dev>      pump this endpoint's real L/R into the ring
                      (a name substring, or "default")
  --no-source         no pump: the cave mirrors the client's own mono
                      frame (no real L/R, no stereo)

diagnostics (need --debug-mode):
  --debug-mode        unlocks the flags below, and keeps the pump
                      status block on its every-2 s beat
  --loopback          with --source: capture what the default render
                      device plays instead of an input
  --list-devices      enumerate render/capture endpoints
  --list              list processes holding discord_media_core.dll
  --stats             print live encoder counters, no patching
```

Exit codes: `0` ok, `1` failure, `2` usage. (`--view <log>` is internal: it is how
a `dbchecker` / `dbcheck` window is started, see the decoder checker section.)

- `--pan` / `--gain` / `--swap` write the same DynamicConfig block the cave and
  the pump read, so they take effect without re-patching or dropping voice.
- `--gain` is a plain linear multiply with no cap and no limiter; anything past
  full scale is clipped by the encoder's float-to-PCM conversion.
- `--highpass` / `--presence` are an EQ chain on the pumped send (highpass first,
  then the presence boost); they need the pump, so they do nothing under
  `--no-source`.
- `--pacing` / `pacing` store a packets-per-second value in the config block
  (0x98). In this build nothing in the DLL reads it yet: the 100 pps ceiling is
  hardcoded in the client, so treat the value as recorded, not applied.
- `--bitrate` sets the *starting* value; `bitrate <kbps>` in the console changes
  it later, and a rejoin rebuilds the encoder with whatever the block says.
- `--keep-silence-guard`, `--keep-limiter` and `--keep-bwe` each leave one of the
  default-on patches below stock. The limiter and BWE patches change what the
  client builds at the next voice join, not a call that is already running.
- `--source` / `--loopback` / `--list-devices` / `--list` / `--stats` are refused
  without `--debug-mode`; the patch, the balance flags, the pump and the console
  are not gated.
- A run with no `--source` pumps, and takes the endpoint the client itself is
  recording from: Windows registers that capture stream as an audio session on
  the endpoint, and the session carries the owning process id, so the input is
  read from the live stream rather than guessed from a name. An *active* session
  wins, because the client leaves an inactive one behind on every device it has
  moved away from (that is why switching VB Cable -> Hi-Fi Cable used to keep
  reporting VB Cable). It is re-read every 2 s, which means changing the input in
  the client moves the pump with it. The pump is the only thing that carries real
  L/R, so patching alone would send the client's own mono frame under a stereo
  header.
- Without a live session (client not in voice) the auto-pick falls back to the
  first active capture device whose name contains `CABLE Output`, then to the
  system default capture device — a microphone left as the system default would
  otherwise put the room on the wire in stereo. `--source <name>` pins an
  endpoint and stops the following; `--no-source` asks for the patch-only run.
- `--source default` follows the system default: it is re-resolved every 2 s, so
  switching microphones in Windows moves the pump to the new device. A named
  `--source` substring stays on that device and the pump reopens it (with
  backoff) whenever the endpoint goes away — see the pump section. The console
  `device <name>` command switches the pump at runtime without restarting.

Typical sessions:

```
Xores.exe                              :: patch + pump + console + decoder checker
Xores.exe --source "CABLE Output"      :: same, endpoint pinned by name
Xores.exe --loopback --source default  :: pump what the system is playing
Xores.exe --no-source                  :: patch only, no pump
Xores.exe --no-db                      :: everything except the decoder checker
Xores.exe --debug-mode --stats         :: read the live counters, patch nothing
Xores.exe --revert                     :: back to stock bytes
Xores.exe --dbrestore                  :: put the decoder entry back after a killed run
Xores.exe --debug-mode --list-devices
```

## Live console

After patching, the tool stays in the foreground and reads commands from stdin
(`PrintConsoleHelp` lists them, `ConsoleLoop` parses them). The prompt is
`xores> `.

| command | effect |
|---|---|
| `gain <dB>` | boost both lanes; linear, no cap, no limiter |
| `pan <-100..100>` | balance law for a mono source / the fallback |
| `swap on\|off` | exchange L and R on the way out |
| `bitrate <kbps>` | target bitrate, clamped to 1..1024 |
| `width <0..4>` | side gain on the pumped send: 0 mono, 1 untouched, 2 double |
| `complexity <0..10>` | OPUS_SET_COMPLEXITY |
| `bandwidth narrow\|medium\|wide\|superwide\|fullband` | OPUS_SET_MAX_BANDWIDTH |
| `signal auto\|voice\|music` | OPUS_SET_SIGNAL |
| `highpass <hz\|off>` | cut below this, 20..1000 Hz (pumped send) |
| `presence <0..12\|off>` | clarity + bite EQ, dB of 3.5 kHz boost (pumped send) |
| `pacing <1..1000\|0>` | packets-per-second value stored in the config (see above) |
| `vbr on\|off` | OPUS_SET_VBR |
| `loss <0..100>` | OPUS_SET_PACKET_LOSS_PERC, live encoder only (a rejoin re-creates the encoder and the stock setting returns) |
| `reset` | OPUS_RESET_STATE on the live encoder |
| `devices` | list capture and render endpoints, marking the one the pump holds |
| `device <name>` | point the pump at another endpoint now (substring, or `default`); also stops following the client input |
| `follow on\|off` | follow the client's own input device as it changes (default on) |
| `sessions` | every audio session on every capture endpoint, with pid and state |
| `dbchecker [--detail]` | open a window with every user's decoded dB / LUFS / kbps (`--detail` adds mode, clip %, crest) |
| `dbcheck <userid>` | open a separate window for one user |
| `dbstatus` | who is mapped, with live/idle state |
| `dbmap <dec>=<id>\|<name>` | label a decoder by hand |
| `dbdebug` | toggle the checker's background status lines (off by default) |
| `dbprobe <dec>` | memory diagnostic for a decoder |
| `dbhelp` | the checker's command list |
| `status` | print the live counters now, plus the pump state line |
| `help` / `h` / `?` | command list |
| `quit` / `exit` / `q` | leave the console (the patch stays applied; the checker is removed and Discord's decoder restored) |

A command rewrites the same DynamicConfig block the cave and the pump read, so
nothing has to be re-patched and no voice session has to be dropped. The
quality commands also reach the encoder that exists *right now*: the stored
`OpusEncoder*` plus the resolved `opus_encoder_ctl` address are called from a
one-instruction stub through `CreateRemoteThread`, and the return value is
reported in `status` (`ctl result 0` = `OPUS_OK`).

Output from background threads never lands beside the prompt: answers to a
command are printed on the console thread before the next `xores> `, and anything
asynchronous that does print takes its own lines and redraws the prompt beneath
it. The checker's routine status lines are debug-only (`dbdebug`).

The console also runs when no live encoder exists yet (nobody in voice), so the
decoder checker can be started on an empty call; the `Xores` commands then act once
voice is rejoined.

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
| encoder energy guard (`jbe`) | — | signature |
| APM gain controller 1 `enable_limiter` immediate | 0x818918 area | signature |
| congestion-control field-trial strings | `.rdata` | exact text, found once |
| decoder entry (float decode, 6 args; decoder checker) | 0x2C2E530 | hardcoded, 17-byte prologue verified |

What is installed (see the comments at the top of `Xores.cpp` for the byte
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
6. **Silence guard** (default on): opus_encode_native zeroes a frame whose energy
   is at or above 1e9. The `jbe` that decides it is turned into `EB 00`, so loud
   (boosted) frames reach the encoder; only a NaN frame is still cleared.
   `--keep-silence-guard` leaves it stock.
7. **Capture AGC limiter** (default on): the WebRTC APM gain controller 1 config
   is built on the stack with `enable_limiter = 1`; that immediate becomes 0. It is
   read when the APM is created, so it applies from the next voice join.
   `--keep-limiter` leaves it stock.
8. **Congestion-control field trials** (default on): five same-length text edits in
   the client's field-trial strings, found exactly once each, applied from the next
   voice join:
   - `MaxRttLimit/limit:1500ms,floor:100kbps/` → `limit:9999ms,floor:900kbps/`
   - `BwRampupUpperBoundFactor:1.5/` → `3.0/`
   - `ExponentialProbing/step_size:3/` → `6/`
   - `InitialProbing/p1:6,p2:0/` → `p1:9,p2:0/`
   - `WebRTC-DontIncreaseDelayBasedBweInAlr/Enabled/` → `...InAlx/...` (the trial
     name no longer matches, so it is off)

   `--keep-bwe` leaves all five stock.
9. **Decoder wrapper** for the decoder checker (below), installed on the decoder
   entry unless `--no-db` is given.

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
- **Late pump:** when the ring has nothing new, the last pumped frame is
  replayed for up to 25 calls (0.5 s); only a pump that stays away longer hands
  the voice back to the host frame, so a dead pump still leaves working voice.
- Stats counters (calls, pointers, sizes) are bumped every call; see below.

## Stereo source pump

The client's own voice pipeline is mono before the encoder is reached: the FFI
stub gets 960 floats per 20 ms, produced from mono capture. Nothing inside that
pipeline carries L/R, so the pump captures the same endpoint the client records
from, in shared mode, where WASAPI still delivers the real stereo mix (the
client asking for one channel only affects its own stream).

Behaviour (`SourceThread`; the endpoint lifetime helpers are `OpenEndpoint` /
`CloseEndpoint`):

- event-driven shared-mode capture on the chosen endpoint (`--source` substring,
  `"default"`; `--loopback` captures the default *render* device instead of an
  input), mix format resampled to 48 kHz float;
- the endpoint hands over 10 ms packets, which are staged into 20 ms frames of
  960 interleaved L/R pairs;
- each finished frame is published into the target's scratch ring (below);
- the status block is a change report, not a heartbeat: pump state, endpoint,
  reconnect and error counters are printed when one of them changes, and
  `--debug-mode` puts it back on an every-2 s beat. Ring produced/sent/hold/
  mirrored counters and the live lane peaks are in the console `status`;
- `devices` lists the endpoints and marks the one the pump holds; `device
  <name>` pins one (`device default` goes back to the system default) and stops
  the following, `follow on` resumes it. The switch is taken between streams, so
  the reopen is the same path an unplug takes;
- with following on, the client's capture session is re-read every 2 s: its pid
  names the endpoint, so changing the input inside the client moves the pump to
  the same device on its own. `sessions` prints what that check sees (endpoint,
  pid, state) — that is the difference between "the client holds no stream yet"
  and "the pump is on the wrong device";
- if the ring addresses go dead (client restarted), the pump re-resolves them.

Endpoint loss and recovery (this is what a mic switch is): a stream cannot
survive its device going away — unplug, Bluetooth drop, driver reload, audio
service restart — and with `--source default` it also has to survive the default
*moving*. The loop therefore treats the endpoint as disposable:

- `EndpointLost` classifies `AUDCLNT_E_DEVICE_INVALIDATED`,
  `AUDCLNT_E_RESOURCES_INVALIDATED`, `AUDCLNT_E_SERVICE_NOT_RUNNING` and
  `AUDCLNT_E_ENDPOINT_CREATE_FAILED` as a lost stream; other drain failures are
  retried twice before the stream is also treated as wedged and rebuilt.
- A lost stream is closed whole (`CloseEndpoint`) and opened again
  (`OpenEndpoint`), enumerator included — the enumerator is what caches the
  default device, so a stale one would keep finding the old default. The half
  20 ms frame and the resampler position are dropped with it, because they
  belong to the endpoint that went away.
- While nothing can be opened the loop backs off 250 ms → 2 s instead of
  spinning on the open (a Bluetooth link or driver reload can take seconds), and
  it keeps trying: an empty ring only means the cave folds back to the host
  frame, so the pump coming back later is enough.
- `--source default` polls the system default every 2 s and reopens when it has
  moved, so switching microphones in Windows hands the pump to the new one.
- Recovery is visible: the `[source]` status line and the console `status`
  command print the pump state (`live` / `reopening` / `stopped`), the endpoint
  name while live, the reconnect count and what the last failure was
  (`PrintPumpStatus`). `quit` stops the pump instead of waiting on it forever.

Forwarding rules (this is the part that keeps pans intact):

- A source with a real difference between its lanes is forwarded untouched, so a
  pan set in FL Studio goes out exactly as it was made.
- A source with one dead lane, or two identical ones for 200 ms
  (`kMonoRunsFrames = 10`), has no side information of its own — the samples
  cannot tell a hard-panned send from a mono one. It is only *replaced* when the
  run asks for the tool's placement (`--pan`): then the live lane is mirrored
  and placed by the balance law, and the status line counts those frames under
  "mirrored".
- `--gain` alone is not a placement, so it never mirrors: it scales the lanes as
  they are, which keeps a hard pan the source already carries. (Mirroring under
  gain is what turned a 100% panned send into a centred one, on and off, as the
  source crossed the flat threshold.)
- `--swap` exchanges L and R for a far end that hears the pan the other way
  round; it is folded into the balance law before that law is written, so the
  cave's own mono fallback is turned around exactly like the pump.
- `width` is a mid/side gain applied after place/swap and before the gain; 1.0
  leaves the lanes alone, 0 sums to mono.
- The boost is a plain linear multiply with no cap and no limiter.

## Decoder checker (`dbchecker` / `dbcheck`)

Shows, per remote user, how loud their audio really is as the client decodes it:

```
userid | username | dB | LUFS | kbps
```

(`dbchecker --detail` / `dbcheck <userid> --detail` add `| mode | clip % | crest dB`.)

one line per decoded frame. It exists to see a sender that has modified its
input gain: that audio arrives far above full scale. It starts with the console
(`--no-db` leaves it off) and is removed again on `quit`.

### Using it

- `dbchecker` opens a window with every user's lines.
- `dbcheck <userid>` opens a separate window for that one user; each call opens its
  own window.
- Each window is this same exe relaunched as `Xores.exe --view <log>`, following
  `views\all.log` or `views\<userid>.log` (a `views` folder in the working
  directory of the run). It polls every 2 ms and writes new lines in one call per
  batch, so it keeps up with a busy call.
- A line whose **dB is 3.5 or more prints in red**.
- The window title is live. The `dbchecker` title lists whoever is at 3.5 dB or
  above, loudest first (`| name : (Peak: 5.2 dB) | name2 : (Peak: 4.1 dB) |`) and
  drops a user 2 s after they stop. The `dbcheck` title is a running highest-peak
  counter for that user (`| name : (Highest Peak: 7.30 dB) |`) over the history the
  window loaded plus everything since.
- Log lines carry a trailing `peak:` field that only feeds the title; the window
  strips it.
- `dbstatus` lists who is mapped and whether each stream is live or idle.
  `dbdebug` turns on the mapper's status lines (`[map]`, `[auto]`, `[sniffer]`).
  `dbprobe <dec>` and `dbmap <dec>=<id>|<name>` are diagnostics / a manual label.

### The numbers

- **dB** is the reference "standard Discord db checker" formula: the highest
  *signed* sample of the frame (all channels, no absolute value), then
  `log10f(max) * 10.0f`. That is 10·log10 of the amplitude, not 20·log10 dBFS, so
  amplitude 1.0 reads 0 dB, 2.24 reads 3.5 dB, and a +100 dB boosted sender reads
  roughly 50 (the reading is half the gain in dB). A frame with no positive sample
  shows `-120.00`. The whole frame is read (the original loop stops four samples
  short and can miss a peak there).
- **LUFS** is momentary loudness: ITU-R BS.1770 K-weighting at 48 kHz, 400 ms window.
- **kbps** is the sender's Opus bitrate: a rolling 50-frame window of packet bytes
  over decoded time.
- **mode, clip %, crest** show only in `--detail` windows.
- **mode** is read from the packet's TOC byte (RFC 6716): codec (`CELT`, `SILK`,
  `HYB`), bandwidth (`NB`/`WB`/`SWB`/`FB`), frame length and `MONO`/`ST`, e.g.
  `CELT FB 20ms ST`.
- **clip %** is the share of samples in the frame with magnitude at or above 1.0 (full
  scale); a boosted sender shows high values.
- **crest** is 20·log10(peak / RMS) of the frame in dB: about 3 for a sine, near 0
  for a hard-clipped square-ish signal, 15+ for natural speech.
- Samples are not filtered by magnitude, since boosted senders are the point; only
  NaN/infinity frames are dropped. Concealment frames (the decoder called with no
  packet) are skipped: they are not the sender's audio.

### How it measures

A wrapper replaces the decoder's entry (RVA `0x2C2E530`, the 6-argument float
decode function; frame size and `decode_fec` are its two stack arguments). The
entry's first 13 bytes become `mov r11, wrapper ; jmp r11`, and the wrapper:

1. notes the packet's Opus TOC byte while the packet is valid (`0x100` when there is
   no packet),
2. calls the original through a copy of its 17-byte prologue plus a jump to
   entry+17,
3. copies the freshly decoded floats (up to 4096) into its own per-slot buffer,
4. publishes a record (decoder state, copy address, TOC, packet length, samples
   returned, ready flag last) into a 256-slot ring, and returns the decoder's
   result unchanged.

It has to measure at that moment: the decoder writes into a temporary on the
caller's stack and the pipeline limits it in place, so a later read sees clamped
or stale data. All per-call state lives in callee-saved registers and on the calling
thread's stack, so concurrent decodes cannot disturb each other. The cave block
(`0x410000` bytes: counter at 0, records at 0x100, code at 0x8000, PCM copies at
0x10000) is allocated with `VirtualAllocEx` per Discord process and is never freed.

The install checks the 17 prologue bytes first and refuses on a mismatch
(`prologue mismatch`), so a different build is left alone. If the entry holds this
tool's own branch (an earlier run closed without `quit`), it is cleared and the
install carries on; any other bytes there are not touched. `--dbrestore` puts the
stock bytes back by hand.

### Who is who (automatic)

Nothing is typed in. For each decoder:

1. A raw-socket sniffer (needs administrator) records incoming RTP, payload type 120,
   per SSRC with the payload sizes, ignoring repeats by RTP sequence number and
   outgoing packets.
2. The decoder is paired with its SSRC by packet sizes: the decoder's packet lengths
   plus the constant overhead (about 34 bytes) equal the wire payload sizes. For a
   sender that bundles several frames into one packet the sizes cannot line up, so
   the bytes per second over a few seconds are compared instead. Timing alone cannot
   separate two steady streams.
3. The user id is read from the Discord process memory: it sits 316 bytes before
   copies of the SSRC. Noise numbers (channel / server ids) sit there too, so a
   candidate is accepted only if a username can be found for it and it is not shared
   with the other active streams.
4. The username comes from Discord's own user objects in memory: the most common
   `"username":"..."` near copies of the id (at least two hits). The discriminator is
   not available, so a name shows without `#1234`.

### Limits

- The sniffer needs administrator rights; without it, decoders stay `unmapped:<n>`
  but the levels still work.
- The 316-byte offset and the pairing thresholds were measured on this build only.
- A decoder needs a few seconds of audio before it is mapped; mapping is redone
  after Discord restarts (decoder addresses change).
- The packet capture costs some CPU in proportion to network traffic, and the
  checker raises the system timer resolution to 1 ms while it runs.
- The standalone `ex-patcher/xdbtap.cpp` is the earlier single-purpose version of the
  same tool; it is not part of this build and is kept as it was.

## Memory layout in the target

Everything the cave and the pump share lives in blocks allocated in the client
(`VirtualAllocEx`) and reused across runs via the magic/version handshake
(`ReadExistingConfig`). The decoder checker's block (above) is separate.

### DynamicConfig (0xA0 bytes, magic `"XFG1"`, version 6)

| off | field | meaning |
|---|---|---|
| 0x00 | bitrate (int) | kbps, clamp 1..1024 |
| 0x04 | width (float) | side gain, 1.0 untouched / 0 mono / 2 double |
| 0x08 | gainL (float) | balance law, 1.0 = unity (already carries swap) |
| 0x0C | gainR (float) | " |
| 0x10 | half (float) | 0.5, so the cave needs no fld |
| 0x14 | magic | 0x31474658 |
| 0x18 | version | 6 (blocks ≥ 3 can be taken over) |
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
| 0x6C | reserved | was `noHost` (`dsp off`), retired; must read 0 |
| 0x70 | complexity | 0..10 |
| 0x74 | bandwidth | 1101..1105 |
| 0x78 | signal | -1000 auto / 3001 voice / 3002 music |
| 0x7C | vbr | 0/1 |
| 0x80–0x97 | reserved | retired screenshare overrides; kept so older blocks line up |
| 0x98 | pacingPps (int) | packets per second, 0 = no limit, 1..1000 (stored, not read by the DLL) |

The replica reads every quality value as `[r10+disp8]`, so all ctl fields must
stay below 0x80 (`static_assert`s pin the layout and the 0xA0 size).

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
- rising `hold` with a stopped `produced` counter and a pump line stuck at
  `reopening` means no endpoint could be opened (the name is printed under
  `last error`); the pump keeps retrying every 2 s and picks the source back up
  when the device returns — no restart needed.

## Retargeting a new client build

1. `offset_dumper.exe` — see `docs/offset_dumper.md`. Exit 1 + a `moved` /
   `missing` row names the anchor that changed.
2. Update the hardcoded RVA(s) in `Xores.cpp` / the dumper's site table, or the
   signature strings if the bytes moved.
3. The decoder checker's entry (`kEntryRva`, `kPrologue` in the `xdb` block) is not
   in the dumper: after a new build the install reports `prologue mismatch` and
   leaves the client alone. Re-find the 6-argument float decode function (frame size
   and `decode_fec` on the stack), update the RVA and the 17 prologue bytes, and
   check that nothing in it touches a stack argument beyond the sixth.
4. Rebuild both, re-run the dumper until it exits 0, then patch a live client
   and check `--stats` (`chbits 1`, `r9 960`, `ctl result 0`), and `dbchecker` on a
   call.


Honestly, I got no more plans to update the patcher anymore unless something breaks in the code itself, for the offsets part, just use ai if you are not smart enough to do it yourself, i already gave the source to the offset dumper

will add the standalone db checker later

Made By Noxious | 13/12/2026 | Updated on 18/12/2026
