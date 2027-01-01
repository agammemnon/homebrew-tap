class ResolveFfmpeg < Formula
  desc "Private FFmpeg libraries and NVIDIA video codecs for DaVinci Resolve on Linux"
  homepage "https://ffmpeg.org/"
  url "https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz"
  sha256 "1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433"
  license all_of: ["LGPL-2.1-or-later", "MIT"]

  bottle do
    root_url "https://github.com/agammemnon/homebrew-tap/releases/download/resolve-ffmpeg-9.1"
    rebuild 1
    sha256 x86_64_linux: "3be60f427950ccddc5367fa64dac33921ff44b0d186a416d0b7d6af61f2b79a1"
  end

  depends_on "nasm" => :build
  depends_on "pkgconf" => :build
  depends_on arch: :x86_64
  depends_on :linux

  # Only interface headers are used at build time. FFmpeg loads the user's
  # driver at runtime and can still decode in software without NVIDIA.
  resource "nv-codec-headers" do
    url "https://github.com/FFmpeg/nv-codec-headers/archive/refs/tags/n12.1.14.1.tar.gz"
    sha256 "f40c8a27417eb2688412da32985e382e811196311c4d103d1fcaafad2876cfc1"
  end

  def install
    headers = buildpath/"nv-headers"
    resource("nv-codec-headers").stage do
      system "make", "install", "PREFIX=#{headers}"
    end
    ENV.prepend_path "PKG_CONFIG_PATH", headers/"lib/pkgconfig"
    # Do not expose a second ffmpeg on PATH or link against a host libav ABI.
    args = %W[
      --prefix=#{libexec}
      --cc=#{ENV.cc}
      --disable-autodetect
      --disable-network
      --disable-doc
      --disable-debug
      --disable-ffplay
      --disable-ffprobe
      --disable-avdevice
      --disable-everything
      --enable-pthreads
      --enable-ffnvcodec
      --enable-cuda
      --enable-nvdec
      --enable-nvenc
      --enable-hwaccel=h264_nvdec,hevc_nvdec
      --enable-protocol=file
      --enable-demuxer=mov
      --enable-muxer=mp4
      --enable-parser=h264,hevc,aac,flac,apv
      --enable-decoder=h264,hevc,apv,flac,aac,pcm_s16le,pcm_s24le,pcm_s32le,pcm_s16be,pcm_s24be
      --enable-encoder=h264_nvenc,hevc_nvenc,aac
      --enable-filter=scale,format,aformat,aresample,null,anull,trim,atrim
      --enable-bsf=aac_adtstoasc,extract_extradata
      --enable-pic
    ]
    system "./configure", *args
    system "make"
    system "make", "install"
  end

  test do
    encoders = shell_output("#{libexec}/bin/ffmpeg -hide_banner -encoders")
    assert_match "h264_nvenc", encoders
    assert_match "hevc_nvenc", encoders
    assert_match "cuda", shell_output("#{libexec}/bin/ffmpeg -hide_banner -hwaccels")
    %w[h264 hevc].each do |codec|
      assert_match "cuda", shell_output("#{libexec}/bin/ffmpeg -hide_banner -h decoder=#{codec}")
    end
    assert_path_exists libexec/"lib/libavcodec.a"
  end
end
