#!/bin/bash
# Offline integration test. No Resolve download, GPU, project, display or audio device required.
set -euo pipefail
prefix=$(brew --prefix)
ffmpeg="${prefix}/opt/ffmpeg/bin/ffmpeg"
work=$(mktemp -d)
trap 'rm -rf -- "${work}"' EXIT
if [[ "$#" -eq 0 ]]
then
  src=$(cd "$(dirname "$0")/../lib/resolve-linux" && pwd)
  /bin/sh "${src}/build.sh" "${work}/support" "${prefix}"
  launcher="${work}/support/davinci-resolve"

  # Model an editor that exits unsuccessfully. Never retry after starting it.
  cat >"${work}/support/resolve-stock" <<'SH'
#!/bin/sh
printf '%s\n' "$@" >>"${MARKER}"
exit 19
SH
  chmod +x "${work}/support/resolve-stock"
  export MARKER="${work}/started"
  export HOME="${work}/home"
  mkdir "${HOME}"
  unset DISPLAY
  for option in --stock ''
  do
    : >"${MARKER}"
    result=0
    "${launcher}" ${option:+"${option}"} "file with space.drp" || result=$?
    [[ "${result}" == 19 ]]
    forwarded=$(cat "${MARKER}")
    [[ "${forwarded}" == "file with space.drp" ]]
  done
else
  # Only use --check with a real installation, never start a GUI.
  launcher=$1
fi

mkdir "${work}/内景 #1"
avc="${work}/内景 #1/new clip.MP4"
hevc="${work}/HEVC.mp4"
other="${work}/other.mp4"
input=(-v error -nostdin -f lavfi -i testsrc2=size=320x192:rate=24:duration=1)
"${ffmpeg}" "${input[@]}" -f lavfi -i anullsrc=r=48000:cl=stereo:d=1 \
  -c:v libx264 -threads 2 -c:a aac "${avc}"
"${ffmpeg}" "${input[@]}" -pix_fmt yuv420p10le -c:v libx265 \
  -x265-params pools=1:frame-threads=1:log-level=error "${hevc}"
"${ffmpeg}" "${input[@]}" -c:v mpeg4 "${other}"
sha256sum "${avc}" "${hevc}" "${other}" >"${work}/sources"
"${launcher}" --check "${avc}" "${hevc}" "${other}" | tee "${work}/result"
video_count=$(grep -c 'codec_name=v210.*width=320.*height=192.*nb_frames=24' "${work}/result")
[[ "${video_count}" == 2 ]]
grep -q 'codec_name=pcm_s24be.*sample_rate=48000.*channels=2' "${work}/result"
grep -q 'codec_name=mpeg4' "${work}/result"
sha256sum -c "${work}/sources"
if [[ "$#" -eq 0 ]]
then
  tests=$(dirname "$0")
  nv="${prefix}/opt/resolve-ffmpeg/libexec"
  /usr/bin/c++ -O2 -std=c++20 -pthread -Wall -Wextra -I"${src}" -I"${nv}/include" \
    "${tests}/resolve_decode.cpp" "${nv}"/lib/libav{format,codec,util}.a -lm -ldl -latomic -o "${work}/frames"
  for movie in "${avc}" "${hevc}"
  do
    "${work}/frames" "${movie}" "${EXPECT_DECODER:-auto}"
    DAKOTA_RESOLVE_CPU=1 "${work}/frames" "${movie}" cpu
  done
  /usr/bin/python3 -I -B "${tests}/resolve_deliver.py" "${work}/support" "${avc}"
  DAKOTA_RESOLVE_CPU=1 EXPECT_NVENC='' /usr/bin/python3 -I -B "${tests}/resolve_deliver.py" "${work}/support" "${avc}"
  sha256sum -c "${work}/sources"
fi
