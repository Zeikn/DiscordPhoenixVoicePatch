# Xores

Xores is a Discord voice patcher for Discord Development `2.0.101497`, which uses the Rust media engine.

The main reason for this project is stereo audio. Discord's capture pipeline turns the input into mono before it reaches the Opus encoder, so changing the encoder to stereo on its own isn't enough. Xores patches the encoder and uses a separate WASAPI capture stream to supply actual left and right audio.

It runs alongside `DiscordDevelopment.exe`, works directly with `discord_media_core.dll`, and provides a console for changing audio settings while you're in a call. There's no download step or dependency on Electron internals.

## Building

Run the build script:

```bat
cl /nologo /EHsc /std:c++17 /O2 Xores.cpp /Fe:Xores.exe /link ole32.lib uuid.lib
```

The tool scans for the required patch sites. If no running client has the media DLL loaded, it reports what it found without applying anything.

## Usage

For normal use, just run `Xores.exe`. It patches the client, starts the stereo capture pump and opens the console. By default, the pump follows the input device selected in Discord.

```
usage: Xores.exe [options]

patching (always available):
  --pan <-100..100>   balance law for a mono source / the fallback
  --gain <dB>         gain in dB, soft-clipped above 0.8
  --swap              exchange L and R before encoding
  --bitrate <1..1024> starting bitrate in kbps (default 1024)
  --revert            restore the stock bytes in every patched process

stereo source (on by default):
  a plain run pumps the endpoint the client itself records from
  (its capture session names it), and follows that input as it
  changes; without a live session it prefers CABLE Output, then
  the system default capture device
  --source <dev>      capture stereo from this endpoint
                      (a name substring, or "default")
  --no-source         no pump: the cave mirrors the client's own mono
                      frame (mirrored mono, no independent L/R)

diagnostics (need --debug-mode):
  --debug-mode        unlocks the flags below, and keeps the pump
                      status block updated every 2 seconds
  --loopback          with --source: capture what the default render
                      device plays instead of an input
  --list-devices      enumerate render/capture endpoints
  --list              list processes holding discord_media_core.dll
  --stats             print live encoder counters, no patching
```

Exit codes: `0` = success, `1` = failure, `2` = invalid usage.

A few things worth knowing:

- Pan, gain and channel swapping can be changed without reapplying the patch or leaving the call.
- The bitrate flag sets the initial target. You can change it later through the console, and the setting is carried over when the encoder is recreated on rejoin.
- `--source`, `--loopback`, `--list-devices`, `--list` and `--stats` require `--debug-mode`. Normal patching, capture and console use don't.
- Without `--source`, Xores follows the active capture session belonging to Discord. It checks every two seconds, ignoring old inactive sessions left behind when Discord switches devices.
- When Discord has no active capture session, Xores first looks for an active device containing `CABLE Output` in its name. If it can't find one, it uses the Windows default input. Bear in mind that this may be your microphone.
- A named source stays on that device. `--source default` follows the Windows default instead, checking for changes every two seconds. If a device disappears, the pump keeps trying to reopen it.
- `--no-source` disables the pump. The encoder then receives mirrored mono rather than genuine stereo.

### Examples

```bat
Xores.exe
Xores.exe --debug-mode --source "CABLE Output"
Xores.exe --debug-mode --loopback --source default
Xores.exe --no-source
Xores.exe --debug-mode --stats
Xores.exe --debug-mode --list-devices
Xores.exe --revert
```

The loopback example captures audio playing through the default Windows output device. `--stats` reads the encoder counters without patching anything, and `--revert` restores the original bytes.

## Console commands

The console stays open after the patch has been applied. Most audio settings can be changed while a call is active.

| command | effect |
|---|---|
| `gain <dB>` | boost both lanes; soft-clipped above 0.8, no cap |
| `pan <-100..100>` | balance law for a mono source / the fallback |
| `swap on\|off` | exchange L and R before encoding |
| `bitrate <kbps>` | target bitrate, clamped to 1..1024 |
| `width <0..2>` | side gain: 1.0 untouched, 0 mono, 2 double-side |
| `complexity <0..10>` | OPUS_SET_COMPLEXITY |
| `bandwidth narrow\|medium\|wide\|superwide\|fullband` | OPUS_SET_MAX_BANDWIDTH |
| `signal auto\|voice\|music` | OPUS_SET_SIGNAL |
| `vbr on\|off` | OPUS_SET_VBR |
| `loss <0..100>` | OPUS_SET_PACKET_LOSS_PERC, live encoder only (a rejoin re-creates the encoder and the stock setting returns) |
| `reset` | OPUS_RESET_STATE on the live encoder |
| `devices` | list capture and render endpoints, marking the one the pump holds |
| `device <name>` | point the pump at another endpoint now (substring, or `default`); also stops following the client input |
| `follow on\|off` | follow the client's own input device as it changes (default on) |
| `sessions` | every audio session on every capture endpoint, with pid and state |
| `status` | print the live counters now, plus the pump state line |
| `help` / `h` / `?` | command list |
| `quit` / `exit` / `q` | leave the console (the patch stays applied) |

The console, pump and patch share a `DynamicConfig` block. This is why changing a setting doesn't require another patch or a voice reconnect.

Encoder quality commands also call the currently active `opus_encoder_ctl` using the stored `OpusEncoder*` and a small remote-thread stub (`CreateRemoteThread`). The result is shown in `status`; `ctl result 0` means `OPUS_OK`.

The command list and parser are in `PrintConsoleHelp` (line 2486) and lines 2520–2613 of the source, respectively.

## How it works

### Patch sites

Most patch sites are located by scanning the DLL on disk for signatures, then applying the changes to the loaded module. The encode FFI entry still uses a hardcoded RVA, so compatibility with future builds isn't guaranteed.

These are the addresses for `2.0.101497`. The signatures are defined in the `kSig*` constants.

| site | RVA | kind |
|---|---|---|
| encoder create FFI wrapper | 0x16736A0 | signature |
| set_bitrate FFI wrapper (→ encoder ctl) | 0x1673470 | signature |
| encode FFI wrapper entry | 0x16734D0 | hardcoded |
| mono mixdown (capture hook) | 0x7514E4 | signature |
| opus_encode_float call, normal path | 0x751712 (E8) | signature |
| opus_encode_float call, silence path | 0x751905 (E8) | signature |
| dtx / fec ctl wrappers | — | signature |

### Encoder changes

- **Stereo creation:** `opus_encoder_create` receives two channels, the sample-rate index is set to 48000 and the encoder stores `channels - 1` as its sample-count shift. The application index (`r9b`) is set to 0. Without the latter change, the wrapper can index past its three-entry table and fail with `Opus encoder creation failed: opus: invalid argument`.
- **DTX and FEC:** both are disabled through their boolean control wrappers.
- **Encode calls:** both `opus_encode_float` paths use code caves that supply 1920 interleaved floats instead of 960. The original call semantics are preserved because the wrapper expects its fifth and sixth arguments at `[rsp+0x28]` and `[rsp+0x30]`.
- **Encoder controls:** the `set_bitrate` FFI body is replaced with a replica that stores the active encoder pointer and applies bitrate, maximum bandwidth, complexity, signal and VBR settings from the config block. The defaults are 1024 kbps, fullband, complexity 10, music and VBR enabled.
- **Capture hook:** the mixdown entry has a 15-byte hook, with displaced instructions replayed after the jump. It's used for diagnostics only, as this function isn't on the voice-send path in the current build.

Running Xores again on an already patched client reuses the existing config, ring and stats blocks. Sites that already contain the patched bytes report `already`.

### Why the frame size matters

At 48 kHz, a 20 ms mono frame contains 960 floats. A stereo frame contains 1920 floats: 960 samples for each channel.

The stereo FFI wrapper divides the sample count by two using the shift at `[enc+0x32]`. If it receives the original 960 mono floats, it encodes only 480 frames, or 10 ms of audio for a 20 ms packet. This causes garbled, half-speed audio.

The patched calls supply the full 1920 floats. Mono encoders and zero-sample calls keep their original arguments.

### Where the audio comes from

Under normal conditions, each encode call consumes one frame from the stereo ring. If the pump hasn't published a new frame yet, the last frame can be reused for up to 25 calls (roughly half a second).

After that, the encoder falls back to the client's mono input, using `L = in * gainL` and `R = in * gainR`. This allows voice to continue even if the capture pump stops. The host frame behind the mono buffer, along with call counters, pointers and frame sizes, is recorded for diagnostics.

## Stereo capture

The separate capture pump is what makes real stereo possible. It opens the same input endpoint as Discord using WASAPI shared-mode capture. Discord's own stream can request mono without affecting the stereo format available to Xores.

The pump works as follows:

- Capture is event-driven. The endpoint's mix format is resampled to 48 kHz float audio.
- Incoming 10 ms packets are assembled into 20 ms frames, each containing 960 interleaved left/right pairs.
- Completed frames are published to the shared ring.
- Device, pump state, reconnect and error messages are printed when something changes. Debug mode prints them every two seconds instead.
- The console's `status` command shows the ring counters and live channel peaks.
- `devices` and `sessions` show the available endpoints and their capture sessions. `device <name>` selects an endpoint manually, while `follow on` resumes tracking Discord's input.
- If the client restarts and the ring addresses become invalid, the pump resolves them again.

The relevant code is in `SourceThread` (line 1513), with endpoint helpers starting at line 1372.

### Device changes and reconnecting

Unplugging a microphone, switching Bluetooth devices, restarting the audio service or changing the default input can invalidate a WASAPI stream. The pump handles this by closing the old stream and opening a fresh one.

`EndpointLost` (line 1402) treats the following errors as endpoint loss:

- `AUDCLNT_E_DEVICE_INVALIDATED`
- `AUDCLNT_E_RESOURCES_INVALIDATED`
- `AUDCLNT_E_SERVICE_NOT_RUNNING`
- `AUDCLNT_E_ENDPOINT_CREATE_FAILED`

Other drain errors get two retries before the stream is rebuilt. `CloseEndpoint` and `OpenEndpoint` handle the entire stream, including the enumerator, since keeping an old enumerator can leave the pump looking at the previous default device. Any unfinished frame and resampler state are discarded as well.

Reconnection attempts back off from 250 ms to two seconds. In the meantime, the encoder uses its fallback rather than depending on the pump being available. When the endpoint comes back, capture resumes without restarting Xores.

The `[source]` output and `status` show whether the pump is `live`, `reopening` or `stopped`, along with the endpoint name, reconnect count and most recent error. This is handled by `PrintPumpStatus` (line 1492). The `quit` command stops the pump.

### Pan and gain

Existing stereo placement is preserved. If you've panned something in FL Studio, for example, Xores doesn't automatically centre it.

A source with one silent channel or identical left and right channels for 200 ms (`kMonoRunsFrames = 10`) is treated as mono for placement purposes. Samples alone can't distinguish a hard-panned signal from a mono source. Mirroring only happens when a non-centred balance has been requested (`place = mono && gl != gr`, line 1153). These frames are counted as `mirrored`.

Gain by itself doesn't trigger mirroring. It scales the existing channels, so a hard-panned signal stays hard-panned. This avoids the earlier behaviour where a signal could jump back to the centre as it crossed the mono detection threshold.

`--swap` reverses the left and right channels for both the pump and the mono fallback.

Gain has no fixed upper limit. `SoftClip` (line 1106) bends samples above the 0.8 knee towards 1.0 instead of hard-clipping them. Heavy gain still compresses the signal, so it won't sound identical to the original.

## Internal memory layout

The patch and pump share memory allocated in the client using `VirtualAllocEx`. These blocks are reused on subsequent runs through the magic/version check in `ReadExistingConfig` (line 1736).

### DynamicConfig (0x80 bytes, magic `"XFG1"`, version 4)

| off | field | meaning |
|---|---|---|
| 0x00 | bitrate (int) | kbps, clamp 1..1024 |
| 0x04 | width (float) | side gain, 1.0 untouched / 0 mono / 2 double |
| 0x08 | gainL (float) | balance law, 1.0 = unity (already carries swap) |
| 0x0C | gainR (float) | same as gainL, for the right channel |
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
| 0x6C | reserved | was `noHost` (`dsp off`), retired; must read 0 |
| 0x70 | complexity | 0..10 |
| 0x74 | bandwidth | 1101..1105 |
| 0x78 | signal | -1000 auto / 3001 voice / 3002 music |
| 0x7C | vbr | 0/1 |

The quality-control fields must remain below `0x80` because the encoder-control replica addresses them using `[r10+disp8]`. The layout is checked with `static_assert`s.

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

### Stereo ring

The ring starts at `0x10000` in the scratch block. It contains four slots, each holding 960 stereo pairs (7680 bytes per slot).

The pump writes the sample data before publishing the produced counter, so the consumer uses published frames rather than reading a frame while it's being filled.

### Stats page

All entries use 8-byte slots.

| Offset | Field |
|---|---|
| 0x00 | Calls |
| 0x08 | Result |
| 0x18 | Sample count |
| 0x20 | Channel bits |
| 0x28 | Packet |
| 0x30 | Capture |
| 0x38 / 0x40 | Host input pointers |
| 0x50 | Mixdown calls |
| 0x58–0x80 | Capture channel information |
| 0x98 | PCM pointer |
| 0xA0 | PCM length |
| 0xA8 | Host mono buffer |
| 0xB0 | Host stack qwords (8) |
| 0xF0 | Frames from the capture hook |
| 0xF8 | Frames from the stereo source |
| 0x100 | Calls served by replay |

## Checking the encoder

Run `Xores.exe --debug-mode --stats` to read the live counters without applying a patch. An example of the output:

```
calls 5994   r9 960   chbits 1            <- patched stereo encoder, being called
config  bitrate 512000  L 1.000  R 1.000 <- unity, not forcing anything
toc fc: config 31, stereo bit 1, code 0  <- genuinely stereo packet
pcm[0..3] -0.102509 -0.097626 ...        <- real audio, non-zero
ring produced / sent / hold / mirrored   <- pump health
```

`chbits 1` and the stereo bit in the TOC indicate that the encoder is producing stereo packets. They don't prove the source has different left and right channels: identical channels still amount to mono audio inside a stereo packet.

`r9 960` is the expected frame count for a 20 ms stereo frame. A smaller value points to a missing sample-count shift patch.

If `hold` keeps increasing, `produced` stops moving and the pump stays at `reopening`, check `last error`. The capture device may be unavailable. The pump keeps retrying, so it should recover once the device is available again.

## Updating for a new Discord build

Xores is currently documented for `2.0.101497`. A Discord update can move or change the patch sites.

1. Run `offset_dumper.exe` (see `docs/offset_dumper.md`). A `moved` or `missing` entry with exit code 1 identifies the affected anchor.
2. Update the hardcoded RVAs in `Xores.cpp` and the dumper's site table, or update the signature strings if necessary.
3. Rebuild both tools and run the dumper again. Once it exits with code 0, check a live client using `--debug-mode --stats`. The expected values are `chbits 1`, `r9 960` and `ctl result 0`.


Made By Noxious | 13/12/2026
