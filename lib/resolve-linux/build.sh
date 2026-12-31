#!/bin/sh
# Build only into this cask version. The tap may be read-only.
set -eu
src=$(dirname "$0")
dest=$1
prefix=$2
av="${prefix}/opt/ffmpeg"
nv="${prefix}/opt/resolve-ffmpeg/libexec"
fuse="${prefix}/opt/libfuse"
x11="${prefix}/opt/libx11"
for tool in /usr/bin/cc /usr/bin/c++ /usr/bin/python3
do
  if ! test -x "${tool}"
  then
    echo "Resolve needs ${tool}. Install the host C/C++20 development tools and Python 3." >&2
    exit 1
  fi
done

mkdir -p "${dest}"
/usr/bin/c++ -O3 -std=c++20 -Wall -Wextra -Wno-deprecated-declarations -pthread -D_FILE_OFFSET_BITS=64 \
  -I"${nv}/include" -I"${fuse}/include/fuse3" "${src}/view.cpp" -o "${dest}/view" \
  "${nv}/lib/libavformat.a" "${nv}/lib/libavcodec.a" "${nv}/lib/libavutil.a" \
  -L"${fuse}/lib" -Wl,-rpath,"${fuse}/lib" -lfuse3 -ldl -lm -latomic
/usr/bin/cc -std=gnu11 -O2 -Wall -Wextra -fPIC -pthread -shared -Wl,-z,relro,-z,now \
  "${src}/mp4-path.c" -o "${dest}/mp4-path.so" -ldl
/usr/bin/c++ -std=c++20 -O2 -Wall -Wextra -I"${x11}/include" -I"${prefix}/opt/xorgproto/include" \
  "${src}/titlebar.cpp" -L"${x11}/lib" -Wl,-rpath,"${x11}/lib" -lX11 -o "${dest}/titlebar"
install -m 0644 "${src}/deliver.py" "${src}/deliver.xml" "${dest}/"
ln -sfn "${av}/bin/ffmpeg" "${dest}/ffmpeg"
ln -sfn "${nv}/bin/ffmpeg" "${dest}/ffmpeg-nv"
ln -sfn "${av}/bin/ffprobe" "${dest}/ffprobe"
install -m 0755 "${src}/davinci-resolve" "${dest}/davinci-resolve"
