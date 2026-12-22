#!/usr/bin/env bash
# Makes the release files in dist/ from the programs already built in build/
# (64-bit) and build/x86 (32-bit), after checking that everything carries the
# version in CMakeLists.txt.
#
#   bash tools/release.sh --apk PATH/TO/app-release.apk [--publish NOTES.md]
#
# --apk       the signed Android app, built separately (it is a release asset,
#             or phones can't update to the release)
# --publish   also tag the current commit vVERSION, push the tag and create
#             the GitHub release with these notes (needs the gh command)
#
# Run tools/build_pdf.sh first when the manual has changed.
set -euo pipefail
cd "$(dirname "$0")/.."

apk= notes=
while [ $# -gt 0 ]; do
  case $1 in
    --apk) apk=$2; shift 2 ;;
    --publish) notes=$2; shift 2 ;;
    *) echo "usage: bash tools/release.sh --apk APK [--publish NOTES.md]" >&2; exit 2 ;;
  esac
done
fail() { echo "release: $*" >&2; exit 1; }

v=$(sed -n 's/^project(Bookr VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
[ -n "$v" ] || fail "no version in CMakeLists.txt"
echo "Version $v"

# the sources all say the same version
grep -qF "WT_VERSION \"$v\"" src/cli/main.c || fail "src/cli/main.c isn't $v"
grep -qF "WT_GUI_VERSION \"$v\"" src/gui/gui.h || fail "src/gui/gui.h isn't $v"
grep -qF "\"FileVersion\", \"$v\"" src/gui/bookr.rc || fail "src/gui/bookr.rc isn't $v"
grep -qF "version=\"$v.0\"" src/gui/bookr.manifest || fail "src/gui/bookr.manifest isn't $v"
grep -qF "versionName = \"$v\"" android/app/build.gradle.kts || fail "android/app/build.gradle.kts isn't $v"
grep -qF "version $v<" docs/manual/index.html || fail "the HTML manual isn't $v: run docs/manual-src/build_manual.pl"

# the built programs are this version, and pass their checks
file_version() { # the version in an exe's resources
  powershell.exe -NoProfile -Command "(Get-Item '$(cygpath -w "$1")').VersionInfo.ProductVersion" | tr -d '\r'
}
for d in build build/x86; do
  for f in Bookr.exe bookr-cli.exe wt_tests.exe; do [ -f "$d/$f" ] || fail "$d/$f is missing: build first"; done
  [ "$("$d/bookr-cli.exe" --version)" = "bookr-cli $v" ] || fail "$d/bookr-cli.exe isn't $v: build again"
  [ "$(file_version "$d/Bookr.exe")" = "$v" ] || fail "$d/Bookr.exe isn't $v: build again"
  "$d/wt_tests.exe" | tail -1 | grep -q "passed" || fail "$d/wt_tests.exe failed"
done

[ -n "$apk" ] || fail "give the Android app with --apk"
[ -f "$apk" ] || fail "$apk not found"
aapt=$(ls -d "${LOCALAPPDATA:-/nonexistent}"/Android/Sdk/build-tools/*/aapt.exe 2>/dev/null | tail -1 || true)
if [ -n "$aapt" ]; then
  "$aapt" dump badging "$apk" | grep -q "versionName='$v'" || fail "$apk isn't version $v"
else
  echo "  (no aapt found: the app's version isn't checked)"
fi

# the files
rm -rf dist && mkdir dist
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
zipdir() { # zipdir FOLDER ZIP: the folder's contents, at the top of the zip
  powershell.exe -NoProfile -Command "Add-Type -AssemblyName System.IO.Compression.FileSystem; [IO.Compression.ZipFile]::CreateFromDirectory('$(cygpath -w "$1")', '$(cygpath -w "$2")')"
}
for a in x64:build x86:build/x86; do
  arch=${a%%:*} dir=${a#*:}
  s="$stage/$arch"; mkdir -p "$s"
  cp "$dir/Bookr.exe" "$dir/bookr-cli.exe" docs/Bookr-manual.pdf README.md "$s/"
  cp -r docs/manual "$s/manual"
  zipdir "$s" "dist/Bookr-$v-windows-$arch.zip"
  cp "$dir/Bookr.exe" "dist/Bookr-windows-$arch.exe"
  cp "$dir/bookr-cli.exe" "dist/bookr-cli-windows-$arch.exe"
done
mkdir -p "$stage/web" && cp -r weblink "$stage/web/weblink"
zipdir "$stage/web" "dist/Bookr-$v-weblink-pages.zip"
cp "$apk" dist/Bookr-android.apk
ls -l dist | tail -n +2

[ -n "$notes" ] || { echo "Release files are in dist/. To publish: bash tools/release.sh --apk $apk --publish NOTES.md"; exit 0; }
[ -f "$notes" ] || fail "$notes not found"
[ -z "$(git status --porcelain)" ] || fail "commit your changes first"
git tag "v$v"
git push origin HEAD "v$v"
gh release create "v$v" --title "Bookr $v" --notes-file "$notes" --latest dist/*
gh release view "v$v" --json assets --jq '"\(.assets | length) files published"'
