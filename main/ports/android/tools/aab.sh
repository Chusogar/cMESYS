# aab.sh - sourced by build_apk.sh and build_arcade.sh with PLAY=1: an Android
# App Bundle (.aab) for Google Play instead of an APK, from the same pieces.
#
#   aab_link <manifest> <out> <assets> <res dir>...   resources as protobuf
#       (aapt2 --proto-format) and R.java in <out>/gen (later dirs override)
#   aab_bundle <out> <dex> <aab>                      the base module, signed
#
# The bundle: BundleConfig.pb (bundletool 1.17.2's version, as Gradle's; the
# splits by ABI, density and language are bundletool's defaults) and base/
# (manifest/, resources.pb, res/, assets/, dex/, lib/). Signed with the upload
# key: $CMESYS_UPLOAD_KEYSTORE, its password in $CMESYS_UPLOAD_PASS (default
# build/android/upload.jks and upload.pass, made on the first run: keep both,
# Play knows the app's uploads by that key). Check one with Google's
# bundletool: java -jar bundletool.jar validate --bundle <aab>.
AAPT2="${AAPT2:-aapt2}"
UPLOAD_KS="${CMESYS_UPLOAD_KEYSTORE:-$ROOT/build/android/upload.jks}"
UPLOAD_PASS_FILE="$ROOT/build/android/upload.pass"
if [ -z "${CMESYS_UPLOAD_PASS:-}" ]; then
    if [ ! -f "$UPLOAD_KS" ]; then
        mkdir -p "$(dirname "$UPLOAD_KS")"
        head -c 18 /dev/urandom | base64 | tr -d '/+=' > "$UPLOAD_PASS_FILE"
        keytool -genkeypair -keystore "$UPLOAD_KS" -storepass "$(cat "$UPLOAD_PASS_FILE")" \
            -keypass "$(cat "$UPLOAD_PASS_FILE")" -alias upload -keyalg RSA -keysize 4096 -validity 10000 \
            -dname "CN=cMESYS, O=Chusogar" >/dev/null 2>&1
        echo "upload key: $UPLOAD_KS (password in $UPLOAD_PASS_FILE): keep them" >&2
    fi
    CMESYS_UPLOAD_PASS="$(cat "$UPLOAD_PASS_FILE")"
fi

aab_link() {
    local manifest=$1 out=$2 assets=$3; shift 3
    rm -rf "$out/flat" "$out/aab" "$out/gen"
    mkdir -p "$out/flat" "$out/aab" "$out/gen"
    local n=0 flats=""
    for d in "$@"; do
        n=$((n + 1))
        "$AAPT2" compile --dir "$d" -o "$out/flat/$n.zip"
        flats="$flats -R $out/flat/$n.zip"
    done
    "$AAPT2" link --proto-format -o "$out/aab/proto.apk" -I "$JAR" --manifest "$manifest" \
        --min-sdk-version 24 --target-sdk-version 35 --auto-add-overlay \
        --java "$out/gen" --custom-package com.chusogar.cmesys.app -A "$assets" $flats
}

aab_bundle() {
    local out=$1 dex=$2 aab=$3
    local b="$out/aab/bundle"
    rm -rf "$b" "$aab"
    mkdir -p "$b/base/manifest" "$b/base/dex"
    (cd "$b/base" && unzip -q ../../proto.apk)
    mv "$b/base/AndroidManifest.xml" "$b/base/manifest/"
    cp "$dex" "$b/base/dex/classes.dex"
    cp -r "$out/lib" "$b/base/lib"
    # BundleConfig { bundletool { version: "1.17.2" } }
    printf '\x0a\x08\x12\x061.17.2' > "$b/BundleConfig.pb"
    (cd "$b" && zip -q -X -D -r "$aab" BundleConfig.pb base)
    jarsigner -sigalg SHA256withRSA -digestalg SHA-256 -keystore "$UPLOAD_KS" \
        -storepass "$CMESYS_UPLOAD_PASS" -keypass "$CMESYS_UPLOAD_PASS" "$aab" upload >/dev/null
    jarsigner -verify "$aab" >/dev/null && echo "$aab ($(stat -c %s "$aab") bytes)"
}
