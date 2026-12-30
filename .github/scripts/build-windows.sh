#!/usr/bin/env bash
# Called by Actions from the repository root.
set -euo pipefail
cd windows
version=$(awk -F '[ ,]+' '/^FILEVERSION /{print $2"."$3"."$4}' app.rc)
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "Invalid FILEVERSION"; exit 1; }
if [[ -n ${RELEASE_TAG:-} && $RELEASE_TAG != "windows-v$version" ]]; then
  echo "Expected windows-v$version from windows/app.rc"; exit 1
fi

work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
for test in tests preferences_tests clipboard_tests queue_tests performance_tests performance_ui_tests; do
  g++ -std=c++17 -O2 -pthread "$test.cpp" -o "$work/$test"
  timeout 120 "$work/$test"
done

# Use the exact same bundled codec sources as a local build.
JOBS=3 bash build-linux.sh
shopt -s nullglob
files=(LightPick-Windows-*.exe)
[[ ${#files[@]} -eq 1 ]] || { echo "Expected exactly one EXE"; exit 1; }
file="${files[0]}"
[[ $file == "LightPick-Windows-$version.exe" || $file == "LightPick-Windows-${version%.0}.exe" ]] || {
  echo "Check the output name in build-linux.sh and version in app.rc"; exit 1
}
x86_64-w64-mingw32-objdump -f "$file" > "$work/header"
grep -F 'file format pei-x86-64' "$work/header"
mkdir -p ../dist
cp "$file" "../dist/LightPick-Windows-$version.exe"
cp THIRD-PARTY.txt ../dist/
(cd ../dist && sha256sum ./*.exe THIRD-PARTY.txt > SHA256SUMS.txt)
printf 'version=%s\n' "$version" >> "$GITHUB_OUTPUT"
