# Agamemnon Homebrew Tap

A custom WIP Homebrew tap providing formulas and casks for Linux and macOS applications, with a focus on vendor tools, privacy-focused browsers, modern terminal emulators, and development tools. Features automated CI/CD workflows for bottle building and version updates.

## Installation

To add this tap to your Homebrew installation:

```bash
brew tap agammemnon/homebrew-tap
```

## Available Packages

### Formulas

Formulas are built from source and support pre-compiled bottles for faster installation.

- **asusctl** - Control daemon and CLI tools for interacting with ASUS ROG laptops
  ```bash
  brew install agammemnon/tap/asusctl
  ```
  *Includes RGB lighting control, fan profiles, and power management for ASUS ROG devices*

- **foundry** - CLI development tool for building IDE-like environments (GNOME project)
  ```bash
  brew install agammemnon/tap/foundry
  ```
  *Command-line interface for project management and development workflows*

### Casks

Casks provide pre-built GUI applications with desktop integration.

#### Browsers

- **google-chrome-linux** - Google Chrome web browser
  ```bash
  brew install --cask agammemnon/tap/google-chrome-linux
  ```

- **zen-browser-linux** - Privacy-focused web browser based on Firefox
  ```bash
  brew install --cask agammemnon/tap/zen-browser-linux
  ```

- **helium-browser-linux** - Open-source browser based on ungoogled-chromium
  ```bash
  brew install --cask agammemnon/tap/helium-browser-linux
  ```

#### Development Tools

- **ghostty-linux** - Fast, feature-rich, and native terminal emulator
  ```bash
  brew install --cask agammemnon/tap/ghostty-linux
  ```

- **zed-linux** - High-performance, multiplayer code editor
  ```bash
  brew install --cask agammemnon/tap/zed-linux
  ```

- **godot-linux** - Multi-platform 2D and 3D game engine with a feature-rich editor
  ```bash
  brew install --cask agammemnon/tap/godot-linux
  ```

#### Video Editing

**davinci-resolve-linux** installs DaVinci Resolve Free on x86-64 Linux. On
Bluefin Dakota, launch **DaVinci Resolve** from GNOME and drag supported
H.264 or HEVC MP4s into the Media Pool, including files added after startup.
On Deliver choose **MP4 - H.264 + AAC** or **MP4 - H.265 + AAC** and queue
a single clip. The launcher handles FFmpeg and GNOME window controls.
Compatible NVIDIA GPUs use NVDEC for imports and NVENC for final encoding.
The same presets work with automatic CPU fallback. On standard x86-64 Linux
Homebrew installations, the codecs, native helpers and compatibility library
all install from bottles. No local compiler is needed.
Allow temporary space for a full APV render alongside the final MP4.

On an uncached download, the cask sends a [generic registration profile](lib/resolve_download_strategy.rb)
to Blackmagic Design. Review the [requirements and limitations](lib/resolve-linux/README.md)
before installing. On Homebrew versions with tap trust enabled, the first
four commands grant trust just to the packages used here.

```bash
brew trust --cask agammemnon/tap/davinci-resolve-linux
brew trust --formula agammemnon/tap/libxcrypt-compat
brew trust --formula agammemnon/tap/resolve-ffmpeg
brew trust --formula agammemnon/tap/resolve-helpers
brew install --cask agammemnon/tap/davinci-resolve-linux
```

#### AI Assistants

- **chatgpt-linux** - OpenAI's official ChatGPT desktop app
  ```bash
  brew install --cask agammemnon/tap/chatgpt-linux
  ```

- **claude-desktop-linux** - Anthropic's official Claude AI desktop app
  ```bash
  brew install --cask agammemnon/tap/claude-desktop-linux
  ```

#### macOS Apps

- **peekcal** - Menu bar view of a shared Google Calendar work week (Apple silicon)
  ```bash
  brew install --cask agammemnon/tap/peekcal
  ```

## Features

- **Automated Bottle Building**: Formulas are automatically built and bottled via GitHub Actions for faster installation
- **Version Updates**: Automated workflows check for new releases and update casks
- **Desktop Integration**: Linux GUI applications include proper `.desktop` files and icons
- **systemd Support**: Services for system-level tools like asusctl

## Usage Tips

### Building from Source

If you prefer to build formulas from source instead of using bottles:

```bash
brew install --build-from-source agammemnon/tap/<formula-name>
```

### Desktop Integration

Casks automatically install desktop files to `~/.local/share/applications/` and icons to `~/.local/share/icons/`. Applications should appear in your application launcher after installation.

### Post-Install Configuration

Some packages require additional setup:

- **asusctl**: Requires systemd service installation (see post-install instructions)
- **foundry**: Requires GSettings schema compilation (see post-install instructions)

Run `brew info <package-name>` to view detailed post-install instructions.

## Requirements

- Homebrew on Linux, or macOS 13 or newer for PeekCal
- Apple silicon (for PeekCal)
- systemd (for asusctl)
- Some packages may require additional system dependencies (automatically installed via Homebrew)

## Troubleshooting

### Zen Opens Onboarding After an Upgrade

Zen normally chooses a default profile based on its installation directory. Homebrew's
versioned Caskroom paths can therefore make an upgrade look like a new installation.
The cask's `zen` launcher sets `MOZ_LEGACY_PROFILES=1` for Zen only, using a shared
default profile across upgrades for both terminal and desktop launches.

If you already have multiple profiles, switching to this launcher may initially select
a different default. After installing the updated cask:

1. Quit Zen completely and back up your Zen profile directory (normally `~/.config/zen`).
2. Run `zen -P` to open the profile manager.
3. Select your original profile, enable **Use the selected profile without asking at startup**,
   and start Zen. Profile names vary; do not assume the newest profile contains your data.
4. Verify your history and bookmarks, then quit and reopen Zen normally to confirm the selection persists.

The cask does not migrate or delete profiles when installing this launcher. Keep your
other profiles until you have verified recovery. Explicit `-P` and `--profile` arguments
remain available. This setting also shares the legacy default with other Zen installations
using the same profile directory; it does not disable downgrade protection.

A launcher-only cask change does not bump Zen's upstream version. To apply it without
waiting for the next version upgrade, reinstall the cask once the fix is available:

```bash
brew reinstall --cask agammemnon/tap/zen-browser-linux
```

### Zen Cannot Connect to the 1Password Desktop App

1Password checks browser ownership on Linux. A user-owned Zen executable can fail
with `BrowserProcessVerification(BinaryPermissions)`, even when `zen` is already
in `/etc/1password/custom_allowed_browsers`.

The cask makes Zen's application directory and its contents root-owned on every
install and upgrade. It restores user ownership before removal so Homebrew can
clean up the old version. This does not change your profile or the Linuxbrew prefix.
Installation, upgrades and removal may prompt for sudo. Use Homebrew to update Zen,
not the browser's built-in updater.

To apply this cask change without waiting for a new Zen version, quit Zen and run:

```bash
brew reinstall --cask agammemnon/tap/zen-browser-linux
```

If needed, follow [1Password's additional-browser instructions](https://support.1password.com/additional-browsers/)
to add `zen` to `/etc/1password/custom_allowed_browsers`, then fully restart both apps.
The cask deliberately leaves this trust decision and the existing allowlist unchanged.

### GSettings Schema Errors

If you encounter GSettings-related errors with foundry, ensure you've compiled the schemas:

```bash
glib-compile-schemas $(brew --prefix foundry)/share/glib-2.0/schemas
export GSETTINGS_SCHEMA_DIR=$(brew --prefix foundry)/share/glib-2.0/schemas:$GSETTINGS_SCHEMA_DIR
```

### systemd Service Issues

For asusctl, verify services are running:

```bash
sudo systemctl status asusd.service
systemctl --user status asusd-user.service
```

### Desktop Files Not Appearing

If installed applications don't appear in your launcher, try updating the desktop database:

```bash
update-desktop-database ~/.local/share/applications/
```

## Documentation

Detailed technical documentation is available in the `docs/` directory:

- `foundry-homebrew-debugging.md` - Debugging notes for foundry formula

## Contributing

This tap uses automated workflows for testing and publishing:

- **Bottle Building**: Triggered via GitHub Actions for formulas
- **Version Updates**: Automated checks for new cask releases
- **Testing**: CI runs tests on all formulas

Pull requests are welcome for:
- New formulas or casks
- Version updates
- Bug fixes
- Documentation improvements

Please ensure formulas/casks follow Homebrew conventions and test locally before submitting.

## License

Individual packages maintain their own licenses:
- **asusctl**: MPL-2.0
- **foundry**: LGPL-2.1-or-later
- **Browsers and GUI apps**: See respective upstream projects

See individual formula/cask files for complete license information.
