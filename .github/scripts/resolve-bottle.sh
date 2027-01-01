#!/bin/bash
# Run in the read-only test-bot job. Use Homebrew's package versions (including
# revisions) and archive names. The release job never executes the artifacts.
set -euo pipefail
tap=$(brew --repository agammemnon/tap)
packages=(libxcrypt-compat resolve-ffmpeg resolve-helpers)
root="https://github.com/$GITHUB_REPOSITORY/releases/download"

check() {
  git -C "$tap" cat-file -e "$BASE_SHA^{commit}" || git -C "$tap" fetch origin "$BASE_SHA"
  if git -C "$tap" diff --quiet "$BASE_SHA" HEAD -- Formula/{libxcrypt-compat,resolve-ffmpeg,resolve-helpers}.rb \
    Casks/davinci-resolve-linux.rb lib/resolve-linux; then
    return
  fi

  # Don't silently publish a helper built from an older native source tree.
  local pin name info version url
  pin=$(sed -nE 's|^  url ".*/archive/([0-9a-f]{40})\.tar\.gz"$|\1|p' "$tap/Formula/resolve-helpers.rb")
  [[ $pin =~ ^[0-9a-f]{40}$ ]]
  git -C "$tap" cat-file -e "$pin^{commit}" || git -C "$tap" fetch origin "$pin"
  git -C "$tap" diff --exit-code "$pin" HEAD -- 'lib/resolve-linux/*.[ch]' 'lib/resolve-linux/*.[ch]pp' lib/resolve-linux/build.sh

  local pending=()
  for name in "${packages[@]}"; do
    info=$(brew info --json=v2 "agammemnon/tap/$name")
    version=$(jq -er '.formulae[0] | .versions.stable + (if .revision > 0 then "_\(.revision)" else "" end)' <<<"$info")
    [[ $version =~ ^[0-9]+(\.[0-9]+)*(_[0-9]+)?$ ]]
    url="$root/$name-$version"
    if ! jq -e --arg url "$url" '.formulae[0].bottle.stable |
      .root_url == $url and .files.x86_64_linux != null' <<<"$info" >/dev/null; then
      pending+=("$name=$version")
    fi
  done
  if (( ${#pending[@]} )); then
    echo "pending=${pending[*]}" >>"$GITHUB_OUTPUT"
    return
  fi

  # Test the public releases before test-bot builds anything locally.
  local deps=("${packages[@]/#/agammemnon/tap/}" ffmpeg)
  brew fetch --force-bottle "${deps[@]}"
  brew install "${deps[@]}"
  for name in "${deps[@]}"; do
    jq -e '.poured_from_bottle == true' "$(brew --prefix "$name")/INSTALL_RECEIPT.json"
  done
  "$(brew --prefix ffmpeg)/bin/ffmpeg" -version
  "$(brew --prefix ffmpeg)/bin/ffprobe" -version
  for name in "${packages[@]}"; do
    brew test "agammemnon/tap/$name"
  done
  brew uninstall agammemnon/tap/{resolve-helpers,resolve-ffmpeg,libxcrypt-compat}
}

stage() {
  local name=$1 version=$2
  local formula="agammemnon/tap/$name" dest="release/$name"
  local metadata="$name--$version.x86_64_linux.bottle.json"
  local tag file archive digest
  tag=$(jq -ce --arg f "$formula" --arg url "$root/$name-$version" '
    .[$f].bottle | select(.root_url == $url) | .tags.x86_64_linux' "$metadata")
  file=$(jq -er .filename <<<"$tag")
  archive=$(jq -er .local_filename <<<"$tag")
  digest=$(jq -er .sha256 <<<"$tag")
  [[ $file =~ ^"$name-$version.x86_64_linux.bottle"(\.[0-9]+)?\.tar\.gz$ ]]
  [[ $archive == "${file/#"$name-"/"$name--"}" ]]
  mkdir -p "$dest"
  cp "$archive" "$dest/$file"
  echo "$digest  $dest/$file" | sha256sum -c -
  brew bottle --merge --write --no-commit --no-all-checks "$metadata"
  cp "$tap/Formula/$name.rb" "$dest/"
  # Bundle matching sources. The reader statically links the private FFmpeg.
  brew ruby -e '
    f = Formulary.factory(ARGV.fetch(0))
    sources = [f.stable]
    if f.name == "resolve-helpers"
      f = Formulary.factory("agammemnon/tap/resolve-ffmpeg")
      sources << f.stable
      FileUtils.cp f.path, ARGV.fetch(1)
    end
    sources << f.resource("nv-codec-headers") if f.name == "resolve-ffmpeg"
    sources.each do |r|
      r.fetch
      r.verify_download_integrity(r.cached_download)
      FileUtils.cp r.cached_download, ARGV.fetch(1) + "/" + r.cached_download.basename.to_s.split("--", 2).last
    end' -- "$formula" "$dest"
}

case "$1" in
  check) check ;;
  stage)
    read -ra items <<<"${PENDING:?missing packages}"
    for item in "${items[@]}"; do
      stage "${item%=*}" "${item#*=}"
    done
    # A codec update must also re-link the reader. The follow-up CI run
    # builds the new helper revision against the just-published FFmpeg.
    if [[ $PENDING == *resolve-ffmpeg=* && $PENDING != *resolve-helpers=* ]]; then
      mkdir -p release/relink
      awk '/^  version / { bump=1 }
           /^  revision / { print "  revision " $2+1; bump=0; next }
           /^$/ && bump { print "  revision 1"; bump=0 }
           { print }' "$tap/Formula/resolve-helpers.rb" > release/relink/resolve-helpers.rb
    fi
    ;;
  *) exit 2 ;;
esac
