cask "google-chrome-linux" do
  os linux: "linux"

  version "158.0.8127.107"
  sha256 :no_check

  url "https://dl.google.com/linux/direct/google-chrome-stable_current_x86_64.rpm"
  name "Google Chrome"
  desc "Web browser"
  homepage "https://www.google.com/chrome/"

  livecheck do
    url "https://versionhistory.googleapis.com/v1/chrome/platforms/linux/channels/stable/versions"
    strategy :json do |json|
      json["versions"]&.first&.dig("version")
    end
  end

  depends_on arch: :x86_64
  depends_on formula: "cpio"
  depends_on formula: "rpm2cpio"
  depends_on :linux

  binary "#{staged_path}/chrome-extracted/opt/google/chrome/google-chrome", target: "google-chrome"

  preflight_steps do
    mkdir_p "chrome-extracted"
    run "{{HOMEBREW_PREFIX}}/opt/rpm2cpio/bin/rpm2cpio",
        args:        ["{{staged_path}}/google-chrome-stable_current_x86_64.rpm"],
        stdout_path: "google-chrome.cpio"
    run "{{HOMEBREW_PREFIX}}/opt/cpio/bin/cpio", args: ["-idmv"],
                                             stdin_path: "google-chrome.cpio", chdir: "chrome-extracted"
    remove ["google-chrome-stable_current_x86_64.rpm", "google-chrome.cpio"]

    mkdir_p ".local/share/applications", base: :home

    if_path_exists "chrome-extracted/usr/share/applications/google-chrome.desktop" do
      # Edit in staging, preserving arguments for desktop actions such as incognito.
      run "/bin/sed", args:        ["-e", "s|^Exec=[^ ]*|Exec={{HOMEBREW_PREFIX}}/bin/google-chrome|",
                                    "-e", "s|^TryExec=.*|TryExec={{HOMEBREW_PREFIX}}/bin/google-chrome|",
                                    "{{staged_path}}/chrome-extracted/usr/share/applications/google-chrome.desktop"],
                      stdout_path: "google-chrome.desktop"
      copy "google-chrome.desktop", ".local/share/applications/google-chrome.desktop", target_base: :home
    end
    unless_path_exists "chrome-extracted/usr/share/applications/google-chrome.desktop" do
      write_file ".local/share/applications/google-chrome.desktop", <<~EOS, base: :home
        [Desktop Entry]
        Name=Google Chrome
        Comment=Access the Internet
        GenericName=Web Browser
        Exec={{HOMEBREW_PREFIX}}/bin/google-chrome %U
        Icon=google-chrome
        Type=Application
        StartupNotify=true
        StartupWMClass=Google-chrome
        Categories=Network;WebBrowser;
        Keywords=web;browser;internet;
        MimeType=text/html;text/xml;application/xhtml+xml;application/xml;application/vnd.mozilla.xul+xml;application/rss+xml;application/rdf+xml;image/gif;image/jpeg;image/png;x-scheme-handler/http;x-scheme-handler/https;x-scheme-handler/ftp;x-scheme-handler/chrome;video/webm;application/x-xpinstall;
      EOS
    end
  end

  uninstall_postflight_steps do
    remove ".local/share/applications/google-chrome.desktop", base: :home
  end

  zap trash: [
    "~/.cache/google-chrome",
    "~/.config/google-chrome",
    "~/.local/share/applications/google-chrome.desktop",
  ]
end
