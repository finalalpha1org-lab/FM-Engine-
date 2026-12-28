# FM Engine — iOS game template

The FM Engine exporter (`fm_editor --export ios`, or **Export Game → iOS** in the editor) copies
this CMake project, writes the game bundle into `data/` and the game's identity into
`fm-export.cmake`, and on a Mac with Xcode builds it:

    cmake -S . -B build -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphonesimulator
    cmake --build build --config Release -- CODE_SIGNING_ALLOWED=NO      # Simulator .app

    cmake -S . -B build -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
          -DCMAKE_XCODE_ATTRIBUTE_DEVELOPMENT_TEAM=<your team id>
    cmake --build build --config Release -- -allowProvisioningUpdates   # iPhone / iPad (.ipa)

Or open `build/FMGame.xcodeproj` in Xcode and Run / Archive. Requirements: macOS, Xcode 15+,
CMake 3.21+. iPhone builds need an Apple developer team (Apple's signing rules).
The player is `main.mm`: WKWebView runs the exported game — the C++ engine compiled to
WebAssembly — from the app bundle through a `fmgame://` scheme handler, without network access.
