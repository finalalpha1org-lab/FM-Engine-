# FM Engine — iOS game template (filled in by the FM Engine exporter: fm-export.cmake + data/).
#
#   cmake -S . -B build -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphonesimulator
#   cmake --build build --config Release -- CODE_SIGNING_ALLOWED=NO        # simulator
#
#   cmake -S . -B build -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
#         -DCMAKE_XCODE_ATTRIBUTE_DEVELOPMENT_TEAM=<team id>                  # iPhone / iPad
#   cmake --build build --config Release -- -allowProvisioningUpdates
#
# The app (main.mm) shows the exported game bundle (data/) in a WKWebView through a
# WKURLSchemeHandler (fmgame://game/...): WebAssembly + WebGL2, no network access.
cmake_minimum_required(VERSION 3.21)

include(${CMAKE_CURRENT_SOURCE_DIR}/fm-export.cmake OPTIONAL)
if(NOT DEFINED FM_APP_NAME)
    set(FM_APP_NAME "FM Game")
endif()
if(NOT DEFINED FM_APP_SLUG)
    set(FM_APP_SLUG "FMGame")
endif()
if(NOT DEFINED FM_BUNDLE_ID)
    set(FM_BUNDLE_ID "com.fmengine.game")
endif()
if(NOT DEFINED FM_VERSION)
    set(FM_VERSION "1.0.0")
endif()
if(NOT DEFINED FM_VERSION_CODE)
    set(FM_VERSION_CODE "1")
endif()
if(NOT DEFINED FM_ORIENTATION)
    set(FM_ORIENTATION "landscape")
endif()

set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum iOS version")
project(FMGame LANGUAGES C CXX OBJC OBJCXX)

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/data/index.html")
    message(FATAL_ERROR "data/index.html is missing: export the game from FM Engine (fm_editor --export ios) to fill in data/")
endif()

if(FM_ORIENTATION STREQUAL "portrait")
    set(FM_ORIENTATIONS "<string>UIInterfaceOrientationPortrait</string>")
elseif(FM_ORIENTATION STREQUAL "sensor")
    set(FM_ORIENTATIONS "<string>UIInterfaceOrientationPortrait</string><string>UIInterfaceOrientationLandscapeLeft</string><string>UIInterfaceOrientationLandscapeRight</string>")
else()
    set(FM_ORIENTATIONS "<string>UIInterfaceOrientationLandscapeLeft</string><string>UIInterfaceOrientationLandscapeRight</string>")
endif()

# XML-escape the display name for Info.plist.
string(REPLACE "&" "&amp;" FM_APP_NAME_XML "${FM_APP_NAME}")
string(REPLACE "<" "&lt;" FM_APP_NAME_XML "${FM_APP_NAME_XML}")
string(REPLACE ">" "&gt;" FM_APP_NAME_XML "${FM_APP_NAME_XML}")
configure_file(Info.plist.in "${CMAKE_CURRENT_BINARY_DIR}/Info.plist" @ONLY)

# The game bundle (data/) is copied into <App>.app/data by Xcode's resource copy phases: every file
# gets MACOSX_PACKAGE_LOCATION data/<sub folder> (bundle-relative on iOS), so the tree is preserved
# and the files are part of the signed bundle.
file(GLOB_RECURSE FM_DATA_FILES RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/data" "${CMAKE_CURRENT_SOURCE_DIR}/data/*")
set(FM_DATA_SOURCES "")
foreach(f IN LISTS FM_DATA_FILES)
    get_filename_component(sub "${f}" DIRECTORY)
    if(sub STREQUAL "")
        set(loc "data")
    else()
        set(loc "data/${sub}")
    endif()
    set(src "${CMAKE_CURRENT_SOURCE_DIR}/data/${f}")
    set_source_files_properties("${src}" PROPERTIES MACOSX_PACKAGE_LOCATION "${loc}")
    list(APPEND FM_DATA_SOURCES "${src}")
endforeach()
list(LENGTH FM_DATA_SOURCES FM_DATA_COUNT)
message(STATUS "FM game bundle: ${FM_DATA_COUNT} files -> ${FM_APP_SLUG}.app/data")

add_executable(${FM_APP_SLUG} MACOSX_BUNDLE main.mm ${FM_DATA_SOURCES})
target_compile_options(${FM_APP_SLUG} PRIVATE -fobjc-arc)
target_link_libraries(${FM_APP_SLUG} PRIVATE "-framework UIKit" "-framework WebKit" "-framework Foundation")
set_target_properties(${FM_APP_SLUG} PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${FM_BUNDLE_ID}"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
    XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "15.0"
    XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC YES
    XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Automatic"
    XCODE_ATTRIBUTE_ENABLE_BITCODE NO)
