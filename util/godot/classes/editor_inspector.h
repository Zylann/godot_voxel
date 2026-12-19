#ifndef ZN_GODOT_EDITOR_INSPECTOR_H
#define ZN_GODOT_EDITOR_INSPECTOR_H

#if defined(ZN_GODOT)

#include "../core/version.h"

#include <editor/inspector/editor_inspector.h>

#elif defined(ZN_GODOT_EXTENSION)
#include <godot_cpp/classes/editor_inspector.hpp>
using namespace godot;
#endif

#endif // ZN_GODOT_EDITOR_INSPECTOR_H
