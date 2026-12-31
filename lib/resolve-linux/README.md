# DaVinci Resolve Free on Linux

This community cask targets x86-64 Bluefin Dakota with GNOME and XWayland.
It installs one **DaVinci Resolve** desktop entry and the `davinci-resolve`
command. Both use the same launcher.

## Install

Allow about 18 GiB of free space for the archive, extraction and application,
plus space for any missing dependencies and your projects. You need a GPU
and driver supported by Resolve, X11 or XWayland, Python 3 at
`/usr/bin/python3`, and a host C and C++20 toolchain with Linux headers.
Live import needs a readable and writable `/dev/fuse`, unprivileged user
and mount namespaces, and `/usr/bin/{bwrap,unshare,umount}`. These host
tools were present on the Dakota test system. Homebrew supplies the FFmpeg,
libfuse and X11 development files. No OpenFX setup is required.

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
brew install --cask agammemnon/tap/davinci-resolve-linux
```

Skip the two trust commands if your Homebrew version does not use tap trust.
The cask extracts the editor into the Caskroom, builds the reader and frame
helper from this directory, and uses a private `libcrypt.so.1` compatibility
library. Launch normally and complete Blackmagic's first-run setup. USB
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

This is an unofficial FFmpeg import path. It does not unlock Studio features
or add H.264/HEVC export. A process-local `LD_PRELOAD` adapter checks read-only
MP4 opens against a private, read-only FUSE mount. It checks the executable's
identity and restores the loader environment for child processes. A separate
reader decodes on demand and presents a seekable QuickTime stream as v210
10-bit 4:2:2 video and optional 24-bit linear PCM. The original file stays
unchanged. No converted movie, folder scan or background service is needed.

Decoding uses the CPU. The shared frame cache targets 640 MiB in addition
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

## Check or bypass the integration

```sh
davinci-resolve --check "/path/to/clip.mp4"
davinci-resolve --stock
```

The first command probes files without opening the editor. Look for `v210`
and, for AAC audio, `pcm_s24be`. Seeing the input codec means the file passed
through. If the view cannot start, the desktop launcher falls back to normal
Resolve with the window helper. Run from a terminal to see errors. The
`--stock` option bypasses both helpers. Close Resolve before switching modes.

Update with `brew upgrade --cask agammemnon/tap/davinci-resolve-linux`.
If a library upgrade changes its ABI, rebuild the helpers with
`brew reinstall --cask agammemnon/tap/davinci-resolve-linux`.
Uninstall with `brew uninstall --cask agammemnon/tap/davinci-resolve-linux`.
Projects and preferences remain in the user profile.

## Maintainer checks

Run from the tap root. The shell test creates small synthetic files,
checks supported formats, pass-through and source checksums, and exercises
the launcher with a stub editor. Supplying the installed executable tests
its reader without starting the GUI. No Blackmagic download is needed for
the source and registration tests.

```sh
brew ruby test/resolve_download_strategy.rb
bash test/resolve_linux.sh
bash test/resolve_linux.sh "$(brew --prefix)/bin/davinci-resolve"
brew test agammemnon/tap/libxcrypt-compat
```

For a release, also launch via the desktop entry in an isolated profile.
Drop a new H.264/AAC clip and an HEVC clip from a late-mounted drive into
the Media Pool, check the video and audio on a timeline, switch between
Cut and Edit, and verify window controls. After uninstall, check the desktop
entry, icon and command are gone and the project library remains.
