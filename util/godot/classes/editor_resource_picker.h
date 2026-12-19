#ifndef ZN_GODOT_EDITOR_RESOURCE_PICKER_H
#define ZN_GODOT_EDITOR_RESOURCE_PICKER_H

#if defined(ZN_GODOT)

#include "../core/version.h"

#include <editor/inspector/editor_resource_picker.h>

#elif defined(ZN_GODOT_EXTENSION)
#include <godot_cpp/classes/editor_resource_picker.hpp>
using namespace godot;
#endif

#endif // ZN_GODOT_EDITOR_RESOURCE_PICKER_H
