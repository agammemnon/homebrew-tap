#!/bin/bash
# Run in the read-only test-bot job. Use the same version, filenames and
# bottle DSL as Homebrew, including the _N suffix on formula revisions.
set -euo pipefail
formula=agammemnon/tap/resolve-ffmpeg
tap=$(brew --repository agammemnon/tap)
path=Formula/resolve-ffmpeg.rb

case "$1" in
  check)
    git -C "$tap" cat-file -e "$BASE_SHA^{commit}" || git -C "$tap" fetch origin "$BASE_SHA"
    if git -C "$tap" diff --quiet "$BASE_SHA" HEAD -- "$path" Formula/libxcrypt-compat.rb; then
      exit 0
    fi
    info=$(brew info --json=v2 "$formula")
    version=$(jq -er '.formulae[0] | .versions.stable + (if .revision > 0 then "_\(.revision)" else "" end)' <<<"$info")
    [[ $version =~ ^[0-9]+(\.[0-9]+)*(_[0-9]+)?$ ]]
    url="https://github.com/$GITHUB_REPOSITORY/releases/download/resolve-ffmpeg-$version"
    if jq -e --arg url "$url" '.formulae[0].bottle.stable |
      .root_url == $url and .files.x86_64_linux != null' <<<"$info" >/dev/null; then
      # Check the public release before test-bot builds anything locally.
      brew fetch --force-bottle "$formula"
      # Install the compatibility library first, as the cask does. Forcing a
      # different glibc here can leave core FFmpeg unable to find libstdc++.
      brew install agammemnon/tap/libxcrypt-compat
      brew install "$formula" ffmpeg
      for dep in "$formula" ffmpeg; do
        jq -e '.poured_from_bottle == true' "$(brew --prefix "$dep")/INSTALL_RECEIPT.json"
      done
      "$(brew --prefix ffmpeg)/bin/ffmpeg" -version
      "$(brew --prefix ffmpeg)/bin/ffprobe" -version
      brew test "$formula"
      brew uninstall "$formula" agammemnon/tap/libxcrypt-compat
    else
      echo "version=$version" >>"$GITHUB_OUTPUT"
    fi
    ;;
  stage)
    : "${VERSION:?missing package version}"
    # test-bot has already built, poured and tested this exact archive.
    metadata="resolve-ffmpeg--$VERSION.x86_64_linux.bottle.json"
    url="https://github.com/$GITHUB_REPOSITORY/releases/download/resolve-ffmpeg-$VERSION"
    # The JSON name stays the same on rebuilds, but the archive can have
    # a .bottle.N suffix. Homebrew also uses a single dash in the public URL.
    tag=$(jq -ce --arg f "$formula" --arg url "$url" '
      .[$f].bottle | select(.root_url == $url) | .tags.x86_64_linux' "$metadata")
    file=$(jq -er .filename <<<"$tag")
    archive=$(jq -er .local_filename <<<"$tag")
    digest=$(jq -er .sha256 <<<"$tag")
    [[ $file =~ ^"resolve-ffmpeg-$VERSION.x86_64_linux.bottle"(\.[0-9]+)?\.tar\.gz$ ]]
    [[ $archive == "${file/resolve-ffmpeg-/resolve-ffmpeg--}" ]]
    mkdir release
    cp "$archive" "release/$file"
    echo "$digest  release/$file" | sha256sum -c -
    brew bottle --merge --write --no-commit --no-all-checks "$metadata"
    cp "$tap/$path" release/resolve-ffmpeg.rb
    # Distribute the corresponding unmodified sources alongside the binary.
    brew ruby -e '
      f = Formulary.factory("agammemnon/tap/resolve-ffmpeg")
      [f.stable, f.resource("nv-codec-headers")].each do |r|
        r.fetch
        r.verify_download_integrity(r.cached_download)
        FileUtils.cp r.cached_download, "release/" + r.cached_download.basename.to_s.split("--", 2).last
      end'
    ;;
  *) exit 2 ;;
esac
