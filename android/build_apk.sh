#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
SDK_DIR="${ANDROID_SDK_CACHE:-/tmp/android_sdk}"
BUILD_DIR="${ANDROID_BUILD_DIR:-/tmp/rayseed_apk_build}"
OUT_APK="${1:-$ROOT_DIR/RaySeed_Noclip_DDGI.apk}"

mkdir -p "$SDK_DIR" "$BUILD_DIR/lib/arm64-v8a" "$BUILD_DIR/assets"

# 1. Fetch Android API 34 android.jar if missing
ANDROID_JAR="$(find "$SDK_DIR" -name "android.jar" 2>/dev/null | head -n 1 || true)"
if [ -z "$ANDROID_JAR" ]; then
    echo "[RaySeed Android] Downloading android.jar (API 34)..."
    curl -fL "https://dl.google.com/android/repository/platform-34-ext12_r01.zip" -o "$SDK_DIR/platform34.zip"
    python3 -c "import zipfile; z=zipfile.ZipFile('$SDK_DIR/platform34.zip'); [z.extract(n,'$SDK_DIR') for n in z.namelist() if n.endswith('android.jar')]"
    rm -f "$SDK_DIR/platform34.zip"
    ANDROID_JAR="$(find "$SDK_DIR" -name "android.jar" | head -n 1)"
fi

# 2. Fetch NDK r25c sysroot + native_app_glue + compiler-rt builtins if missing
NDK_DIR="$SDK_DIR/android-ndk-r25c"
if [ ! -d "$NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64/sysroot" ]; then
    echo "[RaySeed Android] Downloading NDK r25c sysroot & native_app_glue..."
    curl -fL "https://dl.google.com/android/repository/android-ndk-r25c-linux.zip" -o "$SDK_DIR/ndk.zip"
    python3 - << PYEOF
import zipfile
with zipfile.ZipFile("$SDK_DIR/ndk.zip") as z:
    for n in z.namelist():
        if ("/sysroot/" in n and ("/usr/include/" in n or "/usr/lib/aarch64-linux-android/" in n)) \
           or "/sources/android/native_app_glue/" in n \
           or "libclang_rt.builtins-aarch64-android.a" in n:
            z.extract(n, "$SDK_DIR")
PYEOF
    rm -f "$SDK_DIR/ndk.zip"
fi

NDK_SYS="$NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64/sysroot"
GLUE="$NDK_DIR/sources/android/native_app_glue"
RT_BUILTINS="$(find "$SDK_DIR" -name "libclang_rt.builtins-aarch64-android.a" | head -n 1)"

# 3. Compile shaders (SW-BVH + HW-RT VK_KHR_ray_query)
echo "[RaySeed Android] Compiling Vulkan 1.2 + HW-RT DDGI shaders..."
(cd "$ROOT_DIR" && bash "$ROOT_DIR/engine/build_shaders.sh")

# 4. Compile librayseed.so (arm64-v8a, Android API 30+)
echo "[RaySeed Android] Compiling librayseed.so (aarch64-linux-android30)..."
mkdir -p "$ROOT_DIR/engine/build/android"
clang++ -target aarch64-linux-android30 \
  --sysroot="$NDK_SYS" \
  -isystem "$NDK_SYS/usr/include/c++/v1" \
  -isystem "$NDK_SYS/usr/include/aarch64-linux-android" \
  -isystem "$NDK_SYS/usr/include" \
  -I"$GLUE" \
  -I"$ROOT_DIR/engine/src" \
  -I"$ROOT_DIR/engine/external/stb" \
  -I"$ROOT_DIR/engine/external/tinyobjloader" \
  -I"$ROOT_DIR/engine/external/miniaudio" \
  -std=c++20 -O2 -DNDEBUG -DRAYSEED_SHIPPING -DVK_USE_PLATFORM_ANDROID_KHR \
  -fPIC -fno-omit-frame-pointer \
  -c "$ROOT_DIR/engine/src/android_main.cpp" -o "$ROOT_DIR/engine/build/android/android_main.o"

clang -target aarch64-linux-android30 \
  --sysroot="$NDK_SYS" \
  -I"$GLUE" -O2 -fPIC \
  -c "$GLUE/android_native_app_glue.c" -o "$ROOT_DIR/engine/build/android/native_app_glue.o"

clang++ -target aarch64-linux-android30 \
  --sysroot="$NDK_SYS" \
  -fuse-ld=lld -shared -nodefaultlibs \
  -Wl,-soname,librayseed.so \
  -Wl,--build-id=sha1 \
  -Wl,-u,ANativeActivity_onCreate \
  -L"$NDK_SYS/usr/lib/aarch64-linux-android/30" \
  -L"$NDK_SYS/usr/lib/aarch64-linux-android" \
  "$ROOT_DIR/engine/build/android/android_main.o" \
  "$ROOT_DIR/engine/build/android/native_app_glue.o" \
  "$NDK_SYS/usr/lib/aarch64-linux-android/libc++_static.a" \
  "$NDK_SYS/usr/lib/aarch64-linux-android/libc++abi.a" \
  "$RT_BUILTINS" \
  -landroid -llog -lm -ldl -lc \
  -o "$ROOT_DIR/engine/build/android/librayseed.so"

llvm-strip --strip-unneeded "$ROOT_DIR/engine/build/android/librayseed.so" 2>/dev/null || true

# 5. Stage assets & package APK
echo "[RaySeed Android] Staging assets & packaging APK..."
rm -rf "$BUILD_DIR/assets"
mkdir -p "$BUILD_DIR/assets/project/noclip_starter" \
         "$BUILD_DIR/assets/engine/assets/sky" \
         "$BUILD_DIR/assets/engine/assets/fonts" \
         "$BUILD_DIR/assets/engine/assets/luts" \
         "$BUILD_DIR/assets/engine/shaders/rt"

cp "$ROOT_DIR/project/noclip_starter/scene.json" "$BUILD_DIR/assets/project/noclip_starter/"
cp "$ROOT_DIR/engine/assets/sky/kloofendal_48d_partly_cloudy_puresky_2k.hdr" "$BUILD_DIR/assets/engine/assets/sky/"
cp "$ROOT_DIR/engine/assets/fonts/JetBrainsMono-Medium.ttf" "$BUILD_DIR/assets/engine/assets/fonts/"
cp "$ROOT_DIR/engine/assets/fonts/JetBrainsMono-Regular.ttf" "$BUILD_DIR/assets/engine/assets/fonts/"
cp "$ROOT_DIR/engine/assets/luts/"*.cube "$BUILD_DIR/assets/engine/assets/luts/"
cp "$ROOT_DIR/engine/shaders/"*.spv "$BUILD_DIR/assets/engine/shaders/"
cp "$ROOT_DIR/engine/shaders/rt/"*.spv "$BUILD_DIR/assets/engine/shaders/rt/"
cp "$ROOT_DIR/engine/build/android/librayseed.so" "$BUILD_DIR/lib/arm64-v8a/librayseed.so"

if [ ! -f "$BUILD_DIR/debug.p12" ]; then
    keytool -genkeypair -v -keystore "$BUILD_DIR/debug.p12" -storetype PKCS12 \
      -storepass android -keypass android -alias rayseeddebug \
      -keyalg RSA -keysize 2048 -validity 10000 \
      -dname "CN=RaySeed Debug, OU=Mobile, O=RaySeed, L=Local, S=NA, C=US"
fi

rm -f "$BUILD_DIR/unsigned.apk" "$BUILD_DIR/aligned.apk" "$OUT_APK"
aapt package -f -M "$ROOT_DIR/android/AndroidManifest.xml" -A "$BUILD_DIR/assets" -I "$ANDROID_JAR" -F "$BUILD_DIR/unsigned.apk"
(cd "$BUILD_DIR" && aapt add unsigned.apk lib/arm64-v8a/librayseed.so)
zipalign -f -p 4 "$BUILD_DIR/unsigned.apk" "$BUILD_DIR/aligned.apk"
apksigner sign --ks "$BUILD_DIR/debug.p12" --ks-type PKCS12 --ks-pass pass:android --key-pass pass:android --out "$OUT_APK" "$BUILD_DIR/aligned.apk"
apksigner verify "$OUT_APK"
echo "[RaySeed Android] Built signed APK: $OUT_APK ($(du -h "$OUT_APK" | cut -f1))"
