#pragma once
// FM Engine — version information.
//
// Mirrors Godot's core/version.h (MIT licensed): version constants used by
// Engine::getVersionInfo(). FM_VERSION_HASH and FM_VERSION_TIMESTAMP are left
// empty by default; build scripts may override them (e.g. via -DFM_VERSION_HASH="...").

#define FM_VERSION_MAJOR 1
#define FM_VERSION_MINOR 0
#define FM_VERSION_PATCH 0
#define FM_VERSION_HEX 0x010000
#define FM_VERSION_STATUS "stable"
#define FM_VERSION_BUILD 1

#ifndef FM_VERSION_HASH
#define FM_VERSION_HASH ""
#endif

#ifndef FM_VERSION_TIMESTAMP
#define FM_VERSION_TIMESTAMP ""
#endif
