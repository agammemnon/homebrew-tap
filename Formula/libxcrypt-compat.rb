class LibxcryptCompat < Formula
  desc "Legacy libcrypt.so.1 ABI for prebuilt Linux applications"
  homepage "https://github.com/besser82/libxcrypt"
  url "https://github.com/besser82/libxcrypt/releases/download/v4.5.2/libxcrypt-4.5.2.tar.xz"
  sha256 "71513a31c01a428bccd5367a32fd95f115d6dac50fb5b60c779d5c7942aec071"
  license "LGPL-2.1-or-later"

  keg_only "only applications that require libcrypt.so.1 should use this ABI"

  depends_on arch: :x86_64
  depends_on "glibc"
  depends_on :linux

  def install
    system "./configure", "--enable-obsolete-api=yes", "--disable-static",
                          "--disable-xcrypt-compat-files", "--disable-valgrind", *std_configure_args
    system "make", "install"
  end

  test do
    assert_path_exists lib/"libcrypt.so.1"
    (testpath/"load.c").write <<~C
      #define _GNU_SOURCE
      #include <dlfcn.h>
      int main(void) {
        void *lib = dlopen("#{lib}/libcrypt.so.1", RTLD_NOW);
        return !lib || !dlvsym(lib, "crypt", "GLIBC_2.2.5");
      }
    C
    system ENV.cc, "load.c", "-ldl", "-o", "load"
    system "./load"
  end
end
