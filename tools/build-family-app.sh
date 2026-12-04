#!/usr/bin/env bash
# LiteKern Go: build the parents' Android app (server/family/android) on the Windows PC, in Git Bash.
#   bash tools/build-family-app.sh test   a test build against the made-up server (127.0.0.1:8799)
#   bash tools/build-family-app.sh        a test build against the real family server
# Needs JDK 17, Gradle and the Android SDK in $ANDROID_TOOLS (default ~/android-tools).
set -euo pipefail
cd "$(dirname "$0")/.."
tools=${ANDROID_TOOLS:-$HOME/android-tools}
app=server/family/android/app
web=server/family/app

if [ "${1:-}" = test ]; then
    url=http://127.0.0.1:8799
    key=test-public-key
else
    conf=server/family/family.conf
    [ -f "$conf" ] || { echo "no $conf (copy family.conf.example and fill it in)" >&2; exit 1; }
    url=$(sed -n 's/^url=//p' "$conf" | tr -d '\r')
    key=$(sed -n 's/^key=//p' "$conf" | tr -d '\r')
    [ -n "$url" ] && [ -n "$key" ] || { echo "$conf lacks url= or key=" >&2; exit 1; }
fi

# The page goes into the app as it is; config.js is made here (neither copy is in git).
rm -rf "$app/src/main/assets" "$app/src/debug/assets"
mkdir -p "$app/src/main/assets/web/fonts" "$app/src/debug/assets/web"
cp "$web"/index.html "$web"/app.css "$web"/app.js "$web"/icons.js "$app/src/main/assets/web/"
cp "$web"/fonts/* "$app/src/main/assets/web/fonts/"
printf 'window.FAMILY_CONFIG = { url: "%s", key: "%s" };\n' "$url" "$key" > "$app/src/debug/assets/web/config.js"

export JAVA_HOME="$(cygpath -w "$(echo "$tools"/jdk/jdk-17*)")"
export ANDROID_HOME="$(cygpath -w "$tools/sdk")"
export GRADLE_USER_HOME="$(cygpath -w "$tools/gradle-home")"
"$tools"/gradle/gradle-9.6.0/bin/gradle -p server/family/android --console=plain :app:assembleDebug
echo "APK: $app/build/outputs/apk/debug/app-debug.apk (server: ${1:-real})"
