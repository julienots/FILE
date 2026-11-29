#!/usr/bin/env bash
# Construit l'APK de Sémo sans Gradle (javac + d8 + aapt2 + apksigner).
# Prérequis : JDK 17+, Android SDK (platforms;android-35, build-tools;35.0.0).
set -euo pipefail
cd "$(dirname "$0")"
SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-/opt/android-sdk}}"
BT="$SDK/build-tools/35.0.0"; JAR="$SDK/platforms/android-35/android.jar"
OUT=build; rm -rf "$OUT"; mkdir -p "$OUT"/{assets,classes,gen,dex}
# assets : le jeu, avec Three.js embarqué (fonctionne hors connexion)
sed -e 's#https://cdnjs.cloudflare.com/ajax/libs/three.js/r128/three.min.js#three.min.js#' \
    -e 's#https://cdn.jsdelivr.net/npm/three@0.128.0/examples/js/[a-z]*/##' ../index.html > "$OUT/assets/index.html"
grep -q 'src="three.min.js"' "$OUT/assets/index.html"
! grep -q 'https://cdn' "$OUT/assets/index.html"
cp assets-static/*.js "$OUT/assets/"
"$BT/aapt2" compile --dir res -o "$OUT/res.zip"
"$BT/aapt2" link -o "$OUT/unsigned.apk" -I "$JAR" --manifest AndroidManifest.xml \
  -A "$OUT/assets" --java "$OUT/gen" "$OUT/res.zip"
javac -source 17 -target 17 -nowarn -classpath "$JAR" -d "$OUT/classes" $(find src "$OUT/gen" -name '*.java')
"$BT/d8" --release --min-api 26 --lib "$JAR" --output "$OUT/dex" $(find "$OUT/classes" -name '*.class')
(cd "$OUT/dex" && zip -q ../unsigned.apk classes.dex)
"$BT/zipalign" -f -p 4 "$OUT/unsigned.apk" "$OUT/aligned.apk"
"$BT/apksigner" sign --ks semo.jks --ks-pass pass:"${SEMO_KS_PASS:-semoule-grain}" \
  --out ../Semo.apk "$OUT/aligned.apk"
"$BT/apksigner" verify ../Semo.apk && echo "OK -> $(cd .. && pwd)/Semo.apk"
