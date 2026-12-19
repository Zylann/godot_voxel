#ifndef ZN_GODOT_CALLABLE_H
#define ZN_GODOT_CALLABLE_H

#if defined(ZN_GODOT)
#include "version.h"

#include <core/object/callable_mp.h>

#elif defined(ZN_GODOT_EXTENSION)
#include <godot_cpp/variant/callable_method_pointer.hpp>
#endif

#endif // ZN_GODOT_CALLABLE_H
