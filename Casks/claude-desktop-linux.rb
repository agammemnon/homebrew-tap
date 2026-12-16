cask "claude-desktop-linux" do
  arch arm: "arm64", intel: "amd64"
  os linux: "linux"

  version "19.28495.1"
  sha256 arm64_linux:  "a86f623df99609d518b9bb9faa5b306c3af6e7f6aaf6708650a7d3ce5b52224b",
         x86_64_linux: "ee0369ee509df6869a6181ea3cf25d0815a8fb802899ab5951b262e468f5b011"

  # Anthropic publishes Claude Desktop for Linux only as a deb in its apt
  # repository: there is no tarball, AppImage or RPM to use instead.
  url "https://downloads.claude.ai/claude-desktop/apt/stable/pool/main/c/claude-desktop/claude-desktop_#{version}_#{arch}.deb"
  name "Claude"
  desc "Anthropic's official Claude AI desktop app"
  homepage "https://claude.com/download"

  livecheck do
    url "https://downloads.claude.ai/claude-desktop/apt/stable/dists/stable/main/binary-#{arch}/Packages"
    regex(/^Version:\s*(\d+(?:\.\d+)+)$/i)
  end

  depends_on formula: "libarchive"
  depends_on :linux

  binary "usr/bin/claude-desktop"
  artifact "com.anthropic.Claude.desktop",
           target: "#{Dir.home}/.local/share/applications/com.anthropic.Claude.desktop"
  # Installed straight into ~/.local/share/icons, as delta-linux does, so the
  # launcher icon does not depend on a fresh hicolor icon-theme.cache.
  artifact "usr/share/icons/hicolor/256x256/apps/claude-desktop.png",
           target: "#{Dir.home}/.local/share/icons/claude-desktop.png"

  preflight_steps do
    # A deb is an ar archive wrapping the payload tarball. bsdtar reads both
    # layers, so libarchive alone replaces dpkg and its dependency tree.
    run "{{HOMEBREW_PREFIX}}/opt/libarchive/bin/bsdtar",
        args: ["-xf", "{{staged_path}}/claude-desktop_{{version}}_{{arch}}.deb",
               "-C", "{{staged_path}}", "data.tar.*"]
    move "data.tar.*", "data.tar", source_glob: true
    run "{{HOMEBREW_PREFIX}}/opt/libarchive/bin/bsdtar",
        args: ["-xf", "{{staged_path}}/data.tar", "-C", "{{staged_path}}"]
    remove ["claude-desktop_{{version}}_{{arch}}.deb", "data.tar"]

    mkdir_p ".local/share/applications", base: :home
    mkdir_p ".local/share/icons", base: :home

    # Edit in staging. Matching only the binary name keeps the arguments of the
    # main entry (`%U`) and of the New Chat and New Code desktop actions.
    run "/bin/sed", args:        ["-e", "s|^Exec=claude-desktop|Exec={{HOMEBREW_PREFIX}}/bin/claude-desktop|",
                                  "{{staged_path}}/usr/share/applications/com.anthropic.Claude.desktop"],
                    stdout_path: "com.anthropic.Claude.desktop"
  end

  uninstall_postflight_steps do
    remove ".local/share/applications/com.anthropic.Claude.desktop", base: :home
    remove ".local/share/icons/claude-desktop.png", base: :home
  end

  zap trash: [
    "~/.cache/Claude",
    "~/.config/Claude",
    "~/.local/share/Claude",
  ]
end
