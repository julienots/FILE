#!/usr/bin/env bash
# Construit l'APK sans Gradle : aapt + javac + dx + zipalign + apksigner.
# Prérequis (Debian/Ubuntu) : apt install aapt dalvik-exchange zipalign apksigner openjdk-17-jdk
# ANDROID_JAR : un android.jar contenant resources.arsc (SDK plateforme, ou android-all de Robolectric).
set -euo pipefail
cd "$(dirname "$0")"
: "${ANDROID_JAR:?Définir ANDROID_JAR=/chemin/vers/android.jar}"
OUT=build; rm -rf $OUT; mkdir -p $OUT/gen $OUT/classes
aapt package -f -m -J $OUT/gen -M AndroidManifest.xml -S res -I "$ANDROID_JAR" -F $OUT/unsigned.apk
javac -encoding UTF-8 --release 8 -Xlint:-options -classpath "$ANDROID_JAR" \
  -d $OUT/classes $(find src $OUT/gen -name '*.java')
dalvik-exchange --dex --min-sdk-version=21 --output=$OUT/classes.dex $OUT/classes
(cd $OUT && zip -q -j unsigned.apk classes.dex)
zipalign -f -p 4 $OUT/unsigned.apk $OUT/aligned.apk
apksigner sign --ks keystore/trilili.jks --ks-pass pass:${TRILILI_KS_PASS:-trilili-calc} \
  --out $OUT/TriliCalc.apk $OUT/aligned.apk
apksigner verify -v $OUT/TriliCalc.apk | head -4
echo "APK : $OUT/TriliCalc.apk"
