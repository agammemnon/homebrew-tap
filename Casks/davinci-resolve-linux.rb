require_relative "../lib/resolve_download_strategy"

cask "davinci-resolve-linux" do
  version "21.2.2"
  sha256 "fa3bdde4164bffaa8831522fc08fd988d61ed3a451d576a277053c6d1a923c65"

  url "https://www.blackmagicdesign.com/api/support/us/downloads.json#DaVinci_Resolve_#{version}_Linux.zip",
      using: ResolveDownloadStrategy
  name "DaVinci Resolve"
  desc "Video editor with color grading, visual effects and audio post-production"
  homepage "https://www.blackmagicdesign.com/products/davinciresolve"

  livecheck do
    url "https://www.blackmagicdesign.com/api/support/us/downloads.json"
    strategy :json do |json|
      json.fetch("downloads").flat_map do |release|
        Array(release.dig("urls", "Linux")).filter_map do |file|
          next if file["product"] != "davinci-resolve"

          file["downloadTitle"][/^DaVinci Resolve (\d+(?:\.\d+)+)(?: Update)?$/, 1]
        end
      end
    end
  end

  depends_on arch: :x86_64
  depends_on formula: "agammemnon/tap/libxcrypt-compat"
  depends_on formula: "agammemnon/tap/resolve-ffmpeg"
  depends_on formula: "ffmpeg"
  depends_on formula: "agammemnon/tap/resolve-helpers"
  depends_on formula: "mesa-glu"
  depends_on formula: "squashfs"
  depends_on :linux

  binary "support/davinci-resolve"
  artifact "com.blackmagicdesign.resolve.desktop",
           target: "#{Dir.home}/.local/share/applications/com.blackmagicdesign.resolve.desktop"
  artifact "davinci-resolve-linux.png", target: "#{Dir.home}/.local/share/icons/davinci-resolve-linux.png"

  preflight_steps do
    run "/bin/sh", args: ["-eu", "-c", <<~'SH'], chdir: "{{staged_path}}"
      prefix="{{HOMEBREW_PREFIX}}"
      src=$("$prefix/bin/brew" --repository agammemnon/tap)/lib/resolve-linux
      test -x /usr/bin/python3
      mkdir -p support
      install -m 0755 "$src/davinci-resolve" support/
      install -m 0644 "$src/deliver.py" "$src/deliver.xml" support/
      for helper in view mp4-path.so titlebar; do
        target="$prefix/opt/resolve-helpers/libexec/$helper"
        test -r "$target"
        ln -sfn "$target" "support/$helper"
      done
      ln -sfn "$prefix/opt/ffmpeg/bin/ffmpeg" support/ffmpeg
      ln -sfn "$prefix/opt/ffmpeg/bin/ffprobe" support/ffprobe
      ln -sfn "$prefix/opt/resolve-ffmpeg/libexec/bin/ffmpeg" support/ffmpeg-nv
    SH

    unless_path_exists "resolve/bin/resolve" do
      # Resolve ships a Type 2 AppImage installer inside the ZIP. The filesystem
      # follows the ELF64 section table. Read the offset without executing the
      # installer or mounting anything. Keep GLib in sync with the host's GTK.
      run "/bin/sh", args: ["-eu", "-c", <<~'SH'], chdir: "{{staged_path}}"
        run=DaVinci_Resolve_{{version}}_Linux.run
        table=$(od -An -j40 -N8 -tu8 "$run")
        set -- $(od -An -j58 -N4 -tu2 "$run")
        offset=$((table + $1 * $2))
        "{{HOMEBREW_PREFIX}}/opt/squashfs/bin/unsquashfs" -quiet -no-progress -no-xattrs \
          -offset "$offset" -d resolve -excludes "$run" \
          'libs/libglib-2.0.so*' 'libs/libgio-2.0.so*' 'libs/libgmodule-2.0.so*' 'libs/libgobject-2.0.so*'
        test -x resolve/bin/resolve
        mkdir -p resolve/.license resolve/easyDCP resolve/configs resolve/logs
      SH
      remove "DaVinci_Resolve_{{version}}_Linux.run"
    end

    mkdir_p ".local/share/applications", base: :home
    mkdir_p ".local/share/icons", base: :home
    copy "resolve/graphics/DV_Resolve.png", "davinci-resolve-linux.png"
    write_file "support/resolve-stock", <<~SH
      #!/bin/sh
      set -eu
      root="{{staged_path}}/resolve"
      export RESOLVE_INSTALL_LOCATION="$root"
      export LD_LIBRARY_PATH="$root/libs:{{HOMEBREW_PREFIX}}/opt/libxcrypt-compat/lib:{{HOMEBREW_PREFIX}}/opt/mesa-glu/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
      export QT_QPA_PLATFORM=xcb
      cd "$root"
      exec "$root/bin/resolve" "$@"
    SH
    set_permissions "support/resolve-stock", "0755"
    write_file "com.blackmagicdesign.resolve.desktop", <<~EOS
      [Desktop Entry]
      Type=Application
      Name=DaVinci Resolve
      GenericName=Video Editor
      Exec="{{HOMEBREW_PREFIX}}/bin/davinci-resolve" %f
      Icon=davinci-resolve-linux
      Terminal=false
      Categories=AudioVideo;AudioVideoEditing;
      StartupWMClass=resolve
    EOS
  end

  zap :not_required

  caveats <<~EOS
    On cache misses the download sends a generic registration profile to Blackmagic.
    Blackmagic Design's license is in #{staged_path}/resolve/docs/License.html.
    Resolve uses your host GPU drivers and X11 or XWayland.
    Live H.264/HEVC MP4 import uses FFmpeg, /dev/fuse, user namespaces and bubblewrap.
    NVDEC and NVENC run automatically on compatible NVIDIA hardware with CPU fallback.
    Run DAKOTA_RESOLVE_CPU=1 davinci-resolve to use software codecs for this session.
    The launcher requests GNOME window controls and overrides borderless editor mode.
    Deliver includes MP4 - H.264 + AAC and MP4 - H.265 + AAC in the default local library.
    Leave the preset selected. FFmpeg needs temporary disk space for a full APV render.
    Run davinci-resolve --stock to bypass the integration.
    This cask leaves your project libraries and preferences in place on uninstall.
  EOS
end
