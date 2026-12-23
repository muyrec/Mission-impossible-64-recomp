#!/bin/bash
# Builds the MI64 Recomp APK without Gradle, using only Android SDK tools.
# Usage: ANDROID_SDK_ROOT=... ./build_apk.sh <native build dir>   (output: out/MI64Recomp.apk)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$HERE/.."
SDK="${ANDROID_SDK_ROOT:?set ANDROID_SDK_ROOT}"; BT="$SDK/build-tools/35.0.0"; JAR="$SDK/platforms/android-34/android.jar"
NATIVE="${1:-$ROOT/build-android}"; NDK="$SDK/ndk/27.1.12297006"
OUT="$HERE/out"; W="$OUT/work"; rm -rf "$W"; mkdir -p "$W"/{gen,classes,dex,stage/lib/arm64-v8a,stage/assets/assets}
APP="$HERE/app/src/main"

# Manifest with package + SDK levels (Gradle normally injects these).
python3 - "$APP/AndroidManifest.xml" "$W/AndroidManifest.xml" <<'PY'
import sys, re
s = open(sys.argv[1]).read()
s = s.replace('<manifest ', '<manifest package="com.mi64.recomp" android:versionCode="10" android:versionName="1.1.2" ', 1)
s = re.sub(r'(<manifest[^>]*>)', r'\1\n    <uses-sdk android:minSdkVersion="28" android:targetSdkVersion="34" />', s, count=1)
open(sys.argv[2], 'w').write(s)
PY
"$BT/aapt2" compile --dir "$APP/res" -o "$W/res.zip"
"$BT/aapt2" link -I "$JAR" --manifest "$W/AndroidManifest.xml" -o "$W/base.apk" --java "$W/gen" "$W/res.zip" --auto-add-overlay

mkdir -p "$W/gen/com/mi64/recomp"
cat > "$W/gen/com/mi64/recomp/BuildConfig.java" <<'J'
package com.mi64.recomp;
public final class BuildConfig {
    public static final boolean DEBUG = false;
    public static final String APPLICATION_ID = "com.mi64.recomp";
    public static final boolean CUSTOM_VULKAN_DRIVER = false;
}
J
find "$APP/java" "$W/gen" -name '*.java' > "$W/sources.txt"
javac -nowarn --release 11 -cp "$JAR" -d "$W/classes" @"$W/sources.txt" 2>&1 | grep -v "^warning\|^Note:\|^1 warning\|bootstrap" || true
"$BT/d8" --release --min-api 28 --lib "$JAR" --output "$W/dex" $(find "$W/classes" -name '*.class')

# Native libraries + game UI assets (no game data: the ROM is picked by the user at first launch).
# Bundle libMI64.so plus every non-system library it needs (recursively) from the build tree.
RE="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf"
queue=("$NATIVE/libMI64.so")
while [ ${#queue[@]} -gt 0 ]; do
    so="${queue[0]}"; queue=("${queue[@]:1}")
    name=$(basename "$so"); [ -f "$W/stage/lib/arm64-v8a/$name" ] && continue
    cp "$so" "$W/stage/lib/arm64-v8a/"
    for dep in $("$RE" -d "$so" | grep NEEDED | sed 's/.*\[\(.*\)\].*/\1/'); do
        [ "$dep" = "libc++_shared.so" ] && continue
        found=$(find "$NATIVE" -name "$dep" -not -path '*/CMakeFiles/*' | head -1)
        [ -n "$found" ] && queue+=("$found")
    done
done
cp "$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so" "$W/stage/lib/arm64-v8a/"
"$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip" --strip-unneeded "$W/stage/lib/arm64-v8a/"*.so || echo "strip skipped"
cp -r "$ROOT/assets/." "$W/stage/assets/assets/"; cp "$ROOT/recompcontrollerdb.txt" "$W/stage/assets/"
# The Chiaro fonts (CJK, ~8.5 MB) are leftovers from the Goemon base and are never loaded.
rm -f "$W/stage/assets/assets/ChiaroBold.otf" "$W/stage/assets/assets/ChiaroNormal.otf"
cp "$W/dex/classes.dex" "$W/stage/"

SYSLIBS="libc.so libm.so libdl.so liblog.so libandroid.so libvulkan.so libOpenSLES.so libGLESv1_CM.so libGLESv2.so libEGL.so libaaudio.so libmediandk.so libz.so"
for so in "$W/stage/lib/arm64-v8a/"*.so; do
    for dep in $("$RE" -d "$so" | grep NEEDED | sed 's/.*\[\(.*\)\].*/\1/'); do
        [ -f "$W/stage/lib/arm64-v8a/$dep" ] || [[ " $SYSLIBS " == *" $dep "* ]] || { echo "MISSING library $dep needed by $(basename "$so")"; exit 1; }
    done
done
cp "$W/base.apk" "$W/unaligned.apk"
(cd "$W/stage" && zip -qr -0 "$W/unaligned.apk" lib && zip -qr "$W/unaligned.apk" assets classes.dex)
"$BT/zipalign" -f -P 16 4 "$W/unaligned.apk" "$W/aligned.apk"
KS="$HERE/debug.keystore"
[ -f "$KS" ] || keytool -genkeypair -keystore "$KS" -storepass android -keypass android -alias androiddebugkey \
    -dname "CN=Android Debug,O=Android,C=US" -keyalg RSA -keysize 2048 -validity 10000 >/dev/null 2>&1
"$BT/apksigner" sign --ks "$KS" --ks-pass pass:android --key-pass pass:android --out "$OUT/MI64Recomp.apk" "$W/aligned.apk"
"$BT/apksigner" verify "$OUT/MI64Recomp.apk" && ls -l "$OUT/MI64Recomp.apk"
