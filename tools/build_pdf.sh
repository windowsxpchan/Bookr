#!/usr/bin/env bash
# Builds docs/Bookr-manual.pdf, the A4 manual for printing, from the manual's
# sources with Microsoft Edge (or Chrome/Chromium) in headless mode, then
# checks that every picture made it in.
#
#   bash tools/build_pdf.sh [OUT.pdf]
#
# Works from Git Bash on Windows, and on Linux or macOS with Chromium.
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-docs/Bookr-manual.pdf}

browser=
for b in "${BROWSER:-}" \
         "/c/Program Files (x86)/Microsoft/Edge/Application/msedge.exe" \
         "/c/Program Files/Microsoft/Edge/Application/msedge.exe" \
         "/c/Program Files/Google/Chrome/Application/chrome.exe" \
         "$(command -v chromium 2>/dev/null || true)" \
         "$(command -v chromium-browser 2>/dev/null || true)" \
         "$(command -v google-chrome 2>/dev/null || true)"; do
  if [ -n "$b" ] && [ -x "$b" ]; then browser=$b; break; fi
done
[ -n "$browser" ] || { echo "build_pdf: no Edge, Chrome or Chromium found (set BROWSER)" >&2; exit 1; }

# Windows paths for the browser when running under Git Bash
winpath() { if command -v cygpath >/dev/null; then cygpath -w "$1"; else printf '%s' "$1"; fi; }
fileurl() { if command -v cygpath >/dev/null; then printf 'file:///%s' "$(cygpath -m "$1")"; else printf 'file://%s' "$1"; fi; }

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# The pictures sit beside the page: a path with a space in it (such as
# "Claude Work") silently drops every picture.
cp -r docs/manual/img "$tmp/img"
perl docs/manual-src/build_print.pl docs/manual-src/pages "$tmp/manual.html" img

"$browser" --headless=new --disable-gpu --no-pdf-header-footer \
  --user-data-dir="$(winpath "$tmp/profile")" \
  --print-to-pdf="$(winpath "$tmp/manual.pdf")" \
  "$(fileurl "$tmp/manual.html")" >/dev/null 2>&1 || true
# Edge on Windows can return before the file is written
for _ in $(seq 1 60); do [ -s "$tmp/manual.pdf" ] && break; sleep 1; done
[ -s "$tmp/manual.pdf" ] || { echo "build_pdf: the browser made no PDF" >&2; exit 1; }
sleep 2

want=$(grep -o 'src="img/[^"]*"' "$tmp/manual.html" | sort -u | wc -l)
got=$(grep -a -c '/Subtype /Image' "$tmp/manual.pdf" || true)
pages=$(grep -a -c '/Type /Page$' "$tmp/manual.pdf" || true)
if [ "$got" -lt "$want" ]; then
  echo "build_pdf: only $got of $want pictures are in the PDF" >&2
  exit 1
fi
cp "$tmp/manual.pdf" "$out"
echo "$out: $pages pages, $got pictures"
