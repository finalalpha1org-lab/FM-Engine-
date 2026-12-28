# FM Engine — Android game template

The FM Engine exporter (`fm_editor --export android`, or **Export Game → Android** in the editor)
copies this Gradle project, writes the game bundle into `app/src/main/assets/data/` and the game's
identity into `fm-export.properties`, then builds it:

    gradle assembleDebug            # debug-signed APK: app/build/outputs/apk/debug/app-debug.apk
    gradle assembleRelease          # with keystore=... in fm-export.properties (Play Store)

Requirements: JDK 17, Gradle 8.7+, Android SDK platform 34 (`ANDROID_HOME`). The player is
`MainActivity.java`: the system WebView (Chromium) runs the exported game — the C++ engine
compiled to WebAssembly — from the APK's assets, without any network permission.
