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
| `unix/` | os_unix, file_access_unix(+pipe), dir_access_unix, thread_posix, net_socket_unix, ip_unix, syslog_logger | `engine/core/OS.h`, `FileAccess.h`, `FileAccessPipe.h`, `DirAccess.h`, `Thread.h`, `Hashing.h`, `PlatformPath.h`, `NetSocket.h`, `IP.h`, `IPAddress.h`, `SyslogLogger.h` | **Ported** (files, folders, pipes, processes, env, locale, time, system info, threads, sockets, resolver, interfaces, syslog) |
| `windows/` | file/dir/os/thread/ip/socket (Win32) | the same headers (POSIX and Win32 in one file) | **Ported** for files/dirs/OS/threads/net_socket_winsock/ip_windows (compile- and link-checked with the mingw toolchain, `-lws2_32 -ladvapi32 -liphlpapi`) |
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

## `unix/` + `windows/` — what changed against Godot

**Files** (`FileAccess.h`, `FileAccessPipe.h`, `FileAccessMemory.h`, `PlatformPath.h`, `Hashing.h`)
- Godot's modes are kept 1:1 (READ, WRITE, READ_WRITE, WRITE_READ, SKIP_PACK), and so are the error codes, endian-aware getters and setters, half floats, Pascal strings, CSV, `get_md5`/`get_sha256`, unix permissions, hidden/read-only attributes and modified/access times.
- Safe save writes a temp file and renames it into place (`ReplaceFileW` on Windows). Symlinks are resolved first, so the link survives.
- `getFileAsBytes` keeps reading until EOF, so `/proc`/`/sys` pseudo-files (which report size 0) and pipes are no longer truncated.
- `pipe://name` maps to a `/tmp` FIFO or `\\.\pipe\LOCAL\name`. Pipes support non-blocking reads, and writes are SIGPIPE-safe.
- Windows paths: long-path `\\?\` prefixes, reserved device names (CON, NUL, COM1…) rejected, UTF-16 conversion.

**Folders** (`DirAccess.h`): the unix and Windows code is merged into one class. It covers list_dir with hidden-file filtering, recursive make_dir, copy with chmod, rename, remove, space left, drive list, symlinks, case-sensitivity probe and filesystem type.

**OS** (`OS.h`)
- `execute`, `executeWithPipe`, `createProcess`, `kill`, `isProcessRunning` and `getProcessExitCode` work on POSIX and Win32. Fixes over Godot:
  - **POSIX:**
    - argv is built *before* `fork`, so the child runs only async-signal-safe calls.
    - All pipes are `O_CLOEXEC`, so a background child can no longer keep the parent's capture pipe open.
    - A status pipe reports an `exec` failure as `FILE_NOT_FOUND` (Godot silently returns OK with exit code 127).
    - A death by signal is reported as `128+sig`.
  - **Win32:**
    - `STARTUPINFOEX` plus `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`, so only the intended handles are inherited.
    - Arguments are quoted with the full `CommandLineToArgvW` backslash rules.
    - Non-UTF-8 output falls back to Latin-1 instead of being dropped.
- Environment: has/get/set/unset with name validation. Path expansion: `~`, `$VAR` and `%VAR%`.
- Also covered: cwd, executable path, temp path (honours `TMPDIR`), pid, std-handle type, user name.
- Locale: follows the POSIX `LC_ALL` > `LC_MESSAGES` > `LANG` precedence, with `C`/`POSIX` mapped to `en`. The `LANGUAGE` list feeds `getPreferredLocales`.
- Time:
  - `getUnixTimeFromDateTimeString` validates dates (Feb 30 is rejected) and accepts `Z`, `±HH:MM`/`±HHMM` and fractional seconds.
  - Time-zone bias is correct for negative offsets with minutes: Godot computes -150 for `-0330`; FM gets -210.
- System info:
  - `/etc/os-release` lookups match the exact key. Godot's `contains()` returned `PRETTY_NAME` for `NAME`.
  - `/proc/cpuinfo` falls back to `Hardware` on ARM.
  - Memory uses `MemAvailable`.
  - On Windows, processor and BIOS model come from the registry and the version from `RtlGetVersion`.

**Threads** (`Thread.h`)
- Kept from Godot: the id counter (main thread = 1), a thread_local caller id, make/release main thread, no restart, no self-join, and a destructor that detaches with a warning.
- Platform hooks (init/wrapper/term) run around the callback.
- `setName` uses pthread/BSD/NetBSD/macOS calls or `SetThreadDescription`. Linux names are truncated to 15 bytes on a UTF-8 boundary; Godot fails with ERANGE instead.
- Improvements over Godot:
  - `setPriority` is implemented (Godot declares it but neither driver implements it).
  - Foreign threads get unique ids.
  - Exceptions escaping a callback are contained.
  - TSan found a race in an intermediate version (the id was published after the thread started), and it is fixed with Godot's order.

**Network** (`NetSocket.h`, `IP.h`, `IPAddress.h`, `SyslogLogger.h`)

Every file's header comment lists what is kept 1:1 and what is fixed. In short:

- `NetSocket` puts Godot's API and error codes (`net_socket_unix`, `net_socket_winsock`) into one class. It covers TCP, UDP and Unix-domain sockets, and `TYPE_ANY` opens a dual-stack socket that falls back to IPv4. Fixes over Godot:
  - **EINTR:** I/O calls retry, poll retries with the remaining timeout, and connect reports `ERR_BUSY`. Godot turned signals such as SIGCHLD into `FAILED`.
  - **poll:** `POLLNVAL` counts as an error. Godot reported a closed descriptor as ready.
  - **Close-on-exec:** set atomically with `SOCK_CLOEXEC`/`accept4`, also on accepted Unix sockets. `setCloseOnExecEnabled(false)` really clears it.
  - **Unix bind:**
    - The path is marked for unlink only after bind succeeds; Godot could delete another process's socket.
    - A live socket at the path returns `ERR_ALREADY_IN_USE`.
    - Symlinks and non-socket files return `ERR_ALREADY_EXISTS`.
    - The full `sun_path` length is usable.
  - **Windows:** `SIO_UDP_CONNRESET`/`NETRESET` go through `WSAIoctl`, and a UDP `WSAECONNRESET` returns `ERR_BUSY`.
  - **Multicast:** an empty interface name lets the OS choose.
- `IP` provides Godot's resolver queue (256 slots, cache, `clear_cache`) and local interfaces (`getifaddrs` / `GetAdaptersAddresses`) behind a pluggable backend. Fixes over Godot:
  - A per-slot generation counter prevents an erased-and-reused slot from receiving a stale answer (ABA).
  - The backend is destroyed only after the thread has been joined. Godot destroyed the platform class while its thread could still call into it.
  - Hostnames containing NUL or longer than 253 bytes are rejected.
  - Single-threaded WASI resolves inline.
- `IPAddress` keeps Godot's semantics: 16 bytes, IPv4 stored mapped, and `"*"` as the wildcard. Fuzzing 200k strings against glibc `inet_pton`/`inet_ntop` found three parser bugs that Godot also has, and all three are fixed:
  - Godot accepts `1:2:3:4:5:6:7::8`, where `::` stands for zero groups.
  - Godot accepts `0:0:0:0:0:ffff::1.2.3.4`.
  - Godot rewrites `0:0:0:0:ffff::1.2.3.4` to `::ffff:1.2.3.4`.
  - `toRFC5952String` adds the compressed form.
- `SyslogLogger` (`syslog_logger`) is a `LogSink` with Godot's priorities and error format. Messages always go through `syslog("%s", …)`, null fields become empty strings, and an injectable writer allows tests and non-POSIX builds.

## Verification

- `tests/net_socket_test.cpp`: 325 checks, clean under ASan+UBSan and TSan. They cover:
  - TCP and UDP over IPv4, IPv6 and dual-stack, multicast on `lo`, and Unix sockets.
  - EINTR via `setitimer`, SIGPIPE, CLOEXEC, and the resolver with a fake backend, including destroying it during a lookup.
  - The IPAddress fuzzing above.
- Cross-builds: Windows (zig/mingw, linked), macOS (aarch64, compiled) and wasm32-wasi (linked and run under Node's WASI).
- `godot_core3`: 68 checks (the IPAddress wildcard test was updated).

- `tests/drivers_test.cpp`: 203 checks, run under ASan+UBSan and under TSan.
- `tests/drivers_os_test.cpp`: 277 checks covering files, folders, pipes, OS processes/env/locale/time/system info and threads. It is clean under ASan+UBSan and TSan, and the Windows build compiles and links with zig/mingw (`-lws2_32 -ladvapi32`). The existing `godot_core*` suites keep their baselines (core 129, core2 95, core4 57, core8 66).
- Cross-check with independent tools: 208 PNGs written by pypng cover every
  colour type × bit depth × tRNS × interlace × 4 sizes. FM decodes all of them
  to the pixels expected from libpng's rules, and Pillow and CPython `zlib`
  decode every FM-encoded output identically.
