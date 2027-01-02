cask "chatgpt-linux" do
  arch arm: "aarch64", intel: "x86_64"
  deb_arch = on_arch_conditional arm: "arm64", intel: "amd64"
  os linux: "linux"

  version "26.1218.151242"
  sha256 arm64_linux:  "0e603cc7a28d60127b40b99e4d8600299c5ccce13d3460d20bf294423f95803f",
         x86_64_linux: "356718c900fba35578044343600238254cd026606ba0e39cf4ad8c56edb2b2ff"

  # OpenAI publishes no tarball or AppImage, only distro packages. Its Arch
  # package is a plain zstd tarball holding the same files as the RPM and deb,
  # so Homebrew unpacks it natively without rpm2cpio, cpio or dpkg.
  url "https://persistent.oaistatic.com/codex-app-prod/linux/arch/#{version}/#{arch}/chatgpt-bin-#{version}-1-#{arch}.pkg.tar.zst"
  name "ChatGPT"
  desc "OpenAI's official ChatGPT desktop app"
  homepage "https://chatgpt.com/"

  # The apt index is the plain-text update feed apt itself polls. The Arch
  # channel's own index is a gzipped pacman database that livecheck cannot
  # read, and OpenAI publishes every Linux channel in the same release job.
  livecheck do
    url "https://persistent.oaistatic.com/codex-app-prod/linux/deb/dists/stable/main/binary-#{deb_arch}/Packages"
    regex(/^Version:\s*(\d+(?:\.\d+)+)$/i)
  end

  depends_on :linux

  binary "usr/lib/chatgpt/codex-launcher", target: "chatgpt"
  artifact "chatgpt.desktop",
           target: "#{Dir.home}/.local/share/applications/chatgpt.desktop"
  # Installed straight into ~/.local/share/icons, as delta-linux does, so the
  # launcher icon does not depend on a fresh hicolor icon-theme.cache.
  artifact "usr/share/pixmaps/chatgpt.png",
           target: "#{Dir.home}/.local/share/icons/chatgpt.png"

  preflight_steps do
    mkdir_p ".local/share/applications", base: :home
    mkdir_p ".local/share/icons", base: :home

    # Edit in staging, keeping the arguments after the binary (`%U`) intact.
    run "/bin/sed", args:        ["-e", "s|^Exec=[^ ]*|Exec={{HOMEBREW_PREFIX}}/bin/chatgpt|",
                                  "{{staged_path}}/usr/share/applications/chatgpt.desktop"],
                    stdout_path: "chatgpt.desktop"
  end

  uninstall_postflight_steps do
    remove ".local/share/applications/chatgpt.desktop", base: :home
    remove ".local/share/icons/chatgpt.png", base: :home
  end

  zap trash: [
        "~/.cache/ChatGPT",
        "~/.cache/Codex",
        "~/.config/ChatGPT",
        "~/.config/Codex",
        "~/.local/share/ChatGPT",
        "~/.local/share/Codex",
      ],
      rmdir: "~/.codex"
end
