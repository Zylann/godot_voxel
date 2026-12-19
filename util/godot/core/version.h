#ifndef ZN_GODOT_VERSION_H
#define ZN_GODOT_VERSION_H

#if defined(ZN_GODOT)

#include <core/version.h>

// In Godot versions prior to 4.5, version macros were mismatching with GodotCpp.
// We define them so we can use the same macros as in extension builds, 
// and I prefer when it's prefixed so it's clear what the macro is referring to.

#ifndef GODOT_VERSION_MAJOR
#define GODOT_VERSION_MAJOR VERSION_MAJOR
#endif

#ifndef GODOT_VERSION_MINOR
#define GODOT_VERSION_MINOR VERSION_MINOR
#endif

// Module builds support Godot 4.7 and later. Version guards for older versions have been removed.
#if GODOT_VERSION_MAJOR == 4 && GODOT_VERSION_MINOR < 7
#error "The voxel module requires Godot 4.7 or later."
#endif

#elif defined(ZN_GODOT_EXTENSION)

#include <godot_cpp/core/version.hpp>

#endif // ZN_GODOT_EXTENSION

#endif // ZN_GODOT_VERSION_H
