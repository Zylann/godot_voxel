#ifndef ZN_PROFILING_H
#define ZN_PROFILING_H

#if defined(ZN_GODOT)
#include "godot/core/version.h"

// Godot supports Tracy, but doesn't define global preprocessor symbols to let us detect it, instead it defines them in
// generated headers. This is to avoid recompiling the whole engine, as not every file uses it. But then, we have to
// include that header, regardless of profiling being enabled or not.
#include "core/profiling/profiling.h"

#endif

#if defined(TRACY_ENABLE)

#include <tracy/Tracy.hpp>

#define ZN_PROFILER_ENABLED

#define ZN_PROFILE_SCOPE() ZoneScoped
#define ZN_PROFILE_SCOPE_NAMED(name) ZoneScopedN(name)

#ifdef GODOT_USE_TRACY
#define ZN_PROFILE_MARK_FRAME()
#else
// Only define our own frame tracking when Tracy is enabled from our own integration instead of Godot's.
#define ZN_PROFILE_MARK_FRAME() FrameMark
#endif

#define ZN_PROFILE_SET_THREAD_NAME(name) tracy::SetThreadName(name)
#define ZN_PROFILE_PLOT(name, number) TracyPlot(name, number)
#define ZN_PROFILE_MESSAGE(message) TracyMessageL(message)
#define ZN_PROFILE_MESSAGE_DYN(message, size) TracyMessage(message, size)

#elif defined(ZN_GODOT) && (defined(GODOT_USE_PERFETTO) || defined(GODOT_USE_INSTRUMENTS))

// The engine was built with another profiler Godot supports (`profiler=perfetto` or `profiler=instruments`).
// Forward zones to it. Plots, messages and thread names have no equivalent there.
// `__func__` is a static array, which Perfetto accepts as a static string.
#define ZN_PROFILE_SCOPE() GodotProfileZone(__func__)
#define ZN_PROFILE_SCOPE_NAMED(name) GodotProfileZone(name)
#define ZN_PROFILE_MARK_FRAME()
#define ZN_PROFILE_PLOT(name, number)
#define ZN_PROFILE_MESSAGE(message)
#define ZN_PROFILE_MESSAGE_DYN(message, size)
#define ZN_PROFILE_SET_THREAD_NAME(name)

#else

#define ZN_PROFILE_SCOPE()
// Name must be static const char* (usually string litteral)
#define ZN_PROFILE_SCOPE_NAMED(name)
#define ZN_PROFILE_MARK_FRAME()
#define ZN_PROFILE_PLOT(name, number)
#define ZN_PROFILE_MESSAGE(message)
// Name must be const char*. An internal copy will be made so it can be temporary.
// Size does not include the terminating character.
#define ZN_PROFILE_MESSAGE_DYN(message, size)
// Name must be const char*. An internal copy will be made so it can be temporary.
#define ZN_PROFILE_SET_THREAD_NAME(name)

#endif

/*
To add Tracy support, clone it under thirdparty/tracy, and add the following lines in core/SCsub:

```
# tracy library
env.Append(CPPDEFINES="TRACY_ENABLE")
env_thirdparty.Append(CPPDEFINES="TRACY_ENABLE")
env_thirdparty.add_source_files(env.core_sources, ["#thirdparty/tracy/TracyClient.cpp"])
```
*/

#endif // ZN_PROFILING_H
