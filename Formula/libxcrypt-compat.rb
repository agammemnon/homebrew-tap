class LibxcryptCompat < Formula
  desc "Legacy libcrypt.so.1 ABI for prebuilt Linux applications"
  homepage "https://github.com/besser82/libxcrypt"
  url "https://github.com/besser82/libxcrypt/releases/download/v4.5.2/libxcrypt-4.5.2.tar.xz"
  sha256 "71513a31c01a428bccd5367a32fd95f115d6dac50fb5b60c779d5c7942aec071"
  license "LGPL-2.1-or-later"

  bottle do
    root_url "https://github.com/agammemnon/homebrew-tap/releases/download/libxcrypt-compat-4.5.2"
    rebuild 1
    sha256 cellar: :any, x86_64_linux: "4d81b4db30b85b8c5219fd911d1cfd13a21813210669530e93c08ad00a0cf68b"
  end

  keg_only "only applications that require libcrypt.so.1 should use this ABI"

  depends_on arch: :x86_64
  depends_on :linux

  def install
    system "./configure", "--enable-obsolete-api=yes", "--disable-static",
                          "--disable-xcrypt-compat-files", "--disable-valgrind", *std_configure_args
    system "make", "install"
  end

  test do
    assert_path_exists lib/"libcrypt.so.1"
    system "/usr/bin/python3", "-I", "-c", <<~PY
      import ctypes as c
      library = c.CDLL("#{lib}/libcrypt.so.1")
      dlvsym = c.CDLL("libdl.so.2").dlvsym
      dlvsym.argtypes = (c.c_void_p, c.c_char_p, c.c_char_p)
      dlvsym.restype = c.c_void_p
      if not dlvsym(library._handle, b"crypt", b"GLIBC_2.2.5"):
          raise SystemExit("Missing legacy crypt ABI")
    PY
  end
end
