#!/usr/bin/env bash
set -euo pipefail
cd android
tools="$ANDROID_HOME/build-tools/35.0.0"
jar="$ANDROID_HOME/platforms/android-35/android.jar"
if [[ ! -x "$tools/apksigner" || ! -f "$jar" || ! -d "$ANDROID_HOME/build-tools/34.0.0" ]]; then
  sdkmanager 'platforms;android-35' 'build-tools;34.0.0' 'build-tools;35.0.0'
fi
echo '498495120a03b9a6ab5d155f5de3c8f0d986a449153702fb80fc80e134484f17  gradle/wrapper/gradle-wrapper.jar' | sha256sum -c -
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
src=app/src/main/java/io/nutsking/lightpick
javac -encoding UTF-8 -cp "$jar" -d "$work" "$src/Catalog.java" "$src/Deck.java" test/DeckTest.java
java -cp "$work:$jar" io.nutsking.lightpick.DeckTest

if [[ -n ${RELEASE_TAG:-} ]]; then
  bash gradlew --no-daemon --console=plain -PparallelInstall :app:testDebugUnitTest :app:assembleRelease
  package=io.nutsking.lightpick.quick
  apk=app/build/outputs/apk/release/app-release-unsigned.apk
  dest=unsigned.apk
else
  bash gradlew --no-daemon --console=plain -PciPreview :app:testDebugUnitTest :app:assembleDebug
  package=io.nutsking.lightpick.ci
  apk=app/build/outputs/apk/debug/app-debug.apk
  dest=LightPick-Android-preview.apk
  "$tools/apksigner" verify "$apk"
fi
"$tools/aapt" dump badging "$apk" > "$work/info"
grep -F "package: name='$package'" "$work/info"
version=$(sed -n "s/^package: .*versionName='\([^']*\)'.*/\1/p" "$work/info")
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "Use a three-part Android versionName"; exit 1; }
if [[ -n ${RELEASE_TAG:-} && $RELEASE_TAG != "android-v$version" ]]; then
  echo "Expected android-v$version from the built APK"; exit 1
fi
mkdir -p ../dist
cp "$apk" "../dist/$dest"
printf 'version=%s\n' "$version" >> "$GITHUB_OUTPUT"
