class ResolveHelpers < Formula
  desc "MP4 reader, Deliver adapter and X11 window controls for DaVinci Resolve"
  homepage "https://github.com/agammemnon/homebrew-tap"
  url "https://github.com/agammemnon/homebrew-tap/archive/db965e70d505a03f0cde8a7efcc37e872dad3f61.tar.gz"
  version "1.0.0"
  sha256 "91a3b0eca70381082baa6dddd1c099d6182e0b6d99b843103947ef3993cdbf56"

  livecheck do
    skip "Versioned with the tap's native helper sources"
  end

  bottle do
    root_url "https://github.com/agammemnon/homebrew-tap/releases/download/resolve-helpers-1.0.0"
    sha256 cellar: :any, x86_64_linux: "3c8cbcb41a4b465321bcdb206ab8dfc40b30ae319a7406343e17bef1c4891533"
  end

  depends_on "agammemnon/tap/resolve-ffmpeg" => :build
  depends_on "xorgproto" => :build
  depends_on arch: :x86_64
  depends_on "libfuse"
  depends_on "libx11"
  depends_on :linux

  def install
    # Only the native artifacts belong in the keg. The cask owns the launcher,
    # preset definitions and links to the two FFmpeg installations.
    system "sh", "lib/resolve-linux/build.sh", buildpath/"support", HOMEBREW_PREFIX
    libexec.install "support/view", "support/mp4-path.so", "support/titlebar"
    ffmpeg = Formula["agammemnon/tap/resolve-ffmpeg"]
    pkgshare.mkpath
    cp ffmpeg.prefix/"COPYING.LGPLv2.1", pkgshare
    cp ffmpeg.prefix/"LICENSE.md", pkgshare
  end

  test do
    # No FUSE mount, GPU, running editor or display needed for loader checks.
    assert_empty shell_output("#{libexec}/view", 2)
    assert_empty shell_output("#{libexec}/titlebar", 2)
    system "/usr/bin/python3", "-I", "-c", "import ctypes; ctypes.CDLL('#{libexec}/mp4-path.so')"
  end
end
