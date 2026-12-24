# Godot `drivers/` → FM Engine port matrix

Source: Godot `drivers/` at commit `1d0a6fe` (MIT). Every folder is listed with
its FM counterpart and status. "Ideology" means the platform-specific API calls
(ALSA, WinMM, CoreAudio…) were not copied, but the driver's behaviour and logic
was ported onto a backend interface FM can test headlessly.

| Godot folder | Files | FM counterpart | Status |
|---|---|---|---|
| (servers/audio) `audio_driver.*`, `audio_driver_dummy.*` | AudioDriver, AudioDriverDummy, AudioDriverManager | `engine/audio/AudioDriver.h` | **Ported** (1:1 API, mix timing, input ring buffer, manager fallback; dummy channel table fixed) |
| `alsa/` | audio_driver_alsa | `AudioDriverStream` + `AudioOutputBackend` | **Ideology ported**: thread loop, EAGAIN unlock/sleep/relock, `snd_pcm_recover`, in-thread device switch with Default fallback, `name;desc` device list, latency → power-of-2 period |
| `pulseaudio/` | audio_driver_pulseaudio | `audio_convert::engineChannelsForDevice`, `convertFrames` | **Ideology ported**: odd device channel counts run the engine at +1 and down-mix the last two |
| `wasapi/` | audio_driver_wasapi | `audio_convert::readSample/writeSample/captureToStereo` | **Ideology ported**: PCM 8/16/24/32 + float32 conversion, capture to stereo |
| `coreaudio/`, `xaudio2/` | audio_driver_coreaudio / xaudio2 | `AudioOutputBackend` | Covered by the same backend contract; native backends need platform SDKs |
| (core/os) `midi_driver.*` | MIDIDriver::Parser, send_event | `engine/platform/MIDIDriver.h` | **Ported** (parser 1:1; QUARTER_FRAME / SONG_POSITION / SONG_SELECT payloads decoded, which Godot leaves unimplemented) |
| `alsamidi/`, `coremidi/`, `winmidi/` | per-OS MIDI input | `MIDIDriver::addInput/feedInput`, `MIDIDriverMemory` | **Ideology ported**: dense device indices for inputs that opened, connected-input names, per-input parser, serialised feeding |
| `png/` | png_driver_common, image_loader_png, resource_saver_png | `engine/asset/PNGDriver.h` (+ `ImageLoader::loadPNG`) | **Ported** without libpng: every colour type and bit depth, Adam7, PLTE/tRNS, CRC, gAMA/sRGB, encoder, `"PNG "` lossless pack, save to buffer or file |
| `unix/` | os_unix, file_access_unix(+pipe), dir_access_unix, thread_posix, net_socket_unix, ip_unix, syslog_logger | `engine/core/OS.h`, `FileAccess.h`, `DirAccess.h`, `IPAddress`, `StreamPeer` | Next: compare line by line (pipes, `get_modified_time`/unix permissions, socket polling, syslog logger) |
| `windows/` | file/dir/thread/ip/socket (Win32) | same as `unix/` | Next, together with `unix/` |
| `sdl/` | joypad_sdl | `engine/platform/Input*.h` | Next: SDL GameControllerDB mapping parse plus axis normalisation `((v-min)/(max-min)-0.5)*2` and trigger `v/max` |
| `apple/`, `apple_embedded/` | os_log logger, thread naming, iOS display server | platform layer | Platform-specific; logger/thread pieces to review with `unix/` |
| `accesskit/` | AccessibilityServer | — | Not started (FM has no accessibility server yet) |
| `egl/` | EGLManager | `engine/rhi/opengl` | Next: compare with rendering drivers |
| `gles3/` | RasterizerGLES3 (canvas, scene, storage, shaders, effects) | `engine/rhi/opengl`, `ShaderPipeline.h` | Next (32.7k lines) |
| `vulkan/` | RenderingDeviceDriverVulkan, context, shader container | `engine/rhi/vulkan` | Next (10.1k lines) |
| `metal/`, `d3d12/` | RenderingDeviceDriver for Metal / D3D12 | `engine/rhi/*` (webgpu covers Metal/D3D12 through Dawn/wgpu) | Review for RD-driver ideas (barriers, pipeline cache, shader container) |
| `register_driver_types.*` | registers PNG loader/saver | `ImageLoader.h` includes `PNGDriver.h` | Done (header-only registration) |

## Bugs fixed while porting `png/`

FM's built-in inflate in `engine/asset/ImageLoader.h` could not decode
dynamic-Huffman deflate blocks. Those are what zlib, libpng, Photoshop and GIMP
emit for almost every real PNG, so real-world PNG loading failed. There were
three causes:

1. Huffman symbol offsets counted zero-length codes.
2. The length extra-bits table held the distance pattern.
3. The last distance extra-bits entry was 14 instead of 13.

Stored blocks also dropped buffered bytes. The inflater now also verifies
Adler-32, rejects truncated streams, and caps output size.

## Verification

- `tests/drivers_test.cpp`: 203 checks, run under ASan+UBSan and under TSan.
- Cross-check with independent tools: 208 PNGs written by pypng cover every
  colour type × bit depth × tRNS × interlace × 4 sizes. FM decodes all of them
  to the pixels expected from libpng's rules, and Pillow and CPython `zlib`
  decode every FM-encoded output identically.
