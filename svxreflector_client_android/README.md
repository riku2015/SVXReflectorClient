# Android build

Full and POC belong to the same application. Build this `svxreflector_client_android/` folder as an Android Studio project. Keep the shared core, the UI texts and `third_party/opus-1.5.2/` in place at the release root.

## Tools

These versions are pinned in `svxreflector_client_android/app/build.gradle` and the root
`build.gradle`; install exactly these:

- Android Gradle Plugin `8.7.3`. AGP 8.7 requires **Gradle 8.9 or later** and **JDK 17**. This
  release ships no Gradle Wrapper, so install a Gradle 8.9+ distribution and run it with JDK 17
  on `JAVA_HOME`.
- `compileSdk 35`, `targetSdk 35`, `minSdk 22`; ABIs `armeabi-v7a` and `arm64-v8a`.
- NDK `30.0.16248370` and Android SDK CMake `4.1.2` (both pinned in `app/build.gradle`).
- Java source/target compatibility `11` (AGP 8.x compiles with JDK 17 while targeting Java 11).
- Gradle dependencies are fetched on the first build from the repositories in `settings.gradle`
  (google, mavenCentral). There is no Gradle Wrapper or local keystore in the release.

## Clean-machine SDK setup

Install the Android command-line tools, then install the exact SDK parts pinned in
`app/build.gradle`:

```sh
export JAVA_HOME=/path/to/jdk-17
export ANDROID_HOME="$HOME/Android/Sdk"
export PATH="$ANDROID_HOME/cmdline-tools/latest/bin:$ANDROID_HOME/platform-tools:$PATH"

sdkmanager --licenses
sdkmanager --install "platform-tools" "platforms;android-35" \
  "build-tools;35.0.0" "ndk;30.0.16248370" "cmake;4.1.2"
```

`build-tools;35.0.0` is the default for AGP 8.7.3. If `sdkmanager` reports that the pinned NDK
or CMake version is not available on the stable channel, add `--channel=3` (preview/canary) to
that install command. Do not silently substitute a different version: `app/build.gradle` pins
`30.0.16248370` and `4.1.2`. Instead of `ANDROID_HOME` you may point AGP at the SDK with a
`local.properties` file containing `sdk.dir=/path/to/Android/Sdk` (do not commit it).

## Debug APK

Open the Android folder in Android Studio, sync Gradle and select **Build → Build Bundle(s) / APK(s) → Build APK(s)**, or run from the root of the release tree with the environment above:

```sh
gradle -p svxreflector_client_android :app:assembleDebug
```

Result: `svxreflector_client_android/app/build/outputs/apk/debug/app-debug.apk`. The application uses the `armeabi-v7a` and `arm64-v8a` ABIs. The debug signature is created in your own build environment; it cannot update a package signed with a different key. Do not publish the signing key or a local `local.properties` file.

The Java and native NDK parts have been checked separately. Gradle packaging or installation has not been checked from this release copy. `app/src/test/` contains separately run host and offline tests; Java `main` tests do not start automatically as JUnit tests.

**Platform build guides:** [macOS](../svxreflector_client_macos/README.md) · [Windows](../svxreflector_client_windows/README.md) · [Android](../svxreflector_client_android/README.md) · [iOS](../svxreflector_client_ios/README.md) · [Linux](../svxreflector_client_linux/README.md)

[V1 security limitations](../SECURITY.md) · [License](../LICENSE)