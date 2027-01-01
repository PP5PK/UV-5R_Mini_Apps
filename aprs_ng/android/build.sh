#!/usr/bin/env bash
# Builds the phone app without Android Studio: android/build.sh key.p12 out.apk, with the key's password in KEY_PASS.
# With a third name, an APK that is not signed yet, it only signs that one: on any computer with a JDK. To build it takes an x86-64 one or a
# Mac, as Google's aapt2 is for no other; with UNSIGNED=1 and any key.p12 name it stops before the signing.
# Needs a JDK, 17 or newer (a JRE has no compiler; on Debian: default-jdk-headless), curl, unzip and zip. The parts come from Maven once, into android/lib (not in the repository).
# A new key: keytool -genkeypair -keystore key.p12 -storetype PKCS12 -alias aprsng -keyalg RSA -keysize 3072 -validity 20000
# Keep it, and out of the repository: a phone takes an update only with the same key.
set -euo pipefail
key=$(realpath -m "$1"); out=$(realpath -m "$2"); ready=${3:+$(realpath "$3")}
[ -n "${UNSIGNED:-}" ] || : "${KEY_PASS:?}"
cd "$(dirname "$(realpath "$0")")"
NAME=1.1 CODE=2
AAPT=8.13.2-14304508 R8=8.13.19 SIG=8.13.2 ANDROID=15-robolectric-14663667
google=https://dl.google.com/dl/android/maven2/com/android/tools
central=https://repo.maven.apache.org/maven2/org/robolectric/android-all
java --list-modules 2>/dev/null | grep "^jdk.compiler" > /dev/null || { echo "This Java is not a JDK, 17 or newer. On Debian: sudo apt install default-jdk-headless" >&2; exit 1; }
mkdir -p lib
get() { [ -s "lib/$1" ] || { curl -fsSL -o "lib/$1.part" "$2" && mv "lib/$1.part" "lib/$1"; }; }
get apksig.jar "$google/build/apksig/$SIG/apksig-$SIG.jar"
sign() { java -cp lib/apksig.jar Sign.java "$1" "$out" "$key"; echo "$out: $(wc -c < "$out" | tr -d ' ') bytes, signed"; }
if [ -n "$ready" ]; then sign "$ready"; exit; fi
case $(uname -s)-$(uname -m) in
Darwin-* | Linux-x86_64) ;;
*) echo "This computer ($(uname -m)) cannot build it, only sign: give an unsigned APK as the third name" >&2; exit 1 ;;
esac
case $(uname -s) in Darwin) os=osx ;; *) os=linux ;; esac
get android.jar "$central/$ANDROID/android-all-$ANDROID.jar"
get aapt2.jar "$google/build/aapt2/$AAPT/aapt2-$AAPT-$os.jar"
get r8.jar "$google/r8/$R8/r8-$R8.jar"
[ -x lib/aapt2 ] || { unzip -oq lib/aapt2.jar aapt2 -d lib; chmod +x lib/aapt2; }
rm -rf out; mkdir -p out/gen out/classes out/dex
lib/aapt2 compile --dir res -o out/res.zip
lib/aapt2 link -I lib/android.jar --manifest AndroidManifest.xml --java out/gen --min-sdk-version 26 --target-sdk-version 34 \
	--version-code "$CODE" --version-name "$NAME" -o out/app.apk out/res.zip
javac -nowarn --release 8 -Xlint:-options -cp lib/android.jar -d out/classes $(find src test out/gen -name '*.java')
java -cp out/classes net.pp5pk.aprsng.AnnouncementTest
java -cp lib/r8.jar com.android.tools.r8.D8 --release --min-api 26 --lib lib/android.jar --output out/dex \
	$(find out/classes -name '*.class' ! -name '*Test*')
(cd out/dex && zip -q -X ../app.apk classes.dex)
if [ -n "${UNSIGNED:-}" ]; then cp out/app.apk "$out"; echo "$out: version $NAME, not signed"; else sign out/app.apk; fi
