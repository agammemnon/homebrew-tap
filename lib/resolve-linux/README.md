# DaVinci Resolve Free on Linux

This community cask targets x86-64 Bluefin Dakota with GNOME and XWayland.
It installs one **DaVinci Resolve** desktop entry and the `davinci-resolve`
command. Both use the same launcher.

## Install

Allow about 18 GiB of free space for the archive, extraction and application,
plus space for any missing dependencies and your projects. You need a GPU
and driver supported by Resolve, X11 or XWayland and Python 3 at
`/usr/bin/python3`. Use the default Linux Homebrew prefix
`/home/linuxbrew/.linuxbrew` to install the prebuilt packages without a compiler.
Live import needs a readable and writable `/dev/fuse`, unprivileged user
and mount namespaces, and `/usr/bin/{bwrap,unshare,umount}`. These host
tools were present on the Dakota test system. Homebrew supplies the FFmpeg,
libfuse and X11 runtime libraries. No OpenFX setup is required.

The [download strategy](../resolve_download_strategy.rb) looks up the exact
Linux Free release. On a cache miss it sends a generic registration to
Blackmagic Design, including a reserved example address and fictional phone
number. Blackmagic can see your IP address and can decline the request.
No personal contact information is read from the machine. Homebrew checks
the archive against its pinned SHA-256. The tap contains no Blackmagic
installer, Studio key or GPU driver. Review the vendor license in
`resolve/docs/License.html` under the installed cask version.

```sh
brew tap agammemnon/tap
brew trust --cask agammemnon/tap/davinci-resolve-linux
brew trust --formula agammemnon/tap/libxcrypt-compat
brew trust --formula agammemnon/tap/resolve-ffmpeg
brew trust --formula agammemnon/tap/resolve-helpers
brew install --cask agammemnon/tap/davinci-resolve-linux
```

Skip the trust commands if your Homebrew version does not use tap trust.
For an existing 21.2.2 installation, update the tap and use
`brew reinstall --cask agammemnon/tap/davinci-resolve-linux` to refresh the helpers.
The cask extracts the editor into the Caskroom. It links the MP4 reader,
Deliver adapter and window controls from `resolve-helpers` and uses a private
`libcrypt.so.1` from `libxcrypt-compat`. Launch normally and complete Blackmagic's first-run setup. USB
panels and DeckLink drivers require separate setup.

## Edit original MP4s

Drag a completed local file into the Media Pool at any time. This includes
files copied after startup and locally mounted drives visible to the session.
Keep the originals in place. If a previous import was audio-only, verify a
new import in a separate bin before replacing timeline clips.

The reader supports a single progressive, square-pixel, constant-frame-rate
SDR H.264 or HEVC track in an MP4 container, with limited-range 8- or 10-bit
4:2:0 or 4:2:2 video. Audio can be absent or a single mono/stereo AAC track.
Variable frame rates, HDR, rotation, extra tracks, nonzero track starts and
other layouts can fall outside this subset. Rejected files pass through to
Resolve. Remote URLs and in-progress downloads are outside this workflow.

This is an unofficial FFmpeg integration for Resolve Free. It does not
unlock Studio features. A process-local `LD_PRELOAD` adapter checks read-only
MP4 opens against a private, read-only FUSE mount. It checks the executable's
identity and restores the loader environment for child processes. A separate
reader decodes on demand and presents a seekable QuickTime stream as v210
10-bit 4:2:2 video and optional 24-bit linear PCM. The original file stays
unchanged. No converted movie, folder scan or background service is needed.

The shared frame cache targets 640 MiB of system memory in addition
to decoder buffers, per-clip audio and operating system caches. Resolve may
create its own render and waveform caches. Long GOPs, multicam and large
frames can be expensive. **Copy and archive your originals outside Resolve.**
Media management inside the app can copy the much larger virtual stream.
Avoid rendering over a source path. Reopen these projects with the integrated
launcher or clips may appear offline or audio-only.

The X11 helper requests normal window frames for this instance's Project
Manager and main editor and restores them if cleared. It intentionally
overrides borderless full screen on the editor. GNOME controls the buttons.
It changes no global settings. Other window managers and translated window
titles may behave differently.

## Automatic NVIDIA acceleration

The [private FFmpeg build](../../Formula/resolve-ffmpeg.rb) includes NVDEC
and NVENC. Homebrew downloads a prebuilt bottle on x86-64 Linux with the
standard `/home/linuxbrew/.linuxbrew` prefix. The same bottle works with
or without an NVIDIA driver. The default FFmpeg on PATH stays untouched. No CUDA
toolkit, project change or new menu option is needed.

The reader tries NVDEC for H.264 8-bit and HEVC 8/10-bit 4:2:0. It copies
decoded frames into system memory for v210 packing and cache reuse. 4:2:2,
10-bit H.264 and clips over the concurrent GPU allocation budget use CPU
decoding. If the driver fails, the reader reopens the same input and retries
the requested frame in software. AAC and PCM conversion run on the CPU.

Deliver tries NVENC independently for each final MP4. A missing driver, busy
encoder, unsupported format, failed encode or failed output check triggers
a software retry from the retained intermediate. A retry can take longer.
Resolve itself still needs a supported GPU for rendering.

To verify the selected decoder for a compatible file, run
`DAKOTA_TRACE=1 davinci-resolve --check "/path/to/clip.mp4"`. To trace
completed encoder choices, launch with `DAKOTA_TRACE=1 davinci-resolve`
and check the terminal for `Verified h264_nvenc`, `Verified hevc_nvenc`,
`Verified libx264` or `Verified libx265`. To test the integrated software
path, close Resolve and start `DAKOTA_RESOLVE_CPU=1 davinci-resolve`.

## Export an MP4 from Deliver

1. In the default local project library, open **Deliver** and select
   **MP4 - H.264 + AAC** or **MP4 - H.265 + AAC** from the preset menu.
2. Set the filename and location. Keep **Single clip** and the preset's
   video and audio settings. If the header changes to **Custom Export**,
   select the preset again before queuing.
3. Choose **Add to Render Queue**, then **Render All**. Wait for completion
   and check the MP4 in the selected folder. The last step can take time
   while the progress bar appears full.

The two SDR presets follow timeline size and frame rate. H.264 uses 8-bit
4:2:0 (NVENC CQ 17 or x264 CRF 17). HEVC uses 10-bit 4:2:0 (NVENC CQ 19 or
x265 CRF 19, hvc1). File sizes and quality can differ across encoders. Both
encode the stereo mix as AAC at a target of 256 kb/s and optimize the MP4
for progressive download. Use even dimensions. Test a short section first.

Resolve's own codec controls still show the intermediate APV/FLAC settings.
Allow space for the full intermediate **and** the final MP4 in the output
directory. For tagged jobs, the launcher redirects the render into a private
temporary file there. When the render thread closes the file, FFmpeg encodes
the MP4. The launcher checks the frame count, codecs, dimensions, frame rate
and audio before publishing it. No separate converter, folder watcher or
manual file swap is required. Resolve's **Replace** prompt still applies.
Choose a fresh name to protect an existing file. If a file appears during
encoding the helper uses a numbered suffix. Check desktop notifications or
terminal output for errors. An abrupt shutdown may leave hidden
`.resolve-*` files in the export directory.

This depends on the local library's render job XML in Resolve Free 21.2.2
for Linux. The launcher temporarily adds missing presets to that library
and removes its entries on normal exit. Existing presets of the same name
are left alone. Avoid those names for personal presets. Other libraries,
individual clips, custom codec settings and Quick Export are outside this
workflow. Recheck jobs on version changes and use the integrated launcher
to render queued jobs.

## Check or bypass the integration

```sh
davinci-resolve --check "/path/to/clip.mp4"
davinci-resolve --stock
```

The first command probes files without opening the editor. Look for `v210`
and, for AAC audio, `pcm_s24be`. Seeing the input codec means the file passed
through. If the view cannot start, the desktop launcher falls back to normal
Resolve with Deliver and window helpers. Run from a terminal to see errors.
The `--stock` option bypasses all helpers. Close Resolve before switching modes.

Update with `brew upgrade --cask agammemnon/tap/davinci-resolve-linux`.
Update the native helpers with `brew upgrade agammemnon/tap/resolve-helpers`
and restart Resolve. The launcher follows Homebrew's current helper links.
Uninstall with `brew uninstall --cask agammemnon/tap/davinci-resolve-linux`.
Projects and preferences remain in the user profile.

## Maintainer checks

Run from the tap root. Running the source test without arguments requires
a C and C++20 toolchain and Linux headers. The installed launcher check
and formula tests work without a compiler. The shell test creates small synthetic files,
checks supported formats, pass-through and source checksums, and exercises
the launcher, job filters, preset lifecycle and encoders. Supplying the installed executable tests
its reader without starting the GUI. No Blackmagic download is needed for
the source and registration tests.

```sh
brew ruby test/resolve_download_strategy.rb
bash test/resolve_linux.sh
bash test/resolve_linux.sh "$(brew --prefix)/bin/davinci-resolve"
brew test agammemnon/tap/libxcrypt-compat
brew test agammemnon/tap/resolve-ffmpeg
brew test agammemnon/tap/resolve-helpers
```

On an NVIDIA test host, run
`EXPECT_DECODER=nvdec EXPECT_NVENC=1 bash test/resolve_linux.sh`
to require both hardware paths. The test compares packed frames and seeks
with software output and exercises forced CPU mode too.

For a release, also launch via the desktop entry in an isolated profile.
Drop a new H.264/AAC clip and an HEVC clip from a late-mounted drive into
the Media Pool, check the video and audio on a timeline, switch between
Cut and Edit, and verify window controls. Queue both Deliver presets and
check each MP4 with ffprobe, including frame count, audio and video. Check
that Custom Export still works and a cancelled job leaves no finished MP4.
After uninstall, check the desktop
entry, icon and command are gone and the project library remains.

## Maintaining the Linux bottles

Update the formulas in a branch of this tap. Use a new version or revision
for each change to the native build. The required `test-bot` check publishes
versioned GitHub releases with sources, then commits all bottle checksums
together using the bump workflow's `PAT_TOKEN`. The follow-up run verifies
public downloads and installation receipts for the three tap formulas
and Homebrew's FFmpeg. No `pr-pull` label is needed. Bring changes from
forks onto an in-repository branch for publishing.

For native helper changes, push the source commit first. Pin its full SHA
and archive checksum in `Formula/resolve-helpers.rb` and bump the helper
version in a second commit. CI checks the pin against the native sources.
The reader links FFmpeg statically, so a private FFmpeg update also triggers
a helper revision and rebuild. Changes to the launcher, presets or the
Resolve cask alone reuse the existing bottles.
