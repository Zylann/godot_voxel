# Voxel Tools for Godot: code audit

**Repository:** `Zylann/godot_voxel`, branch `master`, commit `5c13111d` (2026-12-11, "Don't load terrain until there is a viewer when using VLT Octree mode").
**Scope:** a clean-code and optimisation audit of the module as a library. It does not look at how any particular game uses it.
**Size:** about 124,000 lines of C++ outside `thirdparty/` (util 24k, terrain 25k, generators 19k, meshers 16.5k, editor 13k, tests 9k, streams 8k, storage 8k, edition 8k, engine 5.5k).
**Method and coverage:** three passes. The first read roughly 7,000 lines in depth (storage, threading, the stream parsers, Transvoxel, the blocky mesher, the main-thread paths of `VoxelLodTerrain`) and swept the rest with grep (#1-#23). The second read the subsystems the first had only swept, roughly another 7,000 lines (section F, #24-#41). The third read every remaining line of every file outside `thirdparty/`: C++, GLSL, the Python and GDScript tools, the CI workflows and the doc build (section G, #42-#102, and the appendix, section H). Every finding cites a line read at this commit, and every citation in sections G and H was checked mechanically against the source.

- **Confirmed** means the code at the cited line does what I describe.
- **Confirmed (structure / mechanism / code path / code order / math)** means the code is shaped as described, but the runtime effect was not reproduced.
- **Plausible** means the mechanism is in the code, but I did not show an input where it changes the result.
- **Needs measurement** marks performance findings judged by inspection only. I did not build or profile the module.

The maintainer annotates known debt heavily: grep finds about 1,000 lines carrying `TODO`/`Optimize`/`Slow` markers, about 250 of them in `terrain/`. Where a finding is already flagged in the code, it is marked **(known)**. Those are listed for prioritisation, not presented as discoveries.

---

## Summary

| # | Finding | Area | Kind | Confidence | Effort |
|---|---|---|---|---|---|
| 1 | `VoxelLodTerrain` passes microseconds into a millisecond timeout, so the collision budget is 1000× too long | terrain | Bug / frame stalls | Confirmed | Trivial |
| 1b | `VoxelLodTerrain`'s main-thread work has two separate budgets, and a third path with none | terrain | Frame stalls | Confirmed (structure) | Medium |
| 2 | `VoxelBuffer::equals` compares each voxel metadata with itself | storage | Bug | Confirmed | Trivial |
| 3 | `RegionFile::load_block` size check compares a value with itself | streams | Bug | Confirmed | Trivial |
| 4 | `set_voxel(int, Vector3i, ...)` truncates 64-bit values, which corrupts 64-bit channels (and their LOD mips) | storage | Bug | Confirmed | Trivial |
| 5 | Metadata deserialisation desynchronises on an invalid position | streams | Bug | Confirmed | Small |
| 6 | `MemoryReader` reads are unchecked in release, and sizes from saves or the network are trusted | streams / net | Memory safety | Confirmed | Medium |
| 7 | Corrupt region files `CRASH_COND` the process instead of returning an error | streams | Robustness | Confirmed | Small |
| 8 | Spatial lock wake-up: a counting semaphore that accumulates posts and wakes one waiter | threading | Perf / latency | Confirmed (mechanism) | Small |
| 9 | Spatial lock's same-thread check turns a usage bug into an infinite wait | threading | Debuggability | Confirmed | Trivial |
| 10 | Thread pool picks newest-first between 200 ms re-sorts, and re-sorts under the queue mutex | threading | Scheduling | Confirmed | Medium |
| 11 | Data races on plain `bool`s in the thread pool and in `ZN_DO_ONCE` | threading | UB | Confirmed | Trivial |
| 12 | `VoxelData::copy` holds the map read lock while it runs the generator | storage | Contention | Confirmed (structure) | Medium |
| 13 | Region file growth shifts the whole file tail one sector at a time | streams | Perf, O(file) | Confirmed | Large |
| 14 | Region file header is written only at flush or close, after sectors have moved | streams | Crash safety | Confirmed (structure) | Large |
| 15 | SQLite flush drains the cache before committing, so a failed commit loses data **(known)** | streams | Durability | Confirmed | Small |
| 16 | `ZN_ASSERT` is always on, including in release inner loops | util | Perf | Confirmed / needs measurement | Small |
| 17 | `VoxelBuffer::get_size_in_bytes_for_volume` multiplies in `int` | storage | Overflow UB | Confirmed | Trivial |
| 18 | `VoxelMemoryPool` statistics drift (adds size, subtracts capacity) and a debug count underflows | storage | Bug (stats) | Confirmed | Trivial |
| 19 | Transvoxel's inner loop strides across memory **(known)**, recomputes corner gradients, and carries a stale comment | meshers | Perf / clarity | Needs measurement | Small |
|| 20 | A blocky mesh model without tangents gets all-zero tangents in the editor and indexes an empty array in exports | meshers | Memory safety / crash | Confirmed (code path) | Small ||
| 21 | Per-voxel virtual-free but branchy paths (`downscale_to`, `read_write_action`, paste) **(known)** | storage | Perf | Needs measurement | Medium |
| 22 | Test gaps for #4, #5 and #6, and one test that asserts bug #2 | tests | Coverage | Confirmed | Medium |
| 23 | Architecture: two terrain classes, 4,000-line files, raw lock/unlock pairs, never-shrinking TLS buffers | design | Maintainability | Confirmed | Large |
| 24 | Instance loading task pushes results without holding the lock (an unnamed `MutexLock` temporary) | instancing | Data race | Confirmed | Trivial |
| 25 | Instancer converts between render and data blocks by hand; two copies always give factor 1, others ignore the LOD | instancing | Bug (non-default sizes) | Confirmed (code path) | Small |
| 26 | Updating a scene layer checks `bodies.size()`, so it always instantiates new scenes and keeps the old ones | instancing | Bug / perf | Confirmed | Trivial |
| 27 | `VoxelTerrain` returns from a viewer update on one unexpected block, leaving holes | terrain | Bug | Confirmed (code path) | Trivial |
| 28 | Instance height filter defaults its minimum to the smallest positive float | instancing | Bug | Confirmed | Trivial |
| 29 | Slope falloff clamps the angle to 0-90° | instancing | Bug | Confirmed | Trivial |
| 30 | `parse_arrays` guard can never fire; custom-array check is off by one (a crash from it is plausible) | instancing | Robustness | Confirmed | Trivial |
| 31 | Cubes mesher narrows 16-bit values to an 8-bit palette index | meshers | Bug | Confirmed | Small |
| 32 | Graph generator gathers texture outputs it did not compute in air sections | generators | Bug (low impact) | Confirmed (code path) | Small |
| 33 | `generate_series` reads a buffer index from a runtime a recompile may have replaced; bounds unused | generators | Race / perf | Confirmed (structure) | Small |
| 34 | Multipass column tasks set the cancellation flag after the hand-off, on a plain `bool` | generators | Data race | Confirmed (code order) | Trivial |
| 35 | With no GPU device, GPU generation tasks are taken out and never resumed, and the runner keeps accepting work | engine | Bug / robustness | Confirmed (code path) | Small |
| 36 | A modifier's voxel box can miss its last row | modifiers | Bug | Confirmed (math) | Trivial |
| 37 | `.vox` parser accepts negative sizes and loops on truncated files | streams | Robustness | Confirmed | Trivial |
|| 38 | Heightmap generators make deep SDF blocks hollow (distance 0 reads as outside) | generators | Bug | Confirmed (code path) | Trivial ||
| 39 | Adjacent instance layers share a random stream | instancing | Quality | Plausible | Trivial |
| 40 | Instancer's edited mask depends on layer order for empty octants | instancing | Bug | Plausible | Small |
| 41 | Detail rendering over edits calls the generator per sample, 8 points at a time | engine | Perf | Needs measurement | Medium |

**Third pass (section G).** Severity is defined at the top of section G.

| # | Finding | Area | Severity · confidence |
|---|---|---|---|
| 42 | Cleared 32-bit SDF channels read as the surface, not as far outside | Storage | Moderate · Confirmed (math) |
| 43 | 8-bit INDICES channels overflow the heap in release texture painting | Storage | Major · Confirmed (code path) |
| 44 | A masked paste tests the destination mask after overwriting it | Storage | Moderate · Confirmed (code order) |
| 45 | Every deserialised custom metadata leaks one object | Storage | Moderate (leak) · Confirmed |
| 46 | A failed compression saves an unreadable block and reports success | Streams | Moderate · Confirmed (code path) |
| 47 | Saved instances are dropped unless the block's voxels were also saved | Streams | Major (data loss) · Confirmed |
| 48 | v2 and v3 blocks can never be loaded | Streams | Major (old saves unreadable) · Confirmed (code against the spec) |
| 49 | Region file conversion destroys data in two ways | Streams | Major · Confirmed |
| 50 | The region cache closes the newest region, not the oldest | Streams | Moderate (perf) · Confirmed |
| 51 | SQLite: saving a block's voxels erases its saved instances | Streams | Major (data loss) · Confirmed (code path) |
| 52 | `copy_blocks_to_other_sqlite_stream` always fails | Streams | Moderate · Confirmed |
| 53 | Loading a `.vox` into a channel narrower than COLOR overflows the heap | Streams | Major (memory safety) · Confirmed |
| 54 | SDF edits corrupt every SDF channel that is not 16-bit | Edition | Major · Confirmed (code path) |
| 55 | `smooth_sphere` and `grow_sphere` wipe the area on a `VoxelToolBuffer` | Edition | Moderate · Confirmed (code path) |
| 56 | World raycasts on a scaled terrain report the distance scaled twice | Edition | Moderate · Confirmed (math) |
| 57 | `separate_floating_chunks` can abort the engine | Edition | Major (crash from script) · Confirmed |
| 58 | Baked mesh SDFs are applied half a cell off | Edition | Moderate · Confirmed (math) |
| 59 | Loading a truncated `VoxelMeshSDF` resource over-reads the heap | Edition | Major (memory safety) · Confirmed |
| 60 | Multipass block tasks change column state under a read lock | Generators and the graph | Moderate · Plausible |
| 61 | An `SdfSphereHeightmap` node with an empty image aborts the process | Generators and the graph | Major (crash) · Confirmed |
| 62 | Four graph nodes give wrong results or fail on the GPU | Generators and the graph | Moderate · Confirmed |
| 63 | Use-after-free in the graph compiler's constant folding | Generators and the graph | Major · Confirmed |
| 64 | Copy, duplicate and paste in a graph drop connections | Generators and the graph | Moderate · Confirmed (code) |
| 65 | `subdivision_size = 0` divides by zero on a worker thread | Generators and the graph | Major (crash from a property) · Confirmed (code) |
| 66 | Range analysis is unsound in several places | Generators and the graph | Moderate · Confirmed for the clamp and the Godot noise; Plausible for the others |
| 67 | GPU block generation can erase edited voxels from the mesh | Meshers | Moderate · Confirmed (code) |
| 68 | A script can crash the engine through `build_transition_mesh` | Meshers | Major · Confirmed (code) |
| 69 | The cubes mesher's atlased greedy path draws transparent voxels as opaque | Meshers | Moderate · Confirmed (code) |
| 70 | Blocky libraries: rebakes keep stale state, and ID maps can fail to load | Meshers | Moderate · Confirmed; the ID map is Major for any world saved with such names |
| 71 | Use-after-free on the fading list | VoxelLodTerrain | Major · Confirmed (code) |
| 72 | `wait_for_end_of_task()` doesn't wait for a queued task | VoxelLodTerrain | Major · Confirmed (code) |
| 73 | Four ways the VoxelLodTerrain update stops making progress | VoxelLodTerrain | Moderate · Confirmed unless marked |
| 74 | Mesh results aren't ordered, and the quick reload shares a buffer being saved | VoxelLodTerrain | Moderate · as marked on each item |
| 75 | Clipbox view changes mutate the mesh map outside its write lock | VoxelLodTerrain | Moderate · Plausible |
| 76 | Hiding a parent doesn't hide the terrain's blocks | VoxelLodTerrain | Moderate · Likely |
| 77 | `save_block()` never flushes with automatic loading off | VoxelTerrain, multiplayer and A\* | Moderate · Confirmed (code) |
| 78 | Large blocks are never sent to multiplayer clients | VoxelTerrain, multiplayer and A\* | Moderate · Confirmed (code) |
| 79 | An A\* query on the region's bottom layer writes out of bounds | VoxelTerrain, multiplayer and A\* | Major (memory safety from script) · Confirmed |
| 80 | Removing an instancer from a `VoxelTerrain` leaves a dangling pointer | Instancing | Major (use after free on a plain `remove_child`) · Confirmed (code) |
| 81 | Layer ids lose their high byte in task results | Instancing | Moderate · Confirmed (code) |
| 82 | Replacing or clearing library items leaves stale generators and listeners | Instancing | Moderate · Confirmed (code) |
| 83 | Snapping to the SDF pushes instances deep underground | Instancing | Moderate (opt-in feature) · Confirmed (code) |
| 84 | Floating-instance removal is wrong in two ways | Instancing | Moderate · as marked on each item |
| 85 | A null removal scene crashes only in exports | Instancing | Moderate · Confirmed (code) |
| 86 | The expression parser crashes on an operand after `)` | Util, tasks and the GDExtension layer | Major (crash from user input) · Confirmed |
| 87 | `AsyncDependencyTracker::post_complete` can schedule its follow-ups twice | Util, tasks and the GDExtension layer | Major (double execution of edits) · Plausible (code race) |
| 88 | GDExtension builds lose saved voxel metadata | Util, tasks and the GDExtension layer | Major (data loss, extension only) · Confirmed |
| 89 | GDExtension builds crash on a short read instead of returning an error | Util, tasks and the GDExtension layer | Moderate (extension only) · Confirmed |
| 90 | `StdStringTextWriter` writes one `char` through a null pointer | Util, tasks and the GDExtension layer | Moderate · Confirmed (code) |
| 91 | `SmallVector::resize` destroys the wrong elements when shrinking | Util, tasks and the GDExtension layer | Moderate (latent) · Confirmed |
| 92 | Hash and lock costs on hot paths | Util, tasks and the GDExtension layer | Moderate (perf) · Confirmed (mechanism) |
| 93 | FastNoise2 swaps its generator while workers use it | Util, tasks and the GDExtension layer | Moderate · Confirmed (code) |
| 94 | Undoing "Delete Nodes" doesn't restore what was deleted | Editor | Moderate · Confirmed |
| 95 | Removing an attribute in the blocky type combination selector can crash the editor | Editor | Moderate · Confirmed |
| 96 | Hiding the noise analysis window mid-run leaves it running | Editor | Minor · Confirmed |
| 97 | The detail-rendering shaders don't bound `tile_index` | Shaders, build and CI | Moderate · Plausible (depends on driver robustness) |
| 98 | No CI job runs the module's tests, and the fuzzer's class list is stale | Shaders, build and CI | Moderate (process) · Confirmed. The missing test job is known: `mono.yml:267` |
| 99 | Two doc and shader generators are broken | Shaders, build and CI | Minor (tooling) · Confirmed |
| 100 | Detail rendering ignores edits on large boxes | Storage | Moderate · Confirmed (math) |
| 101 | `convert_to_nodes` with duplicated multimeshes produces empty nodes | Instancing | Moderate (bound API) · Confirmed (code) |
| 102 | A raycast that misses can loop forever | Edition | Moderate · Plausible (hang) |

#1 to #5 are cheap, safe fixes with outsized value. #6, #7 and #20 are the most important robustness work. #1, 1b, #8, #10 and #12 are the most likely sources of unexplained stutter under load. Of the second pass (section F), #24 (a data race) and #35 (GPU generation never completes without a device) are the most serious, and #26, #27, #28, #29 and #38 are one-line fixes. Of the third pass, read the Major findings first:
- crashes and memory corruption reachable from a script, a file or a property: #43, #53, #57, #59, #61, #63, #65, #68, #79, #86;
- use after free on ordinary operations: #71, #80;
- saved data lost, corrupted or unreadable: #47, #48, #49, #51, #54, #88, and the blocky ID map in #70;
- the terrain update losing work: #72, #87, and the full-load case in #73.

---

## A. Correctness bugs

### 1. Deferred collision updates get a 1000× budget
- **Where:** `terrain/variable_lod/voxel_lod_terrain.cpp:1218`, `:2309`, `:2347`; the budget comes from `engine/voxel_engine_gd.cpp:66`.
- **What happens:**
  - `process()` calls `process_deferred_collision_updates(VoxelEngine::get_singleton().get_main_thread_time_budget_usec())`.
  - The parameter is named `timeout_msec` and is compared against `get_ticks_msec()` deltas.
  - The engine stores the project setting as `1000 * time_budget_ms`. With the module default (`DEFAULT_MAIN_THREAD_BUDGET_USEC = 8000`, `engine/voxel_engine.h:149`) the timeout is 8,000 ms instead of 8 ms.
- **Effect:** when many collision shapes are pending (after a big edit or a fast fly-in), shape building on the main thread is not bounded by the budget at all.
- **Fix:** divide by 1000, or better, switch the loop to `get_ticks_usec()` and compare in microseconds. Millisecond ticks are too coarse for a budget of a few ms anyway.

### 1b. `VoxelLodTerrain`'s main-thread work is budgeted in pieces
- **Where:** `terrain/variable_lod/voxel_lod_terrain.cpp:1272-1634` (`apply_main_thread_update_tasks`), `:1786+` (`apply_mesh_update`), `:2309` (deferred collisions).
- **Two budgets and an unbudgeted path:**
  - `apply_mesh_update` runs as an `ApplyMeshUpdateTask` on the `TimeSpreadTaskRunner` (`:99`, `:150`), which respects the main-thread budget.
  - Deferred collisions have their own timeout (#1). The TODO at `:2313` already notes that it does not account for the time-spread tasks, so even with #1 fixed a frame can spend the budget twice.
  - `apply_main_thread_update_tasks` has no budget. It processes every activation, deactivation, unload and transition-mask list the update task produced, in one call.
- **Cost inside the unbudgeted part (with LOD fading on):** when `_lod_fade_duration > 0`, each unloaded block and each block whose transition mask changes, if it is visible and in front of the camera, gets a new `DirectMeshInstance` (created, given mesh, transform, material and world) and a pooled `ShaderMaterial` with its uniforms copied (`:1424-1498`, `:1550-1587`). A fast camera move that drops a whole LOD ring pays for all of them in one frame. Two TODOs in the same code (`:1433`, `:1475`) already suggest reusing the block's own instance and material instead. The call also builds a per-LOD `StdUnorderedSet activated_visual_blocks` (`:1314`) on every call.
- **Duplication:** the fade-out construction is written out twice (`:1436-1499` for unloads, `:1553-1594` for deactivations). One `start_fade_out(block)` helper would remove about 40 lines.
- **Also on the main thread:** `apply_mesh_update` builds the `ArrayMesh` itself when the worker did not (`!ob.has_mesh_resource`), and builds non-deferred collision shapes inline (`:2080-2100`).
- **Fix:** one per-frame budget object passed through all three, with the fade-out creation moved into the time-spread runner or capped per frame.

### 2. `VoxelBuffer::equals` never compares metadata values
- **Where:** `storage/voxel_buffer.cpp:910-911`.
- **What happens:** both lines read `_voxel_metadata.get_value_at_index(i)`. The second should read `p_other._voxel_metadata`, so every metadata value is compared with itself.
- **Effect:** two buffers with the same metadata keys but different values report equal.
- **The test suite asserts the bug:** `tests/voxel/test_voxel_buffer.cpp:218-230` deep-duplicates a buffer holding metadata 42 at `(1,2,3)`, sets 43 at the same position on the copy, and then asserts that `equals()` returns true. The fix will turn that test red, so the test must be corrected in the same change.
- **Fix:** one token in `voxel_buffer.cpp`, plus flipping that assertion to expect `false`.
- **Related, smaller:** the channel comparison at `:890` is a byte loop; `memcmp` would do.

### 3. `RegionFile::load_block` size check is a no-op
- **Where:** `streams/region/region_file.cpp:357`.
- **What happens:** `ERR_FAIL_COND_V(out_block.get_size() != out_block.get_size(), ...)` compares a value with itself.
- **Intent:** presumably to check the caller's buffer against the region format's block size.
- **Search:** I swept the codebase for identical expressions on both sides of `==`/`!=`. This was the only other hit besides #2.

### 4. `set_voxel(int value, Vector3i, ...)` truncates
- **Where:** `storage/voxel_buffer.h:236`.
- **What happens:** the `Vector3i` convenience overload takes `int value`. The `x, y, z` overload it forwards to takes `uint64_t`, so every caller that passes a `uint64_t` through the `Vector3i` form is narrowed to 32 bits.
- **Effect on 8/16/32-bit channels:** none. Sign extension still leaves the low bits correct.
- **Effect on `DEPTH_64_BIT` channels:** the upper 32 bits are lost. Affected callers include:
  - `VoxelData::try_set_voxel` (`storage/voxel_data.cpp:309`)
  - `VoxelDataMap` (`storage/voxel_data_map.cpp:88`)
  - `VoxelToolBuffer` (`edition/voxel_tool_buffer.cpp:102`)
  - LOD downscaling (`storage/voxel_buffer.cpp:854`), so 64-bit mips are corrupted too.
- **Fix:** change the parameter to `uint64_t`. Consider `-Wconversion` (or MSVC C4244) on module code to find others.

### 5. Metadata deserialisation desynchronises on a bad position
- **Where:** `streams/voxel_block_serializer.cpp:230-233`.
- **What happens:** when a metadata entry has an out-of-range position, `ZN_ASSERT_CONTINUE_MSG` skips to the next iteration without consuming that entry's payload. The loop then reads the payload bytes as the next position, and the rest of the block's metadata becomes garbage.
- **Related:** the caller ignores the return value of `deserialize_metadata` (`:688`).
- **Fix:** deserialise the value into a temporary, discard it, then continue. Propagate the result.

### 6. Memory safety when reading saves or network data
- **Where:**
  - `util/io/serialization.h:142-170`: `get_8/16/32/64` have their bounds checks commented out.
  - `util/containers/span.h:75-87`: `Span::operator[]` checks only under `DEBUG_ENABLED`, which release export templates do not define.
- **What happens:** a corrupt block can read past its buffer in release builds. Plain truncation is mostly caught: `deserialize` checks a trailing magic value (`voxel_block_serializer.cpp:584-590`). The over-read happens with very small or empty payloads, and with corruption inside the payload that leaves the magic intact.
- **Inputs that reach this parser:**
  - `BlockSerializer::deserialize` (`streams/voxel_block_serializer.cpp:577-696`)
  - `CompressedData::decompress` (`streams/compressed_data.cpp:13-60`)
  - `VoxelTerrainMultiplayerSynchronizer::_b_receive_blocks` / `_b_receive_area` (`terrain/fixed_lod/voxel_terrain_multiplayer_synchronizer.cpp:186-240`)
  - The script-exposed `VoxelBlockSerializer.deserialize_from_*` (`streams/voxel_block_serializer_gd.cpp:67-131`)
- **Untrusted sizes are used as-is:**
  - `decompressed_size` (`compressed_data.cpp:14,19,39`) is a `uint32` from the payload and goes straight into `dst.resize()`, so a 4-byte header can request a 4 GiB allocation.
  - Block dimensions (`voxel_block_serializer.cpp:613-617`) are not checked against the expected block size.
  - The network loop trusts `block_count` and each `voxel_data_size` (`multiplayer_synchronizer.cpp:196-212`).
- **Trust boundary:** the RPCs are `RPC_MODE_AUTHORITY` (`:24`), so only the server can send them, and `Span::sub` does assert in release (it would trap rather than over-read). So this is "a corrupt save or a misbehaving server crashes the client", not remote code execution.
- **Fix:**
  - Give `MemoryReader` a sticky error flag with checked reads, and test it after each block.
  - Cap `decompressed_size` at the maximum block size for the format.
  - Validate dimensions against the stream's block size.

### 7. Corrupt region files crash the process
- **Where:** `streams/region/region_file.cpp:369` (`CRASH_COND(f.eof_reached())` after reading a block size), `:552` (`CRASH_COND(read_bytes != sector_size); // Corrupted file`), and several `CRASH_COND`s in `save_block`.
- **Related:** `decompress_and_deserialize(FileAccess&, ...)` checks the requested size against the remaining file length only in tools and debug builds (`voxel_block_serializer.cpp:732-736`).
- **Effect:** a truncated save file brings down a release game instead of failing one block load.
- **Fix:** return `ERR_FILE_CORRUPT` from these paths. `load_block` already returns an `Error`; `remove_sectors_from_block` returns `void` and would need a result threaded up through `save_block`.

### 17. Integer overflow in `get_size_in_bytes_for_volume`
- **Where:** `storage/voxel_buffer.cpp:778`.
- **What happens:** `size.x * size.y * size.z` is computed in `int` before widening to `size_t`. `MAX_SIZE` is 65535 per axis, so any volume over about 2^31 voxels overflows (UB) before the `MAX_SIZE_IN_BYTES` guard at `:788` can reject it.
- **Fix:** use `Vector3iUtil::get_volume_u64(size)`, which `get_volume()` already uses.

### 18. `VoxelMemoryPool` statistics drift
- **Where:** `storage/voxel_memory_pool.cpp:138`, `:193`, `:78`.
- **Accounting drift:**
  - `allocate()` adds the requested `size` to `_total_memory` (`:138`).
  - `clear_unused_blocks()` subtracts the pool's power-of-two capacity (`:193`).
  - The unsigned counter therefore drifts downward and can wrap.
- **Debug message:** `debug_print_used_blocks` prints `max_count - count` (`:78`), which underflows. It should be `count - max_count`.
- **Severity:** both affect diagnostics only, but these are the numbers people use to chase leaks.

### 20. A blocky mesh model without tangents gets zero tangents in the editor and indexes an empty array in exports
- **Where:** `meshers/blocky/voxel_blocky_model_mesh.cpp:322-343`, `:392-399`, `:426-433`.
- **What happens:**
  - When the library's tangent baking is on and the source mesh has no tangents, the bake generates them from UVs (`:324-343`). That whole block is inside `#ifdef TOOLS_ENABLED`.
  - The copy loops that follow are not. Under `if (bake_tangents)` they read `tangents[indices[i + j] * 4]` and the next three floats.
  - In a release export, a model whose source mesh has no tangents therefore indexes an empty `PackedFloat32Array` once per baked vertex.
- **Effect in an export:** depends on the build. Godot's `Vector` bounds check stops the process in a module build; whether the GDExtension build checks depends on godot-cpp's packed-array accessor, which I did not verify.
- **Effect in the editor (found in the third pass):** the generated tangents are all zero. `generate_tangents_from_uvs` (`:41-79`) resizes the array to four floats per vertex and then *appends* one tangent per triangle, so the copy loops read `[vertex * 4]` from the zeroed first half. The model is shaded wrongly where it is authored, as well as failing in an export.
- **Second path, tools builds:** a model with neither tangents nor UVs is skipped (`continue` at `:333`) with an error. That is a clear failure, not a bug, but it is the same missing-input case handled two ways.
- **What I first suspected and ruled out:** the mesher appends tangents only for surfaces that have them (`voxel_mesher_blocky.cpp:316-322`, `:438-444`), which could misalign a material's arrays. Cube and mesh models both follow the library flag (`voxel_blocky_model_cube.cpp:171`, `voxel_blocky_model_mesh.cpp:392`), so once this bug is fixed every surface agrees, and the conditional append is harmless.
- **Fix:** write each triangle's tangent to its three vertices instead of appending, and move the generation out of `TOOLS_ENABLED` (it is a bake-time cost, not a per-frame one), or skip the model with an error in every build. A test that bakes a tangent-less mesh model with tangents enabled, in a non-tools build, would cover it.

### Smaller correctness notes
- **`VoxelBuffer::move_to`** (`storage/voxel_buffer.cpp:701-722`) leaves the moved-from buffer with its old `_size` and every channel uniform at `defval == 0`. For a 16-bit SDF channel that reads as "on the surface" rather than "empty". Resetting `_size` and the defaults would make misuse obvious.
- **`VoxelBuffer::get_range_f`** (`:954`) does not bounds-check `channel_index`. It also applies SDF snorm decoding and quantisation scale to every channel, although its name suggests it is generic.
- **`TaskPriority`** (`util/tasks/task_priority.h:12`) compares an anonymous-struct union through `whole`. That depends on little-endian byte order for band precedence, and on a compiler extension (anonymous structs in unions). Building `whole` with shifts would be portable at the same cost.
- **`TimeSpreadTaskRunner::flush`** (`util/tasks/time_spread_task_runner.cpp`) loops until the queues are empty. A time-spread task that always postpones would hang shutdown, and `VoxelEngine`'s 100-iteration guard cannot help because the hang is inside one `flush()`. No time-spread task postpones today, so this is latent.

---

## B. Concurrency

### 8. Spatial lock wake-up policy
- **Where:** `util/thread/spatial_lock_3d.h:67-69`, `:96-98`, `:193`; `util/thread/semaphore.h`. `spatial_lock_2d.h` is a copy with the same behaviour.
- **What happens:** a failed `lock_*` waits on a counting semaphore, and every `unlock` posts it once, whether anyone is waiting or not.
- **Stale posts:** the count accumulates while nobody waits. A thread that later blocks on a long-held box (a generator running under a write lock) returns from `wait()` immediately once per stale post. Each return retries `try_lock` under the spin-lock `_boxes_mutex`, so the wait is a busy loop until the count drains.
- **Wrong waiter:** with several waiters, `notify_one` wakes one of them. If it was waiting on a different box, it consumes the post and goes back to sleep, while the waiter whose box was just freed stays asleep until some later unlock.
- **Effect:** no permanent deadlock, since every holder eventually unlocks and posts, but there is CPU burn and convoying under contention.
- **Fix:** a `std::condition_variable` paired with a real mutex guarding `_boxes`, with `notify_all` on unlock. Box lists are tiny, so a thundering herd costs little.

### 9. The same-thread check hangs instead of failing
- **Where:** `spatial_lock_3d.h:154`, `:175`.
- **What happens:** in tools builds, `can_lock_for_*` returns `false` when the calling thread already holds a box. `lock_read`/`lock_write` treat `false` as "busy" and wait forever, printing the error on every wake-up.
- **Fix:** have `lock_*` treat the diagnostic as fatal (`ZN_CRASH_MSG`), or return early, so the bug shows up as a clear error rather than a hang.

### 10. Thread pool scheduling
- **Where:** `util/tasks/threaded_task_runner.cpp:207-270`; period set at `engine/voxel_engine.cpp:62`.
- **Picks ignore priority between sorts:** staged tasks are appended to the end of `_tasks` (`:208`), and workers pick from the end (`:255`). Between re-sorts (every 200 ms in the general pool), the newest tasks therefore run first regardless of priority.
- **Sorting stalls all workers:** each re-sort calls the virtual `get_priority()` on every queued task and sorts the whole vector while holding `_tasks_mutex`. With tens of thousands of queued tasks, every worker waits on that mutex.
- **Cancelled tasks linger:** they are purged only during a re-sort.
- **Serial-only queues poll:** when only serial tasks remain and one is running, idle workers poll with `sleep_usec(1000)` (`:322`).
- **Possible fixes:**
  - Insert staged tasks at their sorted position (`std::upper_bound` on the cached priority), or use a binary heap and re-key on the period.
  - Compute priorities outside the queue lock: copy the pointers out, score them, then lock and sort.
  - Give serial tasks their own queue, which removes the 1 ms poll.

### 11. Data races (UB) on plain flags
- **Thread pool:** `_is_serial_task_running` (`threaded_task_runner.h:168`) is written at `threaded_task_runner.cpp:363` outside the mutex **(known: the code comment says the unguarded write is deliberate)**. It is still a data race in the C++ memory model, and `std::atomic<bool>` with relaxed ordering costs nothing. `ThreadData::stop` and `waiting` (`:113-114`) are read across threads in `destroy_all_threads` and `wait_for_all_tasks`.
- **One-shot logging:** `ZN_DO_ONCE` (`util/io/log.h:16-23`) and six hand-written `static bool s_once` flags (`meshers/transvoxel/transvoxel.cpp:1230`, `transvoxel_materials_single_common.h:69,90,103`, `edition/mesh_sdf.cpp:210,239`) run on worker threads.
- **Effect:** all are benign in practice on x86, but they are UB and TSan will flag them.
- **Fix:** `std::atomic<bool>`, with `exchange(false)` for the one-shots.
- **Macro note:** `ZN_PRINT_*_ONCE` expands to `{...};` with its own trailing semicolon, which breaks an unbraced `if/else`. Wrapping it in `do { } while (0)` avoids that.

### 12. `VoxelData::copy` generates while holding the map lock
- **Where:** `storage/voxel_data.cpp:380-404`.
- **What happens:** when a generator is set, `copy()` takes `RWLockRead(map_lock)` and calls `generate_block` inside the `VoxelDataMap::copy` callback for every non-edited block. Every writer of that LOD's map waits for the whole generation: block loads inserting results, unloads, `pre_generate_box`.
- **Contrast:** `pre_generate_box` (`:576-679`) already uses the right pattern: find missing blocks under the lock, generate unlocked, then lock and insert.
- **Related (known):** `update_lods` generates under a spatial write lock (`:883`, `:978-993`). It also clears `needs_lodding` without the spatial lock (`:849`). (An earlier version of this report said it downscales into an unlocked destination; the third pass found the destination's spatial write lock is held from `:885`, so only the TODO at `:1010` is stale.)

### Locking style
`VoxelData::get_voxel` (`storage/voxel_data.cpp:180-205`, `:220-230`) pairs `lock_read` and `unlock_read` by hand across branches, although `SpatialLock3D::Read` exists. It also calls `get_generator()` once per voxel query, which takes `_settings_mutex` and copies a `Ref` (an atomic increment and decrement). For script loops over `get_voxel`, both are avoidable: use RAII, and fetch the generator only on the branch that needs it.

The graph generator is inconsistent too:
- `generate_block` copies the runtime `shared_ptr` under `_runtime_lock` and then releases the lock (`generators/graph/voxel_generator_graph.cpp:640-643`).
- `generate_set` and `generate_series` hold the read lock for the whole evaluation (`:1335-1372`), which blocks a graph recompile until they finish.

The copy-the-pointer pattern should be used everywhere.

---

## C. Performance

### 13. Region file growth is O(file size) per block
- **Where:** `streams/region/region_file.cpp:467-493`, `:515-589`.
- **What happens:** when a saved block needs more sectors, `remove_sectors_from_block` shifts every following sector back, one sector at a time (seek, read `sector_size`, seek, write), then appends the block at the end.
- **Cost:** a region with many blocks that grow during play pays roughly quadratic I/O. It is all small virtual `FileAccess` calls, and `pad_to_sector_size` writes padding one `store_8` at a time (`:509-512`). The file is also never truncated after shrinking (`:561`, known).
- **Fix:** keep a free-sector list (or bitmap) in memory, append grown blocks at the end, reuse holes on later writes, and compact only on close or explicitly. That is the standard region format design and it removes the shifting entirely.

### 14. Region file crash safety
- **Where:** `region_file.cpp:289-317` and `:430`/`:492`.
- **What happens:** sector moves and in-place rewrites go to disk immediately, but the header that maps blocks to sectors is written only in `flush()`/`close()` (`_header_modified`).
- **Effect:** a crash or kill between a shift and the next flush leaves an on-disk header pointing at moved data, which corrupts every block after the shift point.
- **Fix:** with the free-list design from #13, data never moves, so the header can be written after each batch. Ordering "write data, then header" makes a crash lose at most the last batch. Shadow headers (two copies plus a sequence number) are the usual next step.

### 15. SQLite flush can lose a batch (known)
- **Where:** `streams/sqlite/voxel_stream_sqlite.cpp:554-603`.
- **What happens:** `_cache.flush(lambda)` drains the cache into the transaction. The comment at `:599` acknowledges that a failed commit drops those blocks. In addition, a block that fails `validate_range` or serialisation inside the lambda (`:562`, `:575`, `:586`, `:588`) is dropped silently.
- **Fix:** move the drained blocks to a local list and put them back into the cache when the commit fails.
- **Related:**
  - Each new `sqlite::Connection` with the key cache enabled re-scans every block key into the cache (`:637-643`). That happens whenever pool demand exceeds one connection, for example from main-thread access (#881).
  - Instance blocks are always stored with `COMPRESSION_NONE` (`:589`), whatever compression mode is configured. That may be deliberate, but it is undocumented.
  - The file uses raw `new`/`delete` (`:632`, `:634`, `:657`, `:663`), against the project's own `ZN_NEW` rule in `doc/source/development.md`.

### 16. Assertions in release inner loops
- **Where:** `util/errors.h:24-35`.
- **What happens:** `ZN_ASSERT` has no release-off variant, and it appears on hot paths:
  - Transvoxel's `Cache::get_reuse_cell` asserts on every non-empty cell (`meshers/transvoxel/transvoxel.h:142`).
  - `VoxelBuffer::downscale_to` asserts per voxel (`storage/voxel_buffer.cpp:843`).
  - The blocky mesher asserts per surface (`voxel_mesher_blocky.cpp:288`, `:426`).
  - `VoxelBuffer::get_voxel`/`set_voxel` validate the channel and position on every call (`:268-269`, `:304-305`).
- **Fix:** add a `ZN_DEV_ASSERT` (on in `DEV_ENABLED`/`DEBUG_ENABLED`, off in release) for invariants inside loops, and keep `ZN_ASSERT` for API boundaries. The branches are predictable, so expect a few percent at most. This needs measurement, but it is cheap to try.

### 19. Transvoxel inner loop
- **Where:** `meshers/transvoxel/transvoxel.cpp:227-233`, `:423-428`, `:549-587`.
- **Memory order (known, `:229`):** the cell loop walks `z, y, x` with `x` innermost. The data is ZXY (Y fastest), so the inner loop strides `block_size_with_padding.y` elements per step. Reordering to `z, x, y` makes it contiguous and keeps vertex reuse valid, because reuse only requires that the -x, -y and -z neighbours were visited earlier and `z` stays outermost. `Cache::get_reuse_cell` indexes `pos.y * size.x + pos.x`, which would need transposing to match.
- **Redundant gradients:** `get_corner_gradient` is computed per created vertex for both edge endpoints. A corner shared by several edges of a cell is recomputed each time, and again in neighbouring cells. Computing the cell's 8 gradients lazily, once, would remove most of that work.
- **Stale comment:** the long comment at `:549-587` says degenerate triangles are removed as a workaround for Jolt, but the removal code is commented out and `effective_triangle_count` is never decremented. The comment at `:1130-1134` also says "fixed by eliminating triangles". As far as I can tell, `edge_clamp_margin` (default 0.02, which keeps `t` away from 0 and 1) is what prevents them now. That also makes the `t == 0` and `else` branches (`:453-536`) unreachable whenever the margin is non-zero. The comments should say so.
- **Uniform channels:** `get_or_decompress_channel` fills a whole TLS buffer to represent a uniform channel (`:1099-1106`). A sampler specialised for constant input would avoid writing about 40 K values per block.

### 21. Per-voxel generic paths (known)
- **Where:** `VoxelBuffer::downscale_to` (`storage/voxel_buffer.cpp:812-859`), `read_write_action` (`voxel_buffer.h:335-354`), and the `paste_src_masked*` family (`voxel_buffer.cpp:1394+`).
- **What happens:** they go through `get_voxel`/`set_voxel` per voxel. Each call repeats the channel bounds check, position check, compression branch and depth switch. `downscale_to` runs for every edited block on every LOD cascade (`voxel_data.cpp:1013`).
- **Fix:** dispatch on depth once per channel, then run a typed loop, the way `copy_channel_to` already does.
- **Related:** `transform_channel` allocates a temporary per channel (`:1024`, known).

### Smaller performance notes
- **Blocky mesher:**
  - `tint_sampler.evaluate()` runs for every non-air voxel before checking whether any face is visible (`voxel_mesher_blocky.cpp:204`). Moving it after an early-out for `visible_sides_mask == 0` with no inner geometry skips fully buried voxels.
  - The inner-geometry path uses per-vertex `push_back` (`:446-469`, known); the side path already does resize-and-write.
- **`VoxelMemoryPool`** rounds to powers of two (`storage/voxel_memory_pool.h`). Padded meshing buffers waste up to about 40%; for example, 18³ voxels × 2 B = 11,664 B lands in the 16 KiB pool. The pool also never shrinks unless `clear_unused_blocks()` is called, so it holds the high-water mark. Size classes at 1.25× or 1.5× steps would cut the waste.
- **Meshing input gather** (`meshers/mesh_block_task.cpp:63-231`, needs measurement): the area left to generate is the mesh box minus every present block, and box subtraction can fragment it into many small boxes. Each box gets its own `generated_voxels.create()` and its own `generate_block()` call (`:207-229`), so a mesh block at the edge of edited terrain can pay a generator's per-call setup many times over. Merging the remainder boxes, or generating the whole padded box once and overwriting with block data, would bound that. The TODO at `:160` raises the same question. The commented-out cache code at `:467-498` is dead.
- **Thread-local scratch buffers:** grep finds 94 lines declaring `thread_local` buffers across the module, 28 of them in three files (`voxel_instance_generator.cpp`, `voxel_mesher_transvoxel.cpp`, `detail_rendering.cpp`). They grow to their high-water mark per thread and never shrink. Their memory is invisible to the pool's statistics. Many carry "Candidate for temp allocator" TODOs; a per-task arena would make this memory bounded and visible.
- **`VoxelLodTerrain::process`** allocates a new `VoxelLodTerrainUpdateTask` each frame the previous one completed (`voxel_lod_terrain.cpp:1243`, known). It is small, but trivially poolable.

---

## D. Architecture and maintainability

- **Two terrain classes:** `VoxelTerrain` (`terrain/fixed_lod/voxel_terrain.cpp`, 2,593 lines) and `VoxelLodTerrain` (`terrain/variable_lod/voxel_lod_terrain.cpp`, 4,096 lines) appear to duplicate streaming, mesh-response, collision and configuration logic. This is judged by a name inventory, not a side-by-side read: several functions exist in parallel under the same name (`apply_mesh_update`, `apply_data_block_response`, `set_mesher`, `set_stream`, `get_configuration_warnings`). If they are as parallel as the names suggest, a shared "mesh block lifecycle" component would let fixes land once.
- **Two streaming systems** inside `VoxelLodTerrain` (octree and clipbox) share copy-pasted helpers (`voxel_lod_terrain_update_clipbox_streaming.cpp:665`, "Copypasta from octree streaming file"). `update_transition_masks` is flagged as slow and not incremental (`:1614`).
- **Long functions:**
  - `VoxelLodTerrain::apply_main_thread_update_tasks` (364 lines), `apply_mesh_update` (341), `update_gizmos` (282).
  - `voxel_instancer.cpp` (3,411 lines) and `voxel_instance_generator.cpp` (2,313).
  - `generators/graph/voxel_generator_graph.cpp` (2,600), `voxel_graph_function.cpp` (2,174), `voxel_graph_compiler.cpp` (2,078).
  These are the files where the TODO density is highest, which is no coincidence.
- **`SpatialLock2D`** is a literal copy of `SpatialLock3D` (`util/thread/spatial_lock_2d.h:17`, known). A dimension template would fix #8 and #9 once instead of twice.
- **Dual-build wrappers:** `util/godot/classes/` holds 159 files (133 headers) for module/GDExtension parity. That is the right call, but it is a large surface to keep in sync. A generated inventory would help: which wrappers are thin forwards and which carry behaviour.
- **Dead code:** commented-out blocks (`voxel_buffer.cpp:42-60`, `:137-139`, `:1117-1154`; `mesh_block_task.cpp:467-498`; `voxel_data.h:218-228`; transvoxel `apply_zero_sdf_fix`) should be deleted. Version control keeps them.
- **The project's own rules are followed unevenly:**
  - Raw `new`/`delete` in `voxel_stream_sqlite.cpp`.
  - Manual lock pairs where RAII helpers exist.
  - On the positive side, grep shows `mutable` used only for synchronisation primitives.

---

## E. Tests

There are 98 test functions under `tests/`, and they are good on utilities: FlatMap, SlotMap, spatial lock, the task runner, the expression parser and math. Gaps that matter:

- **`VoxelBuffer::equals`:** the one test of differing metadata values asserts the buggy result (#2), so it hides the bug rather than missing it.
- **64-bit channels** through `set_voxel(Vector3i)` and `downscale_to` are not tested (#4).
- **Corrupt or truncated input** is not tested anywhere: no fuzz or negative tests for `BlockSerializer::deserialize`, `CompressedData::decompress` or `RegionFile::load_block` (#5, #6, #7). A small libFuzzer or AFL harness around `decompress_and_deserialize` would pay for itself quickly. A table of truncated buffers is not enough, because the trailing magic rejects most of them; #5 needs a buffer with an out-of-range metadata position and a valid tail.
- **`VoxelData`** has no direct tests: `update_lods`, `pre_generate_box`, `copy` with a generator, `paste_masked`.
- **The blocky mesher** has no dedicated test; it appears only incidentally in raycast and edition tests. Baking a mesh model without tangents in a non-tools build would have caught #20.
- **`VoxelMemoryPool`** is untested (#18).
- **The spatial lock** has a test, but not one that measures contention or wake-up latency (#8).
- **The instancer and instance generator** (section F) have no tests at block sizes where the render and data grids differ (#25), for scene layers being regenerated (#26), or for the height and slope filters (#28, #29).

---

## F. Second pass

The second pass read the graph runtime and the graph generator's block and series paths, the instancer, its loading task and the instance generator, fixed-LOD `VoxelTerrain`, the cubes mesher, the multipass generator and its column task, the simple generators, the modifier stack, the GPU task runner and the edited-data path of detail rendering. It touched edition only where the shape operations lock (`voxel_tool_terrain.cpp` and `DoSphere`), and the `.vox` parser only around its chunk reads. The coverage table at the end gives the depth for each, and names what is still unread. Numbering continues from #23.

### Correctness and concurrency

#### 24. The instance loading task pushes results without holding the lock
- **Where:** `terrain/instancing/load_instance_block_task.cpp:273-274`.
- **What happens:** the line is `MutexLock(_output_queue->mutex);`. It has no variable name, so class template argument deduction makes it a temporary that locks and unlocks on the same line. The `results.push_back` on the next line runs unguarded.
- **Who it races with:**
  - The main thread moves and clears the same vector under the mutex (`voxel_instancer.cpp:247-255`).
  - `GenerateInstancesBlockTask` pushes into it from other workers, and it does lock correctly (`MutexLock mlock(...)`).
- **Effect:** a data race on a `std::vector`: lost results, or heap corruption if a reallocation overlaps the main thread's move. It only shows when instance blocks are loaded from a stream while others are generated or collected, which makes it rare and hard to reproduce.
- **Search:** I grepped for a statement that opens with an unnamed `MutexLock(`, `RWLockRead(`, `RWLockWrite(`, `ShortLockScope(`, `SpatialLock2D/3D::Read/Write(`, `VoxelDataGrid::LockRead/LockWrite(`, `std::lock_guard(` or `std::unique_lock(`. This is the only one; the other matches are constructor definitions.
- **Fix:** name the lock. `MutexLock` is the module's own class (`util/thread/mutex.h:29`), so the module can prevent a repeat by marking its constructor `[[nodiscard]]` (C++20 allows that on constructors), or by enabling clang-tidy's `bugprone-unused-raii`.

#### 25. The instancer converts between render and data blocks by hand, and four of the copies are wrong
- **Where:** `terrain/instancing/voxel_instancer.cpp:267-269`, `:953`, `:2907-2908`, `:1538`, `:1729`. The correct form is at `:1351` and `:1887`.
- **Background:** a render (mesh) block covers one data block or 2×2×2 of them (`render_to_data_factor` is 1 or 2). The code recomputes that factor, and positions between the two grids, inline in many places.
- **The wrong copies:**
  - `process_task_results` (`:267-269`) builds both block sizes from `_parent_mesh_block_size_po2`, so the factor is always 1. With factor 2 the octant bits of `edited_mask` are mapped to the wrong data block positions.
  - `regenerate_layer` (`:953`) computes `1 << (_parent_mesh_block_size_po2 - _parent_mesh_block_size_po2)`, which is always 1. It then uses a render block position as a data block position and never takes its factor-2 octant path.
  - `on_body_removed` (`:2907-2908`) shifts a data block position by `mesh_po2 + lod`, so with factor 2 the world origin passed to the removal callback is wrong by a factor of two.
  - Bodies and scene instances find their data block with `floor(origin) >> data_po2` (`:1538`, `:1729`), without the LOD. At LOD > 0 that names the wrong block, which is then marked modified.
- **Effect:** none at the default sizes (16 and 16, factor 1, and instances are usually on LOD 0). With a 32-voxel mesh block, edited instances can be regenerated where the user removed them, or saved under the wrong block. The last case may save an empty block over real data; I did not trace that through to the stream, so it is plausible rather than confirmed.
- **Fix:** one pair of helpers (`render_to_data_factor()`, `data_block_from_voxel(pos, lod)`) used everywhere, and a test at mesh block size 32.

#### 26. Updating a scene layer always instantiates new scenes
- **Where:** `voxel_instancer.cpp:1790` (`update_scene_block_from_transforms`).
- **What happens:** the reuse test is `instance_index < block.bodies.size()`, but this branch reuses `block.scene_instances`. Scene blocks have no bodies, so the test is always false and every transform instantiates a new scene, appended after the old ones (`:1795-1798`). The trim loop then frees every entry from index N (the new transform count) onwards, and `resize(N)` keeps the first N (`:1805-1814`).
- **Effect:** with K old scenes and N new transforms, the first N kept are the old scenes (plus N − K new ones when N > K). The old scenes are never moved, so they stay at their old transforms, and every update instantiates N scenes and frees up to N of them. That happens whenever an existing scene block is updated (`regenerate_layer`).
- **Fix:** compare against `block.scene_instances.size()`.

#### 27. `VoxelTerrain` stops a whole viewer update on one unexpected block
- **Where:** `terrain/fixed_lod/voxel_terrain.cpp:1586-1590` (`process_viewer_data_box_change`).
- **What happens:** inside the loop that cancels blocks leaving the view, the case "Request to unview a loading block that was never requested" executes `return`. That exits the function, not the iteration, so it skips the remaining cancellations and the whole "blocks coming into range" section that follows.
- **Effect:** the caller has already advanced the viewer's previous box, so the skipped blocks are never requested. That leaves a hole in the terrain until the viewer moves away and back, and the per-block viewer refcounts drift.
- **When it is reached:** loading new blocks is gated by `can_load_blocks` and unviewing is not, so a terrain whose generator or stream was not usable for its first frames can unview blocks it never requested. The wrong-size drop at `:1759` erases from `_loading_blocks` and can feed the same path.
- **Fix:** `continue`. The comment ("Not expected, but fine I guess") already treats the case as harmless.

#### 28. Setting only a maximum height discards every instance below zero
- **Where:** `terrain/instancing/voxel_instance_generator.h:200`; `voxel_instance_generator.cpp:1285-1287`.
- **What happens:** `_min_height` defaults to `std::numeric_limits<float>::min()`. That is the smallest positive float (about 1.2e-38), not the most negative. The filter becomes active as soon as either bound differs from its default. When a user sets only `max_height`, the minimum stays at about 0, and every instance below y = 0 is discarded.
- **Fix:** `std::numeric_limits<float>::lowest()`, or `-INFINITY`, in both the default and the comparison. Saved resources that store the old default would need it mapped on load.

#### 29. The slope falloff clamps the angle to 0-90°
- **Where:** `voxel_instance_generator.cpp:937`, `:945` (`AngularFalloffRange::should_discard_cosine`).
- **What happens:** the angle is `acos(clamp(cosine, 0.f, 1.f))`. The slope range goes up to 180° (overhangs and ceilings), and for those the cosine is negative, so the falloff is computed as if the angle were 90°.
- **Effect:** the falloff gradient is wrong for any range that ends beyond 90°. The hard cut-off before it uses the cosine directly, so only the soft edge is affected.
- **Fix:** clamp to [-1, 1].

#### 30. `parse_arrays` validates nothing, and a missing custom array may assert
- **Where:** `voxel_instance_generator.cpp:789-792`, `:812`.
- **What happens:**
  - The size guard is `size() < ARRAY_VERTEX && size() < ARRAY_NORMAL && size() < ARRAY_INDEX`. `ARRAY_VERTEX` is 0, so the first term is never true and the guard never fires. It needs `||` and `<=`.
  - The custom attribute check is `size() >= ARRAY_CUSTOM1`, which accepts an array whose last index is `CUSTOM1 - 1`. It needs `>`.
- **Plausible consequence:** with the material filter on and a surface that has no `CUSTOM1` data, `tex_attribs` is empty and the later `tex_attribs.sub(0, vertex_range_end)` asserts when `vertex_range_end > 0`. `Span::sub` asserts in release, so that is a crash rather than an over-read. I did not confirm that a mesher can produce such a surface with the filter on.

#### 31. The cubes mesher narrows 16-bit voxel values to a palette index
- **Where:** `meshers/cubes/voxel_mesher_cubes.cpp:874`, `:941`; `meshers/cubes/voxel_color_palette.h:32` (`get_color8(uint8_t)`, `MAX_COLORS = 256`).
- **What happens:** both palette modes (`COLOR_MESHER_PALETTE`, `COLOR_SHADER_PALETTE`) have a `DEPTH_16_BIT` case. The functors take a `uint64_t` and pass it to `get_color8(uint8_t)`, and `Color8(i, ...)` narrows it the same way. Values from 256 up silently alias to `i % 256`.
- **Fix:** refuse 16-bit channels in palette modes with an error, or support larger palettes. `-Wconversion` (#4) would have flagged both lines.

#### 32. The graph generator gathers texture outputs it did not compute
- **Where:** `generators/graph/voxel_generator_graph.cpp:834`, `:849`, `:939`, `:951`.
- **What happens:**
  - `generate_block` asks for the weight outputs and the single-texture output only when the section's SDF is not air (`:834`, `:849`).
  - The per-slice gathers into `CHANNEL_INDICES` and `CHANNEL_WEIGHTS` do not check that: `if (weight_outputs_count > 0)` at `:951`, and `if (single_texture_output_index != -1 && !single_texture_is_uniform)` at `:939`.
  - A query runs in an air section when another output still needs per-voxel work: range analysis finds the SDF uniformly air, but the TYPE output is not uniform (`:822-831`), so `required_outputs` is not empty.
  - With the optimised execution map (the default), that query computes only TYPE, and the gathers then copy whatever an earlier section left in the texture buffers, or the buffers' initial contents. The comment at `:918-924` says outputs that are not queried must not be gathered. Without the execution map the whole graph runs and the buffers are current.
- **Effect:** low. The voxels are air, so the stale texture data is rarely visible, but it ends up in saved data and in anything that reads those channels.
- **Related:** when the graph has no SDF output, `sdf_is_air` stays `true` (`:791-793`), so the texture outputs are never requested. If no other output needs a query, the section is skipped (`:863-866`) and the texture channels are never written; if TYPE needs one, they are gathered stale as above.
- **Fix:** gate the gathers on the same conditions as the requests, and write the texture defaults in sections that skip them.

#### 33. `generate_series` for one channel can read a buffer index from the wrong runtime
- **Where:** `voxel_generator_graph.cpp:1376-1429` (the overload that takes a channel and an output span), `:1335`.
- **What happens:** this overload copies `runtime_ptr` under the lock, releases it, and takes the output's `buffer_index` from the copy. It then calls `generate_set(x, y, z)`, which locks `_runtime_lock` again and evaluates the current `_runtime`. If the graph is recompiled in between, an index from the old runtime is used to read state prepared by the new one. (Section B's note is about `generate_set` and the four-argument `generate_series`, which hold the lock for their whole evaluation. This overload mixes the two patterns.)
- **Also:** its `min_pos` and `max_pos` parameters are unused, so series queries never benefit from range analysis. Detail rendering calls it on every tile (#41), so that matters there.
- **Fix:** evaluate once against the copied runtime (the copy-the-pointer pattern from section B), and pass the bounds to range analysis.

#### 34. Multipass column tasks set the cancellation flag after the hand-off
- **Where:** `generators/multipass/generate_column_multipass_task.cpp:384-400`; flag at `generate_column_multipass_task.h:68`.
- **What happens:** `return_to_caller(false)` decrements the shared dependency counter first, then sets `_caller_mp_task->_cancelled = true`, a plain `bool`. If a sibling subtask brings the counter to zero in between, the caller is already queued and may run on another thread before the flag is written.
- **Effect:**
  - It is a data race (UB) in any case.
  - If the caller misses the flag, it re-checks its neighbourhood. A missing column makes it cancel (`:196-212`); a column below the previous subpass with no pending task makes it spawn that subtask again (`:243-268`). So the usual cost is repeated work.
  - Worse, a caller that takes its own cancel path in that window finishes and is freed by the task runner, and the late write then lands in freed memory. The window is a few instructions wide, so that is plausible rather than shown.
- **Fix:** set the flag before decrementing, and make it `std::atomic<bool>`.

#### 35. With no GPU device, GPU generation never completes
- **Where:** `engine/gpu/gpu_task_runner.cpp:40-60`, `:81-87`; `gpu_task_runner.h:101`; `generators/generate_block_task.cpp:58-60`, `:118-121`; `terrain/fixed_lod/voxel_terrain.cpp:1224-1229`; `meshers/mesh_block_task.cpp:573-574`.
- **The runner:**
  - If `create_local_rendering_device()` returns null (the Compatibility renderer and headless runs have no RenderingDevice), the worker thread logs a verbose-only message and returns. `_running` stays `true`.
  - `push()` keeps queuing tasks and incrementing `_pending_count`. Nothing runs or frees them until shutdown, and `get_pending_gpu_tasks_count()` grows without bound.
  - `_running` is a plain `bool` written by `stop()` and read by the worker, which is a data race.
- **The callers do not check for a device:**
  - `GenerateBlockTask` takes the GPU path when `params.use_gpu` is set (`:58-60`). That comes from the terrain's `use_gpu_generation` property and is gated only on `generator->supports_shaders()`, which describes the graph, not the machine. Shader compilation (`voxel_terrain.cpp:1224-1229`) also only pushes GPU tasks, so the shader object exists even though it is never built.
  - The task sets `STATUS_TAKEN_OUT` and pushes its GPU task (`:118-121`). It is resumed only when that task completes, which never happens.
  - Detail textures choose the GPU path the same way (`mesh_block_task.cpp:573-574`).
- **Effect:** with `use_gpu_generation` on and no device, every generated block is taken out and never comes back, so the terrain never fills in, and no warning is shown at the default log level. `ComputeShader`'s destructor and every `ComputeShaderResource` update also push tasks, so the queue grows even without terrain.
- **Fix:** record a "no device" state that the engine exposes and that `push()` checks. Fall back to the CPU path where there is one (both generation and detail textures have one), say so at the normal log level, and make `_running` atomic.

#### 36. A modifier's voxel box can miss its last row
- **Where:** `modifiers/voxel_modifier_stack.cpp:221`.
- **What happens:** the box is built as `Box3i(floor(position * w_to_v), ceil(size * w_to_v))`. When the modifier's AABB does not start on a voxel boundary, `floor(p) + ceil(s)` can be one less than `ceil(p + s)`. For example, p = 0.5 and s = 1.0 give [0, 1) where [0, 2) is needed.
- **Effect:** the modifier is clipped by one voxel at its maximum edge, which would show as a flat face or seam on that side of a sphere or mesh modifier. The arithmetic is certain; I did not reproduce the artefact.
- **Fix:** `Box3i::from_min_max(floor(min * w_to_v), ceil(max * w_to_v))`.

#### 37. The `.vox` parser accepts negative model sizes
- **Where:** `streams/vox/vox_data.cpp:243-254`, `:257-270`.
- **What happens:**
  - The `SIZE` chunk reads each dimension with `get_32()` into an `int` and checks only `> 256`. A value of 0x80000000 or more becomes negative and passes.
  - The `XYZI` chunk then calls `color_indexes.resize(x * y * z)`. With one negative dimension the product is negative, and converted to `size_t` it requests an impossible allocation. With larger values the `int` product can also overflow (UB) before the conversion.
  - `num_voxels` has no cap and the loop never checks for end of file. On a truncated file each read returns 0, so the loop runs up to 4 billion times writing voxel (0, 0, 0).
- **Reach:** the editor's `.vox` importers and the script-exposed `VoxelVoxLoader.load_from_file` (`vox_loader.cpp:89`).
- **Effect:** a malformed file aborts the process or hangs the import. The per-voxel position checks do stop out-of-bounds writes.
- **Fix:** reject `size < 1` per axis, compute the volume in 64 bits, cap `num_voxels` at the volume, and check `eof_reached()` in the loop.

#### 38. Heightmap generators make deep blocks hollow
- **Where:** `generators/simple/voxel_generator_heightmap.h:65-70`. Used by `VoxelGeneratorImage`, `VoxelGeneratorNoise2D` and `VoxelGeneratorWaves`.
- **What happens:** a block entirely below `height_start` is cleared with `clear_channel(channel, use_sdf ? 0 : matter_type)`. For SDF that raw 0 is a distance of 0, which is the isosurface itself. The other generators fill with a negative distance (`clear_channel_f(channel, -100.0)` in `voxel_generator_flat.cpp:84` and `voxel_generator_noise.cpp:175`).
- **Effect:** the module treats an SDF of exactly 0 as *outside* (Transvoxel's sign test is `v < 0`, and so are the raycasts), so the deep blocks are air. Digging past `height_start` opens into a void, raycasts pass through, and the mesher draws a downward-facing sheet at the block boundary. (Confirmed by the third pass; the second pass had left the effect inferred.)
- **Also:** the early-outs assume `height_func` returns [0, 1], so the terrain lies in `[start, start + range]`. A `Curve` on `VoxelGeneratorNoise2D` can return any value, and then hills above `start + range` are cut flat at block boundaries and valleys below `start` are filled (`voxel_generator_heightmap.h:59-71`, `voxel_generator_noise_2d.cpp:96`).
- **Fix:** `clear_channel_f(channel, -some_distance)` in the SDF case, matching the other generators.

### Plausible issues

#### 39. Instance layers share random streams
- **Where:** `voxel_instance_generator.cpp:988-992`.
- **What happens:** the seed is `block_pos_hash + layer_id`, and the second generator is seeded with `seed + 1`. So layer L's second stream is identical to layer L+1's first stream in the same block.
- **Effect:** adjacent layers can place instances in correlated positions. Whether that is visible depends on how each stream is used.
- **Fix:** mix the seed with a hash (`hash(block_pos_hash, layer_id, stream_index)`) rather than adding.

#### 40. The instancer's edited mask depends on the order layers are seen
- **Where:** `terrain/instancing/load_instance_block_task.cpp:141-155`.
- **What happens:** when an octant's saved data is null, the task marks that octant edited only for layers it has already seen. A layer first seen in a later octant, and a layer that only the generator produces, never gets that octant's bit.
- **Effect:** removed instances could reappear in that octant for those layers. I did not build a case that shows it.
- **Related:** the loop at `:254-256` drops a loaded layer even when no task was created for it (`vertices.size() == 0`).

### Performance

#### 41. Detail rendering over edits calls the generator per sample (needs measurement)
- **Where:** `engine/detail_rendering/detail_rendering.cpp:200-290`.
- **What happens:** for tiles that touch edited blocks, `query_sdf_with_edits` handles one query point at a time. For each it reads up to 8 neighbouring voxels from the grid and calls `generate_series` for the ones that are not edited, so each call evaluates at most 8 points. Each call also locks the runtime and prepares state (#33), and runs the modifier stack the same way.
- **Note:** the TODO at `:226` about locking per sample is stale. The grid lock is taken once for the whole query at `:200`.
- **Fix:** two passes. Gather every sample that is not edited across the tile into one series call, then interpolate.

#### Smaller notes
- **Instancer:** `save_block` reads back every multimesh transform for each data block it saves, 8 times per render block when the factor is 2 **(known: "terrible in MT mode")**. The TODO "lod_index has become unused" (`voxel_instance_generator.cpp:959`) is stale: it is used at `:1075` and `:1090`.
- **`VoxelTerrain`:** `_blocks_pending_load` is searched linearly per block (`:1601-1607`, known), and so is the mesh block list in `unload_mesh_block` (`:508`). `post_edit_area` sends to the multiplayer synchronizer once per edit (known, `:852`).
- **Cubes mesher:** the colour function runs twice per cell per axis, so each voxel's palette is looked up six times; the alpha could be precomputed once per voxel. The quad loop uses `push_back` without reserving. A `MaskValue` with side `NONE` leaves `color` uninitialised, and `==` compares `color` before `side` (`:236-237`), so comparing such a mask reads an indeterminate value. Initialising `color`, or comparing `side` first, fixes it.
- **Graph runtime:** constant fills write `buffer_size` values even when the output is unused (known, `:247`). `NodeTypeDB::get_type` is looked up per operation in the execution loop. The input-SDF range used for culling is computed over the whole block rather than per section (`voxel_generator_graph.cpp:760-763`), so a block that is mostly air with one solid corner is never culled.
- **Multipass:** a viewer that teleports while columns are generating can stall the main thread on the spatial write lock (known, `voxel_generator_multipass_cb.cpp:321`). The synchronous `generate_block` (`:30-54`) returns an empty result at LOD > 0, and inside the column range it returns nothing and logs "Not implemented" on every call. So any synchronous query of a multipass generator in that range (a `VoxelData::copy` with a generator, #12, or a script call) gets empty blocks.
- **GPU runner:** the shared output buffer grows to its high-water mark and never shrinks.
- **Modifiers:**
  - `move_from_noclear` (`voxel_modifier_stack.cpp:131-136`) moves `other`'s containers out while holding only a read lock on `other`, and takes no lock on `this`. A worker applying `other` under its own read lock could see the stack emptied mid-iteration. It needs a write lock on both.
  - `has_modifier` and `get_modifier` read `_modifiers` without the lock that `remove_modifier` takes. Their callers are the `VoxelModifier` node classes (`modifiers/godot/`), which run on the main thread, so this matters only if a worker ever calls them.
- **Simple generators:** `VoxelGeneratorImage` calls `Image::get_pixel` once per column, five times with blur (`voxel_generator_image.cpp:15-25`). That is a format switch per pixel, and in a GDExtension build a call across the binding per pixel. Converting the image once to a float array in `set_image` would remove both. The heightmap base writes SDF voxels one at a time with `set_voxel_f` (`voxel_generator_heightmap.h:84-87`), the per-voxel path from #21.

### What looked sound
- `voxel_graph_runtime.cpp`: buffer reallocation in `prepare_state` and the execution map are correct as far as I traced them.
- Edition: `VoxelToolTerrain` locks consistently. `do_sphere` relies on `VoxelDataGrid::write_box` taking the lock itself, which it does.
- `streams/vox/vox_data.cpp`: apart from #37, the chunks I read check their counts (string length, dictionary items, child counts) and every voxel position before writing.
- `process_collision_distances` in the instancer is time-sliced.

---

## G. Third pass: every remaining line

The third pass read every file outside `thirdparty/` line by line. That covers the C++, the GLSL shader sources and their embedded copies, the Python build and doc tools, the GDScript dev tools, the CI workflows and the doc build config. The appendix lists everything found, by area. This section numbers only the findings that matter most (#42-#102), and gives each one a severity and a confidence:

- **Severity:**
  - **Major**: a crash, memory corruption, or lost or corrupted user data, reachable through ordinary use, a script, or a file.
  - **Moderate**: a wrong result a user would see, or a race with a visible effect.
  - **Minor**: everything else.
- **Confidence:** as defined at the top of this report. **Likely** sits between Confirmed (code) and Plausible: the mechanism is traced, and the effect follows from engine behaviour I did not trace into Godot itself.

Every `file:line` in sections G and H was checked mechanically against the source at this commit. A script pulled out each citation, resolved the file, confirmed the line exists, and confirmed that an identifier named in the finding appears within 15 lines of it. Some early log entries had line numbers offset by a concatenated listing. Those were re-pinned by hand, and every flag the script still raises was checked by hand. They are false positives of three kinds: a `:line` that continues a file named earlier in the same entry, a short file name (`heightmap.cpp` for `generators/simple/voxel_generator_heightmap.cpp`), and a name shared by several folders (`funcs.h` is in `edition/`, `storage/` and `util/math/`; the appendix heading says which).

### Corrections and additions to sections A-F

#12, #20 and #38 have been corrected in place above; these notes say what changed.

- **#12, "Related":** the second pass said `update_lods` downscales into an unlocked destination. It doesn't: it holds the destination's spatial write lock from `storage/voxel_data.cpp:885`. That clause is removed; the rest of #12 stands.
- **#20:** the tools-build tangent generator is wrong too, so the bug isn't confined to release builds. `generate_tangents_from_uvs` (`voxel_blocky_model_mesh.cpp:41-79`) resizes the array to `4 × vertex_count` and then *appends* one tangent per triangle. The bake reads `[vertex * 4]` from the zeroed first half, so every generated tangent is (0,0,0,0). A model without source tangents therefore gets zero tangents in the editor and out-of-bounds reads in an export.
- **#38:** the effect is now confirmed (code path), not just inferred. An SDF of 0 counts as *outside* everywhere else in the module (Transvoxel's sign test is `v < 0`, and so are the raycasts). Deep blocks are therefore air: digging past `height_start` opens into a void, raycasts pass through, and the mesher draws a downward-facing sheet at the block boundary. The early-outs also assume `height_func` returns [0, 1], and a `Curve` on `VoxelGeneratorNoise2D` can return anything (`voxel_generator_heightmap.h:59-71`, `voxel_generator_noise_2d.cpp:96`).
- **#27:** two more ways to reach the bad `return`. One is a box change while loading was disabled (`automatic_loading_enabled = false`, a multiplayer client, or a stream not yet runnable) followed by one while it is enabled. The other is a load response refused for a wrong block size or a null buffer (`voxel_terrain.cpp:1752`, `:1759`). In every case the whole "load new blocks" half of the update is also skipped.
- **#6:** two more unchecked size paths:
  - `VoxelBlockSerializer.deserialize_from_stream_peer` resizes to a caller-supplied size with no upper bound, and ignores `deserialize`'s result when `decompress` is false (`voxel_block_serializer_gd.cpp:67-131`).
  - The SQLite key decoders index past a corrupt row's data (`block_location.h:94-125`, `:150-176`).
- **#11:** a longer list of plain flags written on the main thread and read by workers is in the appendix, each tagged "adds to #11". It includes `MeshingDependency::valid`, `StreamingDependency::valid`, `VoxelStream::_compression_mode`, the stream cache's `_count`, the instance generator's settings, every setter of `FastNoiseLite` and `FastNoise2`, and `check_ref_ownership`'s globals.
- **#18:** `_total_memory` adds the requested `size` on allocation (`voxel_memory_pool.cpp:139`) but subtracts the pool's `capacity` in `clear_unused_blocks` (`:193`), so after a clear it can wrap to about 1.8e19. Both the editor's task indicator and `VoxelEngine.get_stats()` display it.
- **Found again by this pass, with more detail:** #25, #26, #31, #32 and #37 (a `.vox` chunk with extra bytes also desynchronises the rest of the file: `vox_data.cpp:233-493`). The appendix tags these "adds to #N". Six other entries repeated an earlier finding with nothing new and are left out.

### Storage

#### 42. Cleared 32-bit SDF channels read as the surface, not as far outside
`storage/voxel_buffer.cpp:117-118`.
- `get_default_sdf_raw_value` returns `SDF_FAR_OUTSIDE`, a `float`, as `uint64_t`, which converts it numerically to the integer 100.
- Every reader reinterprets a 32-bit raw value as float bits (`raw_voxel_to_real`, `voxel_buffer.h:132`), so a fresh 32-bit SDF buffer reads 1.4e-43: on the surface. 8-bit and 16-bit buffers read as far outside.
- **Fix:** return the bits. Add a test that a cleared 32-bit buffer reads 100.
- *Moderate · Confirmed (math).*

#### 43. 8-bit INDICES channels overflow the heap in release texture painting
`storage/voxel_data_map.h:206-224`, `voxel_data_grid.h:162-177`.
- `write_box_2` hard-codes `uint16_t` and skips the depth dispatch that `VoxelBuffer::write_box` has.
- `VoxelFormat` allows an 8-bit INDICES channel. `MODE_TEXTURE_PAINT` then reads and writes that channel as 16-bit.
- Debug builds assert and return; release builds write past the end of the channel.
- *Major · Confirmed (code path).*

#### 44. A masked paste tests the destination mask after overwriting it
`storage/voxel_buffer.cpp:1470-1578`.
- `paste_src_masked_dst_predicate` processes channels in the caller's order. Once the mask channel itself has been pasted, later channels test the *source's* value.
- Any caller that lists the mask channel first gets a different result from one that lists it last.
- *Moderate · Confirmed (code order).*

#### 45. Every deserialised custom metadata leaks one object
`storage/metadata/voxel_metadata_factory.cpp:41-46`.
- `try_construct` calls the constructor, checks the result for null, then returns a *second* `ctor()` call.
- That leaks one object per custom metadata loaded from a save or the network, `VoxelMetadataVariant` included.
- **Fix:** `return m;`.
- *Moderate (leak) · Confirmed.*

### Streams

#### 46. A failed compression saves an unreadable block and reports success
`streams/compressed_data.cpp:140-179`.
- `compress()` ignores the results of `compress_lz4` and `compress_gd` and returns `true`. That happens when LZ4 fails (a source over 4 GiB, or a zero output size).
- The stored block holds only the header byte and can't be read back.
- *Moderate · Confirmed (code path).*

#### 47. Saved instances are dropped unless the block's voxels were also saved
`streams/load_block_data_task.cpp:121-130`.
- The test reads `voxel_query_data.result == RESULT_BLOCK_FOUND` where it should read `instances_query.result`.
- Take a block whose instances were edited (trees removed) but whose voxels never were. It loads with no instance data, the defaults regenerate, and the removal is lost.
- *Major (data loss) · Confirmed.*

#### 48. v2 and v3 blocks can never be loaded
`streams/voxel_block_serializer.cpp:385-486`, `:590`, `:603-606`.
- `migrate_v3_to_v4` treats the v3 metadata header and epilogue as metadata. The v3 spec (`doc/source/specs/block_format_v3.md`) defines them separately.
- Every v3 block, and so every v2 block migrated through v3, fails to load.
- *Major (old saves unreadable) · Confirmed (code against the spec).*

#### 49. Region file conversion destroys data in two ways
`streams/region/voxel_stream_region_files.cpp:885-891`, `:690-691`, `:771-794`.
- `convert_files` builds the new `Meta` without `channel_depths` and writes the uninitialised values to disk. Every converted block then fails the format check in `_save_block` (`:219-221`).
- Shrinking the block size computes `area = new_block_size / old_block_size`, which is 0, so every block is dropped from the converted world.
- *Major · Confirmed.*

#### 50. The region cache closes the newest region, not the oldest
`streams/region/voxel_stream_region_files.cpp:552-562`.
- `oldest_time` starts at 0, so `time >= oldest_time` holds for every entry, and the loop keeps the most recently opened region.
- `last_opened` is set only on open (`:535`), never on use.
- Past the cache limit, every miss closes the region just opened and reopens it on the next access.
- *Moderate (perf) · Confirmed.*

#### 51. SQLite: saving a block's voxels erases its saved instances
`streams/sqlite/voxel_stream_sqlite.cpp:580-593`, `voxel_stream_cache.h:19-31`.
- A cache `Block` can't tell "instances not saved in this window" from "instances deleted": both are `nullptr`.
- `flush_cache` writes the null as a deletion.
- *Major (data loss) · Confirmed (code path).*

#### 52. `copy_blocks_to_other_sqlite_stream` always fails
`streams/sqlite/voxel_stream_sqlite.cpp:719-723`.
- The assertion's condition is inverted (`dst != src`), so streams with equal block sizes, the only supported case, are rejected as "different block sizes".
- *Moderate · Confirmed.*

#### 53. Loading a `.vox` into a channel narrower than COLOR overflows the heap
`streams/vox/vox_loader.cpp:31`, `:43-58`.
- `load_from_file` takes the write depth from `CHANNEL_COLOR`, not from `dst_channel`.
- Loading into an 8-bit channel while COLOR is 16-bit writes `2N` bytes into an `N`-byte buffer.
- *Major (memory safety) · Confirmed.*

### Edition

#### 54. SDF edits corrupt every SDF channel that is not 16-bit
`edition/funcs.h:262-272`, `:539-561`, `:680-702`, `:744-766`.
- Every add, remove and set goes through `SdfOperation16bit`, which takes and returns `int16_t`.
- `write_box` dispatches on the channel's real depth, so an 8-bit or 32-bit SDF channel is edited through the wrong type.
- *Major · Confirmed (code path).*

#### 55. `smooth_sphere` and `grow_sphere` wipe the area on a `VoxelToolBuffer`
`edition/voxel_tool.cpp:339-410`, `voxel_tool_buffer.h:14-46`.
- Both work as copy, modify, paste. `VoxelToolBuffer` overrides `paste` but not `copy`, so the copy is empty and pasting it erases the area.
- *Moderate · Confirmed (code path).*

#### 56. World raycasts on a scaled terrain report the distance scaled twice
`edition/raycast.cpp:463-466`.
- The scale is computed from squared lengths, so a terrain scaled 2× reports 4× the distance.
- *Moderate · Confirmed (math).*

#### 57. `separate_floating_chunks` can abort the engine
`util/island_finder.h:23`, `:67`, with `edition/floating_chunks.cpp:157-166`.
- `IslandFinder` labels into `uint8_t` and `CRASH_COND`s when it runs out of *provisional* labels.
- Provisional labels are allocated before equivalent labels are merged, so a box with many small fragments runs out even when the number of real islands is small.
- *Major (crash from script) · Confirmed.*

#### 58. Baked mesh SDFs are applied half a cell off
`edition/funcs.h:24-47`, `mesh_sdf.cpp:746-767`, `voxel_tool.cpp:567-569`.
- The baker samples at cell centres; `do_mesh` and `stamp_sdf` map buffer index `i` to the cell's lower corner.
- Every stamped mesh is shifted by half a cell on each axis.
- *Moderate · Confirmed (math).*

#### 59. Loading a truncated `VoxelMeshSDF` resource over-reads the heap
`edition/voxel_mesh_sdf_gd.cpp:467-493`.
- `_set_data` allocates `res` cells from the file and `memcpy`s that many floats without checking the array's real size.
- *Major (memory safety) · Confirmed.*

### Generators and the graph

#### 60. Multipass block tasks change column state under a read lock
`generators/multipass/generate_block_multipass_cb_task.cpp:67-150`.
- `pending_subpass_tasks_mask` and `final_pending_task` are written while the task holds only a shared spatial lock, so two block tasks on one column can race.
- *Moderate · Plausible.*

#### 61. An `SdfSphereHeightmap` node with an empty image aborts the process
`generators/graph/nodes/image.h:225-251`, `image_range_grid.cpp:21-30`, `:167-168`.
- The compile step checks the image for null and for compression, but not for `is_empty()`.
- The first range analysis then hits `ZN_ASSERT(_lod_count > 0)`, which traps in every build.
- *Major (crash) · Confirmed.*

#### 62. Four graph nodes give wrong results or fail on the GPU
- `Powi` (`nodes/math_funcs.h:526-534`) squares the running value, so power 3 returns x⁴ and power 5 returns x¹⁶ on the CPU.
- `Stepify`'s GLSL helper reads a parameter name that doesn't exist (`:138-143`), so any graph with that node fails to compile its shader.
- `Noise2D` and `FastNoise2D` with domain warp emit broken GLSL: a stray comma ends the format string early (`nodes/noise.h:205-214`, `:376-385`).
- `Normalize` of a zero vector returns NaN on both paths (`nodes/math_vectors.h:123-146`).
- *Moderate · Confirmed.*

#### 63. Use-after-free in the graph compiler's constant folding
`generators/graph/voxel_graph_compiler.cpp:1245-1267`.
- `evaluate_single_node` takes pointers into `values`, then resizes the vector, which can reallocate.
- Every folded node with outputs reads through dangling pointers.
- *Major · Confirmed.*

#### 64. Copy, duplicate and paste in a graph drop connections
`generators/graph/voxel_graph_function.cpp:1860-1881`.
- `duplicate_subgraph` sends every copied connection to input 0 of its destination node, and an input holds one connection, so all but one are lost.
- *Moderate · Confirmed (code).*

#### 65. `subdivision_size = 0` divides by zero on a worker thread
`generators/graph/voxel_generator_graph.cpp:121-123`, `:711-715`, `:767-769`.
- The setter has no check and the property no range.
- *Major (crash from a property) · Confirmed (code).*

#### 66. Range analysis is unsound in several places
Each of these can make a block look uniform when it isn't, so it gets filled with the wrong value:
- `clamp(Interval, Interval, Interval)` returns a single value where the true result is an interval (`util/math/interval.h:238-253`). This is reached through the Clamp node with non-constant bounds.
- The FastNoiseLite cellular "cell value" range test samples the wrong points (`fast_noise_lite_range.cpp:12-36`, `:230-244`, `:453-495`).
- The OpenSimplex2 3D derivative bound is 4.237, while the comment above it says measurements show about 8 (`:189-209`).
- Godot's own `Noise` is assumed to be [-1, 1] (`util/noise/gd_noise_range.cpp:9-17`), and FastNoise2 returns [-1, 1] even for encoded node trees (`fast_noise_2.cpp:591-599`).

*Moderate · Confirmed for the clamp and the Godot noise; Plausible for the others.*

### Meshers

#### 67. GPU block generation can erase edited voxels from the mesh
`meshers/mesh_block_task.cpp:384-410`.
- When a neighbour block is missing, `gather_voxels_gpu` copies the existing blocks and then runs `generate_broad_block` over the whole padded buffer.
- If range analysis finds that buffer uniform, it overwrites the edited blocks just copied.
- *Moderate · Confirmed (code).*

#### 68. A script can crash the engine through `build_transition_mesh`
`meshers/transvoxel/voxel_mesher_transvoxel.cpp:403-431`, `transvoxel.cpp:611-676`.
- `direction` is never validated, and a value outside 0-5 reaches `CRASH_NOW()`.
- *Major · Confirmed (code).*

#### 69. The cubes mesher's atlased greedy path draws transparent voxels as opaque
`meshers/cubes/voxel_mesher_cubes.cpp:505`, `:509`.
- `color.a < 0.999f` compares a `Color8` alpha (0-255) with a threshold meant for 0-1, so it is true only for alpha 0.
- *Moderate · Confirmed (code).*

#### 70. Blocky libraries: rebakes keep stale state, and ID maps can fail to load
- `bake()` resizes the models in place, and `BakedModel::clear()` resets only part of each model, so a rebake keeps properties from the previous one (`blocky_baked_library.h:106-138`, `voxel_blocky_library.cpp:75-90`).
- A type library whose names don't fit the ID-map tokenizer saves but can't load, and then every voxel ID is reassigned (`types/voxel_blocky_type_library.cpp:537-549`, `:614-696`).
- *Moderate · Confirmed; the ID map is Major for any world saved with such names.*

### VoxelLodTerrain

#### 71. Use-after-free on the fading list
`terrain/variable_lod/voxel_lod_terrain.cpp:881-943`, `:2376-2399`, `:1454-1457`, `:1914-1931`, `:1589-1592`.
- `reset_mesh_maps()` deletes every mesh block but never clears `_fading_blocks_per_lod`. A second path, an empty mesh result, removes a block without unlisting it.
- The next fade update dereferences the freed blocks.
- Reached through `reset_mesh_maps()`: `set_stream`, `set_generator`, a format change, toggling full-load mode, changing the streaming system, `restart_stream`, the LOD count or the mesh block size, while any block is mid-fade (the normal state while the camera moves, with `lod_fade_duration > 0`).
- *Major · Confirmed (code).*

#### 72. `wait_for_end_of_task()` doesn't wait for a queued task
`voxel_lod_terrain_update_data.h:345-360`, `voxel_lod_terrain.cpp:1226-1258`, `voxel_lod_terrain_update_task.cpp:925-928`.
- It takes the completion mutex, which the task only takes once it starts running.
- A task still queued behind generation work is therefore not waited for, and the setter that called it mutates state the task is about to read.
- *Major · Confirmed (code).*

#### 73. Four ways the VoxelLodTerrain update stops making progress
- **Blocks stuck in "mesh update sent":** two paths leave a block in that state, after which it never remeshes.
  - `apply_mesh_update` returns early while the node is outside the tree (`voxel_lod_terrain.cpp:1786-1797`). *Plausible.*
  - Changing the mesher strands every block that was mid-mesh (`:683-711`, `:373-389`).
- **Full-load mode with the clipbox system loses the initial view box** (`voxel_lod_terrain_update_clipbox_streaming.cpp:1647-1670`). The terrain shows nothing until the viewer moves, then only the strips that enter range. *Major · Likely.*
- **Async edits that never run:** `request_block_generate` returns early on a null generator without decrementing the `AsyncDependencyTracker` it was given (`voxel_lod_terrain_update_task.cpp:58-107`, `:402-508`). The edits waiting on that tracker never run, and since `running_async_edits` never empties, every later async edit is blocked too. *Plausible.*

*Moderate · Confirmed unless marked.*

#### 74. Mesh results aren't ordered, and the quick reload shares a buffer being saved
- **Mesh order:** both terrains let a second mesh task for a block start while the first is running. The older result can arrive last and win, so an edit appears and then reverts (`voxel_terrain.cpp:1963-2101`, `voxel_lod_terrain.cpp:1841-1846`). *Plausible.*
- **Quick reload:** VLT's quick reload hands the block the same buffer the save task is serialising, so the next edit races the I/O thread (`voxel_lod_terrain_update_task.cpp:128-140`). VoxelTerrain copies first. *Confirmed (code).*
- *Moderate · as marked on each item.*

#### 75. Clipbox view changes mutate the mesh map outside its write lock
`voxel_lod_terrain_update_clipbox_streaming.cpp:1172-1191`.
- `view_mesh_box` and `unview_mesh_box` can insert into the map while the main thread reads it under a read lock. A rehash under a reader is undefined behaviour.
- *Moderate · Plausible.*

#### 76. Hiding a parent doesn't hide the terrain's blocks
`voxel_lod_terrain.cpp:1117-1124`.
- `NOTIFICATION_VISIBILITY_CHANGED` passes the node's own `is_visible()`, which an ancestor's change doesn't alter.
- *Moderate · Likely.*

### VoxelTerrain, multiplayer and A\*

#### 77. `save_block()` never flushes with automatic loading off
`terrain/fixed_lod/voxel_terrain.cpp:2345-2350`, `:1514-1519`.
- The save queue is flushed only when `can_load_blocks` is true, which manual-loading setups turn off.
- *Moderate · Confirmed (code).*

#### 78. Large blocks are never sent to multiplayer clients
`terrain/fixed_lod/voxel_terrain_multiplayer_synchronizer.cpp:55-70`.
- The size field is 16-bit, so a block whose compressed size exceeds 65,535 bytes is refused with an error. Nothing retries, and the client keeps a hole.
- *Moderate · Confirmed (code).*

#### 79. An A\* query on the region's bottom layer writes out of bounds
`util/a_star_grid_3d.cpp:207-208`, `terrain/voxel_a_star_grid_3d.cpp:36-99`.
- `get_neighbor_positions` tests the voxel below without the region check every other neighbour gets.
- *Major (memory safety from script) · Confirmed.*

### Instancing

#### 80. Removing an instancer from a `VoxelTerrain` leaves a dangling pointer
`terrain/instancing/voxel_instancer.cpp:156-170`.
- On `NOTIFICATION_UNPARENTED` the VoxelTerrain branch reads `get_parent()`, which Godot has already cleared, so the terrain keeps the instancer's pointer.
- *Major (use after free on a plain `remove_child`) · Confirmed (code).*

#### 81. Layer ids lose their high byte in task results
`instancer_task_output_queue.h:14` against `voxel_instance_library.h:24`.
- Ids go up to 65,534, but results carry a `uint8_t`, so layer 256 is delivered as layer 0.
- *Moderate · Confirmed (code).*

#### 82. Replacing or clearing library items leaves stale generators and listeners
`terrain/instancing/voxel_instance_library.cpp:257-281`, `:83-91`.
- `set_item` on an existing id swaps the listener but never calls `update_packed_items()`, so workers go on generating with the replaced item's generator, at its LOD.
- `clear()` neither clears the packed lists nor unregisters from the items. Generation goes on for layers that no longer exist, and a cleared item that outlives the library (it is a shared Resource) calls the freed library when it is next edited.
- *Moderate · Confirmed (code).*

#### 83. Snapping to the SDF pushes instances deep underground
`voxel_instance_generator.cpp:170-189`.
- The fallback compares `abs(sd)` against a signed minimum, so when no crossing is found the instance is moved the full search distance into the ground.
- *Moderate (opt-in feature) · Confirmed (code).*

#### 84. Floating-instance removal is wrong in two ways
- Floating scene instances are tested at the wrong position (the block origin is added twice), so edits don't remove them (`voxel_instancer.cpp:2683-2694`). *Confirmed.*
- The specialised path marks every block in the edit box as modified at every LOD. At coarse LODs that saves empty instance data over what was saved before (`:2443-2552`). *Perf confirmed; the lost data is Plausible.*

*Moderate · as marked on each item.*

#### 85. A null removal scene crashes only in exports
`voxel_instancer.cpp:2095-2133`.
- The null guard returns only inside `#ifdef TOOLS_ENABLED`, so a misconfiguration the editor tolerates crashes an export.
- *Moderate · Confirmed (code).*

### Util, tasks and the GDExtension layer

#### 86. The expression parser crashes on an operand after `)`
`util/string/expression_parser.cpp:467-511`, `:547`.
- `(a)b`, `2(3)` and `(1)(2)` leave two operands and no operator, and a later step asserts. This is reachable from an Expression node.
- *Major (crash from user input) · Confirmed.*

#### 87. `AsyncDependencyTracker::post_complete` can schedule its follow-ups twice
`util/tasks/async_dependency_tracker.cpp:54-65`.
- It decrements, then reads the counter again in a separate load. Two tasks finishing together can both see 0.
- The window is a few instructions, but it is reachable on every VLT edit that waits for several blocks to generate.
- *Major (double execution of edits) · Plausible (code race).*

#### 88. GDExtension builds lose saved voxel metadata
`util/godot/core/variant.cpp:57-68`.
- `decode_variant` reports the whole remaining buffer as consumed, so the second and later variants in a block are lost.
- *Major (data loss, extension only) · Confirmed.*

#### 89. GDExtension builds crash on a short read instead of returning an error
`util/godot/classes/file_access.h:40-47`, `stream_peer.h:26-37`.
- `copy_to` asserts the full size was read, so every caller's short-read handling is dead, and a truncated `.vox` or region file aborts the process.
- *Moderate (extension only) · Confirmed.*

#### 90. `StdStringTextWriter` writes one `char` through a null pointer
`util/io/text_writer.cpp:20-26`, `util/io/std_string_text_writer.h:12`.
- Any `<< 'c'` or `format("{}", some_char)` on that writer reaches it. One caller is `to_hex_table` (`util/string/format.cpp:20-31`), the dump a DEV build prints for a block with a bad trailing magic, so the diagnostic for a corrupt save crashes instead.
- *Moderate · Confirmed (code).*

#### 91. `SmallVector::resize` destroys the wrong elements when shrinking
`util/containers/small_vector.h:55-89`.
- It destroys one past the end and leaks the last live element.
- Harmless while every element type is trivially destructible.
- *Moderate (latent) · Confirmed.*

#### 92. Hash and lock costs on hot paths
These need measurement:
- `std::hash<Vector3i>` collides heavily on block grids: 36,928 distinct hashes for 131,072 positions (`util/math/vector3i.h:199-211`).
- `RWLock` wraps `std::shared_timed_mutex` where `std::shared_mutex` would do. The timed variant is several times slower on MSVC (`util/thread/rw_lock.h:53`).
- *Moderate (perf) · Confirmed (mechanism).*

#### 93. FastNoise2 swaps its generator while workers use it
`util/noise/fast_noise_2.cpp:476-588`.
- `update_generator` replaces a ref-counted `SmartNode` with no lock. (Adds to #11, but with a visible failure mode: a use after free on the generator.)
- *Moderate · Confirmed (code).*

### Editor

#### 94. Undoing "Delete Nodes" doesn't restore what was deleted
`editor/graph/voxel_graph_editor.cpp:751-822`.
- Node names, unconnected default inputs, sizes and Expression inputs are lost. Connections into a restored Expression node are silently dropped.
- **Fix:** serialise the deleted subgraph with `duplicate_subgraph`, as copy and paste already does.
- *Moderate · Confirmed.*

#### 95. Removing an attribute in the blocky type combination selector can crash the editor
`editor/blocky_library/types/voxel_blocky_type_attribute_combination_selector.cpp:136-171`.
- Option buttons are bound to an index that goes stale when an earlier attribute editor is removed. Picking a value then writes out of bounds.
- **Fix:** bind the attribute name instead.
- *Moderate · Confirmed.*

#### 96. Hiding the noise analysis window mid-run leaves it running
`editor/noise/noise_analysis_window.cpp:244-262`.
- It prints an error every frame, and the Calculate button stays disabled.
- *Minor · Confirmed.*

### Shaders, build and CI

#### 97. The detail-rendering shaders don't bound `tile_index`
`shaders/dev/detail_gather_hits.glsl:104-171` and the three other detail shaders.
- The dispatch rounds the tile count up to a multiple of 4. The extra invocations read and write past the data, into pooled buffers that may hold stale contents.
- **Fix:** pass the tile count and return early.
- *Moderate · Plausible (depends on driver robustness).*

#### 98. No CI job runs the module's tests, and the fuzzer's class list is stale
`.github/workflows/*.yml`, `misc/fuzzer_config.txt`.
- The test suite is compiled (`voxel_tests=yes` in the extension CI) but never launched.
- The fuzzer misses 22 classes, `VoxelAStarGrid3D` (#79) among them, and still lists a removed one.
- **Fix:** one Linux job that runs `--run_voxel_tests` would have caught several items above.
- *Moderate (process) · Confirmed. The missing test job is known: `mono.yml:267`.*

#### 99. Two doc and shader generators are broken
- `doc/tools/build.py:42` passes `" --doctool "` with its spaces, so `-d` never runs the doctool and reports success.
- `doc/tools/graph_nodes_doc.py:272-273` uses a variable before assigning it, so the node docs never regenerate after the C++ header.
- The two shader-embedding generators can't regenerate every header between them (`shaders/text2cpp.py`, `shaders/dev/text_to_cpp.gd`).
- The embedded copies match their sources today.
- *Minor (tooling) · Confirmed.*

### Other findings

#### 100. Detail rendering ignores edits on large boxes
`storage/voxel_data.cpp:1173-1207`.
- `has_blocks_with_voxels_in_area_broad_mip_test` computes `top_lod_index` as up to `get_lod_count()` itself, one past the last LOD. That map is always empty, so the test answers "no edits" for any box at least 2^(lod_count-1) blocks across. With one LOD, that is any box over one block.
- Both callers are in detail rendering (`detail_rendering.cpp:325`, `:446`). Above the 8-block shortcut, edited terrain gets normal maps from the generator alone, so edits vanish from the detail texture.
- *Moderate · Confirmed (math).*

#### 101. `convert_to_nodes` with duplicated multimeshes produces empty nodes
`terrain/instancing/voxel_instancer.cpp:3121-3127`.
- The copy is built and never assigned, so every `MultiMeshInstance3D` gets a null multimesh. `debug_dump_as_scene` goes through the same path.
- *Moderate (bound API) · Confirmed (code).*

#### 102. A raycast that misses can loop forever
`util/voxel_raycast.h:155-200`, through `VoxelTool.raycast` (`edition/raycast.cpp:150-212`).
- `max_distance` is checked only for NaN. With `INF`, or with a float `max_distance` above about 1.6e7 (where `tcross += tdelta` stops changing `tcross`), a ray that misses never ends.
- Below that, the cost is linear in the distance, with one locked `VoxelData::get_voxel` per cell on the main thread.
- **Fix:** clamp `max_distance`, and end the ray when it leaves the loaded or bounded area.
- *Moderate · Plausible (hang).*

### Cross-cutting patterns

These recur across files, and each is better fixed once than file by file. The individual instances are in the appendix.

- **Editor plugins that don't undo what they add.** The terrain plugin's `EXIT_TREE` leaves its menu button, task indicator and file dialog behind (`voxel_terrain_editor_plugin.cpp:111-130`). The spot-noise plugin never removes its inspector plugin. The blocky library plugin has the same gap, and the analysis windows are never freed. One helper that records what `_enter_tree` added and removes it on exit would cover all of them.
- **Per-frame polling in the editor.** The instance library list, the instancer stat view and the blocky model viewer process every frame for their whole lifetime, and some rebuild a `Tree` each frame. The instance library's listener code is commented out in favour of polling. Signals would replace the polling.
- **Setters that don't emit `changed`.** Most simple generators, the cubes mesher and palette, blocky models and attributes, and the graph generator's tuning settings update their value without `emit_changed()`. Editing them in the inspector doesn't regenerate or remesh.
- **CPU and GPU disagree.** Divide and Wrap by zero (the CPU returns 0, the GLSL gives inf or NaN), smooth union and subtract at zero smoothness, the sphere modifier's scale, the mesh modifier's isolevel update, and the last 1% of a curve's domain (the GPU texture holds the second-to-last sample there; the CPU's `sample_baked` does not). A generated block can differ between the two paths. A test that runs the same graph on both and compares the results would catch every one.
- **Near-copies.** Three noise viewers (FastNoiseLite, FastNoise2, spot noise), two `.vox` importers, two shader generators, and `VoxelMeshBlockVLT` hiding rather than overriding its base class's methods.

---

## H. Appendix: every third-pass finding, by area

This is the third pass's full list, in the order the files were read. An entry marked **(#N)** is written up as #N in section G; one marked **(adds to #N)** adds detail to #N in sections A-F.

Each entry ends with its own tags:
- **Confirmed**, **Confirmed (code / code path / math)**, **Likely** and **Plausible** are the confidences defined at the top of the report and of section G.
- **Major**, **Moderate** and **Minor** are the severities defined in section G. An entry with no severity tag was not ranked; most are Minor.
- **Latent** marks a defect no current caller reaches.
- **Perf**, **Performance** and **Optimization** mark a cost, not a wrong result, judged by reading the code (none was measured unless the entry says so).
- **Clean code**, **Cleanup**, **Nit** and **Trivial** mark findings with no wrong result.

**Counts.** The pass logged 560 findings:
- 82 are written up as the 61 findings #42-#102 (several are merged into one);
- 15 add detail to findings in sections A-F;
- 6 repeated an earlier finding with nothing new and are left out;
- the remaining 457 are listed here only.

### Build and scripts
- [build] voxel_version.py:13-26 — `generate_version_header` rewrites `constants/version.gen.h` on every SCons run, even when nothing changed, so its two includers (`editor/about_window.cpp`, `engine/voxel_engine_gd.cpp`) recompile on every build. Write only if content differs. Include-guard comment at :40 names a different macro. — Confirmed
- [build] SConstruct:67 — default `GODOT_CPP_PATH` is a developer's absolute local path (`D:/PROJETS/...`); anyone without the env var gets an SConscript-not-found error instead of a clear message. — Confirmed
- [build] SConstruct:31-33, :59-60 — the GDExtension build disables MSVC narrowing warnings C4244/C4245/C4267 and has no werror; the narrowing bugs #4 and #31 are exactly that class. (adds to #4) — Confirmed
- [build] common.py:293-306 — test sources are an explicit list; a new `tests/voxel/*.cpp` that is not added there is silently not compiled. Every current file is listed (checked). Typo `smoosh_meshing_enabled`. — Confirmed
- [scripts] misc/check_ci_log.py:33, :116 — substring checks for "Aborted" and "Killed" match any log line containing those words, failing CI spuriously; :76 prints the null-pointer message for an overflow check (copy-paste). — Confirmed
- [scripts] misc/generate_gdextension_icons.py:38, :40 — `dst_lines.append("")` adds nothing (no newline), so the intended blank lines are absent; icons come from an unsorted glob, so regeneration can reorder entries across platforms. — Confirmed

### Engine core
- [engine] priority_dependency.cpp:19-35 — `closest_distance_sq` starts at 999999 (≈1,000 units), so any block farther than 1,000 units from every viewer reports exactly that distance. (a) Within a LOD, distance ordering is lost beyond 1 km. (b) Callers drop a task when the reported distance exceeds `drop_distance_squared`; with view distances above 1,000 units the cap is always below the drop threshold, so after a teleport, tasks for the old area are never dropped and run to completion. Fix: start at `FLT_MAX` (or `numeric_limits<float>::infinity()`). — Confirmed (math); effect (b) confirmed: mesh_block_task.cpp:608 and load_block_data_task.cpp:144 always compare against it, and the generate tasks do when `_drop_beyond_max_distance` is set (generate_block_task.cpp:190)
- [engine] voxel_engine.cpp:221 / .h:195 — `get_viewer_count()` returns `bool`. Its only caller compares to 0, so it works today; any new caller using it as a count gets 0 or 1. — Confirmed
- [engine] register_types.cpp:212 — "Size of GeometryInstance3D" prints `sizeof(MeshInstance3D)`. — Confirmed, trivial
- [engine] register_types.cpp:595-598 — uninitialisation destroys `VoxelStringNames` and `NodeTypeDB` before `VoxelEngine`, whose destructor is what joins worker threads (`wait_and_clear_all_tasks`). Normally the last volume's removal already drained tasks (voxel_engine.cpp:202-206), but a task scheduled through `VoxelEngine.schedule_task` or a generator task still in flight at shutdown could touch the destroyed singletons. Destroy the engine first. — Plausible
- [engine] meshing_dependency.h:17 / streaming_dependency.h:16 — `valid` is a plain `bool` written on the main thread and polled by workers; same class as #11 (benign, UB). `VoxelEngine::_threaded_graphics_resource_building_enabled` (.h:350) is documented as thread-safe to read but is a plain bool. (adds to #11) — Confirmed
- [engine] voxel_engine_updater.cpp:41-45 — known TODO: if `add_child` fails, the updater leaks and `try_initialize_gpu_features` still runs; `g_updater_created` stays true, so no later retry. — Confirmed (known)

### Engine GPU layer
- [gpu] compute_shader_resource.cpp:357-364 — `ComputeShaderResource::update_storage_buffer` calls `_internal.create_storage_buffer`, which frees the buffer and allocates a new one; `ComputeShaderResourceInternal::update_storage_buffer` (:227) is never called. Every sphere, SDF and mesh modifier change (`voxel_modifier_sphere.cpp:85`, `voxel_modifier_sdf.cpp:58`, `voxel_modifier_mesh.cpp:131`) reallocates a GPU buffer, and moving a modifier each frame does so each frame. Use the in-place update when the size is unchanged. — Confirmed (code path); cost needs measurement
- [gpu] compute_shader_resource.cpp:346-355 — the destructor frees `_internal.rid` without checking `is_valid()` (contrast `ComputeShader`, which goes through `clear`). A resource whose creation failed prints an RD error on destruction. — Confirmed, minor
- [gpu] compute_shader_resource.cpp:152 — known TODO: `Curve::sample_baked` lazily bakes, so the GPU thread can write the curve while the main thread reads or edits it. — Confirmed (known)
- [gpu] compute_shader.cpp:142-199 — the binary shader cache is never pruned. Its key includes the source hash, and graph-generator shaders are regenerated on every graph edit, so each edit leaves another `.bin.cache` file under `shader_cache/<name>/`. Writes are not atomic (a crash mid-write leaves a truncated file; the RD rejects it and the code recompiles, so it recovers, at the cost of an error print). The key has no Godot version, so after an engine upgrade every cached file is rejected once. — Confirmed (mechanism)
- [gpu] compute_shader.cpp:143, :159 — the same verbose line is printed twice. The file is not clang-formatted (`if(`, trailing whitespace) unlike the rest of the tree. — Confirmed, trivial
- [gpu] gpu_storage_buffer_pool.cpp:14-20, :90-151 — size classes grow by 1.5×, so a buffer may be up to 50% larger than requested, and pooled buffers are kept until the device is cleared: the pool's footprint is the peak of every size class ever used. A request above the largest class fails with an assertion rather than a direct allocation. — Confirmed (structure)

### Detail rendering (CPU)
- [detail] detail_rendering.cpp:44 — `dilate_normalmap` indexes the neighbour as `nx + ny * size.y`; the row stride is `size.x`. Harmless today because the only caller (:675) passes a square tile, wrong for any other shape. — Confirmed (latent)
- [detail] detail_rendering.cpp:172-179, :686-692 — pixels with no triangle under them keep a zero normal; after two dilation steps the far ones are still zero. Octahedral encoding divides by `|x|+|y|+|z| = 0` and produces NaN. It is saved only by the argument order of `math::max` (`a > b ? a : b` returns 0 for NaN), so those pixels store (0,0), which decodes to a strong diagonal normal rather than a neutral one; the XYZ path stores a neutral 128 grey. Guard `sum == 0` explicitly. Visible only where the shader's filtering reaches past the dilation margin. — Confirmed (math); visual effect plausible
- [detail] detail_rendering.cpp:716-750 — the lookup packs a tile index into 14 bits (max 16,383), but a 32³ mesh block has 32,768 cells. Past 16,383 non-empty cells the index silently wraps in release builds (only a verbose print in debug), so those cells read another cell's tile. Rare (needs a very folded surface) but silent. — Confirmed (math)
- [detail] detail_rendering.cpp:536-543 — samples are taken at pixel corners (`xi * step`), not centres, so each tile is offset by half a pixel from where the shader samples it. Related to the TODO at :538. The GPU path does the same (detail_gather_hits.glsl:133), so the two agree; whether it is half a pixel off depends on how a material's shader maps tile UVs, which the module does not own. — Plausible
- [detail] detail_rendering.h:74-77 — `DetailTextureData::clear()` leaves `tile_indices` behind; a reused instance in edited-tiles mode would carry stale indices. No caller reuses one today. — Confirmed (latent)
- [detail] detail_rendering.cpp:887-898 — `lod_index - begin_lod_index` is unsigned, so a call with `lod_index < begin_lod_index` shifts by about 2³², which is UB. Both terrain callers only reach it at or above `begin_lod_index`: the fallback copies a parent block that already has a detail texture (voxel_lod_terrain.cpp:2184-2196), and the direct path runs after a texture was rendered for that LOD (:2281). It is latent; clamp it anyway. — Confirmed (latent), Nit
- [detail] Sound: the trilinear corner order at :277-287 matches `interpolate_trilinear`'s signature (checked index by index).

### Detail rendering (tasks and GPU)
- [detail] render_detail_texture_task.cpp:142-144 and :429-431 — both `apply_result`s check `callbacks.mesh_output_callback != nullptr` and then call `callbacks.detail_texture_output_callback`, which `check_callbacks()` does not require (voxel_engine.h:117-123; the detail check is commented out). A volume that registers without the detail callback crashes here instead of hitting the assertion. Check the callback that is called. — Confirmed (code path)
- [detail] render_detail_texture_gpu_task.cpp:28-298 — `prepare` has about twenty `ERR_FAIL_COND` early returns, several after resources were created, and the runner calls `collect` regardless (gpu_task_runner.cpp:166, :198). `collect` then downloads from an invalid texture, frees invalid RIDs (an error print each) and queues a pass-2 task whose `Image::create_from_data` fails on the empty data (render_detail_texture_task.cpp:399). `output_textures->valid` is never set, so that block never gets detail textures and nothing retries. A failing shader (for example a graph the detail shader cannot compile, :37) makes this happen for every block. Give the task a `_prepared` flag, skip the download when false, and report the failure to the volume. — Confirmed (code path)
- [detail] render_detail_texture_gpu_task.cpp:179, :196, :209, :219, :243 — five pool allocations are not checked for null, unlike the four before them. A request above the pool's largest size class (gpu_storage_buffer_pool.cpp:156) binds an invalid RID to the uniform set. — Confirmed, minor
- [detail] render_detail_texture_gpu_task.cpp:42-53, :257, :271-298 — per task it creates two textures, a uniform buffer, four or more compute pipelines and five or more uniform sets, and frees them all after a blocking `texture_get_data` (:571). The TODOs name the pipeline cache; caching the four fixed pipelines in `BaseGPUResources` and pooling the dilation UBO is the cheap part. — Confirmed (structure); gain needs measurement
- [detail] render_detail_texture_task.cpp:153-156 — `is_cancelled` always returns false, so detail tasks for blocks the viewer has left still run (CPU path) or reach the GPU. — Confirmed (known TODO)
- [detail] render_detail_texture_task.cpp:269, :272-275 — the mesh indices and vertices are copied a second time into the GPU task (the first copy is the TODO in the header at :135). — Confirmed (known)
- [detail] render_detail_texture_gpu_task.h:23-24 — the atlas size is `uint16_t`; `pixels_across` reaches 182 × tile_resolution for a full 32³ block, under 65,535 but above common GPU texture limits (16,384) once tile_resolution is 128 or more, where `texture_create` fails into the path above. — Plausible (needs large settings)
- [detail] render_detail_texture_gpu_task.cpp:190 — field name typo `pxiel_world_step`. — Trivial
- [detail] Sound: the modifier ping-pong (:392-442) swaps the C++ references after `set_binding`, and `uniform_set_create` copies bindings at creation, so each stage reads the previous output and the normalmap stage reads the last one. Checked by hand.

### Storage: VoxelBuffer
- **(#42)** [storage] voxel_buffer.cpp:117-118 — **the default raw value of a 32-bit SDF channel is the integer 100, not the bits of 100.0f.** `get_default_sdf_raw_value` returns `constants::SDF_FAR_OUTSIDE` (a `float`, voxel_constants.h:51) as `uint64_t`, which converts it numerically. Every reader reinterprets a 32-bit raw value as float bits (`raw_voxel_to_real`, voxel_buffer.h:132), so an untouched 32-bit SDF channel reads as 1.4e-43, on the surface, where 16-bit and 8-bit channels read as far outside. `clear()` (:227) runs this on every `create`, so every fresh 32-bit-SDF buffer is "all surface" until written. 32-bit SDF is a supported format (`VoxelFormat::get_supported_depths`, voxel_format.cpp:30-31). Fix: return the bits (`MarshallFloat{SDF_FAR_OUTSIDE}.i`), and add a test that a cleared 32-bit buffer reads 100. — Confirmed (math); visible wherever a cleared, unwritten 32-bit buffer is read, for example the out-of-bounds chunks of `VoxelData::copy` (item below)
- [storage] voxel_buffer.cpp:111-135 — the same function has no 64-bit case: a 64-bit SDF channel prints "Unsupported depth" on every `clear()` (so on every create and destruction) and defaults to 0.0, the surface. `get_default_indices_raw_value` does the same for 32/64-bit index channels. `VoxelFormat` limits SDF to 32-bit, but `VoxelBuffer::set_channel_depth` accepts 64 from scripts. — Confirmed
- EXTENDS(smaller note on get_range_f) [storage] voxel_buffer.cpp:954-1010 — `get_range_f` is wrong for quantised channels. The non-uniform path converts to normalised and then multiplies by `get_sdf_quantization_scale` (0.1 / 0.002), when decoding needs the inverse (×10 / ×500; compare `get_unscaled_sdf` :1269). The result is 100× too small for 8-bit and 250,000× too small for 16-bit, and the seed value from `get_voxel_f` (:956, already decoded) is mixed into the comparisons in the other unit. Its only caller is the mesh SDF viewer in the editor (`voxel_mesh_sdf_viewer.cpp:83`), so the visible effect is a wrong display range. — Confirmed (math)
- **(#44)** [storage] voxel_buffer.cpp:1470-1578 — **`paste_src_masked_dst_predicate` reads the destination mask after it has already pasted into it.** Channels are processed in the caller's order; once the mask channel itself is pasted (:1485-1502), later channels evaluate `dst_predicate(dst_buffer.get_voxel(pos, dst_mask_channel))` on the new value (:1520-1521), which is the source's non-writable value, so they are not pasted where the mask channel was. The metadata pass runs after all channels (:1531-1577) and has the same problem for every voxel that was pasted: the old destination metadata is not erased and the source metadata is not copied. With the default "TYPE is both masks" setup, pasting TYPE and any other channel, or metadata, gives a partial paste. Fix: evaluate the destination predicate into a bitmask first (or process the mask channel last, and do metadata before channels). — Confirmed (code order); reached through both `paste_src_masked_dst_writable_*` and `VoxelTool.paste_masked_writable_list`
- [storage] voxel_buffer.cpp:1444, :1544, :1548 — `const uint32_t src_v/dst_v = get_voxel(...)` truncates the 64-bit value before comparing it with a `uint64_t` mask value. (adds to #4) — Confirmed, minor
- [storage] voxel_buffer.cpp:364-415 — `fill` on an allocated channel writes every voxel and keeps the allocation; it could free the channel and set `defval`, which is what the uniform case does. Same for a `fill_area` covering the whole buffer (:417-481). — Confirmed (structure)
- [storage] voxel_buffer.h:304-327 — `copy_channel_to<T>`'s uniform path passes the raw `uint64_t` `defval` to `fill_3d_region_zxy<T>`, which converts it numerically: for `T = float`/`double` that is the same bug as the first item. The template has no caller. — Confirmed (latent)
- [storage] voxel_buffer.h:218, voxel_format.h:32 — `VoxelBuffer::get_default_sdf_value` and `VoxelFormat::get_default_sdf_raw_value` are declared and never defined. — Confirmed, trivial

- [storage] (adds to the masked-paste item) tests/voxel/test_voxel_buffer.cpp:413, :668 — both masked-paste tests paste a single channel that is also both masks and never check metadata, so neither can see the ordering bug. — Confirmed
### Storage: metadata, funcs, mixel4
- **(#45)** [storage] metadata/voxel_metadata_factory.cpp:41-46 — **`try_construct` calls the constructor twice**: it checks the first instance `m` for null, then returns a second `ctor()` and leaks `m`. Every custom metadata deserialised from a save or the network (each `VoxelMetadataVariant` included) leaks one object. Fix: `return m;`. — Confirmed
- [storage] metadata/voxel_metadata_variant.cpp:20-24 — `duplicate()` uses `Variant::duplicate()`, which is shallow for arrays and dictionaries, so metadata copied by `copy_from` (copy, paste, `copy_voxel_metadata*`) shares nested containers with the source; editing a pasted voxel's inventory array edits the original's too. Use `duplicate(true)`. — Confirmed (Godot API semantics)
- [storage] metadata/custom_voxel_metadata.h:24 — `duplicate()` is not `const`, though it is called on the source of a copy through a pointer whose constness is lost (voxel_metadata.cpp:47-55). Make it `const`. — Trivial
- [storage] mixel4.h:16-31, :122-179 — decoding scales a 4-bit weight by 16 (maximum 240) and blending divides by 255, so a full weight reads back as 0.94. `weights_f[i] < target_weight` (:167) is therefore always true for `target_weight == 1`, and every stroke re-encodes every voxel it touches. Encoding truncates (`>> 4`) rather than rounding, which biases weights downward. — Confirmed (math); quality effect minor
- [storage] funcs.h:139-140 — the comment for `s16_to_snorm` says "int8" and "-32767" (the unmatched value is -32768). — Trivial
- [storage] Sound: `clip_copy_region_coord`, `copy_3d_region_zxy` (row-wise memcpy with the whole-buffer fast path) and `fill_3d_region_zxy` were checked for negative and partial regions.

### Storage: VoxelBuffer script bindings
- [storage] voxel_buffer.cpp:752-765 — `set_channel_from_bytes` allocates the channel uninitialised (`create_channel_noinit`) and only then checks `src.size() == channel.size_in_bytes`. A script calling `set_channel_from_byte_array` with an array of the wrong size gets an error and a channel full of uninitialised heap memory, marked `COMPRESSION_NONE`. Check the size first. — Confirmed (code order)
- [storage] voxel_buffer_gd.cpp:604-662 — `op_select_less_src_f_dst_i_values` clamps the two output values to 0-65535 only on the 32→16-bit fast path's non-uniform branch. The uniform branch (:631) and the generic path (:656) put them through `int16_t`, so values above 32,767 come out negative and are sign-extended into the `uint64_t` written by `fill`/`set_voxel` (a 64-bit `defval` on a 16-bit channel, or 0xFFFF… on a 32-bit one). — Confirmed
- [storage] voxel_buffer_gd.cpp:680-707 — in GDExtension builds `for_each_voxel_metadata` never calls the callback and prints an error per item, claiming godot-cpp lacks `Callable::call`, while `for_each_voxel_metadata_in_area` (:728-731) calls `callback.call(...)` in the same build. The first is stale and broken for no reason. — Confirmed
- [storage] voxel_buffer_gd.cpp:910, doc/classes/VoxelBuffer.xml:302-305 — `op_mul_value_f`'s float argument is bound and documented as `other`. `fill_area_f` (:890) lacks the `DEFVAL(0)` its siblings have. `VoxelBuffer::duplicate(bool)` (:455) exists but is not bound, so scripts can only copy a buffer channel by channel. `get_sdf_quantization_scale` (voxel_buffer_gd.h:180) is declared and never defined. — Confirmed, trivial
- [storage] voxel_buffer_gd.cpp:779-797 — the top-down debug image takes `h = -1` for a column with no negative voxel (the loop runs out), giving a negative colour. — Trivial
- [storage] voxel_buffer_gd.cpp:139 — `size.x * size.y` multiplies in `int` before widening; it overflows at the 65,535 maximum size. (adds to #17) — Confirmed, minor

- [storage] voxel_data_block.h:53-61 — the copy assignment `VoxelDataBlock operator=(const VoxelDataBlock &)` returns by value, so every copy-assign makes a second copy (and a second shared_ptr increment/decrement). Return `VoxelDataBlock &`. The move constructor and assignment copy `viewers` and leave it in the source. — Confirmed, minor
- [storage] voxel_format_gd.cpp:101 — the depth enum hint is "8bit,16bit,32bit", so a 64-bit depth cannot be chosen in the inspector, and an existing 64-bit setting shows as out of range. `_b_set_data` (:59-70) does not `emit_changed()`. — Confirmed, trivial

### Storage: memory pool
- [storage] voxel_memory_pool.h:82-88 — `get_pool_index_from_size` asserts that `size` fits in 32 bits only in debug builds, but the caller has already ruled out anything over 1 MiB, so the assert is dead. — Trivial

### Storage: VoxelDataMap
- **(#43)** [storage] voxel_data_map.h:206-224, voxel_data_grid.h:162-177 — **`write_box_2` hard-codes `uint16_t, uint16_t`** and skips the depth dispatch that `VoxelBuffer::write_box` has (the dispatching `write_box_2` is commented out, voxel_buffer.h:451-479). `VoxelFormat` allows an 8-bit INDICES channel (voxel_format.cpp:34-35). With one, texture painting (edition/funcs.h:564, `MODE_TEXTURE_PAINT`) reads and writes the 8-bit buffer as 16-bit. A debug build's assert returns early (voxel_buffer.h:414-415); a release build writes past the end of the channel, a heap overflow. Refuse a non-16-bit channel in release too, or restore the dispatch. — Confirmed (code path)
- [storage] (adds to the 32-bit default SDF item) voxel_data_map.cpp:262-272 — `copy()` fills missing blocks with `_format.get_default_raw_value(channel)`, which is `VoxelBuffer::get_default_raw_value` (voxel_format.h:27-28), so with a 32-bit SDF and no generator callback a copy over unloaded space returns SDF ≈ 1.4e-43 (on the surface), not "far outside". The callers are `VoxelData::copy` (voxel_data.cpp:358), both voxel tools' `copy` and `VoxelAStarGrid3D` (voxel_a_star_grid_3d.cpp:54). — Confirmed (code path)
- [storage] voxel_data_map.cpp:84-89 — `set_voxel` does not check `has_voxels()` (its float twin does, :106). On a block made by `set_empty_block`, `get_voxels()` dereferences a null shared_ptr in release builds. The only caller in the tree is a test, so this is latent. — Confirmed, latent
- [storage] voxel_data_map.cpp:91-100 — `get_voxel_f` on a missing block returns `SDF_FAR_OUTSIDE` for every channel, colour and data channels included. `get_voxel` returns `int`, `set_voxel` takes `int` (adds to #4), and `get_block_count` returns `int`. — Confirmed, minor
- [storage] voxel_data_map.cpp:182-191 — `is_block_surrounded` does 26 hash lookups per call; the TODO says so. Callers are in the terrain loop (checked in the terrain pass). — Needs measurement
- [storage] Sound: `copy()`'s per-block clipping (it relies on `clip_copy_region` to shift `dst_min`) and the metadata offset in `copy_voxel_metadata_in_area` were checked for blocks before and after `min_pos`.

### Storage: VoxelDataGrid
- [storage] voxel_data_grid.h:25-58 — the grid takes the spatial read lock only while collecting the blocks' shared_ptrs, then releases it, and `write_box` takes the write lock later. If a block is replaced in the map in between (`set_block_buffer(..., overwrite=true)` from a finished load, or an unload and reload), the edit lands in the orphaned buffer, which the shared_ptr keeps alive, and is silently lost. Blocks present without voxels are skipped silently too (the TODO at :45). — Plausible (window is between reference and write; check the edit callers in the edition pass)
- [storage] voxel_data_grid.h:250-256 — `create()` sets `_block_size` from the map but leaves `_block_size_po2` at the default, and `try_get_voxel_f` (:123, :132) uses the po2. They agree only because the block size is a compile-time constant today. Derive one from the other. — Confirmed, latent
- [storage] voxel_data_grid.h:162-177 — the hard-coded `uint16_t` `write_box_2` (see the VoxelDataMap item). — Confirmed

### Storage: VoxelData
- **(#100)** [storage] voxel_data.cpp:1173-1207 — **`has_blocks_with_voxels_in_area_broad_mip_test` can probe a LOD that does not exist.** `top_lod_index = min(next_pow2_shift(longest side in blocks), get_lod_count())` reaches `lod_count` itself, one past the last LOD. `_lods` is a fixed array of `MAX_LOD`, so this is not out of bounds, but that map is empty (cleared by `reset_maps`), and the test returns "no edits" whenever the box is at least 2^(lod_count-1) blocks across. With `lod_count == 1`, any box over one block reports no edits. Both callers are detail rendering (detail_rendering.cpp:325, :446): above the 8-block shortcut, edited terrain gets normal maps from the generator alone, so edits vanish from the detail texture. Fix: `min(..., lod_count - 1)`. — Confirmed (math)
- [storage] voxel_data.cpp:841-856 vs :887-899 — `update_lods` expects a listed LOD0 block may be gone (`ERR_CONTINUE(data_block == nullptr)` at :848) but leaves it in the list, and the cascade then hits `ZN_ASSERT(src_block != nullptr)` (:898). `ZN_ASSERT` traps in every build (util/errors.h:24-32). With more than one LOD, a block unloaded between `mark_area_modified` and `update_lods` crashes the process instead of being skipped. Remove it from the list, or `continue`. — Confirmed (code path); whether the terrain can unload in that window is to be checked in the terrain pass
- [storage] voxel_data.cpp:1116-1129, :1209-1288 — `get_missing_blocks(Box3i, lod)`, `view_area` and `unview_area` take a `lod_index` but clip to the bounds downscaled by the LOD0 block size, so at LOD n the clip is 2^n too loose. The clipbox streamer passes LOD > 0 boxes that it has clipped itself, so it is harmless there; the update task's preload (voxel_lod_terrain_update_task.cpp:439-446) passes boxes that are not obviously clipped, so blocks outside the bounds may be requested at LOD > 0. Use `get_block_size() << lod_index`. The header calls the view API "LOD0 only" while the streamer uses it at every LOD. — Confirmed (math); effect Plausible
- [storage] voxel_data.cpp:559-680 — `pre_generate_box` generates without locks and re-checks before inserting, but in streaming mode it re-checks only "already has voxels". A block unloaded during generation (`prev_block == nullptr`) is re-created as a generator cache in an area that is no longer loaded, which breaks the invariant at :611-613 ("non-loaded blocks must not be touched"). When that block's real data then arrives, `try_set_block` refuses it because a block exists, so the edits are not shown. In streaming mode, skip when `prev_block == nullptr`. — Plausible (needs the unload to land inside the window)
- [storage] voxel_data.cpp:387-395 — for an out-of-bounds chunk the generator callback returns without writing, so the map's temporary chunk buffer (`temp`, voxel_data_map.cpp:243-246) keeps the format defaults, and with 32-bit SDF that is the near-zero default (see the 32-bit default SDF item). — Confirmed (code path)
- [storage] voxel_data.cpp:143-150, :166, :321, :1322, :1340 — `_streaming_enabled` and `_full_load_completed` are plain bools; the second is commented "can be set by other threads". `_bounds_in_voxels` and `_format.depths` are read without the `_settings_mutex` their setters take. (adds to #11) — Confirmed
- **(adds to #12)** [storage] voxel_data.cpp:1010-1012 — the "TODO The destination block should be locked!" is stale: the destination's spatial write lock is held from :885. This corrects #12, which said the destination was unlocked. — Trivial
- [storage] voxel_data.h:436-440 — `FixedArray<Lod, MAX_LOD>` puts 24 RWLocks and 24 spatial locks in every `VoxelData` (more than 5 KB, per the TODO), whatever the LOD count. — Confirmed, minor
- [storage] Sound: `get_voxel`'s lock pairing on every path, `try_get_writable_voxel_buffer_assuming_spatial_lock` (generation under the block's own spatial write lock), save consumption (`consume_*`, `BeforeUnloadSaveAction`) and refcounting in `view_area`/`unview_area`.

### Streams: base and compression
- **(#46)** [streams] compressed_data.cpp:140-179 — **`compress()` ignores the result of `compress_lz4` / `compress_gd` and returns `true`.** If LZ4 compression fails (`compressed_size == 0`, or a source over 4 GiB), the caller gets success and a buffer holding only the header byte, so a save stores a block that cannot be read back, and the next load fails or reads it as empty. Return the inner result. — Confirmed (code path)
- [streams] compressed_data.cpp:155-165 — `compress_gd` ignores its `mode` parameter and always uses ZSTD. It also copies the data three times (to a PackedByteArray, through Godot's compressor, into the writer); the comment admits the overhead. Calling zstd directly, as LZ4 is called, would avoid it. — Confirmed, minor
- [streams] compressed_data.cpp:106-110 — `COMPRESSION_NONE` resizes to `src.size() - 1` with no check that `src` is non-empty, so an empty payload underflows to a huge resize. (adds to #6) — Confirmed
- [streams] voxel_stream.h:155, voxel_stream.cpp:95-96 — `_compression_mode` is a plain field read by save tasks on worker threads while the inspector can set it. (adds to #11) — Confirmed, benign in practice
- [streams] voxel_stream.cpp:134-135, :150 — `get_block_size` is bound as returning `Vector3` (floats) for an integer size. — Trivial

### Streams: instance data and load/save tasks
- **(#47)** [streams] load_block_data_task.cpp:121-130 — **saved instances are kept only when the voxel block was found.** The check is `voxel_query_data.result == RESULT_BLOCK_FOUND` where it should be `instances_query.result`. A block whose instances were saved (the player removed some trees) but whose voxels were not (never edited, `save_generator_output` off) loads with `_instances == nullptr`, so the instancer regenerates the defaults and the removal is lost. — Confirmed (code)
- [streams] load_block_data_task.cpp:79-80, :160-175 — on `RESULT_ERROR` the task logs and then delivers `_voxels`, a freshly created default buffer, as a successfully loaded block (`dropped = false`). A transient read error therefore shows an empty block, and the first edit there marks it modified and saves the empty block over the real one on disk. Deliver it as dropped (so it is requested again) or as an error the terrain can show. — Confirmed (code path); data loss needs an edit after the error
- [streams] save_block_data_task.cpp:126-130 — "flush on the last tracked task" reads `get_remaining_count() == 1` and then calls `post_complete()` as two separate steps. Two tasks finishing together can both read 2, and then nobody flushes; one task can also flush while another of the group is still writing. Have `post_complete` return the new count and flush when it reaches 0. — Confirmed (code path; the window is small)
- [streams] save_block_data_task.cpp:96-97, :147-160 — the save's `q.result` is never read: a stream that fails to write reports nothing, and `apply_result` tells the terrain the block was saved. — Confirmed
- [streams] save_block_data_task.cpp:89-94 — each save copies the block again, though the voxels it is given are usually already a copy (`VoxelData::consume_block_modifications` at voxel_data.cpp:1075, `ScheduleSaveAction` with `with_copy`). That is two full copies per saved block; the TODO says so. — Confirmed (code path)
- [streams] instance_data.cpp:24-52 — the quaternion encoding is asymmetric: `norm_to_u8` maps 0 to 128 (`128x + 128`), but `u8_to_norm` decodes 128 as `(128 - 127)/127 = 0.0079`. Every saved rotation picks up a bias of about +0.008 on x, y and z before normalisation (about 0.9° on an identity rotation), and an instance saved and loaded repeatedly drifts further each time. Use one convention (×127 + 127, rounded). — Confirmed (math)
- [streams] instance_data.cpp:163-168 — positions and scales are cast to `uint16_t`/`uint8_t` without clamping or rounding. An instance with a negative local coordinate (spawned below its block's origin, which the TODO at :136 expects) or a scale outside `[scale_min, scale_max]` converts a negative float to unsigned, which is undefined behaviour and in practice lands far from where it was. Clamp, then round. — Confirmed (UB)
- [streams] instance_data.cpp:133, :153 — the layer count is stored in 8 bits and the instance count in 16 without a check. Past 255 layers or 65,535 instances per layer in one block, the count wraps while every instance is still written, so the reader stops early, misses the trailing magic and rejects the whole block. — Confirmed (code path); the limits are generous
- [streams] load_block_data_task.h:52 — `_block_size` is a `uint8_t`. Fine at the current maximum of 32, but a block size of 256 would wrap to 0. — Trivial

### Streams: block serializer, cache, memory and script streams
- **(#48)** [streams] voxel_block_serializer.cpp:385-486 with :590, :603-606 — **v3 (and therefore v2) blocks can never be loaded.** The v3 format (doc/source/specs/block_format_v3.md:38-46, :82-109) puts a `uint32` `metadata_size` header before the metadata and a 4-byte epilogue `0x900df00d` at the end. `migrate_v3_to_v4` treats everything after the channels as a run of Variants: it decodes the size header (and, for a block with no metadata, the epilogue itself) as Variant data, and its output has neither a metadata size header nor an epilogue. The recursive `deserialize` (:606) checks the epilogue first (:584-590), so it rejects every migrated block. A v2 block migrates to v3 and then hits the same wall. No test covers migration (tests/voxel/test_block_serializer.cpp only round-trips the current version). Fix: skip the size header, stop at `size - 4`, write the v4 size header and the epilogue, and add a fixture per old version. — Confirmed (code against the spec)
- [streams] voxel_block_serializer.cpp:403, :512 — the migrations compute `volume` as `size_x * size_y * size_z` in `int`/`unsigned int` from untrusted 16-bit sizes, which overflows (signed: undefined behaviour) for large headers before any check. (adds to #6, #17) — Confirmed
- [streams] voxel_block_serializer.cpp:104-115 — the `read`/`write` helpers cast through `*(T *)ptr` (unaligned, strict-aliasing violation); nothing uses them. Delete them. — Trivial
- [streams] voxel_stream_memory.cpp:58-74 — `load_instance_blocks` never sets `q.result = RESULT_BLOCK_FOUND` when it finds a block. In `LoadBlockDataTask` the query is default-constructed with `result` uninitialised (load_block_data_task.cpp:121), so the caller then reads an indeterminate value (undefined behaviour). Initialise `result` in the struct, and set it. — Confirmed
- [streams] voxel_stream_cache.cpp:32-57 — `save_voxel_block` copies the caller's buffer on first insert but `move_to`s it (leaving it emptied, with the `move_to` problems) when the position is already cached. Whether the caller's buffer survives depends on the cache state. Callers pass the save task's private copy, but `VoxelStream.save_voxel_block` from a script passes the script's own buffer through. Pick one: always copy, or take by rvalue. — Confirmed (code path; script effect depends on the stream, see the SQLite and region items)
- [streams] voxel_stream_cache.h:51-65, voxel_stream_cache.cpp:50, :108 — `_count` is a plain `unsigned int` incremented under per-LOD locks (different mutexes) and reset in `flush` before any lock is taken. (adds to #11) — Confirmed
- [streams] voxel_stream_script.cpp:52-77 — when `_load_voxel_block` is not implemented, the result is `RESULT_ERROR`, which `LoadBlockDataTask` turns into an empty "loaded" block (see the load-task item). — Confirmed (code path)
- **(adds to #6)** [streams] voxel_block_serializer_gd.cpp:67-131 (ignored results at :91 and :131, unbounded resizes at :79 and :88) — with `decompress == false`, `deserialize_from_*` ignores `deserialize`'s result, so a corrupt buffer fails silently and leaves the target half-written. `deserialize_from_stream_peer` resizes to a caller-supplied `size` with no upper bound (a size read off the network allocates whatever it says). `serialize_to_stream_peer` returns 0 on a null argument and -1 on failure. (adds to #6) — Confirmed

### Streams: region files
- **(#50)** [streams] voxel_stream_region_files.cpp:552-562 — **`close_oldest_region` always closes the newest region.** `oldest_time` stays 0, so `time >= oldest_time` holds for every entry and the loop keeps the last index, which is the region opened most recently. `last_opened` is also set only on open (:535), never on use, so even a fixed loop is FIFO, not LRU. With more than 8 regions in play, the stream closes the region it just opened and re-opens (re-reads the header, and in debug builds walks every block, see below) on the next request. Fix: track `oldest_time = time` and stamp `last_opened` on every cache hit. — Confirmed
- **(#49)** [streams] voxel_stream_region_files.cpp:885-891, :690-691 — **`convert_files` writes garbage channel depths.** The new `Meta` is built without `channel_depths` (`FixedArray` has no initialiser, fixed_array.h:142), `_convert_files` assigns it to `_meta` and `save_meta` writes it to disk. `_meta_saved` is then true, so `_save_block` never takes depths from the first block (:207-214) and its format check (:219-221) rejects every converted block. Copy `channel_depths` from the current meta. — Confirmed
- **(#49)** [streams] voxel_stream_region_files.cpp:771-794 — **shrinking the block size converts nothing.** The "copy to multiple blocks" branch runs when the old blocks are larger, but computes `area = new_block_size / old_block_size`, which is 0, so the loop body never runs and every block is dropped from the converted world. It should be `old / new`. The other branch (:747-770) computes `rel = block_pos % ratio`, which is negative for negative block positions (C++ `%` truncates), so blocks below the origin are pasted outside the target; use `math::wrap`. The old block's load result is not checked either (:731), so a failed read is converted as default voxels. The source says the path is untested (:590). — Confirmed
- [streams] voxel_stream_region_files.cpp:605 — the comment says "keep file cache to a minimum", but `MAX(1, FOPEN_MAX)` picks the maximum. Meant `1`. — Confirmed (trivial)
- [streams] voxel_stream_region_files.cpp:414-417, :837-883 vs region_file.cpp:30-45, :81-83 — the stream accepts sizes the region format cannot hold. `region_size_po2 = 8` (256 blocks) passes `check_meta` and the setter, but `RegionFormat::validate` rejects 256 (`>= MAX_BLOCKS_ACROSS`, and the header stores it in a byte). Large blocks fail the worst-case sector check (`block_size_po2 = 5` with the default 512-byte sector already needs 640 sectors > 255). `open_region` ignores `set_format`'s result (:494), opens or creates the file with the previous format (on a new `RegionFile`, an empty block table with a 16³ header, written to disk), and then rejects it as "unexpected format". Loads report "not found" and the terrain regenerates over saved data; every save fails. Validate in the setters and in `check_meta` with the same rule, and check `set_format`. — Confirmed (code path)
- [streams] region_file.cpp:136-180 — `load_header` reads the format only for version 3 and accepts any other version byte (a future v4, or garbage) as if it were v2, reading the block table from the wrong offset. Reject unknown versions there. The stream meta has the same gap: `version` is never compared to `FORMAT_VERSION`, and `meta.version < 0` on a `uint8_t` (voxel_stream_region_files.cpp:396) is always false. — Confirmed
- [streams] region_file.cpp:209-231 — `open` treats any failure of the read-write open as "not found" and, with `create_if_not_found`, re-opens with `WRITE_READ`, which truncates an existing file. A transient failure (a sharing violation from a backup tool or antivirus on Windows) can therefore wipe a region. Create only on `ERR_FILE_NOT_FOUND`. — Plausible
- [streams] region_file.cpp:282-284, :689-724 — `debug_check` runs on every `open` in `DEBUG_ENABLED` builds, which include the editor: one seek and read per stored block. With the eviction bug above, the editor pays it on nearly every request once more than 8 regions are live. — Confirmed
- [streams] voxel_stream_region_files.cpp:466-516, :166-169 — a missing region costs an allocation, a `set_format` and a failed file open per block request, and the "file does not exist" state is never cached (`file_exists` is always true for a cached region, so the check at :167 is dead). The source notes it (:501-504). Cache misses as negative entries. — Confirmed
- [streams] region_file.cpp:364, :403-405, :458, :527-536 — sector offsets are computed in `unsigned int`; `validate` allows up to 2^24 sectors of up to 64 KiB, so offsets past 4 GiB wrap. Use `uint64_t`. — Confirmed (edge)
- [streams] region_file.cpp:104-110, :177-179 — the block table is written and read as raw native-endian `uint32` (TODOs acknowledge it); files are not portable to a big-endian host. — Trivial
- [streams] voxel_stream_region_files.cpp:934-936 — the size setters are bound without argument names (`D_METHOD("set_block_size_po2")`), so the docs show `arg0`. — Trivial
- [streams] voxel_stream_region_files.cpp:134, :190, :919 — every load, save and flush takes one stream-wide mutex for the whole file I/O, so region I/O is serial across worker threads. A per-region lock would let different regions load in parallel. — Confirmed (design)

### Streams: SQLite
- **(#51)** [streams] voxel_stream_sqlite.cpp:580-593 with voxel_stream_cache.h:19-31 — **saving a block's voxels erases its saved instances.** A cache `Block` has `has_voxels`/`voxels_deleted` for voxels but only a `UniquePtr` for instances, so "instances not saved in this window" and "instances deleted" are both `nullptr`. `flush_cache_to_connection` always writes the instance column; for a voxel-only block it binds NULL (connection.cpp:493-494), and the `ON CONFLICT ... SET instances=excluded.instances` upsert (connection.cpp:276-281) wipes whatever the database held. The terrain saves edited voxel blocks and the instancer saves instance blocks on separate schedules, so editing terrain in a block with persisted instance changes (removed trees, for example) loses those changes at the next flush. No test saves both kinds (tests/voxel/test_stream_sqlite.cpp). Fix: add `has_instances` to the cache block and skip the instance write when it is false. — Confirmed (code path)
- **(#52)** [streams] voxel_stream_sqlite.cpp:719-723 — **`copy_blocks_to_other_sqlite_stream` always fails for equal block sizes.** `ZN_ASSERT_RETURN_V_MSG` returns when its condition is false, and the condition is `dst != src`, so streams with the same block size (the only supported case) are rejected with the message "different block sizes is not supported". Neither stream overrides `get_block_size_po2`, so in practice the function never copies anything. It is not bound to scripts or tested. When fixed, it should copy inside one destination transaction (each `save_block` currently auto-commits, one fsync per row), check each location against the destination's coordinate range (a smaller range silently masks bits and collides keys), and bypass or invalidate the destination's caches. — Confirmed
- [streams] voxel_stream_sqlite.cpp:637-643, :666-668 — the key cache is filled only when a new connection is opened. Enabling it with `set_key_cache_enabled(true)` after the stream has opened a connection (the pool keeps it) leaves the cache empty, and `load_voxel_blocks` then reports every stored block as not found (:187-190): the terrain regenerates over saved data and the next save overwrites it. The flag is a plain `bool` read on worker threads. The result of `load_all_block_keys` is ignored, so a failed scan has the same effect. Fill the cache in the setter (or on first use after it), and make the flag atomic. — Confirmed (code path)
- [streams] voxel_stream_sqlite.cpp:268-271 — a save inserts into the block cache before adding the key, so a concurrent load can see "no key" (not found) for a block that is in the cache. Add the key first. — Plausible (race window)
- [streams] voxel_stream_sqlite.cpp:224-229, :466 — `load_voxel_blocks` ignores `decompress_and_deserialize`'s result and reports a corrupt block as found with a half-written buffer; `load_all_blocks` drops it with only an error. Return `RESULT_ERROR` for the first. (adds to #6) — Confirmed
- [streams] connection.cpp:255-331 — when any statement fails to prepare, or `load_version` fails, `open` returns false without `close()`, so `_db` and the already prepared statements stay open and `is_open()` reports true. `get_connection` deletes the object, which closes it, so the stream itself does not leak, but a direct user of `Connection` sees an open, half-built connection. — Confirmed
- [streams] connection.cpp:149-167, :871-920 — `TransactionScope` commits on scope exit whether or not the work inside succeeded. In `migrate_from_v0_to_v1`, if the `UPDATE` fails after `ALTER TABLE` succeeded, the scope commits a three-column `meta` with version still 0. The next `open` prepares the v0 two-value `INSERT INTO meta` against three columns, which fails, so the database can never be opened again. `save_meta` has the same shape (meta row committed, channel rows not). Give the scope an explicit `commit()` and roll back otherwise. — Confirmed (code path)
- [streams] connection.cpp:633, :680 — `String("...{0}...{1}").format(rc, sqlite3_errmsg(db))` passes an `int` as the values and the error text as the placeholder pattern, so the logged message keeps a literal `{0}`/`{1}` and loses the SQLite error. Use `varray(rc, ...)` or `zylann::format`. — Confirmed
- **(adds to #6)** [streams] block_location.h:94-125, :150-176, connection.cpp:126-139 — decoding a key from a corrupt row reads out of range: `decode_string_csd` indexes `s[pos]` without checking `pos < s.size()`, and `decode_blob80` checks the 10-byte length only in debug builds (a NULL or short blob reads past it in release). (adds to #6) — Confirmed
- [streams] connection.cpp:202-216 — no `PRAGMA journal_mode=WAL` (or `synchronous`) is set, so the database uses the rollback journal: a reader holds a shared lock that blocks a writer's commit. `load_all_blocks` keeps its statement stepping through the whole table while callbacks deserialise each block, so a concurrent flush waits on the 1 s busy timeout and then fails (#15). WAL lets readers and the writer proceed together and is the usual setting for this access pattern. — Confirmed (design)
- [streams] voxel_stream_sqlite.cpp:290-312 — `load_instance_blocks` does not consult the key cache (unlike the voxel path), so with the cache enabled every instance query still reaches the database. — Confirmed
- [streams] block_location.h:145-147 — the bit-layout comments for bytes 7-9 of the blob key say `y` where they mean `z`. — Trivial

### Streams: MagicaVoxel (vox)
- **(#53)** [streams] vox_loader.cpp:31, :43-58 — **`load_from_file` picks the write format from the COLOR channel, not `dst_channel`.** `depth = voxels.get_channel_depth(CHANNEL_COLOR)` is used to write into `dst_channel`. Loading into an 8-bit channel while COLOR is 16-bit writes `2 * N` bytes into an `N`-byte buffer (a heap overflow); the reverse fills half the channel with packed garbage. Use `get_channel_depth(dst_channel)`. — Confirmed
- [streams] vox_data.cpp:14-47, :274-284, vox_data.h:131 — the MagicaVoxel default palette (`g_default_palette`) is defined but never used. A file without an `RGBA` chunk (the format's default-palette case) gets an all-zero, fully transparent palette, and `clear()` does not reset the palette between loads either. Initialise `_palette` from the default in `clear()`. — Confirmed
- [streams] vox_loader.cpp:28 — `data.get_model(0)` `CRASH_COND`s on a file with no `XYZI` chunk, so a script loading an empty or scene-only file aborts the process. Check `get_model_count()`. — Confirmed
- **(adds to #37)** [streams] vox_data.cpp:243-257 — `SIZE` is checked for `> 256` but not for negative or zero values; a negative axis makes `resize(x * y * z)` request a huge `size_t` (an uncaught `length_error`/`bad_alloc` aborts the editor on import). `num_voxels` in `XYZI` is not checked against `chunk_size`, so a garbage count loops up to 2^32 times reading zeros past EOF. (adds to #6's "untrusted input" theme) — Confirmed
- **(adds to #37)** [streams] vox_data.cpp:233-493 — known chunks never re-sync to `chunk_start + chunk_size`, so a chunk with extra bytes (a newer revision) desynchronises the rest of the file; `nTRN` with more than one frame and `nSHP` with more than one model (animation, MagicaVoxel 0.99.7 and later) are rejected and fail the whole load rather than taking frame 0. — Plausible (format evolution)
- [streams] vox_data.cpp:505, :563-577 — cycles are not detected (TODO). The root check catches a graph with no root, but a cycle reachable from a valid root (R→A→B→A) passes validation, and any recursive traversal of the scene graph (the scene importer) then recurses without end. Track visiting state in one DFS. — Plausible
- [streams] vox_data.cpp:509, :539, :552 — `reinterpret_cast` from `const Node *` to the derived node types; it should be `static_cast`. `get_material_id_for_palette_index` (:618-624) looks the key up only to return the key. — Trivial

### Edition: funcs
- **(#54)** [edition] funcs.h:262-272, :539-561, :680-702, :744-766 — **SDF edits corrupt any SDF channel that is not 16-bit.** Every add, remove and set goes through `SdfOperation16bit`, whose `operator()` takes and returns `int16_t`. `VoxelBuffer::write_box` dispatches on the channel's actual depth (voxel_buffer.h:428-445), so the functor is fed `uint8_t` or `uint32_t` raw values. For an 8-bit channel the byte is decoded as a near-zero 16-bit snorm and the result is truncated back to 8 bits; for a 32-bit channel the float's bit pattern is truncated to `int16_t`, decoded and written back as a sign-extended integer, so every edited voxel becomes a meaningless float. `VoxelFormat` allows 8- and 32-bit SDF, nothing in `VoxelTool`/`VoxelToolTerrain`/`VoxelToolLodTerrain`/`VoxelToolBuffer` checks the depth before editing (grep: no depth checks besides the 32-bit-only stamp paths), and the TODOs at :542, :683 and :747 acknowledge the gap. Mesh SDF buffers are 32-bit (voxel_mesh_sdf_gd.cpp:130, :482), so `do_sphere` on such a buffer through `VoxelToolBuffer` is affected too. Fix: dispatch on depth with an 8/16-bit snorm functor and a float functor (or decode/encode through `get_voxel_f`/`set_voxel_f` semantics). — Confirmed (code path)
- [edition] funcs.h:24-47 — `interpolate_trilinear` computes `pfi = floor(pos - 0.5)` but then `pf = pos - pfi` instead of `pos - 0.5 - pfi`, so the fraction runs over [0.5, 1.5) and the interpolation extrapolates past the upper sample for half of every cell. Whatever the sample convention (corner or centre), the result is off by half a voxel and overshoots on curved fields; `SdfBufferShape` (stamping a mesh SDF) uses it. The "TODO Clamp pf" hints at the problem. — Confirmed (math; see the mesh SDF item for the sample convention)
- [edition] funcs.cpp:311-336 — `indices_to_bitarray_u16` validates the range only in debug builds; in release a negative entry in the script-supplied writable list (`paste_masked_writable_list`) becomes `set(uint64_t(-n))`, a heap write far out of bounds. A large value (2^31-1) sizes the bitset at 256 MB. Validate in every build. — Confirmed
- [edition] funcs.cpp:436-470 — `box_blur` accepts a zero-size destination axis (`dst_size >= 0`), but then `tmp` has zero volume and the Y pass still writes `tmp[tmp_i]` once per column: an out-of-bounds write when the source is exactly `2 * radius` thick. Require `> 0`. Every source read and destination write goes through `get_voxel_f`/`set_voxel_f` (a depth switch and decode per voxel); the TODOs at :483 and :613 note it. — Confirmed (edge) / perf
- [edition] funcs.cpp:127-128 — `get_path_aabb` reads `positions[0]` without checking for an empty span, and does not check `radii.size() == positions.size()`. — Confirmed (trivial)
- [edition] funcs.cpp:183-185 — `random.rand() % max_value` has modulo bias (negligible for small sizes). The callback adaptor (:287-307) cannot report a failed `Callable` call in GDExtension (TODO). — Trivial

### Edition: VoxelTool and its subclasses
- **(#55)** [edition] voxel_tool.cpp:339-410 with voxel_tool_buffer.h:14-46 — **`smooth_sphere` and `grow_sphere` wipe the area on a `VoxelToolBuffer`.** Both are bound on the base class and work as copy → modify → paste. `VoxelToolBuffer` overrides `paste` but not `copy`, so `copy` prints "Not implemented" and leaves the freshly created buffer at its defaults (far-outside SDF). The blur or grow then runs on air, and `paste` writes the whole box back, replacing the terrain inside it. `_allow_out_of_bounds = true` (voxel_tool_buffer.cpp:14) skips the only check. Implement `VoxelToolBuffer::copy` (it is a `copy_channel_from`), and make the base operations bail out when `copy` is unsupported. — Confirmed (code path)
- [edition] voxel_tool_terrain.h:90, voxel_tool_lod_terrain.h:82, voxel_tool_terrain.cpp:22-26, voxel_tool_lod_terrain.cpp:25-29 — the tools hold a raw `VoxelTerrain *` / `VoxelLodTerrain *` with only a comment ("Don't destroy the terrain while a voxel tool still references it"). A script that keeps the `RefCounted` tool after the terrain is freed (a scene change) calls through a dangling pointer. Store an `ObjectID` and resolve it per call (or have the terrain clear its tools). — Confirmed (design; use-after-free on misuse that scripts can easily reach)
- [edition] voxel_tool_terrain.cpp:18-26, voxel_tool_lod_terrain.cpp:25-29 — only `VoxelToolTerrain`'s default constructor calls `_random.randomize()`; the constructors the terrains actually use (and `VoxelToolLodTerrain`, which has no other) leave the PCG at its fixed default seed, so `run_blocky_random_tick` replays the same "random" sequence every session. — Confirmed
- [edition] voxel_tool_terrain.cpp:308-355 — `for_each_voxel_metadata_in_area` iterates a block's metadata `FlatMap` while calling a script callback, without a lock (TODO :329). A callback that sets or clears metadata in the same block (the obvious use) inserts into or erases from the map being iterated: iterator invalidation, undefined behaviour. Collect the entries first, then call back. Its box uses `floor(size)` rather than `ceil(position + size) - floor(position)`, so a fractional area loses its last voxel; `separate_floating_chunks` (voxel_tool_lod_terrain.cpp:342) has the same shape. — Confirmed (code path)
- [edition] voxel_tool_lod_terrain.cpp:489-494, :541 — `do_graph` scales by `transform.basis.get_scale().length()`, which is √3 for an unscaled transform, so a graph brush writes SDF values √3 times too steep (the zero crossing is unchanged, but blending, smoothing and the quantisation range are not). Use the mean or largest axis scale, as `do_mesh_chunked` does (voxel_tool.cpp:573). `graph` is not null-checked (:434). — Confirmed (math)
- [edition] voxel_tool_lod_terrain.cpp:434-548, voxel_tool.cpp:356-405 — `do_graph`, `smooth_sphere` and `grow_sphere` copy the area, modify the copy and paste it back without holding the blocks' locks across the sequence. `do_sphere_async` edits run on worker threads at the same time, so an async edit that lands between the copy and the paste is silently overwritten. Hold the grid write lock across the read-modify-write, or route these through the async edit queue too. — Plausible (race)
- [edition] voxel_tool.cpp:205, :267, voxel_tool_buffer.cpp:83 — the default `do_sphere`/`do_box` and `VoxelToolBuffer::do_box` copy the 64-bit `_value`/`_eraser_value` into an `int`, truncating values above 2^31. — Confirmed
- [edition] voxel_tool.cpp:197-202, :259-264 with funcs.h:500-521 — the default SDF `do_sphere`/`do_box` (still used by `VoxelToolTerrain::do_box` for non-SDF channels only, so reachable only through subclasses that do not override) ignore `_sdf_strength`, and in `MODE_TEXTURE_PAINT` `sdf_blend` returns 0 for every voxel, flattening the SDF in the box. — Confirmed (latent: no shipped subclass reaches the SDF branch)
- [edition] voxel_tool_buffer.cpp:125-164 — `VoxelToolBuffer::paste` copies voxel by voxel (`get_voxel`/`set_voxel`, a depth switch each) and calls `erase_voxel_metadata` per voxel *per channel*, then copies metadata again. `copy_channel_from` per channel plus one metadata pass does the same in a fraction of the time. — Confirmed (perf)
- [edition] voxel_tool.cpp:846, :823-837 — the `mode` property hint lists "Add,Remove,Set" without "Texture Paint", so the inspector cannot show or pick mode 3; the static encoding helpers are bound without argument names. — Trivial

### Edition: raycast
- **(#56)** [edition] raycast.cpp:463-466 — **`raycast_generic_world` scales the hit distance by the squared scale.** `to_world_scale = max_distance_world_sq / max_distance_local_sq` is (world/local)², so on any terrain whose transform is scaled, `get_distance()` is wrong by the scale factor (a 2× terrain reports 4× the distance, a 0.5× one a quarter of it). Use `sqrt` of the ratio (or divide the unsquared lengths). Unit scale hides it; test_raycast.cpp has no scaled case. — Confirmed (math)
- [edition] raycast.cpp:468-469 — the normal is transformed with `to_world.basis.xform` and not re-normalised; under scale it is no longer unit length, and under non-uniform scale it needs the inverse transpose. — Confirmed
- [edition] raycast.cpp:286-291 — the blocky predicate returns the first collision AABB the segment touches in list order, not the nearest, so a model with several boxes can report a far box's position, normal and distance. — Plausible
- [edition] raycast.cpp:218-237, :137-148 — each binary-search step samples 8 voxels through `VoxelData::get_voxel` (map lookup + lock per voxel), and the normal is a `VoxelData::copy` into a pooled 4×4×4 buffer per hit. Fine for one player ray (as the comments say); expensive for AI or many rays. The block broad phase the TODOs describe is the fix. — Confirmed (perf)
- [edition] raycast.cpp:381 — `raycast_nonzero`'s normal is `hit_pos - prev_pos`, which is zero when the ray starts inside a filled voxel. — Trivial

### Edition: floating chunks (with util/island_finder.h)
- **(#57)** [util] island_finder.h:23, :67 with floating_chunks.cpp:157-166 — **`separate_floating_chunks` can abort the engine.** `IslandFinder` labels into `uint8_t` with `MAX_ISLANDS = 256` and `CRASH_COND(next_unique_label >= MAX_ISLANDS)` on running out of *provisional* labels. Provisional labels are allocated before equivalences merge, so a box of rubble, a jagged overhang or any surface that the ZXY scan enters many times uses far more than the final island count. The call is bound to scripts (`VoxelToolLodTerrain.separate_floating_chunks`) with no size cap, and `CRASH_COND` fires in release. Return failure instead (the TODO at :66 says so), use 16-bit labels, or union-find with path compression. — Confirmed (reachable crash from script)
- [edition] floating_chunks.cpp:143, :289 — the copies run before any `is_area_editable` check (only the later `sdf_stamp_erase` checks), so a box over unloaded blocks builds bodies from default data, and then the erase is refused: the chunk is duplicated rather than moved. Check once up front. — Plausible
- [edition] floating_chunks.cpp:162, :297, :309 — per-voxel `get_voxel_f`/`set_voxel_f`/`fill_area_f` with depth dispatch on each call in the CCL predicate and filters; the TODO at :161 notes it. Direct span access would be several times faster for large boxes. `create_convex_shape` goes through Godot's TriangleMesh path (TODO :464). — Confirmed (perf)
- [edition] floating_chunks.cpp:135-137 — hard-coded to the SDF channel (TODO); on a blocky terrain the function silently finds nothing. Fail loudly when the mesher is not an SDF mesher. — Confirmed (trivial)

### Edition: mesh SDF baking and VoxelMeshSDF
- **(#58)** [edition] funcs.h:24-47 with mesh_sdf.cpp:746-767, voxel_tool.cpp:567-569 — **baked mesh SDFs are applied half a cell off.** The baker samples at cell centres (`GridToSpaceConverter` adds half a cell), and `do_mesh`/`stamp_sdf` map buffer index `i` to the cell's lower corner, so in buffer space sample `i` sits at `i + 0.5`. `interpolate_trilinear` finds the right base cell (`floor(pos - 0.5)`) but uses `pf = pos - pfi`, which runs 0.5..1.5 instead of 0..1. The result is the field evaluated half a cell further along every axis (the stamped shape is shifted by −0.5 cell), extrapolated past the upper sample, and discontinuous at every cell centre wherever the field curves (small ridges in stamped meshes). Fix: `pf = pos - 0.5f - pfi`, clamped to [0,1] at the edges. Every `do_mesh`, `stamp_sdf` and `VoxelModifierMesh` CPU path uses it. — Confirmed (math)
- **(#59)** [edition] voxel_mesh_sdf_gd.cpp:467-493 — **`_set_data` (the resource-load path for a baked `VoxelMeshSDF`) over-reads the heap.** It allocates `res` cells (unbounded) and `memcpy`s `channel.size()` floats from `sdf_f32` without checking `sdf_f32.size()`. A truncated or hand-edited `.tres`/`.res` reads past the PackedFloat32Array. Check `sdf_f32.size() == volume`, cap `res`, and read `min_pos`/`max_pos` with `try_get` (missing keys become a zero AABB and a divide by zero in `do_mesh`). (adds to #5/#6: memory safety when loading saved data) — Confirmed
- [edition] voxel_mesh_sdf_gd.cpp:387-402, :164, :371, :479 — `get_gpu_resource` caches the 3D texture on first use and nothing ever clears it. After a re-bake, `bake_async`, or `_set_data`, `VoxelModifierMesh`'s GPU path keeps stamping the old field while its CPU path and `get_aabb` use the new one. Reset `_gpu_resource` (under its mutex) wherever `_voxel_buffer` is replaced. `_voxel_buffer` itself is a plain `Ref` swapped on the main thread while modifier tasks read it on workers (adds to #11). — Confirmed (stale cache); race Plausible
- [edition] mesh_sdf.cpp:1179-1182 with funcs.h:28, voxel_tool.cpp:567-568 — `auto_compute_grid_resolution` truncates, so a flat or thin mesh (a plane, a sign, a blade thinner than about 1/64 of its length at the default cell count) gets a resolution of 0 or 1 on that axis. With 0 the bake "succeeds" with an empty buffer and `do_mesh` divides by zero building the buffer transform; with 1, `interpolate_trilinear`'s `max(res - 2, 0)` clamp still reads index +1 on that axis, past the buffer. Round up and enforce a minimum of 2 per axis. — Confirmed (math); the OOB read is Plausible in practice
- [edition] mesh_sdf.cpp:454-517 with voxel_mesh_sdf_gd.h:33 — `partition_triangles` pads each triangle's AABB by 1% of a chunk but sizes the grid to the bake box exactly, so with `margin_ratio = 0` (allowed by the setter and the inspector range) a triangle on the box face indexes chunk −1 or `size`, and the always-on `ZN_ASSERT(ci < chunks.size())` aborts the editor. Default margin 0.25 hides it. Clamp the triangle's grid range to the grid. — Confirmed (math, non-default setting)
- [edition] mesh_sdf.cpp:95-136 — in the chunk-grid raycast used for sign finding (`APPROX_FLOODFILL` mode), `hit_distance` (world units) is compared with `rs.distance` (chunk units, since the DDA runs on `cposf`). For meshes whose chunk is larger than one unit, valid hits are rejected and the cell's sign vote fails (the cell stays positive, i.e. outside); for small meshes the guard never applies and a farther triangle can win. Multiply `rs.distance` by `chunk_size`. — Confirmed (units); visible effect Plausible
- [edition] mesh_sdf.cpp:351-452 with voxel_mesh_sdf_gd.h:37 — `compute_near_chunks` is O(chunks × non-empty chunks) and `partition_subdiv` may be 255: up to 256³ ≈ 16.8 M `Chunk`s, each with two vectors (≈1 GB before any triangle), then a quadratic scan. The TODO at :382 notes the cost; the setter's cap should be far lower (64), or the near-chunk search should be a distance transform over the grid. — Confirmed (perf/memory cliff)
- [edition] mesh_sdf.cpp:1106-1160 — `prepare_triangles` never checks that an index is inside `vertices`; a script-built `ArrayMesh` with a bad index reads out of bounds. Degenerate triangles produce `1/0` precalc terms (harmless only because NaN comparisons are false). — Plausible
- [edition] voxel_mesh_sdf_gd.cpp:170-363 — `bake_async` has its "already baking" guard commented out (:179); two overlapping bakes race and whichever finishes last wins, with `_is_baking` cleared by the first. The first-pass task copies the whole surface `Array` (fine) but every sub-task holds a strong `Ref` to the resource, so freeing it mid-bake is deferred rather than cancelled. — Plausible (minor)
- [edition] mesh_sdf.cpp:1221-1249, :1344 — every near-surface cell casts up to three rays toward arbitrary triangles anywhere in the mesh (the reference index just rotates), so ray length is mesh-sized rather than cell-sized; the TODO at :1227 says so. Aiming at the closest triangle found in the distance pass would cut the cost and the ambiguity. — Confirmed (perf)

### Modifiers
- [modifiers] godot/voxel_modifier_gd.cpp:100-102 — `post_edit_modifier` builds `Box3i(floor(position), floor(size))`, so whenever the AABB's position is fractional the re-generated box stops up to one voxel short of the AABB's far side. Moving, resizing or removing a modifier then leaves a stale slab of voxels (and a visible step) at its upper faces. Use `Box3i::from_min_max(floor(min), ceil(max))`. The same truncation appears in `VoxelModifierStack::apply` (voxel_modifier_stack.cpp:296: `floor(position)` with `ceil(size)` instead of `ceil(max)`). — Confirmed (math)
- [modifiers] voxel_modifier_mesh.cpp:21-27 — `VoxelModifierMesh::set_isolevel` does not set `_shader_data_need_update`, so with GPU generation enabled an isolevel change re-generates blocks with the old value on the GPU path and the new one on the CPU path. `_isolevel` has no initialiser (voxel_modifier_mesh.h:31; `create()` sets it straight away, so it is latent). — Confirmed
- [modifiers] voxel_modifier_sphere.cpp:63-70 with voxel_modifier_sdf.cpp:46 — the CPU sphere ignores the node's scale (`sdf_scale = 1`, radius unscaled, AABB unscaled; TODO :70) while the GPU parameters carry `sd_scale = largest scale`. A scaled sphere modifier gives different terrain on the CPU and GPU paths, and its AABB is wrong for the GPU shape. Either apply scale on both paths or strip it on both. — Confirmed
- [modifiers] voxel_modifier_mesh.cpp:84-91 — the mesh modifier's AABB ignores `smoothness`, unlike the sphere's (:58). With smoothness > 0 the smooth union reaches past the AABB, but blocks outside it never run the modifier, so the blend is cut off along the AABB faces. Grow the AABB by the smoothness. — Confirmed
- [modifiers] godot/voxel_modifier_sphere_gd.cpp:14-22 — `set_radius` clamps into `_radius` and then passes the unclamped `r` to the core modifier; a negative radius gives a negative-size AABB and a negative re-generation box. — Confirmed (trivial)
- [modifiers] voxel_modifier.h:37-39, voxel_modifier_stack.cpp:206, :287, :318, :341 — `get_aabb()` returns a reference read by generation threads without the modifier's `_rwlock`, while the main thread rewrites `_aabb` under that lock in `set_transform`; `VoxelModifierMesh::get_shader_data` reads `_mesh_sdf` before taking its lock; `request_shader_data_update` writes a plain bool. Torn AABBs only misclassify one block, so the impact is small. (adds to #11) — Plausible
- [modifiers] voxel_modifier_stack.cpp:277-335 — every block generated scans every modifier linearly (TODO BVH at the header :68), and the first intersecting modifier decompresses the whole block's SDF channel. Fine for tens of modifiers; quadratic-feeling for a level with hundreds of placed rocks. — Confirmed (perf)
- [modifiers] godot/voxel_modifier_gd.cpp:81-109 — on `NOTIFICATION_PARENTED` every modifier node triggers its own re-generation box (TODO :103), so loading a scene with N modifiers queues N overlapping re-generations before the terrain has even streamed. Batching them per frame (or skipping when the terrain is not yet loaded) would avoid redundant work. — Confirmed (perf)

### Generators: base, block task, GPU block task
- [generators] generate_block_gpu_task.cpp:333-345 — `convert_gpu_output_uint` (the `TYPE` output of GPU generation) switches on the depth of `CHANNEL_SDF`, not of the channel it writes. When the two differ (an 8-bit `TYPE` channel with the default 16-bit SDF channel, a common blocky setup), `copy_channel_from`'s `ZN_ASSERT_RETURN(depth == sizeof(T))` rejects the copy: every GPU-generated block keeps an empty TYPE channel and an error is printed per block. Use `dst.get_channel_depth(channel_index)`. — Confirmed
- [generators] generate_block_gpu_task.cpp:42-122 with :434-493 — `prepare()` bails out on several conditions (invalid shader RID, missing outputs, a failed storage-buffer allocation at :104, a failed pipeline at :122) without telling the runner, and `collect()` then runs anyway: it frees whatever RIDs exist, hands the consumer task results sliced from the shared output buffer that no shader wrote this frame, and the block is filled with stale data from another task. `prepare` needs a failure flag that `collect` honours by giving the consumer an explicit failure (or falling back to CPU). — Plausible (failure path)
- [generators] generate_block_task.cpp:79-88 — when the generator's block shader has not been compiled (`get_block_rendering_shader()` is null), the GPU path returns through `ERR_FAIL_COND` with `_has_run` false, so the block is reported as dropped, re-requested and dropped again, with an error each time. Fall back to `run_cpu_generation()` instead. The GPU path also never sets `_max_lod_hint` (only the CPU path does, :144). (related to #35, which covers the no-device case) — Confirmed (code path)
- [generators] voxel_generator.cpp:262-286 — `compile_shaders` stores the results of both compile functions even when they return `create_invalid()` (for example a graph without an SDF output, which fails only the detail shader), so the block shader can be valid while the detail shader is an invalid object; consumers must check `is_valid()` separately for each. — Plausible (minor)
- [generators] voxel_generator.cpp:64-70 — the bound `generate_block` takes `origin_in_voxels` as a `Vector3` and converts it to `Vector3i` by truncation toward zero, so a script passing `(-0.5, …)` gets 0. Bind a `Vector3i`. `generate_single`'s default allocates a pooled 1×1×1 `VoxelBuffer` per call (TODO :37). — Trivial
- [generators] generate_block_task.cpp:238 — "Gemerated" typo in the verbose message. — Trivial

- [generators] voxel_generator_script.cpp:20-23 — the wrapper is built with `memnew(godot::VoxelBuffer(input's allocator))` and then `instantiate()` immediately replaces it with a default-constructed one, so the allocator the code chose is thrown away (and an object is created and destroyed for nothing). Drop the `instantiate()` call. — Confirmed (trivial)

### Generators: simple
- **(adds to #38)** [generators] simple/voxel_generator_heightmap.h:65-70 — **heightmap generators make every block wholly below `height_start` hollow.** The "below the lowest ground" early-out fills the SDF channel with raw `0` (`clear_channel(channel, use_sdf ? 0 : matter_type)`). An SDF of 0 is *outside* everywhere else in the module (transvoxel's `sign_f` is `v < 0`, raycasts test `< 0`), so those blocks are air: digging down past `height_start` opens into a void, raycasts pass through, and the mesher puts a downward-facing sheet at the block boundary. `VoxelGeneratorFlat` and `VoxelGeneratorNoise` use `clear_channel_f(..., -100)` for the same case. Applies to `VoxelGeneratorNoise2D`, `VoxelGeneratorImage` and `VoxelGeneratorWaves`. — Confirmed (code path)
- **(adds to #38)** [generators] simple/voxel_generator_heightmap.h:59-71 with simple/voxel_generator_noise_2d.cpp:96 — the early-outs assume `height_func` returns [0,1], so the terrain lies in `[start, start + range]`. A `Curve` on `VoxelGeneratorNoise2D` can return any value (curves have editable min/max), and then hills above `start + range` are cut flat at block boundaries and valleys below `start` are filled. Clamp the curve output or derive the bounds from the curve's range. — Confirmed (math)
- [generators] simple/voxel_generator_heightmap.h:122-156 — `generate_series_template` ignores `offset` (the block path subtracts it, :53), so with a non-zero offset the series output used for detail normal maps describes a different terrain from the blocks. It also ignores `iso_scale` on purpose (comment :146). — Confirmed
- [generators] simple/voxel_generator_noise_2d.cpp:44-65, :85, :124 — `generate_block` and `generate_series` run on worker threads but test the main-thread member `_curve` and then dereference `params.curve`. `set_curve` assigns `_curve` before taking the lock (:53-54), so a block that copies `params` in that window sees `_curve` valid and `params.curve` null and dereferences null. Test `params.curve` instead. — Confirmed (race)
- [generators] simple/voxel_generator_waves.cpp:27, :45-50 — `set_pattern_size` allows 0, which makes `freq = PI / 0` infinite and every height NaN. Clamp to a small positive minimum. — Confirmed (trivial)
- [generators] simple/voxel_generator_flat.cpp:38-56, heightmap.cpp:40-79, noise.cpp:75-96, image.cpp:34-57, waves.cpp:45-62 — only `set_channel` calls `emit_changed()`; height, range, offset, iso scale, voxel type, image, blur and pattern setters do not, so the editor terrain does not regenerate when they are edited. `VoxelGeneratorImage` also never listens to its image's `changed`. The noise comments still talk about `OpenSimplexNoise` (`FastNoiseLite::get_noise_*` is const and safe to share). — Confirmed (minor)
- [generators] simple/voxel_generator_heightmap.h:45-120, noise.cpp:189-244, flat.cpp:94-106 — all simple generators write voxel by voxel through `set_voxel_f`/`set_voxel` (a depth switch and bounds check per voxel), and `VoxelGeneratorImage` samples through `Image::get_pixel` (format decode per call, five per column when blurred). Writing into the raw channel span, and caching the image as a float array once, would be several times faster. — Confirmed (perf)
- [generators] simple/voxel_generator_flat.cpp:147 — the `voxel_type` hint range ends at 65536, one past what a 16-bit channel holds. — Trivial

### Generators: multipass
- **(#60)** [generators] multipass/generate_block_multipass_cb_task.cpp:67-150 — the block task changes the column's control fields (`pending_subpass_tasks_mask` at :119/:136, `block.final_pending_task` at :100/:143) while holding only a **read** spatial lock, with `map.mutex` released at :78. Read locks are shared, so two block tasks of the same column (a viewer entering requests the whole vertical stack at once) can run this section together: both see the final-subpass bit clear and both spawn a full column task (the second only finds the work done), the `uint8_t` read-modify-writes race, and two tasks for the *same* block (the re-request case the comment at :107 describes) can both store themselves in `final_pending_task`, so one pointer is overwritten and that task is never resumed: its block never arrives and the task leaks. Take the write lock (try-lock and postpone, as the column task does) for the not-ready branch, or keep `map.mutex` held across it. — Plausible (race; needs concurrent tasks on one column)
- [generators] multipass/generate_block_multipass_cb_task.cpp:51-61, :87 — the task takes one `Internal` snapshot for the map but then reads pass count, `column_base_y_blocks` and `column_height_blocks` through the generator, each of which fetches the *current* `Internal`. If a property changes between (every setter swaps in a new `Internal`), `block_index` is computed against the new column range and used on a column of the old map: raising `column_height_blocks` or lowering the base indexes past `column->blocks` (an unchecked `StdVector`). Read all three from the snapshot. — Plausible (editor-time race)
- [generators] multipass/voxel_generator_multipass_cb.cpp:560-562 — `debug_generate_test_column` reads `passes[get_pass_index_from_subpass(subpass_index + 1)]` on the last subpass, which is index `pass_count`, one past the end. With `pass_count == MAX_PASSES` (4, the top of the property's range) this trips `SmallVector`'s `ZN_ASSERT(i < N)` and aborts in debug and editor builds, where the method is meant to be used; in release it reads past the array. Skip the shrink on the last subpass. The method also builds blocks with the default format and a fixed 16-voxel size (:503), not the terrain's, so its output can differ from real generation. — Confirmed
- [generators] multipass/voxel_generator_multipass_cb_structs.h:144 with multipass/voxel_generator_multipass_cb.h:152 — `Internal::expired` is a plain `bool` written on the main thread and read by worker tasks. (adds to #11 and #34) — Confirmed (race)
- [generators] multipass/voxel_generator_multipass_cb.cpp:237-255 — `_paired_viewers` only grows: unpairing sends an empty box but the entry is never removed, so a long editor session or many short-lived viewers keep stale entries that `re_initialize_column_refcounts` replays. Loading a saved generator runs `set_pass_count` and every `set_pass_extent_blocks`, each allocating a fresh `Internal` and replaying viewers. — Confirmed (minor)
- [generators] multipass/voxel_generator_multipass_cb.cpp:201-226 — every `generate_pass` call instantiates a new `VoxelToolMultipassGenerator` (TODO "Cache it?") and then runs `compress_uniform_channels` over every block of the neighbourhood grid, including the neighbours untouched by this pass; with extent 2 that is 25 columns × height per main column per pass. The tool implements only copy/paste/do_path/metadata, so `do_sphere`, `do_box` and friends fall back to the per-voxel default path. A script that keeps the tool past the call holds raw `Block*` into the cache (documented at the header). — Confirmed (perf)
- [generators] multipass/voxel_generator_multipass_cb.cpp:586-600 — `_set`/`_get` parse `pass_<n>_extent` with `find("_", 5)`; a name with no second underscore gives `-1` and `substr` treats it as "to the end", so `pass_3` reads as index 3 with an empty sub-property and is ignored silently. — Trivial

### Generators: graph helpers (program graph, node DB, curve, image)
- **(#61)** [graph] nodes/image.h:225-251 with image_range_grid.cpp:21-30, :167-168 — **an `SdfSphereHeightmap` node with an empty `Image` aborts the process.** Its compile step checks null and compressed but not `is_empty()` (the `Image` node checks all three, :151). `ImageRangeGrid::generate` returns early on an empty image with `_lod_count == 0`, and the first range analysis hits `ZN_ASSERT(_lod_count > 0)` in `get_range_repeat`, which traps in every build; the per-voxel path would divide by zero in `math::wrap(x, 0)`. An `Image.new()` placeholder or a failed load is enough. Add the same `is_empty()` check. — Confirmed
- [graph] curve_utility.cpp:65-80 — `get_curve_range` looks for the monotonic section holding `x.min` with `if (x.min >= section.x_min)`, which section 0 always satisfies, so the search never moves past it. For any input range that starts past the first section, the result spans every section from the start of the curve to `x.max`. The answer stays conservative but loses precision: on a curve with a dip or a bump, range analysis over a high input band reports the whole curve's span, so fewer blocks are proved uniform and fewer branches are pruned. The test should be `x.min < section.x_max`. — Confirmed (perf, range analysis)
- [graph] curve_utility.cpp:108-125 and engine/gpu/compute_shader_resource.cpp:150-153 — both sample the curve at `i / res` for `i < res`, so neither ever reads the value at the domain's end: the GPU curve texture holds the second-to-last sample over the last `1/bake_resolution` of the domain (1% by default), differing from the CPU's `sample_baked` there, and the whole-curve range helper misses a final rise or fall. `get_curve_monotonic_sections` uses `res - 1` and gets this right. The shader's half-texel offset (nodes/curve.h:88-95) matches the texture's layout, so the end of the domain is the only difference. — Confirmed (minor)
- [graph] nodes/image.h:9-11, :182-184 — the nearest-filter path passes the float coordinate to an `int` parameter, which truncates toward zero, so every sample with `x` or `y` in (-1, 0) reads pixel 0 instead of the last one: the negative half of a repeating heightmap is shifted by one pixel, a visible seam at the origin. The bilinear path and the range grid both use `floor`. — Confirmed
- [graph] nodes/image.h:180, :262-275 — both image nodes read through `Image::get_pixel` (a format switch per call; four per sample when bilinear), and `SdfSphereHeightmap` has no bilinear option (TODO) despite sampling a sphere where nearest steps are obvious. Caching a float copy at compile time would be much faster. — Confirmed (perf)
- [graph] program_graph.cpp:360-442 — `branch_equals` ignores `default_inputs` (and `autoconnect_default_inputs`), so `VoxelGraphFunction::equals` reports two graphs equal when they differ only in an unconnected input's value. Only tests use it today. `get_node_ids` reserves `node_ids.size()` (always 0) instead of `_nodes.size()`. `get_node` traps in all builds on an unknown id, so every public path must validate ids first. — Confirmed (minor)
- [graph] node_type_db.h:62, :73 — `Param::default_value_func` is left uninitialised by the scalar constructor; the only reader checks `class_name` first, so it is latent. — Trivial

### Generators: graph math nodes
- **(#62)** [graph] nodes/math_funcs.h:526-534 — **`Powi` computes the wrong power on the CPU for any power of 3 or more.** The loop squares the running value (`v *= v`) `power - 1` times, which gives `x^(2^(power-1))`: power 3 returns x⁴, power 4 returns x⁸, power 5 returns x¹⁶. The node's own range analysis (`powi(x, power)`) and its GPU code (`out *= x`, `power` times) both compute `x^power`, so CPU terrain disagrees with GPU terrain, and range analysis reports intervals that do not contain the values the CPU produces, which can make the optimiser skip or mis-classify blocks. Multiply by `x`, not by `v`. — Confirmed
- **(#62)** [graph] nodes/math_funcs.h:138-143 — **`Stepify`'s GPU code does not compile.** The helper is declared `vg_stepify(float value, float step)` but its body reads `p_value`, which does not exist, so any graph containing a Stepify node fails to build its compute shader; combined with the GPU block task's failure paths (see "Generators: base, block task, GPU block task"), GPU generation for that graph produces dropped or stale blocks. Use `value`. The GPU version also divides by a zero step where the CPU's `snappedf` returns the input unchanged. — Confirmed
- [graph] nodes/math_ops.h:8-40 vs :132-134; nodes/math_funcs.h:150-178 — CPU and GPU disagree at zero: CPU `Divide` returns 0 when the divisor is 0 and CPU `Wrap` returns 0 for a zero length, while the generated GLSL divides plainly and gives ±inf or NaN, which then go through SDF quantisation on the CPU side. Emit the same guards in the shader (`b == 0.0 ? 0.0 : a / b`). — Confirmed
- **(#62)** [graph] nodes/math_vectors.h:123-131, :135-146 — `Normalize` of a zero vector divides by zero on the CPU and GPU (NaN on all three outputs), and its range analysis divides by a length interval that contains 0, so `nx`/`ny`/`nz` get huge or infinite ranges although they can never leave [-1, 1]; clamp the ranges to [-1, 1] and return 0 for a zero length. — Confirmed
- [graph] nodes/math_funcs.h:465-486 with util/math/funcs.h:212-215 — `Smoothstep` with equal edges returns `edge0` for every input on the CPU (the helper returns `p_from`), not a 0/1 step; GLSL's `smoothstep` is undefined when `edge0 >= edge1`, while the CPU accepts reversed edges. — Confirmed (minor)

### Generators: graph SDF and noise nodes
- **(#62)** [graph] nodes/noise.h:205-214 and :376-385 — **`Noise2D` and `FastNoise2D` with domain warp generate broken GLSL.** In both, a stray comma after `"fnlDomainWarp2D(warp_state, wx, wy);\n",` ends the format string early, so the next literal (`"{} = fnlGetNoise2D(state, wx, wy);\n"`) is passed as the first *argument*. The emitted code is `float wx = {} = fnlGetNoise2D(state, wx, wy);` followed by `float wy = <x input>;`, and the output variable is never written: the shader fails to compile, so GPU generation for any graph with a warped 2D noise fails. The 3D variants (:292-297, :462-467) do not have the comma. — Confirmed
- [graph] nodes/noise.h:65-83 — the GPU warp state for Godot's `FastNoiseLite` is filled from the wrong getters: `domain_warp_type` from `get_noise_type()` (a different enum: Perlin = 3 is not a warp type at all), `octaves` from `get_fractal_octaves()` and `gain` from `get_fractal_gain()` instead of the `get_domain_warp_fractal_*` ones. The state config also never passes `offset`, `fractal_weighted_strength` or `fractal_ping_pong_strength`, so any noise that sets them comes out differently on the GPU than on the CPU, warped or not. — Confirmed
- [graph] nodes/sdf.h:284-299, :385-400 — `SdfSmoothUnion` and `SdfSmoothSubtract` default to smoothness 0; the CPU falls back to the hard operation below 0.0001, but the GLSL divides by `s` regardless, so on the GPU every voxel where the two inputs are equal gets `0/0` → NaN. Emit the same fallback (or `max(s, 1e-4)`). (adds to the CPU/GPU zero-handling item above) — Confirmed

- [graph] code_gen_helper.cpp:44-60 — `CodeGenHelper::add(float)` (every constant and default input in generated GLSL goes through it) prints with `%.*f` into a 32-byte buffer and then passes snprintf's *return value* as the length, so a constant of about 1e21 or more (40+ characters in fixed notation) is truncated and the next `add` reads past the buffer. The `float(int(x)) == x` integrality test is undefined for |x| ≥ 2³¹, `inf`/`nan` come out as bare words GLSL rejects, and fixed notation with 10 decimals rounds anything below 1e-10 to `0.0`. Use `%.9g` (adding `.0` when needed) and clamp the length to the buffer. — Confirmed (code)

### Generators: graph compiler
- **(#63)** [graph] voxel_graph_compiler.cpp:1245-1267 — **use-after-free in constant folding.** `evaluate_single_node` pushes the input values into `values`, takes `&values[i]` for each input buffer, and only then calls `values.resize(values.size() + node.outputs.size())`, which reallocates (capacity after n push_backs is about n). Every input `Buffer::data` then points into freed memory, and node functions read `x.data[i]` directly. In release builds the freed block usually still holds the right floats, which is why this is latent; a debug CRT fills freed memory (0xDD on MSVC), so the folded constants are wrong there, and ASan reports it. It runs on every non-debug compile for every node whose inputs are all unconnected. Size `values` once (inputs + outputs) before taking any pointer. — Confirmed
- [graph] voxel_graph_compiler.cpp:448-535, :566-603 — `merge_equivalences` can abort on graphs with three or more equivalent subtrees. `is_node_equivalent` records every matched ancestor pair, and a node can appear in two pairs: `f(x, b)` vs `f(b, c)` with `x ≡ b ≡ c` records `(x, b)` then `(b, c)`. `merge_node(x, b)` removes `b`, and `merge_node(b, c)` then calls `graph.get_node(b)` on a removed id, which traps. The debug-only duplicate check catches identical pairs only. Whether it happens depends on node id order (a pair compared before its parts were merged). Skip pairs whose nodes no longer exist, or merge bottom-up until a fixed point. — Plausible
- [graph] voxel_graph_compiler.cpp:1042-1044 — `expand_function` ignores the result of expanding nested functions, so a nested function node with a null resource or stale ports reports nothing and stays in the expanded graph, failing later with an unrelated message. There is also no cycle guard at compile time: the self-reference check runs only in `add_function` (voxel_graph_function.cpp:370-374), so a function that comes to reference itself through a later edit or a loaded file recurses until the stack overflows. — Confirmed (result ignored); Plausible (cycle)
- [graph] voxel_graph_compiler.cpp:281-300 — a function call inside an Expression node never adds its node to `expanded_node_ids` (the other cases do), so its expanded id has no mapping back to the Expression; a compile error or debug value from it points at no user node. `add_remap` (:37-44) also pushes the expanded-to-user entry once per output instead of once, and after `merge_node` it maps a surviving user node to the *removed* node's id, so the editor attributes debug output for node1 to node2. — Confirmed (code)
- [graph] voxel_graph_compiler.cpp:1594-1631, :1755, :1949 — program addresses, operation offsets and data indices are `uint16_t`, with no check that `next_address`, `operations.size()` or `datas.size()` fit (only the params size and type id are asserted). A very large graph, typically after function expansion, wraps silently and runs a corrupt program. Return a compile error past 65,535. — Plausible (needs a very large graph)
- [graph] voxel_graph_compiler.cpp:1823-1839 — every compile deep-copies nothing but shallow-`duplicate()`s every resource parameter: an `Image` or `Curve` is copied in full on each recompile (memory and time for big heightmaps), while a noise's `warp_noise` sub-resource is still shared with the editor, so editing it races the generation threads the duplicate was meant to isolate. (Godot `FastNoiseLite` has no sub-resources; the module's `ZN_FastNoiseLite` does.) — Confirmed (code)
- [graph] voxel_graph_compiler.cpp:1450-1457 — on a failed compile `clear()` runs, but the remap tables are then filled into the cleared program anyway. Harmless today; return before it. — Minor
- [graph] voxel_graph_compiler.cpp:1321-1377 — `reduce_constants` restarts a full pass over every node id until nothing changes, so a chain of n foldable nodes costs O(n²) passes, each copying the id list. Process in topological order once. — Perf

### Generators: graph function resource
- **(#64)** [graph] voxel_graph_function.cpp:1860-1881 — **copy, duplicate and paste lose connections.** `duplicate_subgraph` resets `dst_port_index` to 0 for each input port and increments it per connection, so every copied connection targets input 0 of its destination node. Since an input holds at most one connection, a copied node whose second or later input was connected inside the selection gets that link on input 0, which is already taken; `connect` prints "already connected" and drops it. The editor's copy (voxel_graph_editor.cpp:1652) and paste (:1704) both go through it. Use the port's own index. No test covers either path. Also, if the first loop skips a missing node (`ZN_ASSERT_CONTINUE`), the copied-id list falls out of step with `original_node_ids`, and the second loop dereferences the null node. — Confirmed (code)
- [graph] voxel_graph_function.cpp:1689-1777 — `execute()` takes the compiled graph under the mutex into a local and then ignores it: every later use reads the member `_compiled_graph` without the lock. A recompile on the main thread while an instance generator runs `execute()` on a worker (voxel_instance_generator.cpp:731, :750) is a data race on the `shared_ptr` itself, and if the swap lands between `prepare_state` and `generate_set` the state was sized for the other program, so it reads out of range. The debug check at :1714 also dereferences `_compiled_graph` before the null check at :1720. Use the local. — Confirmed (code)
- [graph] voxel_graph_function.cpp:537-566 with :186-216 — changing a Function node's function through `set_node_param` (also bound for scripts) has no cycle check (`create_function_node` has one), and `setup_function` replaces the node's `inputs` and `outputs` vectors outright. Connections recorded on the *other* end are left pointing at ports the node no longer has, so the graph is half-connected and later traversals assert. Disconnect first (as `update_function` does) and run the cycle check. — Confirmed (code)
- [graph] voxel_graph_function.cpp:1130-1264 — the loader trusts the file: connections go straight to `ProgramGraph::connect`, which calls `has_path` and `get_node` on the ids, and `get_node` traps on an id that is not there. A connection to a missing node aborts the editor instead of failing the load. One way to produce such a file is the serializer itself: `get_graph_as_variant_data` (:1058-1063) `return`s out of the per-node lambda for a Function node whose function is invalid, so the node is left out of the file while its connections are still written. `var_to_id(..., ProgramGraph::NULL_ID)` meant to reject id 0 but checks `< 0` (should be `<=`), and node id 0 is accepted and then renumbered by `create_node`. — Confirmed (code)
- [graph] voxel_graph_function.cpp:1031-1068, :1197-1248 — node data keys share one namespace: "type", "name", "gui_position", "auto_connect", every param name, every input port name and every Function input name. A Function input named `name` or `type` overwrites the node's own field on save, and on load is matched as both. Nest params and inputs under their own keys in the next format version. — Plausible
- [graph] voxel_graph_function.cpp:495-500 — the duplicate-name warning in `set_node_name` tests `node_id == existing_node_id` and so never fires for a real duplicate; it should be `!=`. — Confirmed
- [graph] voxel_graph_function.cpp:612-638 — `set_expression_node_inputs` changes the node's ports without `emit_changed()`, so nothing recompiles until another edit. `create_node`'s `bind_custom_port` (:344-363) names every new custom input after the *first* custom port, whether or not another node already uses it. — Confirmed (code)
- [graph] voxel_graph_function.cpp:2112-2171 — `NODE_CLAMP_C` and `NODE_OUTPUT_TYPE` are not bound as enum constants, so scripts building graphs must use raw numbers for them. — Minor

### Generators: VoxelGeneratorGraph
- **(#65)** [graph] voxel_generator_graph.cpp:121-123, :711-715, :767-769 — **`subdivision_size` is not validated** (no setter check, no property range). At 0, `bs.x % _subdivision_size` is an integer division by zero on a worker thread, which crashes the process. A negative size passes the `% == 0` test, so `section_size` is negative and `for (sz = 0; sz < bs.z; sz += section_size.z)` never ends, hanging that thread. Clamp to at least 1, or to a power of two no larger than the block. — Confirmed (code)
- [graph] voxel_generator_graph.cpp:2313-2340 — `debug_measure_microseconds_per_voxel(false)` runs `generate_set` on a full 16³ batch `cube_size` times per cube, so it processes 16× the voxels it divides by: the batch figure the editor shows is 16 times too slow, and is not comparable to the singular figure. Every sample is also at (0,0,0), so range-based skipping and data-dependent branches never behave as they would on real terrain. — Confirmed
- [graph] voxel_generator_graph.cpp:1474-1493 — `for_chunks_2d`, used by `bake_sphere_bumpmap` and `bake_sphere_normalmap`, iterates only `w / 32` by `h / 32` full chunks, so the right and bottom edges of any image whose size is not a multiple of 32 are never written. The width test also reads `ry` where it means `rx`, which on images taller than they are wide gives zero-width chunks and skips whole rows. — Confirmed
- [graph] voxel_generator_graph.cpp:1796-1804, :1959-1964 — `raycast_sdf_approx` and `generate_image_from_sdf` always pass three input spans in X, Y, Z order instead of going through `QueryInputs`. For a graph whose inputs are not exactly X, Y and Z (one where unused input nodes were deleted, for instance), `generate_set` fails its input-count check and returns, and both functions then read whatever the SDF output buffer held before. — Confirmed (code)
- [graph] voxel_generator_graph.cpp:269-303 — with more than four weight outputs, Mixel4 fills unused slots from `skipped_outputs`, which holds *output indices*, not layer indices. A voxel with no weight above 1/5 keeps the default full weight on slot 0 and so gets texture `0` instead of the first output's layer, and filler indices can repeat a recorded layer. The `else if (buffers_count == 4)` branch (:245) is unreachable after `<= 4`. Single-texture mode has the same pattern: all weights ≤ 0 select index 0 rather than a real layer. — Confirmed (code)
- **(adds to #32)** [graph] voxel_generator_graph.cpp:834-861, :939-962 — when a section is air, the weight and single-texture outputs are deliberately left out of `required_outputs`, but the slice loop still gathers them whenever anything else (a non-uniform TYPE output) made it run. Those buffers were not computed for this section, so the block stores indices and weights left over from the previous section or block on this thread. That is wasted work and makes output nondeterministic, which affects compression and comparisons. Guard the gathers with `!sdf_is_air` as the requests are. — Confirmed (code)
- [graph] voxel_generator_graph.cpp:1293-1297 — the spare-texture-index scan loops over all 16 slots of `weight_outputs` rather than `weight_outputs_count`. The tail is zero-initialised, so layer 0 is always marked used and never offered as a spare. Harmless today only because value-initialisation zeroes the tail. — Minor
- [graph] voxel_generator_graph.cpp:113-152 — the tuning setters (`subdivision`, `clip threshold`, `xz caching`, `texture mode`, `debug clipping`) write plain fields that worker threads read in the middle of `generate_block`, and do not `emit_changed`, so already-generated terrain never reflects the change. (adds to #11) — Confirmed (code)
- [graph] voxel_generator_graph.cpp:659-681, :1247, :1101-1114 — messages say "set to {} bits" but print `get_depth_byte_count` (bytes); the duplicate single-texture output error says "Multiple TYPE outputs"; `has_output_type` ignores its `node_type_id` argument. `generate_single` answers INDICES and WEIGHTS only for single-texture graphs, so weight-output graphs report texture 0. — Minor

### Meshers: mesh block task
- **(#67)** [meshers] mesh_block_task.cpp:384-410 — **GPU block generation can erase edited voxels from the mesh.** When any neighbour block is missing, `gather_voxels_gpu` first copies the existing blocks into `_voxels` and then calls `generator->generate_broad_block` on the *whole* padded buffer. When the generator's range analysis finds the region uniform, `generate_broad_block` fills every voxel (`fill_f` on SDF, `fill` on TYPE), so the copied blocks, including user edits, are overwritten before meshing. Example: digging a cave deep underground, where the generator is solid over the padded region and the untouched neighbours are absent, so the cave's mesh comes back solid. Modifiers are skipped on that path too. The CPU path generates only the missing boxes and is correct. Run the broad test on each missing box instead (or skip it when any block was copied). — Confirmed (code)
- [meshers] mesh_block_task.cpp:403-413 — a null generator or a missing block-rendering shader in the GPU path `ERR_FAIL`s out of `run()` without taking the task out, so the mesh is reported `TYPE_DROPPED` with no CPU fallback, and the block stays without a mesh until something else re-requests it. (adds to #35) — Confirmed (code)
- [meshers] mesh_block_task.cpp:612-621 — `meshing_dependency->valid` is a plain bool read on worker threads while the main thread clears it. (adds to #11) — Confirmed (code)

### Meshers: Transvoxel
- **(#68)** [transvoxel] voxel_mesher_transvoxel.cpp:403-431 → transvoxel.cpp:611-676 — **a script can crash the engine through `build_transition_mesh(voxels, direction)`.** `direction` is never validated. Any value outside 0-5 reaches `face_to_block` (`CRASH_NOW()`) and `get_face_axes` (`ZN_CRASH()`). Add `ERR_FAIL_INDEX_V(direction, Cube::SIDE_COUNT, …)` at the bound entry point. — Confirmed (code)
- [transvoxel] transvoxel.cpp:866-867 → transvoxel_materials_mixel4.h:222 — the transition case code is 9 bits (`uint16_t`), but every processor's `on_transition_cell` takes `const uint8_t case_code`. Bit 8, the centre sample (`cell_samples[4]`), is lost. `reorder_transition_case_code` then never marks the centre voxel as air, so with `textures_ignore_air_voxels` an air voxel at the centre of a transition cell still adds its texture weights. Change the parameter to `uint16_t`. — Confirmed (code)
- [transvoxel] transvoxel.cpp:1032-1038 (transition corner reuse), and :492-505 under `VOXEL_TRANSVOXEL_REUSE_VERTEX_ON_COINCIDENT_CASES` — corner-vertex reuse doesn't compare `packed_texture_indices`, unlike the edge-reuse paths (:403, :970). A vertex whose texture data was packed for one cell's 4-texture set is then shared by a neighbour that selected a different set, which shows as texture seams on Mixel4/Single where materials change. — Plausible
- [transvoxel] voxel_mesher_transvoxel.cpp:230-279 — the depth checks that make texturing fall back to None (`check_texturing_mode`) only exist under `TOOLS_ENABLED`, so editor and exported builds behave differently when the INDICES/WEIGHTS depth is wrong. In an export, the Mixel4 path's `ZN_ASSERT_RETURN_V(weights size)` aborts with an empty mesh, so terrain disappears where the editor showed untextured terrain, and a bad INDICES depth silently uses texture 0. The Single-mode message warns that 16-bit is "more than required" but then turns texturing off, and it prints byte counts as "bits". Run the check in all builds, once per mesher config rather than per block. — Confirmed (code)
- [transvoxel] voxel_mesher_transvoxel.cpp:70-88, :389-399, voxel_mesher_transvoxel.h:21-26 — the `TEXTURES_SINGLE_S2` mode (`VOXEL_ENABLE_TRANSVOXEL_MATERIAL_SINGLE_S2`) is only half wired. It is missing from the exposed enum (the property hint is "None,Mixel4,Single"), but `set_texturing_mode` accepts it because `TEXTURES_MODE_COUNT` includes it. `get_used_channels_mask` errors and doesn't request INDICES, so the meshing buffer has no material data. `build` errors and never sets the CUSTOM1 format flag while still filling `ARRAY_CUSTOM1` with R-float data. — Confirmed (code, behind a build flag)
- [transvoxel] voxel_mesher_transvoxel.cpp:153-166 — `simplify` exits early through `ERR_FAIL_COND` without clearing the thread-local `tls_simplified_mesh_arrays`, and `build` then emits that array, which is the previous block meshed on this thread. It is unreachable today because the setters clamp and empty meshes return earlier, but it is fragile: clear `dst_mesh` first. — Confirmed (code), Minor
- [transvoxel] transvoxel.cpp:1230-1235, transvoxel_materials_single_common.h:69-105 — several `static bool s_once` warning latches are written from mesher worker threads without synchronisation, which is a data race. Use `ZN_PRINT_*_ONCE` or an atomic. — Minor
- [transvoxel] transvoxel_materials_single_common.h:44, transvoxel_materials_mixel4.h:256, transvoxel_materials_single_s4.h:32, transvoxel_materials_single_s2.h:30 — non-inline, non-template functions are defined in headers, which only works while exactly one TU includes them. Also, `transvoxel_tables.cpp` is `#include`d into two TUs (transvoxel.cpp and voxel_mesher_transvoxel.cpp), and the second doesn't use it. Make the functions `inline` and the tables `inline constexpr` in a header. — Minor (hygiene)
- [transvoxel] transvoxel_tables.cpp:1-30 — the vendored header still carries the 2009 notice ("may not be publicly reproduced without permission"). Eric Lengyel's own Transvoxel repository now ships the tables under the MIT licence; switch to that header so a licence scan doesn't flag the file. — Plausible (verify upstream wording)
- [transvoxel] Perf: transvoxel.cpp:1099-1106 — a uniform WEIGHTS channel is expanded into a full 16-bit buffer every block, when a one-element span with a uniform flag (as the Single path does) would avoid it. `select_textures_4_per_voxel` sorts all 16 slots per cell; a partial selection of the top 4 would be cheaper. — Perf

### Meshers: cubes
- **(#69)** [cubes] voxel_mesher_cubes.cpp:505, :509 — **the atlased greedy path puts transparent voxels on the opaque surface.** `mv.material_index = color.a < 0.999f` compares a `Color8` (alpha is 0-255) against a float threshold made for a [0,1] `Color`, so it is true only when a == 0, and a face's chosen colour always has a > 0. The result is always `MATERIAL_OPAQUE`. The other two paths get it right (`color.a < 255` at :151, and the float `Color` at :350). This path is the one the `.vox` mesh and scene importers use with "store_colors_in_texture" (vox_mesh_importer.cpp:297, vox_scene_importer.cpp:309), so semi-transparent `.vox` voxels import as opaque. Use `color.a < 255`. — Confirmed (code)
- **(adds to #31)** [cubes] voxel_mesher_cubes.cpp:865-931, :937-942, voxel_color_palette.h:28-33 — in both palette modes, 16-bit voxel values are narrowed to `uint8_t` by `get_color8(uint8_t)` and `Color8(i, …)`, so any value of 256 or more silently wraps to another palette entry (value 257 renders as palette colour 1). Either reject 16-bit in palette modes or clamp and warn. — Confirmed (code)
- [cubes] voxel_mesher_cubes.cpp:802-931, :1053 — `store_colors_in_texture` only takes effect for 8-bit, greedy, mesher-palette input; every other combination ignores it silently. The setting isn't bound to scripts, and `MeshBlockTask` drops `output.atlas_image`, so on a terrain it does nothing. Either document it as an importer-only option or warn. — Confirmed (code), Minor
- [cubes] voxel_mesher_cubes.cpp:713-736 — the atlas `PackedByteArray` is resized without zeroing, so the gaps the packer leaves between images hold whatever bytes were there before. They are never sampled at nearest filtering, but mipmaps or linear filtering bleed them in, and imports aren't byte-reproducible. Zero-fill (or use `resize_zeroed`). — Plausible
- [cubes] voxel_mesher_cubes.cpp:1062-1100, voxel_color_palette.cpp:18-66 — none of the mesher's or the palette's setters call `emit_changed`, so editing a palette or the colour mode doesn't remesh a terrain that uses them. The palette's `_colors` is also written on the main thread while mesher threads read it through the `params.palette` copy (a benign tear). (adds to #11) — Confirmed (code)
- [cubes] Perf: voxel_mesher_cubes.cpp:110-214 — the non-greedy path calls `push_back` four times per vertex attribute per face with no `reserve`, and `Color8 → Color` conversion is done per face. The greedy mask comparison in `is_range_equal` re-scans each row once per candidate. Both are fine for the importer, but slow for streamed terrain. — Perf
### Meshers: Blocky
- **(#70)** [blocky] blocky_baked_library.h:106-138, voxel_blocky_library.cpp:75-90, voxel_blocky_library_base.cpp:734 — **rebaking a `VoxelBlockyLibrary` keeps state from the previous bake.** `bake()` resizes `_baked_data.models` in place, so each slot keeps its old `BakedModel`, and `BakedModel::clear()` resets only the geometry and `empty`. Three fields survive:
  - `fluid_index`: a slot changed from a fluid model to a cube or mesh is still meshed as a fluid.
  - `full_sides_mask`: only ever OR-ed in `generate_side_culling_matrix`, so a side that is no longer full still gets a shadow occluder.
  - `cutout_side_surfaces` and `cutout_sides_enabled`: the mesher prefers a stale pre-cut surface over the new geometry.

  `VoxelBlockyTypeLibrary` clears its models first and is not affected. The bug shows in the editor, and in any game that edits and rebakes a library at runtime. Fix: reset the whole `BakedModel` (`= BakedModel()`) in `clear()`. — Confirmed (code)
- [blocky] voxel_blocky_library.cpp:91-95, types/voxel_blocky_type_library.cpp:108-113, voxel_blocky_model_fluid.cpp:132-141 — `_baked_data.fluids` is never cleared between bakes, and `max_level = max(level, max_level)` only grows. Lowering a fluid's top level, or a different fluid landing on that index, keeps the old maximum: heights scale by the wrong `1/max_level`, and the "is full" test at blocky_fluids_meshing_impl.h:293 misfires. — Confirmed (code), Minor
- [blocky] voxel_blocky_model_fluid.cpp:118-121, blocky_baked_library.h:24/34 — the limit check is `fluid_index >= MAX_FLUIDS` (256), so index 255 is accepted, but 255 is `NULL_FLUID_INDEX`. The 256th fluid is baked as "not a fluid" with no geometry. Use `MAX_FLUIDS - 1` or widen the index. — Confirmed (code), Minor
- **(adds to #20)** [blocky] voxel_blocky_model_mesh.cpp:41-79 — **adds to #20:** the tools-build tangent generator is wrong too. It `resize`s the array to `4 × vertex_count` and then `append`s one tangent per *triangle*, so the indices the bake reads (`[vertex*4]`) land in the zeroed first half, and every generated tangent is (0,0,0,0). So #20's suggested fix ("move the generation out of `TOOLS_ENABLED`") would spread zero tangents into exports. Generate per vertex (accumulate and normalise, or call `SurfaceTool::generate_tangents`), then un-gate it. Degenerate UVs also divide by zero at :106. — Confirmed (code)
- [blocky] types/voxel_blocky_type.cpp:893-910 — `VariantKey::parse_from_array` writes `attribute_names[i / 2]` and `attribute_values[i / 2]` with no bound against `MAX_ATTRIBUTES` (4). `FixedArray` checks only under `DEBUG_ENABLED`, so in a release build a key array with more than 8 elements writes past the key. Both `set_variant_model(key, model)` from script and the stored `_variant_models_data` property feed it, so a crafted or corrupted `.tres` can trigger it. Add `ZN_ASSERT_RETURN_V(array.size() <= 2 * MAX_ATTRIBUTES, false)`. — Confirmed (code)
- **(#70)** [blocky] types/voxel_blocky_type_library.cpp:537-549, :614-672, :674-696 — **an ID map whose names don't fit the tokenizer saves but cannot load, and then every voxel ID is reassigned.**
  - The tokenizer accepts only `[A-Za-z_][A-Za-z0-9_:]*` for a type or attribute name (:537-549).
  - `set_unique_name` and `VoxelBlockyAttributeCustom::set_attribute_name` accept any `StringName`. A name such as "oak log", "stone-brick", "2x_slab" or "café" serialises without complaint (:747-772).
  - On load, `parse_voxel_id` fails at the first bad entry, and `load_id_map_from_string_array` returns false (:692) with `_id_map` left empty.
  - The next `bake()` hands out fresh indices in type-list order, and the next save writes that new map. Voxel data saved against the old map now names different models.

  Fix: validate names when they are set, or quote names in the format. And never accept a partial failure as an empty map. — Confirmed (code)
- [blocky] types/voxel_blocky_type_library.cpp:505-518, :552-570 — tokenizer bugs:
  - The `true`/`false` keyword returns a token without advancing `_position`, so the next `get()` returns the same boolean again. An ID written with a boolean value (`[lit=true]`) never parses. The serializer writes integers, so only hand-written or JSON maps hit this.
  - `is_keyword` reads `str[i]` past the end when the remaining text is shorter than the keyword ("tr" at the end).
  - After a full match it does `++i` before testing the next character, so it checks the character *after* the one that matters. For example, "trues]" lexes as BOOLEAN, and "true" at length+1 reads one past the end.
  - `is_name_starter(char)` and `is_name_char(char)` truncate a `char32_t`, so a non-ASCII character whose low byte is a letter is accepted as one.
  - `get_integer` overflows `uint32_t` silently.

  — Confirmed (code), Minor
- [blocky] types/voxel_blocky_type_library.cpp:355-379 — `get_model_index_default` copies `type->get_attributes()` raw. Nulls and duplicates are allowed there (the type's own configuration warning describes the null case as normal while editing). `sort_by_name` returns early on a null, then `attribs[i]->get_attribute_name()` dereferences it and crashes. Use `get_checked_attributes()` as the bake does. — Confirmed (code)
- [blocky] types/voxel_blocky_type.cpp:413-438 — a variant built from the base model gets the base colour twice. `VoxelBlockyModel::bake` sets `baked_model.color = _color` (voxel_blocky_model.cpp:235), and then the type multiplies every variant by `_base_model->get_color()` again (:434). A base model coloured (0.5, 0.5, 0.5) renders at 0.25. The same loop also overwrites `transparency_index` on variants that have their own model. Apply the base properties only to variants that don't have one, and don't multiply when the model is the base. — Confirmed (code)
- [blocky] types/voxel_blocky_type.cpp:607-617, :360 — `generate_keys` refuses `variant_count >= MAX_EDITING_VARIANTS` (256) with an error and leaves the keys empty, and `bake()` calls it with `include_rotations = true`. A type with a rotation attribute (24 values) and a custom attribute of 11 or more values therefore bakes *no* models at all, though only the editing UI needed the cap. The check is also `<`, so exactly 256 is refused. — Confirmed (code), Medium
- [blocky] types/voxel_blocky_type.cpp:200-215 — `set_variant` matches on `vd.key == key && vd.model != model`. Assigning the model a key already has falls through and `push_back`s a duplicate entry, so the list grows on every re-assign. It is pruned only at save time by `_b_get_variant_models_data`. Match on the key alone. — Confirmed (code), Minor
- [blocky] types/voxel_blocky_type.cpp:743-764 — `_b_set_variant_models_data` (the load path) neither `emit_changed`s nor connects the editor change handlers that `set_variant` connects, so editing a variant model loaded from disk doesn't refresh the type. — Confirmed (code), Minor
- [blocky] voxel_mesher_blocky.cpp:611-617 — a padded block whose TYPE channel is uniform returns with no geometry (an acknowledged TODO). That is right for air, full cubes and fluids, but a block filled with one non-culling or non-cube model (leaves, foliage, fences, a decoration-only generator test) renders nothing. Decompress into a scratch buffer in that case. — Plausible, Minor
- [blocky] blocky_lod_skirts.h:210-222 — the skirt tint is sampled at `Vector3i(x, y, z)` in the swizzled face frame, so on the X and Y sides it reads the wrong voxel's tint. It also samples the border voxel rather than the one the skirt stands for. Map through the same side-to-block transform the geometry uses. — Confirmed (code), Minor
- [blocky] blocky_shadow_occluders.cpp:61-203 — `generate_occluders_geometry` grows `out_arrays` by `resize` but writes from index 0, so it would overwrite rather than append if called with non-empty arrays. Today's caller passes empty ones. — Latent
- [blocky] voxel_mesher_blocky.cpp:28-33, voxel_mesher_blocky.h:151-166 — `contributes_to_ao` treats an out-of-range model id as occluding, while `is_face_visible` treats it as non-culling. A voxel id beyond the library therefore darkens its neighbours without hiding their faces. Pick one convention. — Confirmed (code), Minor
- [blocky] voxel_blocky_model_mesh.cpp:590-592, :580-583; voxel_blocky_model_cube.h:49 — `side_cutout_enabled` is declared `Variant::FLOAT` for a bool setter, so the inspector shows a float and stores one. The `mesh_ortho_rotation_index` hint is "0,24", but valid indices are 0-23 (24 hits the setter's assert). `VoxelBlockyModelCube` also declares a private `_mesh_ortho_rotation` that shadows the base field and is never used. — Confirmed (code), Minor
- [blocky] types/voxel_blocky_attribute_custom.cpp:41-45, voxel_blocky_attribute.cpp:27-31 — `set_default_value` clamps to `MAX_VALUES` (256) and stores it in a `uint8_t`, so 256 becomes 0. The base setter clamps only below. Neither checks against the value count. `_set("values/N/name")` grows `_value_names` without `update_values()`, which leaves `_used_values` stale when it is called from script. `set_value_name` doesn't `emit_changed`. — Confirmed (code), Minor
- [blocky] voxel_blocky_attribute_rotation.cpp:71-73 — the `horizontal_roll_enabled` setter is exposed under the property name "horizontal_only", the name the axis and direction attributes use for the *opposite* meaning. — Confirmed (code), Minor
- [blocky] voxel_blocky_library_base.h:65 — `_needs_baking` is written in eight places and read nowhere: a library never re-bakes itself, and the flag only suggests otherwise. Either wire it to `get_baked_data` or remove it. `BakedModel::is_transparent` is likewise declared and never written or read. — Confirmed (code), Minor
- [blocky] Setters that don't `emit_changed` (adds to #11): `VoxelBlockyModel` transparency_index, culls_neighbors, collision mask, AABB, random_tickable, tags, LOD skirts and ortho rotation; `VoxelBlockyModelMesh` side tolerance and cutout; `VoxelBlockyFluid::set_dip_when_flowing_down`. An inspector edit of any of them doesn't remesh. `set_shadow_occluder_side` doesn't validate `side` before shifting. `parse_attribute_value` truncates an int over 255 into the `uint8_t`. — Confirmed (code)
- [blocky] Perf:
  - `MaterialIndexer` finds a material by linear search on every surface. At `MAX_MATERIALS` it errors only under TOOLS and pushes anyway.
  - `generate_library_cutout_sides` is O(models² × 6) with heap-allocated 2D geometry for each pair.
  - Each automatic-rotation variant `Resource::duplicate()`s the model at bake (up to 24 per type).
  - `get_model_index*` scan the whole ID map linearly, and scripts call them per placement.
  - `TintSampler` reads through the bounds-checked `get_voxel` per face.
  - The fluid top surface is emitted even under an opaque non-fluid block.

  — Perf

### Terrain: VoxelLodTerrain (voxel_lod_terrain.cpp/.h, update_data.h, shader_material_pool_vlt)

- **(#71)** [vlt] voxel_lod_terrain.cpp:881-943, :2376-2399, :1454-1457 — **use-after-free on the fading list.** `reset_mesh_maps()` calls `mesh_map.clear()` on every LOD. `VoxelMeshMap::clear()` (voxel_mesh_map.h) `ZN_DELETE`s each block immediately, but `_fading_blocks_per_lod` is never cleared, so it keeps raw pointers to the freed blocks. The next `process()` reaches `process_fading_blocks`, which reads `block->fading_state` and calls `block->update_fading(speed)` on freed memory; the unload path at :1454 reads `fading_block_it->second->fading_state` the same way. `reset_mesh_maps` is reached from `_on_stream_params_changed` (`set_stream`, `set_generator`, a format change, `set_full_load_mode_enabled`, `set_streaming_system`, `restart_stream`), from `_set_lod_count` and from `set_mesh_block_size`. It needs `lod_fade_duration > 0` and at least one block mid-fade, which is the normal state while the camera moves. Fix: `for (auto &m : _fading_blocks_per_lod) m.clear();` (and `_fading_out_meshes` / `_fading_detail_textures` with it) inside `reset_mesh_maps`, before the maps are cleared. — Confirmed (code), Major
- **(#71)** [vlt] voxel_lod_terrain.cpp:1914-1931, :1589-1592 — **second path to the same dangling pointer.** When a mesh result comes back empty, `apply_mesh_update` calls `mesh_map.remove_block(...)` without erasing the block from `_fading_blocks_per_lod`. `remove_block` defers the delete through `FreeMeshBlockTask` on the main-thread time-spread queue, so the pointer stays valid for a few frames and then dangles. The drop-visual path (:1403) and the unload path (:1504) erase it correctly; this one doesn't. Trigger: a block that starts a fade-in because its transition mask changed (:1589), followed by an edit that empties it (digging the last voxels out of a chunk) before the fade ends. Fix: erase from the fading map wherever a block leaves the mesh map; a single `remove_mesh_block(lod, pos)` helper would keep the three call sites in step. — Confirmed (code), Major
- [vlt] voxel_lod_terrain.cpp:2714-2728 — `set_lod_fade_duration(0)` calls `clear_fading()` on every block but leaves them in `_fading_blocks_per_lod`, so the next `process_fading_blocks` hits the "Unexpected non-fading block still referenced in fading blocks (bug?)" `ERR_PRINT` once per block. Clear the maps there too. — Confirmed (code), Minor
- **(#76)** [vlt] voxel_lod_terrain.cpp:1117-1124 — `NOTIFICATION_VISIBILITY_CHANGED` passes `is_visible()` to every block. Godot propagates that notification to children when an ancestor's visibility changes, but `is_visible()` is the node's own flag, which hasn't changed. The blocks are RenderingServer instances, not child nodes, so they don't inherit it. Hiding a parent `Node3D` therefore leaves the terrain drawn. `is_visible_in_tree()` is the fix, and the debug renderer two lines below already uses it. The same code is in VoxelTerrain (voxel_terrain.cpp:933-934), and `set_parent_visible(is_visible())` at :1989 is used for new blocks. — Likely (code + engine semantics), Moderate
- [vlt] voxel_lod_terrain.cpp:3052 — `debug_raycast_mesh_block` computes the block position as `(posi << mesh_block_size_po2) >> lod_index`. A voxel position becomes a block position by shifting **right** by `mesh_block_size_po2 + lod_index`, so this multiplies it instead, and the method reports the wrong blocks (or none) for any non-zero position. It also marches in local space, so the 256 "max distance" isn't a world distance on a scaled terrain. — Confirmed (code), Minor (debug API)
- **(#73)** [vlt] voxel_lod_terrain.cpp:1786-1797 — `apply_mesh_update` returns on `ERR_FAIL_COND(!is_inside_tree())` after the block was marked `MESH_UPDATE_SENT` and after the caller decremented the queued count. The result is dropped, but the state stays SENT, and `schedule_mesh_update` only re-queues a block that isn't NOT_SENT, so nothing resends it. A terrain taken out of the tree mid-update and put back likely keeps holes until something else re-meshes that block. (The TODO above it describes the editor spam this produces.) Reset the state to `MESH_NEED_UPDATE` before returning. — Plausible, Moderate
- [vlt] voxel_lod_terrain.cpp:2215 — `try_apply_parent_detail_texture_to_block` guards `lod_index == get_lod_count()` and then reads the parent at `lod_index + 1`. The top LOD (`lod_count - 1`) gets through and reads the map at `lod_count`, which is always empty, so it is harmless today. The intended guard is `lod_index + 1 >= lod_count`. — Latent, Minor
- [vlt] voxel_lod_terrain.cpp:1906 — `material_indices[surface_index]` is used without a size check against the surface count the mesher produced. A mesher that returns fewer material indices than surfaces reads out of range. — Latent, Minor
- [vlt] voxel_lod_terrain.cpp:881-943 — inside `reset_mesh_maps`, both branches end in the same `mesh_map.clear()`, and the octrees are rebuilt just before `lod_octrees.clear()` throws them away. `_queued_main_thread_mesh_updates` isn't cleared here (only `_set_lod_count` does); stale results are then dropped by the `mesh_map_state` lookup, so this is wasted work, not a bug. — Confirmed (code), Cleanup
- [vlt] Mesh output callback — `ob.lod` and `ob.position` are read after `std::move(ob)` into the queue, and the per-block queued count is incremented after the push. Both work today (the moved-from fields are PODs, and the queue is main-thread only), but reordering them costs nothing. — Minor
- [vlt] Settings written without `wait_for_end_of_task()` while the threaded update task may be copying them (adds to #11): `set_generate_collisions`, `set_normalmap_enabled`, the four `set_normalmap_tile_resolution_*` / `max_deviation` / `octahedral_encoding` setters, `set_normalmap_begin_lod_index`, `set_normalmap_generator_override_begin_lod_index`, `set_normalmap_use_gpu`, `set_generator_use_gpu`, `set_cache_generated_blocks` and `set_streaming_system`'s field write. `send_mesh_requests` copies `detail_texture_settings` (a struct) into each task during the run, so that copy can tear. `set_normalmap_generator_override` does wait, which shows the intent. — Confirmed (code), Minor
- [vlt] voxel_lod_terrain.cpp:2798-2801 vs :2760-2762 — `set_normalmap_generator_override_begin_lod_index` accepts `MAX_LOD` (it tests `> MAX_LOD`), while `set_normalmap_begin_lod_index` uses `ERR_FAIL_INDEX`, which stops at `MAX_LOD - 1`. Pick one. `debug_set_draw_flag`'s index is checked only in TOOLS builds (the whole body is), which is fine. — Minor
- [vlt] update_gizmos (voxel_lod_terrain.cpp:3504-3524) — the voxel-metadata gizmo places each box at `bpos * data_block_size` for every LOD without the `<< lod_index`, so metadata on LOD > 0 is drawn at the wrong place. The edit-item gizmo fades using `DebugMeshUpdateItem::LINGER_FRAMES` rather than its own struct's constant (copy-paste). — Confirmed (code), Minor (debug)
- [vlt] voxel_lod_terrain.cpp:3593-3622 — `_b_debug_print_sdf_top_down` builds one image per LOD from `center >> lod_index` but reads `voxel_data.get_voxel(world_pos, ...)`, which reads LOD 0. Every image after the first shows LOD-0 voxels at the wrong coordinates, not that LOD's data. — Confirmed (code), Minor (debug)
- [vlt] voxel_lod_terrain.cpp:2681-2699 — in `set_voxel_bounds`, the per-axis loop after `math::max(bounds.size, octree_size)` can never fire. — Cleanup
- [vlt] voxel_lod_terrain.cpp:2503-2508 — `get_mesh_block_surface` takes `col_vertex_max` / `col_index_max` out-parameters it never writes. — Cleanup
- [vlt] voxel_lod_terrain.cpp:3759-3761 — `_b_is_area_meshed` checks `lod_index` against `MAX_LOD`, not the live LOD count (safe, because `lods` is a `FixedArray<MAX_LOD>`, but it answers "false" for a LOD that doesn't exist rather than reporting an error), and builds the `Box3i` from a float AABB by truncation. — Minor
- **(#72)** [vlt] voxel_lod_terrain_update_data.h:345-360, voxel_lod_terrain.cpp:1226-1258, voxel_lod_terrain_update_task.cpp:925-928 — **`wait_for_end_of_task()` doesn't wait for a task that is queued but not yet running.**
  - What it does: it locks and releases `completion_mutex`. The task takes that mutex only when it starts running (`run()`, :928).
  - The gap: `_process` sets `task_is_complete = false` and pushes the task to the shared thread pool (:1253-1258), where it can wait behind generation and meshing work for many frames. A main-thread call to `wait_for_end_of_task()` in that window returns at once, and the caller goes on to mutate `state` and `settings` while the task may start at any moment.
  - Callers that do this: `set_mesh_block_size`, `reset_mesh_maps` (`set_stream`, `set_generator`, `set_lod_count`), `remesh_all_blocks`, `save_all_modified_blocks`, `set_voxel_bounds`, `abort_async_edits`, `debug_get_octree*`.
  - The visible failure: `set_mesh_block_size` then trips `ZN_ASSERT(_update_data->task_is_complete)` (voxel_lod_terrain.cpp:476), which traps in every build. The invisible one: `reset_mesh_maps` clears `mesh_map_state.map` while the task is about to iterate it.
  - Fix: wait on the flag itself, with a `std::condition_variable` notified under `completion_mutex` in `SetCompleteOnScopeExit`. Spinning on `task_is_complete` with a yield also works.
  - Not in #11, which covers flags written without any wait.

  — Confirmed (code), Major
- [vlt] voxel_lod_terrain.cpp:1246 — the update task's priority dependency always reads `get_shared_viewers_data_from_default_world()`, so a terrain in a second `World3D` (a SubViewport) prioritises its loads by viewers in the main world. — Confirmed (code), Minor
- **(#73)** [vlt] voxel_lod_terrain_update_task.cpp:58-107, :402-508 — `request_block_generate` returns early (`ERR_FAIL_COND(generator.is_null())`) without decrementing the `AsyncDependencyTracker` it was given. In `preload_boxes_async`, the tracker was created with `todo.size()` as its count. If the generator goes null between the check in `stream_enabled` and here (a stream with no generator in full-load mode), the async edits that wait on it never run, and `running_async_edits` never empties, which blocks every later async edit. — Plausible, Moderate
- Checked and fine: `collision_lod_count` is bound after `lod_count`, so the clamp in `set_collision_lod_count` sees the loaded LOD count. `abort_async_edits` drops trackers without aborting them, but `do_sphere_async` returns nothing to scripts, so no one waits on them. `completion_mutex` / `SetCompleteOnScopeExit` order in the update task is correct.

### Terrain: VoxelLodTerrain clipbox streaming (voxel_lod_terrain_update_clipbox_streaming.cpp/.h)

- **(#73)** [clipbox] voxel_lod_terrain_update_clipbox_streaming.cpp:1647-1670, :246 — **full load mode with the clipbox system loses the initial view box.**
  - Every update, `process_viewers` commits `prev_state = state` and computes the new boxes. Then, in full-load mode, `process_clipbox_streaming` returns early while `is_full_load_completed()` is false (the stream's `LoadAllBlocksDataTask` is async I/O, so that is at least one frame and usually many).
  - The mesh-box diff (`process_mesh_blocks_sliding_box`) only views `new - prev`. When loading completes, `prev == new` for a viewer that hasn't moved, so no mesh block is ever created for the area already in range.
  - The comment at :1665 says meshing is triggered "directly when mesh blocks get created", but nothing creates them. `process_loaded_data_blocks_trigger_meshing` is skipped outside streaming mode.
  - Expected symptom: a full-load terrain with a stream and `streaming_system = Clipbox` shows nothing until the viewer moves, and then only the strips that newly enter range. Octree streaming is the default, so this is an opt-in combination, which would explain it going unreported.
  - Fix: return before `process_viewers` (or don't commit `prev_state`) while the full load is pending. Alternatively, reset every paired viewer's `prev_state` to empty boxes on the frame the load completes.

  — Likely (code), Major
- **(#75)** [clipbox] voxel_lod_terrain_update_clipbox_streaming.cpp:1172-1191 — when a viewer's `requires_visuals` / `requires_collisions` flips, `view_mesh_box` / `unview_mesh_box` run on the intersection box **outside** the `RWLockWrite` taken at :1126. Those calls can `insert_new` into, or `erase` from, `mesh_map_state.map`, while the main thread reads the same `StdUnorderedMap` under `RWLockRead` (`apply_mesh_update`, voxel_lod_terrain.cpp:1822, `is_area_meshed`, `process_deferred_collision_updates`). A rehash under a reader is undefined behaviour. In the common case the blocks already exist, so only values change, but a box entered while `can_load` was false gets inserted here. Take the write lock for the whole per-LOD body. `view_mesh_box` itself has the lock commented out (:776), which shows the intent. — Plausible, Moderate
- [clipbox] voxel_lod_terrain_update_clipbox_streaming.cpp:348-350, :387-389, :529-531, :1283-1285 — the volume bounds are converted to data blocks with `Box3i(position >> po2, size >> po2)`. That truncates the size, unlike the mesh path, which uses `downscaled()` (:332, :1098). It is exact only while the bounds are aligned to the LOD's block size. `set_voxel_bounds` snaps to the octree size, so it holds today, but `downscaled()` would be correct in every case and matches the rest of the file. `unview_mesh_box`'s parent box (:978, `>> 1` on position and size) relies on the same even alignment. — Latent, Minor
- [clipbox] voxel_lod_terrain_update_clipbox_streaming.cpp:208 — the view distance is scaled by the length of the local X basis only, so on a non-uniformly scaled volume the vertical distance is wrong. — Minor
- [clipbox] Perf:
  - `unreference_data_block_from_loading_lists` linearly scans `data_blocks_to_load` for each block leaving range (O(n·m) when the viewer moves fast).
  - `process_loaded_data_blocks_trigger_meshing` constructs a `FixedArray<StdUnorderedSet, MAX_LOD>` per call; MSVC's `unordered_set` allocates on default construction, so that is 32 allocations every update.
  - `find_index` / `contains` are linear in the viewer count for every viewer (quadratic, but viewer counts are small).

  — Perf

### Terrain: VoxelLodTerrain octree streaming (voxel_lod_terrain_update_octree_streaming.cpp/.h), and stop_updater

- **(#73)** [vlt] voxel_lod_terrain.cpp:683-711, :373-389, voxel_lod_terrain_update_task.h:66-85 — **changing the mesher strands every block that was mid-mesh.**
  - What `stop_updater()` does: it clears every LOD's `mesh_blocks_pending_update` and turns `MESH_UPDATE_SENT` into `MESH_UPDATE_NOT_SENT`. Blocks already NOT_SENT stay NOT_SENT, and now none of them is in a pending list.
  - Why they stay stranded: `set_mesher` follows with `remesh_all_blocks()`, but `schedule_mesh_update` deliberately skips a block whose state is NOT_SENT ("already queued"), so those blocks are never queued again.
  - In octree streaming, `check_block_mesh_updated` reports NOT_SENT as "not ready" forever. The octree can never split or join there, and `had_blocked_octree_nodes_previous_update` stays true, so `process_octrees_fitting` re-runs in full on every update. In clipbox streaming, the block keeps its old mesh (or none) until it leaves range.
  - When it happens: assigning a mesher in the editor while a terrain is still loading, or swapping meshers at runtime.
  - Fix: set `MESH_NEED_UPDATE` in `stop_updater` (the state that means "out of date, not queued"), or have `schedule_mesh_update` treat `NOT_SENT` with `update_list_index == -1` as not queued.

  — Confirmed (code), Moderate
- [octree] voxel_lod_terrain_update_octree_streaming.cpp:757-759 — the legacy octree system streams around `viewers[0]` only. Every other viewer (including a second player, or the only viewer that actually requires visuals) is ignored, and `viewers[0]` is whatever order `VoxelEngine::for_each_viewer` yields. This deserves a configuration warning, or documenting next to `streaming_system`. — Confirmed (code), Minor
- [octree] voxel_lod_terrain_update_octree_streaming.cpp:405-412 — `FixedArray<Vector3i, 56>` holds the inner outline of a `(factor+2)³` box. That is exactly 56 for `factor == 2`, and the block-size check that keeps factor ≤ 2 runs only under `DEBUG_ENABLED` (as does the FixedArray's bounds check). A release build with a larger mesh/data ratio would write past it. Today `set_mesh_block_size` limits sizes to 16/32, so it is latent. Size it from the maximum ratio, or assert in every build. — Latent, Minor
- [octree] voxel_lod_terrain_update_octree_streaming.cpp:583-584 — `create_child` `CRASH_COND`s (every build) if the child block is missing or not `MESH_UP_TO_DATE`. That holds only because `can_split` checked the same blocks in the same call. The main thread's CAS at voxel_lod_terrain.cpp:1845 moves only SENT to UP_TO_DATE, so it can't break the invariant. It is correct, but a crash is a heavy way to enforce an invariant of another function. — Note
- [octree] Mesh-box/data-box bounds use `Box3i(position >> po2, size >> po2)` (:79-81, :176-178): same truncation note as clipbox. — Latent, Minor

### Terrain: mesh blocks and LodOctree (voxel_mesh_block.cpp/.h, voxel_mesh_block_vlt.cpp/.h, lod_octree.h)

- [meshblock] voxel_mesh_block.h:24-80, voxel_mesh_block_vlt.h:13-125 — `VoxelMeshBlockVLT` re-implements `set_world`, `set_visible`, `_set_visible`, `set_parent_visible` and `set_parent_transform` by **hiding** the non-virtual base methods. The base versions call the base `_set_visible`, so any call through a `VoxelMeshBlock&` skips the transition meshes and the shadow occluder. The base destructor is public and non-virtual as well. Every use today goes through the concrete type (`VoxelMeshMap<T>`), so this is latent. Either make `_set_visible` virtual and drop the copies, or make the base destructor protected so the hazard can't compile. — Latent, Cleanup
- [meshblock] voxel_mesh_block.cpp:79-83, :98-101, voxel_mesh_block_vlt.cpp:111-116, :213-217, :70-73 — `FreeMeshTask` exists because freeing a mesh instance's RIDs is slow on the main thread, and `drop_visuals` and both destructors route through it. But `set_mesh(null)`, `drop_mesh()`, `set_transition_mesh(null)` and the shadow occluder all call `destroy()` directly. That is the path an edit that empties a block takes, so mass digging pays the cost the task was written to spread out. — Perf
- [meshblock] voxel_mesh_block_vlt.h:105-114 — `for_each_mesh_instance_with_transform` skips the shadow occluder, so `convert_to_nodes` / `debug_dump_as_scene` silently drop the occluder geometry. — Minor
- [lod_octree] lod_octree.h:131-135 — `get_child(node, i)` doesn't check `has_children()`. For a leaf, `first_child` is `NO_CHILDREN` (-1), so index `-1 + 0` wraps to `ROOT_INDEX` and returns the root, and `i > 0` reads pool node `i - 1`. The one caller (`debug_get_octrees_detailed`) checks first, so this is latent. `NO_CHILDREN` and `ROOT_INDEX` being the same value is what makes the wrap silent. — Latent, Minor
- [lod_octree] lod_octree.h:204-211 — `compute_lod_count` has no caller. `subdivide`, `find_in_box` and `for_leaves_in_box` are used only by tests/test_octree.cpp. — Cleanup
- Checked and fine: `update()` re-fetches `node` after the recursive calls that may grow the pool, and `join_all_recursively` recycles without reallocating.

### Terrain: VoxelTerrain (fixed_lod/voxel_terrain.cpp/.h), plus two shared streaming issues

- **(adds to #27)** [vt] voxel_terrain.cpp:1583-1592 — **a `return` that should be `continue` drops a viewer's block requests.**
  - Where: in `process_viewer_data_box_change`, the "Cancel missing blocks" loop meets a missing block that isn't in `_loading_blocks`, prints "Request to unview a loading block that was never requested" and `return`s from the whole member function.
  - What that skips: every remaining missing block in the list (their refcounts are never decremented, so they stay in `_loading_blocks` with stale viewers), and the entire "load new blocks" half of the function. Nothing is requested for the blocks that entered this viewer's box this frame.
  - Why the loss is permanent: `prev_state` has already advanced, so those blocks are never requested and stay as holes until the viewer leaves and comes back.
  - When a never-requested missing block happens:
    - a box change while `can_load_blocks` was false (`automatic_loading_enabled = false`, a multiplayer client, a stream or generator not yet runnable) followed by one while it is true;
    - a load response refused for a wrong block size (:1759) or a null buffer (:1752), both of which erase the loading entry without adding the block.
  - The VoxelLodTerrain equivalent (`unreference_data_block_from_loading_lists`) is a separate function, so its `return` acts as a continue. Here it doesn't.

  — Confirmed (code), Moderate
- **(#74)** [vlt] voxel_lod_terrain_update_task.cpp:128-140 vs voxel_terrain.cpp:1078-1088 — **VoxelLodTerrain's quick reload shares the buffer being saved.**
  - What it does: when a block comes back into range while its save is still in flight, VoxelLodTerrain puts the very `std::shared_ptr<VoxelBuffer>` held by the pending `SaveBlockDataTask` back into the live map.
  - Why that is a race: the next edit writes to the buffer while the I/O thread serialises it, so the saved block can be torn or can contain the post-reload edit.
  - VoxelTerrain does the same thing correctly: it copies first, with the comment "Duplicating to make sure the saving version doesn't get altered by possible upcoming modifications".
  - Fix: copy (`copy_to(..., true)`) on the VoxelLodTerrain side too.

  — Confirmed (code), Moderate
- **(#74)** [both] voxel_terrain.cpp:1963-2101, voxel_lod_terrain.cpp:1841-1846 — **mesh results aren't ordered.**
  - How two meshes end up in flight: both terrains let a second mesh task for the same block start while the first is still running. VoxelTerrain clears `is_in_update_list` on send. VoxelLodTerrain moves SENT to NOT_SENT and re-queues.
  - What goes wrong: each task reads the voxels when it runs. If the older task started before an edit and finishes after the newer one, its pre-edit mesh is applied last.
  - Why neither terrain catches it: VoxelLodTerrain's CAS (`SENT` to `UP_TO_DATE`) only decides the state, and the result is applied whether or not it succeeds. VoxelTerrain has no check at all.
  - Symptom: an edit that briefly appears and then reverts until the next edit of that block. It is more likely with many worker threads and expensive meshers.
  - Fix: a per-block generation counter, copied into the task and compared before applying.

  — Plausible, Moderate
- [vt] voxel_terrain.cpp:192-237 — `set_mesh_block_size` clears the mesh map but neither resets `_meshing_dependency` nor clears `_blocks_pending_update`. (`process_meshing` tolerates the stale positions through `ZN_ASSERT_CONTINUE`, which prints an error per entry.) A mesh result computed for the old block size can then arrive for a new block at the same position and be applied with the wrong extent. Separately, sizes other than 16 and 32 silently become 16, so 64 is clamped by `MAX_BLOCK_SIZE` and then mapped to 16, not 32. — Plausible / Minor
- [vt] voxel_terrain.cpp:723-754 — `generate_block_async` tests a voxel-space box (`block_to_voxel(...)`, block-sized) against `viewer.state.data_box`, which is in block coordinates (voxel_terrain.h:294), so away from the origin no viewer matches and it returns without doing anything. It has no caller and isn't bound, so it is dead code with a units bug. Fix it with `Box3i(block_position, Vector3i(1,1,1))` or delete it. — Latent, Cleanup
- **(#77)** [vt] voxel_terrain.cpp:2345-2350, :1514-1519 — `save_block()` (bound) only queues into `_blocks_to_save`. That list is flushed from `process_viewers` only when `can_load_blocks` is true, so with `automatic_loading_enabled = false` (the manual-loading setup that `save_block` is most useful for), or on a multiplayer client, the save never runs and the list grows. `save_modified_blocks` flushes directly, which shows the intended behaviour. — Confirmed (code), Moderate
- [vt] voxel_terrain.cpp:2116-2140, :2491-2492 — `set_bounds` lowers `max_view_distance` to 512 for large volumes, but the `bounds` property is bound before `max_view_distance`, so on scene load the stored distance is restored afterwards and the clamp doesn't hold. The clamp also measures the unclipped input box. — Minor
- [vt] voxel_terrain.cpp:841-844 — `post_edit_area` passes the unclipped box to `mark_area_modified` and clips it only afterwards for notifications and meshing. — Minor
- [vt] voxel_terrain.cpp:324-326 — `set_generate_collisions(false)` doesn't remove existing colliders, and `true` doesn't build any until blocks re-mesh. The VoxelLodTerrain setter behaves the same. — Minor
- [vt] voxel_terrain.cpp:933-934 — `is_visible()` instead of `is_visible_in_tree()`, as logged under VoxelLodTerrain. — (dup of the VLT item)
- [vt] Perf:
  - The "Cancel missing blocks" loop and `unload_mesh_block` (`unordered_remove_value`) scan `_blocks_pending_load` / `_blocks_pending_update` linearly per block.
  - `get_viewers_in_area`, `try_set_block_data` and `try_get_paired_viewer_index` are linear in viewers, which is fine for small counts.

  — Perf

### Terrain: VoxelTerrainMultiplayerSynchronizer, VoxelMeshBlockVT (send side; receive side is #6)

- **(#78)** [mp] voxel_terrain_multiplayer_synchronizer.cpp:55-70 — `send_block` refuses (`ZN_ASSERT_RETURN`, printed, nothing sent) any block whose LZ4 output exceeds 65,535 bytes, because the size field is 16-bit. Nothing retries, so that client keeps a permanent hole. Noisy multi-channel blocks get there: 16³ voxels × 4 channels × 16-bit is already 32 KiB raw, and metadata adds more. The size check also runs after the `resize`, so the message is allocated before it is rejected. Use a 32-bit length, as `send_area` already does. — Confirmed (code), Moderate
- [mp] voxel_terrain_multiplayer_synchronizer.cpp:65-67 — block positions are sent as `int16`. The volume extent allows far more than ±32,767 blocks, so beyond that range blocks arrive at wrapped positions. Add bounds to the configuration warning, or use 32-bit. — Minor
- [mp] voxel_terrain_multiplayer_synchronizer.cpp:148-185 — `_deferred_block_messages_per_peer` keeps an entry per peer forever, and `process()` `rpc_id`s every queued peer without checking that it is still connected, so a peer that drops leaves errors behind and a map entry that never goes away. Clear the entry on `peer_disconnected`. The RPC channel (`_rpc_channel`) is fixed at 0 and isn't exposed. — Minor
- [mp] voxel_terrain_multiplayer_synchronizer.cpp:86-96 — `send_area` copies and compresses the whole edit box synchronously on the main thread for every edit, whatever its size, and sends one message to every viewer in range. A large `do_box` therefore stalls the frame. — Perf
- [vt-block] voxel_mesh_block_vt.h:38-136 — the same "hide, don't override" pattern as VoxelMeshBlockVLT (`set_world`, `set_visible`, `set_parent_visible`, `_set_visible`, `set_mesh`, `drop_mesh`, `set_render_layers_mask` shadow the non-virtual base). `set_gi_mode` and `set_shadow_casting` aren't overridden, so the shadow occluder keeps its creation-time settings (cast shadows is right for it, but the GI mode isn't), and `set_material_override` doesn't reach it. `set_parent_transform` tests `shadow_occluder.is_valid()` twice. — Cleanup / Minor

### Terrain: VoxelBoxMover (fixed_lod/voxel_box_mover.cpp/.h)

- [boxmover] voxel_box_mover.cpp:269-292 — `collect_boxes` handles only `VoxelMesherBlocky` and `VoxelMesherCubes` and silently collects nothing for any other mesher, so on a Transvoxel or custom-mesher terrain `get_motion` returns the input motion unchanged and `intersects` is always false, with no warning. Add an `ERR_PRINT_ONCE` or document it on the class. — Minor (API trap)
- [boxmover] voxel_box_mover.cpp:296-401 — on a scaled terrain the motion and box are converted to local space, but `margin` (0.001), `motion_diff_epsilon` and `_max_step_height` stay in local units, so the step height scales with the terrain. Document it or divide by the basis scale. — Minor
- [boxmover] voxel_box_mover.cpp:221-241, :257-266 — `voxels.get_voxel(i, channel, defval)` per voxel, and each call does a block-map lookup and a lock, over the whole swept box. A fast mover (long `motion`) sweeps a large box. Use `VoxelData::copy` of the region once, or iterate block by block. The free `get_motion` also allocates `colliding_boxes` on every call (:94). — Perf
- [boxmover] voxel_box_mover.cpp:41-68, :111-121 — `calculate_i_offset(box, other, …)` is called with the environment box as `box` and the moving box as `other`, the reverse of what the names suggest. It is correct but hard to check; rename the parameters. — Cleanup
- [boxmover] voxel_box_mover.cpp:260-262 — the cubes path treats any non-zero colour as solid, including fully transparent colours (alpha 0). — Minor

### Terrain: VoxelNode, VoxelViewer, VoxelAStarGrid3D (+ util/a_star_grid_3d), enter info, save tracker

- **(#79)** [astar] util/a_star_grid_3d.cpp:207-208 with terrain/voxel_a_star_grid_3d.cpp:36-99 — **an out-of-region query writes out of bounds.**
  - The unchecked query: `get_neighbor_positions` calls `is_solid(pos - (0,1,0))` without the `_region.contains` check that every other neighbour query has.
  - When it is reached: for any point on the region's bottom layer (the start position itself, if the caller puts it on the bottom row, or any point the search reaches there).
  - What `VoxelAStarGrid3DInternal::is_solid` then does: it computes a chunk with `cpos.y = -1`, and `get_zxy_index` turns that into either
    - a different, valid chunk's slot (when the chunk's x or z is greater than 0). That slot is then filled with the below-region data and marked cached, so later queries of the real chunk return wrong solidity and give wrong paths; or
    - `0xFFFFFFFF` (at the region's x = z = 0 corner), where `_grid_chunk_states.get` is only checked in debug builds and `_grid_cache[chunk_loc] = chunk` writes far outside the vector. That is heap corruption in a release build.
  - Fix: guard `pos_below` with `_region.contains` (treat it as not solid), and make `is_solid` reject positions outside the region.

  — Confirmed (code), Major
- [astar] terrain/voxel_a_star_grid_3d.cpp:56-61 (the `set` is at :93) — a uniform chunk (the common case: all air or all solid) is computed but never marked cached; `_grid_chunk_states.set` is only in the non-uniform branch. Every `is_solid` query in open air therefore repeats a `VoxelData::copy` of a 4³ box (map lookups and a lock). This defeats the cache for most queries. Move the `set` out of the branch. — Confirmed (code), Perf (large)
- [astar] util/a_star_grid_3d.cpp:281-300 — `reconstruct_path` includes the start position and leaves out the destination, which is the reverse of the usual convention, and neither is documented (the doc says only "contiguous voxel positions to walk through in order to get to the destination"). It also returns a half-built, un-reversed path when the `i < 10000` assert trips. Document or change it, and either clear `_path` or reverse it on the error path. — Minor
- [astar] util/a_star_grid_3d.h:124-132 — `update_priority` scans the open list linearly, O(n) per relaxation. An index map (point → heap slot) makes it O(log n). `_points_map` is a `StdUnorderedMap<Vector3i>` holding every visited point; a dense array over the region would be faster for small regions. — Perf
- [astar] voxel_a_star_grid_3d.cpp:188-210 — the async task holds a `Ref<VoxelAStarGrid3D>`, so when the script drops its reference the RefCounted can be destroyed on a worker thread (the task's destructor). There is no cancellation, and `set_terrain` / `set_region` are refused only while the search runs. `_b_set_region` truncates the size with `floor_to_int`, where VoxelTerrain's `_b_set_bounds` rounds. There are no tests for A*. — Minor
- [viewer] voxel_viewer.cpp:84-108, :152-204 — in the editor, if `enabled_in_editor` is switched off while a deferred unregistration is pending (exit, toggle, re-enter in the same frame), the deferred callback sees the node inside the tree and returns without removing it, so the engine-side viewer leaks and keeps streaming terrain around a stale position. `set_view_distance(unsigned)` is bound as an int, so a negative value from script becomes about 4 billion. — Minor
- [node] voxel_node.cpp:335-352 — `set_gi_mode` validates its index; `set_shadow_casting` doesn't. `VoxelNode::get_storage` is a `ZN_CRASH_MSG` in the base class, a hard crash for any subclass that forgets to override it; make it pure virtual. The base `save_all_modified_blocks` prints "not implemented" and still returns a tracker with zero tasks, which reads as already complete. — Minor
- [enterinfo] voxel_data_block_enter_info.cpp:10-15 with voxel_terrain.cpp:1201-1209 — `get_voxels()` hands script the live shared buffer with no copy, no lock and no edit tracking (writes don't mark the block edited or trigger a re-mesh). The reused `_data_block_enter_info_obj` also keeps the last block's voxels alive after it unloads. Document that it is read-only, or return a copy. — Minor

### Instancing: library, items, small task and component headers

- **(#81)** [inst-lib] instancer_task_output_queue.h:14 (`uint8_t layer_id`) vs voxel_instance_library.h:24 (`MAX_ID = 0xffff`), generate_instances_block_task.h:21 (`uint16_t layer_id`) — **task results lose the high byte of a layer id.** Library item ids may be anything up to 65,534 (`add_item` accepts them, and `_set("item_<n>")` takes any number), but `InstanceLoadingTaskOutput::layer_id` is 8-bit. Both the generator task (`o.layer_id = layer_id`, generate_instances_block_task.cpp:45) and the loading task (load_instance_block_task.cpp:267) truncate into it, and `VoxelInstancer` then looks the layer up by the truncated id (voxel_instancer.cpp:272). For an item with id ≥ 256, generated and loaded instances are either dropped ("layer isn't present") or applied to another layer (item 300's instances appear as item 44's mesh). Ids are sequential from 1 by default, but a library edited over time, or ids chosen by hand, gets there. Make the field `uint16_t`. — Confirmed (code), Moderate
- **(#82)** [inst-lib] voxel_instance_library.cpp:257-281 (`set_item`) — replacing the item at an existing id swaps the listener and notifies REMOVED/ADDED but never calls `update_packed_items()`, so the packed per-LOD generator list keeps the old item's generator, at the old item's LOD. Workers that read `get_packed_items_at_lod` keep generating with the replaced generator. This path is reached from the editor's `_selected_item` setter and from `_set("item_<n>")` on an existing id. — Confirmed (code), Moderate
- **(#82)** [inst-lib] voxel_instance_library.cpp:83-91 (`clear`, bound) — notifies REMOVED and empties `_items`, but doesn't remove itself as a listener from the items and doesn't clear `_packed_items`. Afterwards:
  - the packed lists still hold the cleared generators, so instance generation goes on for layers that no longer exist;
  - the items keep a raw `IInstanceLibraryItemListener*` to the library. The destructor only unregisters from items still in `_items`, so if a cleared item outlives the library (it is a shared Resource) and is later edited, it calls a freed library.

  — Confirmed (code), Moderate (UAF requires the item to outlive the library)
- [inst-lib] voxel_instance_library.cpp:24-31 — `get_next_available_id` returns `last id + 1` with no ceiling, so after id 65,534 it returns `MAX_ID`, which `add_item` refuses. Gaps are never reused. — Minor
- [inst-item] voxel_instance_library_multimesh_item.cpp:411-468 (`setup_from_template`) — the settings aren't reset before the template is read:
  - `mesh_lods` and `mesh_lod_count` are only raised, so after "update from scene" with a scene that has fewer LOD meshes than the previous one, the old LOD1-3 meshes stay and are still drawn;
  - `get_node_groups` appends (util/godot/classes/node.cpp:32-46) and `group_names` is never cleared, so every update from the scene (and every `set_scene`) duplicates the collider group names.

  The undo path, `deserialize_multimesh_item_properties` (:565-583), has the same problem with `group_names`, so undo and redo keep growing the list. Reset `settings` to defaults first. — Confirmed (code), Moderate
- [inst-item] voxel_instance_library_multimesh_item.cpp:440-463 — every MeshInstance3D without a `LODn` suffix maps to LOD 0, and the last one wins silently, as do the render layer, material and shadow settings (last child wins). Only direct children are read, so a scene with nested meshes or shapes gives an empty item with no warning. — Minor
- [inst-item] voxel_instance_library_multimesh_item.cpp:34-48 — `deserialize_collision_shape_infos` returns `false` on success as well as on failure (callers ignore the result). On a null shape it stops part-way with the earlier entries already pushed, so the editor's array property silently truncates. `serialize_collision_shape_infos` returns an empty array if any shape is null. — Cleanup / Minor
- [inst-item] voxel_instance_library_multimesh_item.cpp:202-230, :503-537 — `set_collision_layer`, `set_collision_mask`, `set_collider_group_names`, `set_hide_beyond_max_lod`, the removal settings and the LOD distance ratios don't notify listeners, so existing blocks keep the old collision layers and LOD behaviour until they reload, whereas the visual setters do notify. — Minor
- [inst-item] voxel_instance_library_multimesh_item.cpp:482-497 — `set_scene` assigns `_scene` before instantiating, and on failure returns (`ERR_FAIL_COND`) without notifying, so `get_multimesh_settings()` then returns `_scene_settings` from the previous scene (or defaults). — Minor
- [inst-misc] voxel_instance_component.h:110, voxel_instancer_rigidbody.h:54 — `_render_block_index` is uninitialised in both. `VoxelInstanceComponent` binds nothing (its `mark_modified` / `serialize_state` aren't reachable from script, and the latter two are stubs returning `Variant()`). generate_instances_block_task.cpp:18-39 generates into a thread-local and then copies every transform into `transforms`; generate straight into it. — Cleanup

### Instancing: VoxelInstanceGenerator (rest of the file; #28-#30 and #39 already cover parts of it)

- **(#83)** [inst-gen] voxel_instance_generator.cpp:170-189 — **the snap-to-SDF fallback compares an absolute value against a signed one.** When no zero crossing is found along the search segment, it looks for the sample closest to the surface:
  - The code: `min_sd = sd_samples[0]` (signed), then `if (Math::abs(sd) < min_sd) { min_sd = sd; ... }`.
  - If the first sample is inside (negative), which is the usual case because sampling starts `search_distance` below the point along `-normal`, the test can never pass, so the instance is always moved to sample 0, the full search distance into the ground.
  - If the first sample is positive, the stored `min_sd` turns negative after one swap and the search ends there.
  - Effect: with snapping on, instances whose surface lies outside the search window (a coarse LOD mesh far from the generator's surface) are pushed deep below ground instead of staying put.
  - Fix: `float min_abs = abs(sd_samples[0])` and compare abs to abs, or leave the position unchanged when nothing crosses.

  — Confirmed (code), Moderate (opt-in feature)
- [inst-gen] voxel_instance_generator.cpp:134-148 — the crossing search only accepts an inside-to-outside crossing (`s0 != s1 && sd > 0`). Along `-normal` to `+normal` that is right for a well-oriented normal, but a point whose interpolated normal points into the ground (thin features, flipped normals at a LOD seam) never snaps and falls into the broken fallback above. — Minor
- [inst-gen] voxel_instance_generator.cpp:209, :294, :1896, :1911 — `1 << vmat_index` with an 8-bit material index (0-255), and `1 << i` up to i = 31 on a signed int: shifts of 32 or more, and into the sign bit, are undefined. On x86 an index of 33 tests bit 1, so material 33 passes a filter for material 1. The mask is 32-bit, so materials ≥ 32 can't be filtered at all; say so in the docs and test `vmat_index < 32` first. — Confirmed (code), Minor
- [inst-gen] voxel_instance_generator.cpp:1023-1036, :811-818 — with the material filter enabled on a mesh that has no `ARRAY_CUSTOM1` (mesher texturing set to None, or a different mesher), `texture_data` is empty and the mesh-wide early check returns no instances at all, silently. The `CUSTOM1` array is also reinterpreted as 2 floats per vertex without checking its size against the vertex count, so a custom format of another width gives misindexed attributes. Add a configuration warning (the generator can't see the mesher, but the instancer can). — Minor
- [inst-gen] voxel_instance_generator.cpp:1159-1205 — when both `noise` and `noise_graph` are set and the graph's input or output count is wrong, the graph path fills zeros, then the noise path multiplies into those zeros, so every instance is removed with no runtime message (the configuration warning shows only in the editor). — Minor
- [inst-gen] voxel_instance_generator.cpp:1258-1272 — snapping runs after the octant filter, so an instance can be moved out of the octant it was kept for, and out of its block, into an edited octant whose instances were meant to be suppressed. — Minor
- [inst-gen] voxel_instance_generator.cpp:1721-1758 — `set_noise_graph` compiles the graph (`func->compile(...)`) while holding `_ptr_settings_lock`, a ShortLock that worker threads take in `generate_transforms`, so workers spin for the whole compile. Compile before taking the lock. — Perf / Minor
- [inst-gen] voxel_instance_generator.h:192-242 — every setting except the two Refs is a plain field that worker threads read in `generate_transforms` while setters write them on the main thread (adds to #11). Copying a settings struct under `_ptr_settings_lock` once per call would fix the race and the torn reads (slope and height ranges read separately). — Adds to #11
- [inst-gen] voxel_instance_generator.cpp:427-491 — `EMIT_FROM_FACES_FAST` picks triangles uniformly regardless of area and ignores `triangle_area_threshold` and the block-edge margin that `EMIT_FROM_VERTICES` applies, so density follows triangle count rather than area, and instances on shared block faces can be emitted twice. It is documented as fast; the area bias isn't documented. — Minor

### Instancing: VoxelInstancer (voxel_instancer.cpp/.h; #24-#26 and #40 already cover parts of it)

- **(#80)** [instancer] voxel_instancer.cpp:156-170 — **removing an instancer from a `VoxelTerrain` leaves the terrain holding a dangling pointer.** On `NOTIFICATION_UNPARENTED` the VLT branch casts the stored `_parent`, but the VT branch casts `get_parent()`, which Godot has already cleared by the time this notification arrives (the modifier and synchronizer nodes use their stored pointer for the same reason, voxel_modifier_gd.cpp:111-121, voxel_terrain_multiplayer_synchronizer.cpp:130-134). So `vt->set_instancer(nullptr)` never runs, and `VoxelTerrain::_instancer` still points at the node. Freeing the instancer, then any mesh block exit (voxel_terrain.cpp:514), edit (:862) or save (:536), uses freed memory. Reparenting it under another terrain also fails, because `set_instancer` refuses a second instancer (:630-635). Fix: `Object::cast_to<VoxelTerrain>(_parent)`. — Confirmed (code), **Major** (use after free on a plain `remove_child`/`queue_free`)
- **(adds to #25)** [instancer] voxel_instancer.cpp:267-269 — typo: `data_block_size_base = 1 << _parent_mesh_block_size_po2` (should be `_parent_data_block_size_po2`), so `render_to_data_factor` is always 1. With mesh blocks twice the size of data blocks (32/16, a supported setup that `save_block` and `on_mesh_block_exit` handle), the loaded `edited_mask` is decoded as one bit, and the render block position is inserted into `edited_data_blocks` as if it were a data block position. Edited octants are then missing from the set and wrong positions are added to it. — Confirmed (code), Moderate
- **(adds to #25)** [instancer] voxel_instancer.cpp:953 — the same typo in `regenerate_layer`: `1 << (_parent_mesh_block_size_po2 - _parent_mesh_block_size_po2)` is always 1. The factor-2 branch (:1005-1021, :1055-1060), which keeps the instances of edited octants, is dead code, and the factor-1 branch tests a render block position against the set of data block positions. So changing a generator or the up mode regenerates over the user's edited (saved) instances, or skips unedited blocks. — Confirmed (code), Moderate
- **(adds to #26)** [instancer] voxel_instancer.cpp:1784-1814 — **`update_scene_block_from_transforms` tests `instance_index < block.bodies.size()` where it means `block.scene_instances.size()`.** Scene blocks have no bodies, so every call instantiates M new scenes and appends them after the N existing ones. Then the trim loop frees indices M and up and resizes to M, so it keeps the first M of [old..., new...]. With M ≤ N the old instances stay at their old transforms and every new one is instantiated, added to the tree and freed. With M > N the kept new instances carry `instance_index` j while sitting at N + j, so a later `on_scene_instance_removed` (:2942-2966) swap-removes the wrong entry. Reached through `regenerate_layer` (a generator or up-mode change) on any loaded scene layer. — Confirmed (code), Moderate
- **(#84)** [instancer] voxel_instancer.cpp:2683-2694 — `remove_floating_scene_instances` adds the block's global origin (`parent_transform.xform(block origin)`) to a scene transform that, as the comment at :2703 says, is already in terrain space. The position tested against the edit box is off by the block origin plus the instancer's global transform, so floating scene instances in an edited area are not removed (except in the block at the origin with an identity transform) and ones outside it are tested. Use `scene_transform.origin` directly. — Confirmed (code), Moderate
- **(adds to #25)** [instancer] voxel_instancer.cpp:1538, :1729 (positions from :1708, :1786) and :2907-2908 — the data block position stored on each body and scene component is `floor(origin) >> data_block_size_po2`, without `+ lod_index`. For a layer at LOD > 0 that is a LOD-0 coordinate, and `on_body_removed`, `on_scene_instance_removed` and `on_scene_instance_modified` insert it into the LOD's `modified_blocks`. The right block is never saved and an unrelated one is. `on_body_removed` also rebuilds the removal scene's origin as `data_block_position << (mesh_po2 + lod)`, a data position scaled by the mesh block size, so with 32/16 blocks, or at LOD > 0, the removal scene spawns in the wrong place. Use `block.grid_position << (mesh_po2 + lod)`. — Confirmed (code), Moderate
- **(#85)** [instancer] voxel_instancer.cpp:2095-2133 — the null-scene guard for `REMOVAL_BEHAVIOR_INSTANTIATE` returns only inside `#ifdef TOOLS_ENABLED`. In an export template a null removal scene builds the action anyway, and the callback calls `scene->instantiate()` on a null Ref, which crashes on the first removal. Move the `return` out of the ifdef. — Confirmed (code), Moderate (release-only crash on a misconfiguration the editor tolerates)
- **(#101)** [instancer] voxel_instancer.cpp:3121-3127 — `convert_to_nodes` with `NODE_CONVERSION_DUPLICATE_MULTIMESHES` builds `multimesh_copy` and never assigns it to `multimesh`, so every MultiMeshInstance3D gets a null multimesh. `debug_dump_as_scene`/`debug_dump_as_nodes` (:3055-3057) always pass the flag, so the dump contains only empty nodes. The conversion also leaves out scene instances and bodies, and a block hidden beyond max LOD has a null mesh, so `ERR_CONTINUE` fires for it. — Confirmed (code), Moderate (bound debug API; terrain "convert to nodes" in the editor)
- **(#84)** [instancer] voxel_instancer.cpp:2443-2552 — the specialised floating-removal path marks every data block in the edit box as modified at every LOD that has layers, whether or not anything was removed (contrast `do_area_operation`, :2425, which checks `modified`). Every edit therefore queues instance saves. At coarse LODs whose render blocks are not loaded, `save_block` (:1898-1914) finds no render block and saves an empty `InstanceBlockData`, which replaces whatever was saved for that block before. — Perf Confirmed; the lost-edit case Plausible; Moderate
- [instancer] voxel_instancer.cpp:2519-2523 — a scene layer's block with zero scene instances falls into the multimesh branch, `cast_to<MultiMeshItem>` gives null, and `get_mm_removal_action` prints "Didn't expect multimesh item to be null, bug?" (once). `item` is also dereferenced at :2497-2498 without a null check. — Minor
- [instancer] voxel_instancer.cpp:2176-2182 — `get_instance_positions_local` pushes scene normals into `dst_positions` instead of `*dst_normals`. Only the non-specialised floating removal (:2782) asks for normals, and it is compiled out because the header defines `VOXEL_INSTANCER_USE_SPECIALIZED_FLOATING_INSTANCE_REMOVAL_IMPLEMENTATION` (voxel_instancer.h:29). Turning that macro off would index past the end of `instance_normals`. Either fix it or delete the fallback. — Latent, Cleanup
- [instancer] voxel_instancer.cpp:1103-1104 — `update_layer_meshes` clamps `current_mesh_lod` to `extended_mesh_lod_count` rather than count − 1. Without hide-beyond-max-LOD, a block left at a LOD above a reduced count then reads `mesh_lods[count]`, which `setup_from_template` never clears (see the library section), so it shows a stale or null mesh until the LOD pass moves it. — Minor
- [instancer] voxel_instancer.cpp:1622-1626, :1681-1684 — with distance-based collision (`collision_distance > 0`), regenerating a block replaces the multimesh but not the active bodies, which keep the old transforms until the camera leaves and re-enters range. An empty result destroys the multimesh but leaves the bodies. — Minor
- [instancer] voxel_instancer.cpp:1659-1662 — a new block's visibility uses `is_visible()`, while every other path uses `is_visible_in_tree()`, so blocks created under a hidden parent show. Then :1672-1677 hides every multi-LOD block on each update, including blocks already showing the right LOD, which flickers until the time-sliced LOD pass reaches them. — Minor
- [instancer] voxel_instancer.cpp:2870-2877, :2942-2947, :2968-2969 — `on_body_removed` / `on_scene_instance_*` index `_blocks[render_block_index]` with no bounds check (contrast :2997). A stale component index (see the scene-block bug above) reads past the vector in release. — Minor
- [instancer] voxel_instancer.cpp:327-337 — a fade-in entry is pushed for every loaded result, even when the block is already fading, so the list holds duplicates. `clear_blocks` (:68-94) clears neither fading list. — Minor
- [instancer] voxel_instancer.cpp:3282-3287 — the configuration warning says the node must be a child of a VoxelLodTerrain, but VoxelTerrain is supported (:144-151). — Minor (docs)
- [instancer] voxel_instancer.cpp:3193-3213 — `debug_get_block_infos(world_position)` treats the position as terrain-local; the name says world. — Minor

### util/math (part 1: funcs, interval, box3i, sdf, triangle, ortho_basis, basis3f, conv, vector3i, vector3t, color8)

- **(#66)** [math] util/math/interval.h:238-253 — **`clamp(Interval, Interval min, Interval max)` returns a single value where the true result is an interval.** When the input lies entirely above the max bound's maximum, it returns `from_single_value(p_max.max)`, but `clamp(x, lo, hi)` is then `hi`, which ranges over all of `[p_max.min, p_max.max]`. The same holds for the lower case (`p_min.min` should be `p_min`). Example: `clamp([5,6], [0,1], [2,3])` gives `[3,3]` where the result is `[2,3]`. The graph's Clamp node with non-constant bounds (generators/graph/nodes/math_funcs.h:247) uses it, so range analysis can treat the node's output as a constant and evaluate a block with the wrong value or skip it. Fix: `return p_max;` / `return p_min;`. — Confirmed (code), Moderate
- [math] util/math/interval.h:255-259 — `lerp(a, b, t)` with a single-value `t` returns `(lerp(a.min, b.min, t), lerp(a.max, b.max, t))`, which is right only for t in [0,1]. With t = −1 it is `2a − b`, whose minimum is at (a.min, b.max), so the result is too narrow or inverted (an assertion in DEV builds). The graph's Lerp node takes an unclamped t. Use the 8-corner path, or a 4-corner one for a constant t. — Confirmed (code), Minor
- [math] util/math/interval.h:437-471 — `polynomial_second_degree` with `a < 0` and `x.max == parabola_x` falls through to `(y1, y0)`, but the function is increasing up to the vertex there, so min > max. Use `<=` in the `x.max < parabola_x` test. — Minor
- [math] util/math/interval.h:520-528 — `pow(Interval, float)` with a non-integer exponent returns ±infinity even for non-negative bases, where `pow` is monotonic. That collapses range analysis for every graph that uses `pow` with fractional exponents (common for terrain shaping). `const int pi = pf;` is also UB for |pf| ≥ 2³¹. — Optimization, Minor
- **(#92)** [math] util/math/vector3i.h:199-211, util/hash_funcs.h:12-14 — **`std::hash<Vector3i>` is three XOR-djb2 steps (`h*33 ^ v`), which collides heavily on block grids.** Over a 64×32×64 grid of centred block positions it gives 36,928 distinct hashes for 131,072 keys, an average of 3.5 keys per hash (16×16×32: 3.2). Every `StdUnorderedMap<Vector3i, …>` uses it: `VoxelDataMap::_blocks_map`, the mesh maps, the VLT update state, the stream cache and the instancer. The comment says Godot's murmur3+fmix measured slower, but a single multiply-xor mix (`(x*73856093) ^ (y*19349663) ^ (z*83492791)`, or packing into 64 bits and one fmix64) costs about the same as djb2 and removes the collisions. Measure lookup-heavy paths (data map access, `is_area_meshed`) before and after. — Perf, Confirmed (collision count measured), Moderate
- [math] util/math/vector3i.h:174-179 — `operator<<` on `Vector3i` left-shifts negative block coordinates, which is UB before C++20 (Godot 4 builds as C++17; it works on every mainstream compiler, so this is hygiene). The same applies to `Color8::to_u32` (util/math/color8.h:80-82), where `r << 24` with r ≥ 128 shifts into the sign bit of an `int`. Multiply, or shift as unsigned. — Cleanup
- [math] util/math/color8.h:25-30 — `Color8(Color)` truncates instead of rounding (0.999 gives 254) and doesn't clamp, so an HDR or negative component converts float → uint8 out of range (UB). `Color` values come from user scripts (`VoxelBuffer.set_voxel_f`-style colour paths, the blocky library). — Minor
- [math] util/math/box3i.h:280-286 — `downscaled` of an empty box (size 0) returns a 1-cell box when the position isn't a multiple of the step (position 5, size 0, step 4 gives size 1). `for_inner_outline` (:227-272) visits each cell twice when one dimension is 1, `get_bounding_box`/`merge_with` treat an empty box as a point, and `intersects` returns true for an empty box inside another. Callers mostly guard; worth asserting or documenting. — Minor
- [math] util/math/funcs.h:157-190 — `floordiv` overflows for x near INT_MIN; the unsigned `ceildiv` returns `int` and overflows above 2³¹. `get_shift_from_power_of_two_32` (:266-277) and `get_next_power_of_two_32_shift` (:286-294) loop where a `ctz`/`clz` intrinsic would do. `multiply_check_overflow_u64` (:562-571) checks only in DEV builds, so its name over-promises. — Cleanup
- [math] util/math/triangle.h:33-35 — `is_triangle_degenerate_approx` returns `float`. The parallel tests in `ray_intersects_triangle` (:112, :158, :206) use an absolute epsilon on `dot(e1, cross(dir, e2))`, which scales with triangle area, so small but valid triangles read as parallel and are never hit (relevant to `mesh_sdf`'s baking on small meshes). — Minor
- [math] util/math/sdf.h:241-266 — `sdf_round_cone` with a == b divides by `l2 = 0` and returns NaN; the graph node and the modifier pass user values straight through. — Minor
- [math] util/math/vector4f.h:12-14 — `length_squared(Vector4f)` computes `... + v.w + v.w` instead of `v.w * v.w`, so `normalized` is wrong too. Nothing calls either today. — Latent, Confirmed
- [math] util/math/vector3i16.h:12-17 — the `Vector3i16` hash ORs sign-extended int16 values into a uint64 (`v.x | (uint64_t(v.y) << 16) | ...`). A negative x sets bits 16-63 and wipes out y and z, and a negative y wipes out z, so negative coordinates collapse onto a few hashes. Mask with `uint16_t` first. No map uses `Vector3i16` today. — Latent, Confirmed
- [math] util/math/box3f.h:53-56 — `Box3fT::distance_squared` calls a three-argument vector `math::max` and a member `length_squared()`, neither of which exists. It would not compile if instantiated, so it is dead. — Latent, Cleanup
- [math] util/math/box_bounds_3i.h:39-48, box_bounds_2i.h:39-46 — `intersects` compares an exclusive `max_pos` with `<`/`>`, so boxes that only touch count as intersecting. `from_everywhere().get_size()` overflows. — Minor
- [math] util/math/vector2i.h:28-33 — `get_area` returns `int64_t` but multiplies in `int`. The `Vector2i` hash uses murmur3+fmix while `Vector3i` uses djb2 (see above), which is inconsistent. — Minor
- [math] util/math/quaternionf.h:43-45 and basis3f.h:30-31 — `normalized(Quaternionf)` and `set_quaternion` divide by the length with no zero guard (a zero quaternion gives NaN). — Minor

### util/containers

- **(#91)** [containers] util/containers/small_vector.h:55-71, :73-89 — **shrinking `SmallVector::resize` destroys the wrong elements.** The loop `for (; _size > new_size; --_size) destroy_at(&_items[_size])` destroys index `_size` (one past the last live element, never constructed, and out of bounds when `_size == N`) and never destroys index `new_size`. Going from 3 to 1 destroys [3] and [2] and leaks [1]. Every current element type is trivially destructible (`Box3i`, `Box2f`, `uint8_t`, `unsigned`, the multipass `Pass` with one `int8_t`), so nothing breaks today. The first non-trivial type (a Ref, a `std::shared_ptr`) leaks and calls a destructor on garbage. Fix: `destroy_at(&_items[_size - 1])` before decrementing. The class also has no move constructor or move assignment, and `operator[]` checks `i < N` instead of `i < _size`. — Latent, Confirmed
- [containers] util/containers/flat_map.h:147-153, :358-364 — `FlatMapMoveOnly::operator=` and `operator==` take a `FlatMap<K, T>`, a different class whose `Pair` type differs, so they only compile while never instantiated. `FlatMap`'s own versions drop the `KComp` parameter, so assigning maps that use a custom comparator doesn't compile. `clear_and_insert` (:68-75, :286-293) doesn't remove duplicate keys, and `find`/`erase` then see only the first. — Latent / Minor
- [containers] util/containers/span.h:35-39 — the converting constructor `template <typename U> Span(Span<U>)` accepts any `U*` that converts to `T*`, including Derived to Base, so `Span<Base>` over an array of `Derived` indexes with the wrong stride. Restrict it to `std::is_same_v<std::remove_const_t<T>, U>`. The sub-span constructor (:26-32) asserts `p_begin < size()`, which rejects the valid empty sub-span at the end (begin == end == size). — Minor
- [containers] util/containers/container_funcs.h:131-185 — `is_uniform` reads the item buffer through a `Bucket_T*` (two `size_t`), which breaks strict aliasing and assumes 8-byte alignment of `p_data`. For float data the bucket path compares bits while the tail compares with `!=`, so −0.0/+0.0 and NaN give different answers depending on position. `memcmp` against a filled reference bucket does the same work without UB. — Minor
- [containers] util/containers/slot_map.h:14 — `1 << (8 * sizeof(TVersion) - 1)` is `1 << 31` on an `int` for the default `uint32_t` version, which is UB before C++20. Use `1u`/`TVersion(1)`. — Cleanup
- [containers] util/containers/dynamic_bitset.h:17-21 — `resize_no_init` value-initialises the new words (that's what `vector::resize` does), so the name is misleading. `fill(true)` also sets the padding bits past `_size`. — Cleanup

### util/noise: FastNoise2 (fast_noise_2.cpp/.h)

- **(#66)** [fn2] util/noise/fast_noise_2.cpp:591-599 — `get_estimated_output_range` returns [-1, 1] unless remap is on, including for `TYPE_ENCODED_NODE_TREE`, whose node tree can output any range, and with terrace enabled. Range analysis in the graph trusts this estimate, so a node tree that exceeds [-1, 1] can get blocks culled as uniform when they are not. Return infinity for encoded trees, or let the user declare the range. — Plausible, Moderate
- **(#93)** [fn2] util/noise/fast_noise_2.cpp:476-588 — `update_generator` replaces `_generator` (a ref-counted SmartNode) on the main thread while generator worker threads call `_generator->Gen*` on it (:337-446), with no lock or atomic swap: a data race on the SmartNode, and possibly a use after free if the old tree's last reference drops mid-call. Every setter only calls `emit_changed()` and leaves the generator stale until someone calls `update_generator()`; `set_encoded_node_tree` (:21-26) included. Build the new tree, then publish it atomically (a `std::shared_ptr` swap under a mutex, or a copy taken by each caller). — Adds to #11, Moderate
- [fn2] util/noise/fast_noise_2.cpp:449-474 — `generate_image` calls `Image::set_pixel` once per pixel. It is editor-only, but building a byte array and calling `set_data` once is much faster for large previews. — Perf, Minor


### util/noise: FastNoiseLite wrapper and its range estimation (fast_noise_lite/*, noise_range_utility.h)

- **(#66)** [fnl-range] util/noise/fast_noise_lite/fast_noise_lite_range.cpp:12-36, :230-244, :453-495 — **the range test for cellular "cell value" noise samples the wrong points.**
  - `fnl_get_noise_2d/3d` first applies frequency and the skew or rotation to the intervals (`fnl_transform_noise_coordinate_*`, :130-187). `fnl_single_cellular_value_*` then calls the public `FastNoiseLite::GetNoise`, which applies frequency and the transform again (thirdparty/fast_noise/FastNoiseLite.h:331-335, :697-703). The corners are therefore sampled at frequency² coordinates, in unrelated cells.
  - `GetNoise` also evaluates the whole fractal with the base seed, not the single octave being estimated.
  - In 3D, `c4`-`c7` (:28-31) all sample `(x.max, y.max, z.max)`, so three corners are never tested.
  - When the sampled values happen to be equal, the function returns a single value. Graph range analysis then treats the noise as constant over the block, giving wrong voxels or a skipped block for 3D cellular-value noise.
  - The corner test is only sound for Euclidean distance, whose Voronoi cells are convex. Manhattan and Hybrid cells are not convex, so equal corners don't imply a uniform box.
  - Fix: call `SingleCellular` with the octave seed on the already-transformed corners, test all 8 corners, and return [-1, 1] for non-Euclidean distances.

  — Confirmed (code), Moderate
- **(#66)** [fnl-range] util/noise/fast_noise_lite/fast_noise_lite_range.cpp:189-209, util/noise/noise_range_utility.h:37-58 — the OpenSimplex2 3D range uses a maximum derivative of 4.237, while the comment right above it says empirical measurements show about 8. With the √2 factor in `get_noise_range_3d`, the effective bound is about 6, still under the measured 8, so the range can be too narrow and range analysis can cull blocks that contain surface. Use the measured bound, plus a margin. Separately, the √2 in `max_derivative_half_diagonal` is redundant, because `diag` is already the full diagonal (the half-diagonal is `diag/2`). It makes every other noise's range about 41% looser than needed. Removing it tightens range analysis for Perlin, Value and the other derivative-bounded noises, once their own bounds are verified. — Plausible (unsound) / Optimization, Moderate
- [fnl-range] util/noise/fast_noise_lite/fast_noise_lite_range.cpp:303-331 — every 2D single-noise range is the constant [-1, 1]; the derivative-based 2D variants are commented out. Ping-pong returns [-1, 1] in both 2D and 3D (:466-468, :488-490). Domain warp ranges are just ±amplitude (:520-537). These are sound but loose, which limits block culling for 2D heightmap graphs, the common case. — Optimization, Minor
- [fnl] util/noise/fast_noise_lite/fast_noise_lite.h:129-141, fast_noise_lite.cpp:31-228 — the setters mutate the `FastNoiseLite` object (`_fn`) in place while generator worker threads call `GetNoise` on it (adds to #11). The races are on plain floats and enums, so the effect is torn parameter sets for blocks generated during an edit, not crashes. — Adds to #11
- [fnl] util/noise/fast_noise_lite/fast_noise_lite_gradient.cpp:117-124 — `set_fractal_octaves` on the warp noise has no validation, unlike `ZN_FastNoiseLite` (:108-119, `ERR_FAIL_COND(octaves <= 0)` and a 32 cap). A script can set 0, a negative count or thousands. — Minor
- (The earlier open question about the warp enum mapping is resolved: the hint string "OpenSimplex2,OpenSimplex2Reduced,Value" maps in order to `DomainWarpType_OpenSimplex2`/`OpenSimplex2Reduced`/`BasicGrid`. Only the label "Value" for BasicGrid is misleading.)

### util/noise: spot noise and Godot noise ranges

- **(#66)** [noise] util/noise/gd_noise_range.cpp:9-17 — the range of any Godot `Noise` is assumed to be [-1, 1]. Godot's own `FastNoiseLite` is the same algorithm as the module's copy, and the module's own measurements show cellular noise exceeds 1: Hybrid distance reaches 1.75 to 3.4 depending on the return type (util/noise/fast_noise_lite/fast_noise_lite_range.cpp:100-115). A graph using Godot's FastNoiseLite with cellular Hybrid therefore gets an unsound range, and range analysis can cull blocks that have surface. Return the cellular table when the noise is a Godot `FastNoiseLite` with cellular type, or widen the default. — Confirmed by cross-reference, Moderate
- [noise] util/noise/spot_noise.h:32-43 — `hash2`/`hash3` compute `p.x * PRIME_X` and `hash *= 0x27d4eb2d` on signed `int`, which overflows and is UB in C++. (FastNoiseLite does the same thing upstream, but this file is the module's own.) Do the arithmetic in `uint32_t` and cast back. — Cleanup, Minor
- [noise] util/noise/spot_noise.h:65-73 — `hash_to_vec2` divides by 65535, giving [0, 1] inclusive, while `hash_to_vec3` divides by 1024, giving [0, 0.999]. With jitter 1, a 2D spot can sit exactly on the next cell's origin. Use the same convention (divide by 65536) for both. — Minor
- (Spot-noise range analysis, util/noise/spot_noise.h:145-237, is sound: it checks the same single cell the function reads, and it gives up conservatively when the box is large.)

### util/string: expression parser

- **(#86)** [expr] util/string/expression_parser.cpp:467-511, :547 — **an expression with an operand right after a closing parenthesis crashes the process.**
  - The "multiple operands" check (:468) relies on `previous_was_operand`. That flag is reset to false by every `(` and `)` token (:511, `current_is_operand` stays false for them).
  - So `(a)b`, `2(3)`, `(1)(2)` and `1 (2)` all leave two operands and no operator on `operand_stack`. `ZN_ASSERT(operand_stack.size() <= 1)` (:547) traps in every build.
  - The input is user text typed into a graph Expression node, compiled through generators/graph/voxel_graph_compiler.cpp:325, so a typo crashes the editor. The same happens in function arguments, which go through the same `parse_expression`.
  - Fix: set `current_is_operand = true` after a `)` that closes a group (or after a function call), and turn :547 into a returned `ERROR_MULTIPLE_OPERANDS`.
  - The tests cover `1 2 3` (tests/util/test_expression_parser.cpp:72-75) but no parenthesised case.

  — Confirmed (code), Major
- [expr] util/string/expression_parser.cpp:376-414 — parsing a function call:
  - `ZN_ASSERT(fn->argument_count < fnode->args.size())` should be `<=`. A 4-argument function would trap. Every registered function today takes 3 or fewer (generators/graph/nodes/math_funcs.h), so this is latent.
  - A 0-argument function can never be called: the loop doesn't run, `last_token` stays `INVALID`, and :405 reports "too many arguments".
  - An unclosed call such as `sin(x` also reports "too many arguments" instead of "unclosed parenthesis".

  — Latent / UX, Minor
- [expr] util/string/expression_parser.cpp:812-842 — `to_string(Error)` has no case for `ERROR_EXPECTED_ARGUMENT` or `ERROR_TOO_FEW_ARGUMENTS`, so the user sees "Unknown error" for `max(a)` or `sin()`. The message also drops the position and symbol the parser recorded. — UX, Minor
- [expr] util/string/expression_parser.cpp:75-128 — number parsing:
  - `n * 10` and `p *= 10` on `int64_t` overflow (UB) after 18 digits. `0.1234567890123456789` has 19 decimals, so `p` wraps and the value is garbage. Parse with `std::from_chars` (or `strtod` on a bounded copy).
  - There's no exponent notation: `1e5` is "invalid number".
  - There's no unary minus: `-x` gives "missing operand arguments". This one is a known TODO (:182).

  — Minor
- [expr] util/string/expression_parser.cpp:249-258, :449-452 — `^` pops on equal precedence, so it is left-associative: `2^3^2` is 64, not 512 as in most languages. Either document it or give `^` right associativity (pop on `<` for POWER only). — Minor
- [expr] util/string/expression_parser.cpp:647-655 — `f->argument_count` is read before `ZN_ASSERT(f != nullptr)`. The assert is in the wrong place. — Cleanup
- (Checked: the operator stack pop order at the end, :532-543, is correct, because pushing already popped every equal or higher precedence. The comment at :534, "will not work correctly if precedences are equal", is stale.)

### util/string (conv, format) and util/io

- **(#90)** [io] util/io/text_writer.cpp:20-26, util/io/std_string_text_writer.h:12 — **writing one `char` to a `StdStringTextWriter` writes through a null pointer.**
  - `StdStringTextWriter` is built over an empty `Span<char>()`. `write_char` sees `_pos >= _buffer.size()` (0 >= 0) and calls `flush()`, which does nothing because `_pos` is 0. It then stores to `_buffer[0]`.
  - In a debug build, `Span::operator[]` traps (util/containers/span.h:75-80). In a release build it writes to address 0.
  - `write_chars` doesn't have the problem, because it drains directly when the buffer is too small. So only `<< 'c'` crashes.
  - Callers that write chars:
    - `to_hex_table` (util/string/format.cpp:20-31). This is the diagnostic dump that streams/voxel_block_serializer.cpp:585-589 prints for a block with a bad trailing magic in DEV builds, so the dump meant to diagnose a corrupt save crashes instead.
    - The test printers (tests/voxel/test_util.cpp:58-75, tests/voxel/test_voxel_graph.cpp:696-705), which only run when a test fails.
    - `ExpressionParser::tree_to_string`.
    - Any `format("{}", some_char)`.
  - Fix: in `write_char`, when the buffer is empty, `drain(Span<const char>(&c, 1))`. Or give `StdStringTextWriter` a small inline buffer.

  — Confirmed (code), Moderate
- [io] util/io/text_writer.cpp:92-110 — `unsigned long` and `unsigned long long` (and so `size_t` and `uint64_t`) go through `write_i64`, so values ≥ 2^63, such as hashes and masks, print as negative numbers. Add a `write_u64` (`std::to_chars` handles unsigned). — Minor
- [io] util/string/conv.cpp:71-77 — floats print with `%.8g` and doubles with `%.16g`. Neither round-trips: that takes `max_digits10`, which is 9 and 17. It's only used for logs and `format()` today. Fix it before the writer is used for anything that is read back. — Minor
- [io] util/string/conv.cpp:79-89 — `int_to_string` ignores its `base` parameter and always uses 10. Its buffer-too-small path is a `ZN_ASSERT_MSG`, which traps in release. Callers size their buffers to the maximum, so that is latent. — Cleanup
- [io] util/io/serialization.h:214-225 — `MemoryReader::get_buffer` checks `pos <= data.size()` only in debug builds. If `pos` is past the end (after an unchecked `get_32` on a truncated buffer, see #6), `end - pos` underflows and the `memcpy` reads and writes far out of bounds. — Adds to #6
- [io] util/io/serialization.h:95-99 — `store_buffer` takes `&data[begin]` even when `p_data` is empty and the vector is still empty. That is `operator[]` out of range on `std::vector`, which asserts in MSVC's debug STL. Return early on an empty span. — Minor
- [io] util/io/file_locker.h:29-73 — `File::read_only` is one shared flag that every reader writes after taking the shared lock (:44-46) and that `unlock` reads without holding the map mutex (:68). Concurrent readers write and read it unsynchronised, which is a formal data race but benign, because readers only ever write `true`. Also, `_files` never erases an entry, so every path ever locked stays in the map. Store the mode per lock holder (return a token from `lock_*`), and erase an entry when it has no users. — Minor

### util/thread (rest)

- **(#92)** [thread] util/thread/rw_lock.h:53 — `RWLock` wraps `std::shared_timed_mutex`, but nothing uses the timed operations. On MSVC, `std::shared_mutex` is a thin wrapper over SRWLOCK, while `shared_timed_mutex` is a mutex plus condition variable with several times the uncontended cost. libstdc++ has a similar but smaller gap. `RWLock` sits on per-generate paths: generator parameter locks in every `generate_block` (generators/simple/*.h, generators/graph/voxel_generator_graph.h), `VoxelData`/`VoxelDataGrid`, stream caches and modifiers. Switch to `std::shared_mutex`; it's a one-line change. — Optimization, Moderate
- [thread] util/thread/mutex.h:42 — the default `Mutex` is `std::recursive_mutex`, "for general use". Recursive mutexes cost more than plain ones and hide lock-order mistakes. Make `BinaryMutex` (`std::mutex`) the default and opt in to recursion where it's needed. — Optimization / design, Minor
- [thread] util/thread/spin_lock.h:10-17, util/thread/short_lock.h:20 — `ShortLock` is a spin lock that hammers `test_and_set` with no relaxed-load pre-check and no pause or yield. With more runnable threads than cores (the task runner plus the main thread), a preempted holder makes every waiter spin for a full time slice, and the RMW loop bounces the cache line. The author's own note points to the standard fix: test and test-and-set with `_mm_pause` or `std::this_thread::yield()` after N tries. This matters most where a ShortLock is held for long, such as the instance generator compiling a graph under one (see the inst-gen entry). — Optimization, Minor
- [thread] util/thread/thread.cpp:87-89 — in the GDExtension build, `Thread::set_name` does nothing, so worker threads are unnamed in profilers and debuggers. `Thread::get_caller_id` (:111-114) is a hash of `std::thread::id`, which isn't guaranteed unique. It's used for ownership checks (engine/buffered_task_scheduler.cpp:20, util/thread/spatial_lock_2d.cpp:13). A thread-local counter would be unique and cheaper. — Minor
- [thread] util/thread/spatial_lock_2d.h:150-195 — the same-thread check (`ZN_SPATIAL_LOCK_2D_CHECKS`, editor builds only) makes `can_lock_*` return false. A thread that locks a second box from a blocking `lock_read`/`lock_write` therefore loops on the semaphore forever: the error is printed on every retry and the thread deadlocks, where an assert would be clearer. The check also fires for `try_lock_*`, which its own comment (:166) says is safe. The same applies to the 3D copy. (The wake-up behaviour is #8, and the copy-paste is noted under #9.) — Minor

### util/tasks (rest)

- **(#87)** [tasks] util/tasks/async_dependency_tracker.cpp:54-65 — **`post_complete` can schedule the follow-up tasks twice.**
  - The code decrements (`--_count`, :59) and then reads the counter again in a separate load (`if (_count == 0 && ...)`, :60).
  - The tracker counts generation tasks that run in parallel on workers. One example: VLT creates one with `todo.size()` tasks and an edit task to follow (terrain/variable_lod/voxel_lod_terrain_update_task.cpp:475-481). Those tasks call `post_complete` from worker threads (generators/generate_block_task.cpp:248, generators/multipass/generate_block_multipass_cb_task.cpp:283, streams/save_block_data_task.cpp:130).
  - When the last two finish together, both can decrement and then both read 0. Both then call `push_async_tasks` with the same pointers and run `_next_tasks.clear()` concurrently.
  - The same task gets queued twice. That means a double run and a double `ZN_DELETE`, so use-after-free or heap corruption, on top of a data race on the vector.
  - Fix: `if (_count.fetch_sub(1) == 1 && !_next_tasks.empty())`. Make the `_count > 0` guard a CAS loop if the check must stay.
  - Related: `abort()` can land between the `_aborted` check (:58) and the schedule. The next tasks then run although a dependency aborted. Check `_aborted` again after the final decrement.
  - The window is a few instructions, so it's rare, but it's reachable on every VLT edit that needs several blocks generated first.

  — Plausible (code race), Major
- [tasks] util/tasks/progressive_task_runner.cpp:19-33 — `_last_process_time_msec` starts at 0, so the first `process()` sees `delta_msec` equal to the engine uptime. The dequeue count is then clamped to the whole queue, and every queued task runs in the first frame, which is the spike the runner exists to prevent. Initialise the timestamp on the first call (or in the constructor). Also, the comment "we reset when we are done" (:30) has no matching code; only the clamp at :33 brings the count down. — Minor
- [tasks] util/tasks/cancellation_token.h:28-40 — `cancel()`/`is_cancelled()` on a default-constructed token check for null only in editor builds. In an exported game they dereference a null `shared_ptr`. Each token is also a separate heap allocation; the TODO at :14-16 already notes that. — Minor
- [tasks] util/tasks/godot/threaded_task_gd.cpp:27-35, :22-25 — the script virtuals `_get_priority` and `_is_cancelled` are called from the runner's priority-update pass on worker threads (util/tasks/threaded_task_runner.cpp:226-234). Scripts may not expect to run off the main thread, and the class docs should say so. A cancelled task still goes through `apply_result`, so the script gets a "completed" signal for a task that never ran. Pass a `cancelled` argument, or add a separate signal. — Minor
- (Checked: `VoxelEngine.schedule_task` guards against double scheduling, engine/voxel_engine_gd.cpp:200, before `create_task`'s `CRASH_COND`.)

### util root files, util/memory, util/voxel_raycast.h

- **(#102)** [raycast] util/voxel_raycast.h:155-200 — the DDA loop ends only when the predicate hits or a `tcross_*` passes `max_distance`.
  - `max_distance` is validated only against NaN (:50). An `INF` or very large value from script (edition/raycast.cpp:150-212, `VoxelTool.raycast`) never ends a ray that misses.
  - With `real_t` = float, once `tcross` reaches about 2^24 × `tdelta`, `tcross += tdelta` no longer changes it, so even a finite `max_distance` above about 1.6e7 loops forever.
  - Below that, cost is linear in `max_distance`. Every cell does a locked `VoxelData::get_voxel`, and unloaded cells read as `SDF_FAR_OUTSIDE` (edition/raycast.cpp:166-171), so a 1e6-unit miss is a million locked lookups on the main thread.
  - Fix: clamp `max_distance` to something finite, and end the ray when it leaves the loaded or bounded area.
  - Also, `t`/`t_prev` are `float` while `tcross` is `real_t`, so double builds lose precision in the reported distance. And the starting cell is never tested, because the loop steps before it calls the predicate. Document that.

  — Plausible (hang), Moderate
- [util] util/memory/memory.h:60-63 — `make_shared_instance` builds `std::shared_ptr<T>(ZN_NEW(T), deleter)`, which is two heap allocations per object, and the control block comes from the global `operator new`, not Godot's allocator. `std::allocate_shared<T>(StdDefaultAllocator<T>(), ...)` makes one allocation from the right heap. It's used for per-block objects (`VoxelBuffer`s, trackers, tokens), so this is a cheap win. — Optimization, Minor
- [util] util/profiling.h:7 — `GODOT_VERSION_MAJOR >= 4 && GODOT_VERSION_MINOR >= 6` is false for a future 5.0 to 5.5, so Tracy detection silently turns off. Use `(MAJOR > 4) || (MAJOR == 4 && MINOR >= 6)`. — Latent, Minor
- [util] util/profiling_clock.h:19-24 — `restart()` reads the clock twice and stores the second read, so the time between the two reads is dropped from the next measurement. Store `now`. — Minor
- [util] util/dstack.h:13 — `dstack_scope_##__LINE__` pastes the literal token `__LINE__`, not the number; `ZN_CONCAT` exists for exactly this. Two `ZN_DSTACK()` in one scope won't compile. util/dstack.cpp:20-24: the 64-frame `FixedArray` overflows with deep recursion and traps in the debug builds where dstack is enabled. — Cleanup
- [util] util/safe_ref_count.h:19-24 — `remove()` decrements before checking, so after the "already zero" error the counter is -1. Use a CAS loop if the guard matters. `add()` can be `memory_order_relaxed`. — Minor
- [testing] util/testing/test_macros.h:9-25:
  - The `ZN_TEST_ASSERT*` macros are a bare `if` with no `else ((void)0)` (unlike `ZN_ASSERT`, util/errors.h:25-33), so a following `else` binds to the macro.
  - `ZN_TEST_ASSERT_MSG` stringifies `#m_msg`, so a computed message such as `format(...)` prints its source text, not its value.
  - The TODO at :6-7 still stands: a failed assert traps, so `TestDirectory` is never cleaned up.

  util/testing/test_directory.cpp:7: one fixed directory name means two test runs at once delete each other's data.

  — Cleanup

### util/godot (part 1: direct wrappers, pools, file utils, string names)

- [gd] util/godot/string_names.cpp:28, :32 — the editor's theme type names are case-sensitive. The code sets `Editor = StringName("editor")` and `Label = StringName("label")`, but the engine's types are "Editor" and "Label" (`Tree` at :33 is right).
  - editor/noise/chart_view.cpp:127 and editor/multipass/voxel_generator_multipass_cache_viewer.cpp:157 call `get_theme_color(sn.font_color, sn.Editor)`. That misses and returns the default `Color()` (opaque black), so the chart's axis labels and the cache viewer's text come out black on the dark editor theme.
  - The `Label` font lookups miss as well; they only work because the fallback font happens to be used.
  - Fix the two strings.

  — Plausible (UI), Minor
- [gd] util/godot/node_buckets_strategy.h:21-47 — `_free_buckets` is never pushed to, so `add_child` creates a new bucket node for every child and `BUCKET_SIZE` is never enforced. The parent ends up with one bucket per node, which defeats the workaround (and adds a node per instance). Nothing uses it today (grep finds no other reference). Fix it (fill the last used bucket until it holds `BUCKET_SIZE`, and move buckets to the free list on removal) or delete it. — Dead code with a bug, Minor
- [gd] util/godot/direct_multimesh_instance.cpp:221-247 — `make_transform_and_color8_3d_bulk_array` packs a `Color8` into one float through `*reinterpret_cast<const float *>` (a strict-aliasing violation). The 13-float stride it writes doesn't match any Godot 4 MultiMesh buffer layout: colours are always 4 floats now, which `DebugRenderer` itself notes (util/godot/debug_renderer.cpp:78-80). It has no callers. Delete it, or keep the color32 variant only. — Dead code, Cleanup
- [gd] util/godot/direct_static_body.cpp:76-78 — `get_shape` accepts `shape_index` 0 and 1, but only one shape is ever stored. It should be `shape_index != 0`. — Minor
- [gd] util/godot/file_utils.cpp:43-76 — `insert_bytes` grows the file with `count` separate `store_8(0)` calls and moves the tail in 512-byte chunks, with a seek and read/write pair for each chunk. On region files with large tails that's thousands of small I/O calls. Write the gap with one `store_buffer` of zeros and use a 64 KiB or larger chunk. — Optimization, Minor
- [gd] util/godot/shader_material_pool.cpp:31-50 — `allocate()` copies every cached uniform from the template into a new material, and VLT then immediately copies every cached uniform again from the same material (terrain/variable_lod/voxel_lod_terrain.cpp:1478-1483, :1567-1572). For a fresh material, one of the two passes is wasted, and a `set_shader_parameter` costs a Variant round trip per uniform. Skip the template copy when the caller copies anyway (add an `allocate_uninitialized`). (VLT's subclass does reset its per-block parameters on recycle, terrain/variable_lod/shader_material_pool_vlt.cpp:21, so recycled materials don't carry stale detail textures.) — Optimization, Minor

### util/godot (part 2: classes/*, core/*)

- **(#88)** [gd] util/godot/core/variant.cpp:57-68 — **GDExtension builds lose saved voxel metadata.**
  - In the GDExtension path, `decode_variant` copies the whole remaining span into a `PackedByteArray`, calls `bytes_to_var`, and then reports `out_read_size = src.size()`. In other words, it claims the variant used every byte that follows it.
  - Both callers decode several variants in a row from one buffer:
    - `deserialize_metadata` (streams/voxel_block_serializer.cpp:188-203, with the loop at :214-235) reads the block's metadata and then one entry per voxel. `VoxelMetadataVariant::deserialize` (storage/metadata/voxel_metadata_variant.cpp:13-18) passes `mr.data.sub(mr.pos)`.
    - The v3-to-v4 migration (streams/voxel_block_serializer.cpp:436-447) does the same.
  - So once the first Variant-typed metadata is read, `mr.pos` jumps to the end of the buffer and every later entry is skipped.
  - In a GDExtension build, a block whose metadata holds Variants comes back with at most one of them. Re-saving it makes the loss permanent. Module builds are fine, because they use `decode_variant`'s real `read_length` (:50-55).
  - Fix: after `bytes_to_var`, compute the consumed size as `var_to_bytes(dst).size()` (the encoding is canonical for allow_objects=false). Better, store a length prefix for each custom metadata item in the next format version.
  - Related: `encode_variant` (:32-45) runs `var_to_bytes` twice per item, once for the size and once to write it.

  — Confirmed (code), Major (data loss, GDExtension only)
- [gd] util/godot/classes/object.cpp:39-68 — `get_deep_hash` recurses into every Object-typed property with no visited set. Cycles are possible: a resource that references itself through a sub-resource, a graph function nested in itself, or a noise whose warp references back. A cycle overflows the stack in `program_graph.cpp:398` and `voxel_graph_function.cpp:889`, which call it on graph node parameters. Image parameters hash the whole pixel buffer each time. Track visited instance IDs, and consider `Resource` versioning or `changed` counters instead of deep hashing. — Plausible, Minor
- [gd] util/godot/classes/array_mesh.cpp:31-50 (editor-only debug seams) — the first vertex seen at each position is never put in `src_index_to_dst_index`; only the second and later copies are. So seam edges that touch a first occurrence are dropped and the wireframe is incomplete. Map the first occurrence too, once a second one appears. — Minor (debug tool)
- [gd] Version checks written as `GODOT_VERSION_MAJOR == 4 && GODOT_VERSION_MINOR >= N`:
  - util/godot/classes/rendering_server.cpp:38, :80; util/godot/classes/node.cpp:48, :65; util/godot/classes/editor_import_plugin.cpp:71, :92, :188.
  - Along with util/profiling.h:7 (in "util root files"), these pick the old-API branch on any future major version. That fails to compile at best, and silently drops features at worst (rendering method detection falls back to `OS::`).
  - Centralise as `ZN_GODOT_VERSION_AT_LEAST(4, 4)`.

  — Latent, Cleanup
- [gd] util/godot/classes/rendering_device.cpp:138-147 — in module builds, `uniform_set_create` goes through `rd.call(SNAME("uniform_set_create"), ...)`, a Variant dispatch with Array conversion, on every GPU task dispatch. Build the `Vector<RD::Uniform>` and call the C++ API directly, as `texture_create` and `sampler_create` already do. — Optimization, Minor
- [gd] util/godot/classes/editor_property.cpp:6-14 — returns a `Span` into a function-local static array that every call overwrites. It isn't reentrant, and a span held across calls changes under the caller. Return the `FixedArray` by value. — Minor
- [gd] util/godot/check_ref_ownership.cpp:5-24 — `g_enabled` and `g_reported` are plain globals. They're read by `CheckRefCountDoesNotChange` around GDVIRTUAL calls on worker threads and written from settings and on first report. That's a benign data race (adds to #11). — Adds to #11
- **(#89)** [gd] util/godot/classes/file_access.h:40-47 and util/godot/classes/stream_peer.h:26-37 — **in GDExtension builds, a short read crashes instead of returning an error.**
  - In the GDExtension path, `get_buffer` and `stream_peer_get_data` read into a `PackedByteArray` and then call `copy_to(dst, bytes)`. `copy_to` (util/godot/core/packed_arrays.cpp:81-86) does `ZN_ASSERT(dst.size() == src_size)`, which traps in every build. That happens before the caller, or `stream_peer_get_data`'s own check at :32, can see that fewer bytes came back.
  - Every caller is written to handle a short read:
    - vox_data.cpp:60, :216, :235
    - region_file.cpp:132, :179, :551
    - voxel_block_serializer.cpp:741
    - compute_shader.cpp:80
    - voxel_block_serializer_gd.cpp:80, :89
  - So a truncated `.vox` or region file aborts the process instead of failing to load. Module builds use the pointer API and are fine.
  - Fix: copy `min(dst.size(), bytes.size())` and return the real count.

  — Confirmed (code), Moderate (GDExtension only)
- [gd] util/godot/core/random_pcg.h:63-66 — when not on GCC, `LDEXPF` falls back to `ldexp` (double) instead of `ldexpf`, so `randf` takes an extra conversion. This is inherited from Godot's copy. random_pcg.cpp:57-62 — `random(int, int)` computes `abs(p_from - p_to) + 1` in `int`, which overflows for ranges wider than INT_MAX, such as `random(INT_MIN, INT_MAX)` (also inherited). — Minor
- [gd] util/godot/core/typed_array.h:47-65 — `copy_range_to` with `count == 0` clears `dst` without validating `from`, but with `count > 0` it asserts `from < src.size()`. That's harmless but inconsistent. util/godot/core/array.h — the `varray` overloads could be one variadic template. — Cleanup
- [gd] Header cleanups:
  - util/godot/classes/array_mesh.h: `is_mesh_empty(const ArrayMesh &)` looks only at surface 0, so a mesh whose first surface is empty but whose second isn't is reported empty. That disagrees with the `Span<const Array>` overload in mesh.cpp:11-21, which checks every surface.
  - util/godot/core/pcg.h uses the generic include guard `RANDOM_H`, which can collide with other headers.
  - util/godot/classes/ref_counted.h: `RefHasher` hashes the low 32 bits of the pointer times an odd constant, so allocator alignment keeps the low 4 bits zero. That's fine for Godot's prime-capacity HashMap, but poor for any power-of-two table.
  - util/godot/editor_scale.h: `EDSCALE` makes an EditorInterface singleton call each time it's used.

  — Cleanup

### tests/util

- **(#98)** [tests] **Coverage gaps that line up with defects found in this pass:**
  - **Expression parser** (test_expression_parser.cpp): `"1 2 3"` → MULTIPLE_OPERANDS is covered, but nothing tests an operand next to a parenthesis (`(a)b`, `2(3)`), which is the case that traps. There are also no cases for:
    - `^` associativity (`2^3^2`)
    - exponent notation
    - a 0-argument function
    - `to_string` of EXPECTED_ARGUMENT or TOO_FEW_ARGUMENTS
  - **FastNoiseLite range** (test_noise.cpp:10-51): only OpenSimplex2S with no fractal is checked. The unsound cases (OpenSimplex2 3D, cellular Manhattan/Hybrid, cellular value with a transform) have no analytic-versus-empirical test, even though the harness for one exists.
  - **SlotMap** (test_slot_map.cpp): no check that a stale key stays invalid after its slot is reused, which is the property the generation counter exists for.
  - **IslandFinder** (test_island_finder.cpp:86): asserts only `label_count == 3`, never the labels.
  - **`math::wrap`** (test_math_funcs.cpp): only positive divisors are tested.

  — Test coverage
- [tests] tests/util/noise_tests.cpp — the analysis code mislabels its own output:
  - :121 and :150 sweep the step over `lerp(0.0001, 0.001, …)`, but :111 prints the range as STEP_MIN..STEP_MAX (0.0001..0.01). The "spreadsheet helper" at :316-322 then prints the STEP_MAX-based steps, which aren't the ones used, so every derivative row is matched to the wrong step size.
  - :78 and :81 start the maxima at `numeric_limits<FloatT>::min()`, the smallest positive value, rather than `lowest()`. An all-negative noise would report max ≈ 2e-308.
  - The jitter sweep at :304-306 never reaches 1.0.
  - The comment at :249-252 records an empirical OpenSimplex2 3D derivative of about 8, against the 4.237 bound the range code uses. That corroborates the range-unsoundness finding above.

  — Minor (analysis tool)
- [tests] tests/util/test_threaded_task_runner.cpp:245-252 — `name_counts` inserts a name with 0 on first sight, so every count is one low. `test_threaded_task_runner_debug_names` has no assertions at all: it enqueues up to 5,000 tasks for 5 s and prints. — Minor
- [tests] The "Hardware concurrency is {}, smaller than test requirement {}" warning passes its arguments in the wrong order in four places: test_threaded_task_runner.cpp:84-86, :195-197, :401-403 and test_spatial_lock.cpp:386-388. — Cleanup
- [tests] tests/util/test_spatial_lock.cpp:97-105 — `Map::at` indexes with the constant `AREA_SIZE` instead of `_size`, so the helper only works because the one map built is AREA_SIZE³. tests/util/test_string_funcs.cpp:12-15, :34-36 use `ZN_ASSERT`, which aborts the whole test run, instead of `ZN_TEST_ASSERT`. — Cleanup
- [tests] tests/util/test_flat_map.cpp:43-48 — the shuffle swaps with `rng.rand() % size` across the whole array, which is biased rather than Fisher-Yates. That's harmless for a test, but `erase` and `clear` aren't tested at all. — Cleanup

### tests/tests.cpp, tests/voxel/test_voxel_graph.cpp

- [tests] tests/tests.cpp:57-186 — every `void test_*()` is registered. (`test_block_serializer_uncompressed` is called from `test_block_serializer` at test_block_serializer.cpp:63, and `test_noises` from `run_noise_tests`.) No finding.
- [tests] tests/voxel/test_voxel_graph.cpp:1874 — `test_voxel_graph_unused_inner_output` names its second result `result_ndebug` but calls `compile(true)` again, so the non-debug compile path that the test is meant to cover is never exercised. — Test bug
- [tests] tests/voxel/test_voxel_graph.cpp:1283-1292 — the fuzzing test increments `successful_compiles_count` in the `else` (failure) branch, so the printed "Successful random compiles" is really the failure count. Its only assertion is "doesn't crash". `make_random_name` (:1174) uses `% ('z' - 'a')`, so 'z' is never produced. — Minor
- [tests] tests/voxel/test_voxel_graph.cpp:55-56, :83-85 — the diagnostics call `format("sd1: ", sd1)` with no `{}` placeholder, so the values are never printed, and :56 prints `sd1` where it means `sd2`. When this comparison fails, the log says nothing useful. — Minor
- [tests] tests/voxel/test_voxel_graph.cpp — weak or duplicated checks:
  - :2343 and :2345 run the identical case `L::test(0.5, 0.2, 0.4, 0.8)` twice.
  - :2435 asserts `graph->equals(**graph)`, which is trivially true.
  - `test_voxel_graph_multiple_function_instances` (:2490), `test_voxel_graph_issue783` (:2535), issue461 and issue471 only check that compiling doesn't crash.
  - :1332 uses `ZN_ASSERT` for a result comparison.

  — Test quality

### tests/voxel (buffer, serializer, curve, small tests)

- [tests] tests/voxel/test_voxel_buffer.cpp:586-588 — the fill loop writes `bytes_s[0] = i` instead of `bytes_s[i]`. Only byte 0 is ever set, and the rest are whatever `resize` left there, uninitialised for PackedByteArray. The round-trip check still passes, but it no longer tests a known pattern. — Test bug
- [tests] tests/voxel/test_voxel_buffer.cpp:691-731 — `test_voxel_buffer_get_channel_bytes` checks only the byte array's length. The second case writes a sequence and never reads it back, so neither the byte order nor the values are covered. — Test coverage
- [tests] tests/voxel/test_voxel_buffer.cpp:225-230 — already covered by #2: after setting different metadata, the test asserts the buffers are still equal, which encodes the `VoxelBuffer::equals` bug. — See #2
- [tests] tests/voxel/test_block_serializer.cpp:98 — `test_block_serializer_stream_peer` discards `deserialize_from_stream_peer`'s result. Together with the ignored inner result (voxel_block_serializer_gd.cpp:91, :131, adds to #6), a failed decode surfaces only as the final `equals` mismatch. The serializer tests also never put metadata, uniform channels or 32/64-bit depths through the compressed path. — Test coverage
- [tests] tests/voxel/test_mesh_sdf.cpp, test_transvoxel.cpp, tests/fast_noise_2/test_fast_noise_2.cpp — these are "doesn't crash" checks, which is fine for regressions. `test_fast_noise_2_basic` generates an image and asserts nothing. — Note
- [tests] tests/voxel/test_voxel_instancer.cpp:108-110 — `const Vector3 dst_scale = src_basis.get_scale();` should read `dst_basis`. The scale assertion compares the source with itself, so `test_instance_data_serialization` has never checked that instance scale survives serialisation. That's the very quantity the 11-bit scale encoding (and the `scale_min`/`scale_max` handling at :80-85) exists for. Both branches at :80-85 also assert `scale_min` equality, so the first branch is redundant. — Test bug
- [tests] tests/voxel/test_detail_rendering_gpu.cpp:115-135 — `atlas_texture_data` is a stack local whose address is handed to the GPU task as `testing_output`. If the 10 s timeout assertion fires, `ZN_TEST_ASSERT` returns from the function while the task is still pending, and the GPU thread later writes into a dead stack frame. The CPU and GPU atlas comparison (:204-233) uses the mean per-pixel difference, so a few badly wrong tiles can pass under 0.1. — Minor
- [tests] tests/voxel/test_octree.cpp:202-222 — `test_octree_find_in_box` checks that every leaf found is expected and unique, but never that all expected positions were found (no size comparison). An implementation that returns nothing passes. :106 — `destroyed_block_count` isn't reset inside the loop, unlike `created_block_count`. — Test coverage
- [tests] tests/voxel/test_region_file.cpp:174-205 — `test_voxel_stream_region_files` saves 1,000 blocks and never loads or asserts anything. `test_stream_sqlite.cpp:290-338` uses `ZN_ASSERT`, which aborts the whole run, instead of `ZN_TEST_ASSERT`. — Test quality

### editor/graph (voxel_graph_editor.cpp)

- **(#94)** [editor] editor/graph/voxel_graph_editor.cpp:751-822 — undoing "Delete Nodes" rebuilds each node from its type id, its position and its params, then its connections. Moderate: undo doesn't give back what was deleted.
  - **Lost on undo:**
    - The node's name (`set_node_name`), unconnected default input values (`set_node_default_input`), the default-inputs autoconnect flag and the GUI size.
    - An Expression node's dynamic inputs. The NODE_EXPRESSION type has no static inputs (generators/graph/nodes/misc.h:135-140), and inputs are only ever set through `set_expression_node_inputs` (the inspector wrapper, voxel_graph_node_inspector_wrapper.cpp:186, :202). So after undo, every connection into a restored Expression node fails `is_input_port_valid` (voxel_graph_function.cpp:444) and is silently dropped.
  - **Duplicate connections:** a connection between two deleted nodes is queued for undo twice, once per endpoint (:793-816). One of the two adds always fails, with "Cannot create the same connection twice" (program_graph.cpp:159) or a missing endpoint, depending on order.
  - **Fix:** serialise the deleted subgraph, which `duplicate_subgraph` already does for copy/paste (voxel_graph_editor.cpp:1652), and restore it with `paste_graph_with_pre_generated_ids` using the original ids. That covers names, default inputs, expression inputs and sizes in one place.
- [editor] editor/graph/voxel_graph_editor.cpp:1247-1269 — the range-analysis sampler increments `voxel_pos.x` before writing the first sample. The minimum corner is never sampled, and the last of the `volume` samples lands at `(min.x, min.y, max.z)`, one layer outside the AABB, because z is never wrapped. The "actual range" shown beside the analysed range then includes a point the analysis wasn't asked about. Fix: write the sample first, then advance. — Minor
- [editor] editor/graph/voxel_graph_editor.cpp:999-1003 with voxel_graph_editor_node.cpp:53 — the GUI position is stored divided by EDSCALE (:987) and multiplied back on load (voxel_graph_editor_node.cpp:24). The GUI size is stored as the scaled pixel size (the TODO at :998 asks about it) and multiplied by EDSCALE again on load. On a HiDPI editor (scale 2), resized nodes come back twice as large after reopening, and graphs saved on one scale look wrong on another. Fix: store `new_size / EDSCALE`. The commented-out line at :1015 already does that. — Minor
- [editor] editor/graph/voxel_graph_editor.cpp:1096-1097 — `_on_graph_edit_node_selected` casts to `VoxelGraphEditorNode` and dereferences without a null check. `node_selected` fires for any GraphElement, including a GraphFrame if one is ever added. — Nit
- [editor] editor/graph/voxel_graph_editor.cpp:1454-1477 — profiling ratios sum a node's entries (a node can appear several times) but divide by the largest *single* entry and then clamp. Any node with more than one entry can saturate at 1.0 and read as "as hot as the hottest". Normalise by the largest summed value. — Nit
- [editor] editor/graph/voxel_graph_editor.cpp:1217, :1225, :1367, :1399 — each preview or range update builds two or three `GraphEditorAdapter`s for the same graph. Range analysis runs up to 65,536 synchronous `generate_set` calls of 256 points on the editor's main thread (a 256³ AABB). That's acceptable for a debug tool, but the editor can stall for seconds with no progress feedback. — Performance (editor)
- [editor] editor/graph/voxel_graph_editor.cpp:389-396 with voxel_graph_editor_node.cpp:250-337 — every frame the editor is visible, every node view is polled. Per input, that's a connection lookup, the autoconnect flag, a default-input fetch and a Variant comparison, and every Expression node calls `set_title`. The cost is O(nodes × inputs) per frame on a graph that's usually idle. The graph already emits `changed`, so this could be event-driven, or at least skipped when the graph's hash is unchanged. — Performance (editor)
- [editor] editor/graph/voxel_graph_editor_node.cpp:306-327 — a default input that isn't a FLOAT leaves `s` empty, so the hint reads ": " with nothing after it. — Nit
- [editor] editor/graph/voxel_graph_editor_node.cpp:26, :60 — more `GODOT_VERSION_MAJOR == 4 && MINOR >= N` checks. On 5.x the title bar's auto-translate stays on. — Adds to the version-check item
- [editor] editor/graph/graph_editor_adapter.h:33-36 — the function-graph path dereferences `get_compiled_graph()` without checking it. Today's callers compile first, but `get_slice_previews` (voxel_graph_editor.cpp:1367) doesn't check `is_good()` itself. — Nit
- [editor] editor/graph/voxel_graph_editor_plugin.cpp:218-234, :346-349 — a new inspector wrapper is created and pushed to `_node_wrappers` on every node selection. The vector is never trimmed, only walked at EXIT_TREE. Each wrapper holds strong refs to the generator and graph, so every graph ever inspected in a session stays alive in memory until the editor closes. Keep only the wrappers EditorHistory may still reference, or detach them via a weak ref. — Minor (leak)
- [editor] editor/graph/voxel_graph_editor_plugin.cpp:125-131, :316-338 — `_on_generator_changed` is connected to every generator ever edited and never disconnected. The handler marks the *currently open* generator as edited, not the emitter. So a change to a previously opened generator (from a script, or another inspector) dirties whichever graph is open now, and the emitter's own change isn't marked. Disconnect from the previous generator in `_zn_edit`, or bind the emitter. — Minor
- [editor] editor/graph/voxel_graph_node_dialog.cpp:409 — `String("Unknown ID {} picked in {}").format(...)`. Godot's `String::format` substitutes `{0}`/`{1}` (or `{_}`), not `{}`, so the warning prints the placeholders literally. :473 `on_description_label_meta_clicked` is empty, so links in node descriptions do nothing. KEY_KP_ENTER isn't handled beside KEY_ENTER (:365). — Nit
- [editor] editor/graph/voxel_graph_node_dialog.cpp:27, :181, :395, :453 — more `MAJOR == 4 && MINOR <= 3 / >= 4` checks. On 5.x the `>= 4` include at :27 is skipped while the `<= 3` branches are also skipped, so the quick-open path's `#else` uses a type whose include was compiled out. — Adds to the version-check item
- [editor] editor/graph/voxel_graph_editor_io_dialog.cpp:125-139, :191-196, :203-285 — the dialog builds a full editing UI per side: name, usage, default, and the + / - / ^ / v buttons. The buttons are never connected to anything, and `set_enabled` always disables the whole side ("TODO Allow editing I/Os manually"). Even so, while it's open, `NOTIFICATION_PROCESS` runs `copy_ui_to_data`/`copy_data_to_ui` on both sides every frame. Only Auto-generate works. Either finish the feature or drop the dead controls and the per-frame polling (react to `item_selected` instead). — Clean code
- [editor] editor/graph/voxel_graph_editor_io_dialog.cpp:232, :264-265 — `ZN_ASSERT(usage_id != -1)` and `ZN_ASSERT(usage_index != -1)` trap in every build. A saved port whose `type` isn't in the dialog's category list (an old or hand-edited resource) aborts the editor the moment the item is selected. Use `ZN_ASSERT_RETURN`. — Minor
- [editor] editor/graph/voxel_graph_node_inspector_wrapper.cpp:144-149, :253-262 — if `get_expression_variables` fails (an expression that doesn't parse), `update_expression_inputs` returns silently after the param do-method has already been queued. The expression text changes but its inputs keep their old names and connections until the next valid edit. That's acceptable, but the user gets no message. :259 reads `_graph` where the rest of the function uses the local `graph`. — Nit
- [editor] editor/graph/graph_nodes_doc_tool.cpp:49-60 — for an unknown `<node name=...>`, the parser calls `skip_section()`, leaving the cursor on that node's `</node>`, and then still enters the per-node `while (parser.read() == OK)` loop at :60 with `node == nullptr`. That loop goes on to consume the *next* `<node>`: a warning for the element, `continue` for its self-closing inputs, outputs and params. At its `<description>`, :79 writes `node->description` through a null pointer. A single renamed or removed node type in the XML crashes the doc tool (run from register_types.cpp:570). Even without the crash, the next node's documentation would be lost. Fix: `continue` the outer loop after `skip_section()`. — Minor (developer tool crash)
- [editor] editor/graph/graph_nodes_doc_tool.cpp:229, :237, :251-257 — attribute values (name, category, default values) are written unescaped. A default string containing `"`, `<` or `&` produces invalid XML. The description is escaped (:164), so use `xml_escape()` on these too. :110 `strip_eols` is never called. — Nit
- [editor] editor/graph/voxel_graph_editor_node_preview.cpp:42, :54-55, :116 — `g_mode_shaders` is sized `GraphEditorPreview::VIEW_MODE_COUNT` (a slice-axis enum) but indexed by `PixelMode`. The two happen to be 2 today. :116 indexes it with an unchecked graph param (`mode`), which is bounds-checked only under DEBUG_ENABLED. Size it `PIXEL_MODE_COUNT` and clamp `mode`. — Minor
- [editor] editor/graph/voxel_graph_editor_node_preview.cpp:113-117 with :21-40 — `u_remap` (from the SdfPreview node's min/max params) is set on both shaders, but the SDF colour shader's `u_remap` line is commented out (:24, :32). In SDF mode the node's min and max params do nothing. :151-152 and :158-160 swap `preview_size_x` and `preview_size_y`; that's harmless while the preview is square. — Nit

### editor/vox (importers)

- [editor] editor/vox/vox_mesh_importer.cpp:86-124 and vox_scene_importer.cpp:96-186 — both scene-graph walks cap recursion at `depth > 10` and ignore the return value of every recursive call (mesh :98, :105; scene :124, :157). Minor: silent loss of models.
  - Every nesting level costs two units (an nTRN plus an nGRP), so a shape under more than about five nested groups fails the cap.
  - Its subtree is dropped with one error print, and the import still reports OK.
  - The cap is the only thing standing in for the cycle detection that vox_data.cpp lacks (logged under streams). Validation already guarantees that child and model ids exist (vox_data.cpp:510-560).
  - Fix: detect cycles with a visiting set, propagate errors, and drop the depth cap (or raise it well past real files).
- [editor] editor/vox/vox_scene_importer.cpp:419-446 — if any `.model{N}.mesh` save fails (:430), the function returns before `memdelete(root_node)` at :445, leaking the whole built node tree. Apply the same fix to the `ERR_FAIL_COND_V` paths after `root_node` exists. — Minor
- [editor] editor/vox/vox_scene_importer.cpp:348-349 with :174-175 — a model that meshes to nothing (all empty voxels) is skipped. A shape node that references it then fails `ERR_FAIL_COND_V(mesh_data.mesh.is_null(), ERR_BUG)`, so a legitimate empty model is reported as an engine bug. — Nit
- [editor] editor/vox/vox_mesh_importer.cpp:355-371, vox_scene_importer.cpp:369-385 — in texture mode, each surface creates its own `ImageTexture` from the same atlas, and the texture is embedded in each saved `.mesh`, so the atlas is stored once per surface. Create one texture per mesh and share it. — Minor (size)
- [editor] editor/vox/vox_mesh_importer.cpp:216 — the "too big" message formats `{0}: {0} bytes`, printing the size twice and never the byte count. — Nit
- [editor] editor/vox/vox_mesh_importer.cpp and vox_scene_importer.cpp — the palette build, the mesher setup and the two-material setup with per-surface assignment are duplicated almost line for line. Both also keep a 75-line commented-out `save_stex` (scene :188-263) written against Godot 3 APIs (`PoolVector`, `StreamTexture`). Move the shared part into vox_import_funcs.cpp and delete the dead block. — Clean code

### editor (about window, small plugins)

- [editor] editor/about_window.cpp:271-282 — the format string already ends in `({4})` with `VOXEL_VERSION_STATUS`, and :279-282 appends `"." + VOXEL_VERSION_STATUS` again. A dev build reads "x.y.z module (dev).dev"; a release reads "x.y.z module ()". — Nit
- [editor] editor/about_window.cpp:29-52, :306-319 — the MIT texts aren't verbatim: `files(the " Software ")`, `" AS IS "`, `NONINFRINGEMENT.IN`, `conditions :`, `and / or`. License text should be reproduced exactly. Load it from the bundled LICENSE files at build time, as other Godot modules do, so it can't drift. — Nit
- [editor] editor/terrain/voxel_terrain_editor_plugin.cpp:111-130 — EXIT_TREE removes the viewer and the inspector plugin and destroys the About singleton. It leaves the Terrain menu button, the task indicator (both added to editor containers) and `_save_file_dialog` (added to the base control) in place. Built-in module plugins live for the whole editor session so this rarely matters, but a re-enabled GDExtension plugin adds a second menu and dialog each time. — Nit
- [editor] editor/terrain/voxel_terrain_editor_task_indicator.cpp:29, :32, :55-56, :100-142 — two stats are labelled "Total" (tasks and memory). Memory is shown with the unit "b", which reads as bits ("Mb"); use "B". `with_commas`/`with_unit` negate `INT64_MIN`. The four magnitude branches of `with_unit` are copies of one pattern (only the T branch uses `with_commas`), so a loop over a unit table would replace them. — Nit
- [editor] editor/terrain/editor_property_aabb_min_max.cpp:57-70 — editing a min above its max produces an AABB with a negative size, which is passed straight to the terrain's `bounds`. Either clamp or swap, or show it as invalid. — Nit
- [editor] editor/camera_cache.cpp:11-33 — the "editor camera position" is the *local* position of whichever 3D viewport's camera last received input (voxel_terrain_editor_plugin.cpp:181). That's correct today because the editor camera is a direct child of its viewport, but `get_global_transform().origin` would say what's meant. In a multi-viewport layout the cached camera switches with the mouse. — Nit
- **(#96)** [editor] editor/noise/noise_analysis_window.cpp:244-262, :190-241 — closing the window while an analysis is running calls `set_noise(null)` (:250-254) but leaves processing on. Minor.
  - Every frame afterwards, `process()` hits `ERR_FAIL_COND(_adapter.is_null())` (:263), so the error prints every frame for the rest of the session.
  - The Calculate button stays disabled (:239; it's re-enabled only on completion at :369). Reopening the window for another noise leaves the dialog unable to calculate until the editor restarts.
  - Fix: on hide, `set_process(false)` and re-enable the button.
- [editor] editor/noise/noise_analysis_window.cpp:270-274 — the step length runs from min to `min + (max-min)*(n-1)/n`, so the "Step maximum length" the user sets is never sampled. This is the same lerp as tests/util/noise_tests.cpp. :232-233 builds 3D directions by normalising a random point in a cube, which biases them toward the corners; use a sphere sample or a Fibonacci set. — Nit
- [editor] editor/noise/noise_analysis_window.cpp:276-291 — five sample vectors of up to `samples_count` (1,000,000) floats are allocated and freed every frame, one frame per step. Keep them as members. — Performance (editor)
- [editor] editor/instance_library/voxel_instance_library_list_editor.cpp:110-157, :92-108, :228-247 — the list is kept in sync by comparing every item's id and name with the library on every frame. The listener hooks it was meant to use are left commented out (:97-105, :228-247). Have `VoxelInstanceLibrary` emit `changed` on add, remove and rename, then delete the dead listener code. This is the same per-frame polling pattern as the graph editor and the IO dialog. — Clean code
- [editor] editor/instance_library/voxel_instance_library_list_editor.cpp:110-125 with :33 — EXIT_TREE frees both dialogs and nulls the pointers, but `setup()` refuses to run twice. If the control re-enters the tree (the inspector re-parenting it), "Add scene item" and "Remove" dereference null. Today the inspector rebuilds the control each time, so this is latent. Create the dialogs on ENTER_TREE, or keep them alive for the control's lifetime. — Nit
- [editor] editor/instance_library/voxel_instance_library_list_editor.cpp:215-225 — if the item was removed between the prompt and the confirm (e.g. by undo), `item` is null. The action is still recorded, and its undo calls `add_item(id, null)`, which errors. Check before `create_action`. — Nit
- [editor] editor/instancer/voxel_instancer_stat_view.cpp:20-62 — the stat view holds a raw `const VoxelInstancer *` and dereferences it every frame. Unlike the plugin, which re-resolves its instancer through an `ObjectID` (voxel_instancer_editor_plugin.cpp:145-157), the view relies on the editor calling `edit(null)` before the node is freed. It also clears and rebuilds the whole `Tree` every frame, which resets selection and scroll and allocates on each frame. Store the `ObjectID`, and update the existing rows in place, at a throttled rate like the multipass viewer's 200 ms. — Minor
- [editor] editor/spot_noise/spot_noise_editor_plugin.cpp:7-11 — the inspector plugin is added in the constructor and never removed. Every other plugin here adds on ENTER_TREE and removes on EXIT_TREE. — Nit
- [editor] editor/spot_noise/spot_noise_viewer.cpp:66-78, :107-111 — the preview and grid are drawn with per-pixel `get_pixel`/`set_pixel` calls through `Image`. Fill a `PackedByteArray` and build the image once. Minor at the preview's size. — Performance (editor, nit)
- [editor] editor/multipass/voxel_generator_multipass_cache_viewer.cpp:75-91 — the image is sized from `get_size() / TILE_SIZE` with no zero check, so before layout (or in a collapsed inspector) it asks for a 0×0 image. — Nit. multipass/voxel_generator_multipass_editor_inspector_plugin.cpp:14 names the generator `mesh_sdf`, a copy-paste leftover. — Nit
- [editor] editor/fast_noise_2/fast_noise_2_editor_plugin.cpp:120-128 — `update_preview()` calls `_noise->update_generator()` and only then checks `_noise.is_valid()`. Every caller has a valid noise today, so the check is dead where it sits. Move it to the top. — Nit
- [editor] editor/fast_noise_2/fast_noise_2_editor_plugin.cpp:19-140, editor/fast_noise_lite/fast_noise_lite_viewer.cpp, editor/spot_noise/spot_noise_viewer.cpp — three copies of one viewer: a 300×150 preview, a 0.5 s debounce on `changed` polled from `_process`, and (two of them) the "Analyze..." context menu. Make one base class with a virtual `fill_preview(Image&)`. Each also leaves processing on for as long as a noise is set, only to count down a timer that is usually idle. A one-shot `SceneTreeTimer` or `set_process` on change would do. — Clean code
- [editor] editor/fast_noise_2/fast_noise_2_editor_plugin.cpp:178-188, editor/fast_noise_lite/fast_noise_lite_editor_plugin.cpp:17-33 — each plugin creates its own `ZN_NoiseAnalysisWindow` under the editor base control and adds an inspector plugin, and neither removes them on EXIT_TREE. This is the same lifecycle gap as the terrain and spot-noise plugins. Both plugins could share a single analysis window. — Nit
- **(#95)** [editor] editor/blocky_library/types/voxel_blocky_type_attribute_combination_selector.cpp:136-171 with :88-98, :184-191, :198-204 — editor crash (out-of-bounds write). Moderate.
  - Each attribute's `OptionButton` is bound to its index in `_attribute_editors` at creation (`.bind(editor_index)`, :171).
  - `remove_attribute_editor` erases from that vector (:98). This happens in the cleanup loop when an attribute is unchecked (:184-191), and when an attribute changes (:130). Every later editor shifts down while its bound index stays the same.
  - `_on_attribute_editor_value_selected` indexes `_attribute_editors[editor_index]` without a bounds check (:202) and writes `ed.value`.
  - Repro: a type with attributes A and B. Uncheck A, then pick a value in B's dropdown. The callback reads and writes `_attribute_editors[1]` in a one-element `std::vector`, which is UB (a write past the end). With three attributes it silently updates the wrong one, so the preview shows a different combination from the one selected.
  - Fix: bind the attribute *name* and look it up with `get_attribute_editor_index`, or rebuild every binding after a removal.
- [editor] editor/blocky_library/voxel_blocky_model_viewer.cpp:291-307, :219 — the rotation animation eases with `slerp(Basis(), 0.25)` once per frame and ignores `delta`, so its speed depends on frame rate. The viewer processes every frame for its whole lifetime, even with no animation running. Scale the factor by `delta`, and turn processing on only while animating. — Nit
- [editor] editor/blocky_library/voxel_blocky_library_editor_plugin.cpp:15-46 — three inspector plugins and the IDs dialog are added on ENTER_TREE and never removed. This is the same lifecycle gap as the other plugins (see "Cross-cutting patterns" in section G). — Nit

### shaders/*

The check: each embedded `.h` was compared with its `dev/` source using text tools only, with the PLACEHOLDER and SNIPPET sections stripped. All ten match, so no shader is stale. The only difference is one extra trailing blank line in `detail_modifier_shader_template.h`. `fast_noise_lite_shader.h` matches its source `dev/fast_noise_lite/fast_noise_lite.gdshaderinc` line for line; that source is a vendored port of upstream FastNoiseLite and was spot-checked, not audited.

- **(#97)** [shaders] shaders/dev/detail_gather_hits.glsl:104-171, detail_generator_template.glsl:33-55, detail_modifier_template.glsl:58-114, detail_normalmap.glsl:81-137 — no shader checks `tile_index` against the tile count. Moderate (Plausible: depends on driver robustness).
  - All four use `local_size_z = 4`, and the C++ side dispatches `ceildiv(tile_data.size(), 4)` groups in Z (engine/detail_rendering/render_detail_texture_gpu_task.cpp:338-343, :379-384 and the others).
  - Whenever the tile count isn't a multiple of 4, up to three extra tile layers of invocations run.
  - In gather_hits they read `u_tile_data.data[tile_index]` past the logical end. Pooled buffers are recycled at a larger capacity with stale contents (engine/gpu/gpu_storage_buffer_pool.cpp:89-114), so they read a stale `tri_count` and a 24-bit `tri_info_begin`. They then index `u_cell_tris`, `u_indices` and `u_vertices` at arbitrary offsets, and write `u_hits` past `tile_count*tile²`.
  - The generator and modifier then read those hits and write `u_out_sd` past its logical size.
  - Without `robustBufferAccess` these are out-of-bounds storage-buffer reads at attacker-independent but arbitrary offsets. Depending on the driver that means garbage or a device-lost.
  - Fix: pass `tile_count` in each Params block and `if (tile_index >= tile_count) return;` (X and Y also lack a `< tile_size_pixels` check, but resolutions are powers of two ≥ 4, so Z is the live case). Or pad `tile_data` with zeroed entries to a multiple of 4, *and* have gather_hits write `w = -1` instead of returning early when `tri_count == 0` (:110-112). Today that early return leaves the hit slot stale, and later passes read it.
- [shaders] shaders/dev/detail_normalmap.glsl:105, :134 — a zero SDF gradient (four equal samples, which is common in flat or clamped regions) makes `normalize(vec3(0))` NaN, then `ivec4(255.0 * NaN)` is undefined. Guard on length, and fall back to `tri_normal`. — Minor
- [shaders] shaders/dev/block_modifier_template.glsl:33-42, detail_modifier_template.glsl:47-56 with util/math/sdf.h:81-92 and modifiers/voxel_modifier_sdf.cpp:15-21 — `smoothness` may be 0 (`max(p, 0)`), and both the GPU and CPU smooth ops divide by it. When `a == b` this gives 0/0 = NaN, which `clamp` doesn't reliably remove (`min(max(NaN, 0), 1)` is NaN on IEEE `min`/`max`), so the voxel is written as NaN. Fall back to plain `min`/`max` when `s <= 0`, or clamp `s` to an epsilon. — Minor
- [shaders] generators/graph/nodes/noise.h:13-15, meshers/transvoxel/voxel_mesher_transvoxel.cpp:4 — the generated `.h` files are *definitions* (`const char *g_x[] = {...}`, mutable and external), not declarations. Minor (size, ODR hazard).
  - noise.h includes `fast_noise_lite_shader.h` at global scope, while shaders.cpp includes it inside `zylann::voxel`. The 2,323-entry pointer array is therefore defined twice, under two different names, and the second copy also brings its own literals unless the linker merges them.
  - A second includer of noise.h, or of transvoxel_minimal_shader.h, would fail to link with a duplicate symbol.
  - Fix: include `shaders.h` (the `extern` declarations) everywhere and keep the definitions in shaders.cpp only. Emit `const char *const` or `inline constexpr`.
- **(#99)** [shaders] shaders/text2cpp.py:174-184 and shaders/dev/main.gd, shaders/dev/text_to_cpp.gd — two generators for the same headers, and neither can regenerate them all. Clean code.
  - The Python one omits `detail_modifier_template.glsl`, so that header can only come from the GDScript tool. (Its source `dev/fast_noise_lite/fast_noise_lite.gdshaderinc` does exist, and the embedded `fast_noise_lite_shader.h` matches it exactly.)
  - The GDScript one splits on `// <PLACEHOLDER_SECTION>`, a tag no source uses (they use `// <PLACEHOLDER>`), so it would emit every template as one unsplit literal with the wrong variable name.
  - Keep one generator and run it from SCons, as Godot does for its own GLSL, so the embedded copies can't drift.
- [shaders] shaders/text2cpp.py:112-124 — the "too long for one literal" test counts source characters, but leaves out the `\n` added per line and the escape characters. MSVC's limit (C2026) applies to the emitted literal, so a file just under 65,536 characters with many lines or quotes still overflows. Count the emitted size. Latent: today only the FastNoiseLite port is that large, and it already uses the array form. — Nit

### doc/tools (Python doc generators)

- **(#99)** [doc] doc/tools/build.py:42 — `args = [str(godot_executable), ' --doctool ', str(godot_repo_root)]` passes `" --doctool "`, with its spaces, as a single argv entry. Godot compares arguments exactly, so the doctool never runs. :45-48 ignore the return code and print output only with `-v`, so `build.py -d` "succeeds" without updating any XML. Pass `'--doctool'` and check `result.returncode`. — Minor (tooling bug)
- [doc] doc/tools/build.py:199-209 — with both `-a` and `-m`, the mkdocs class list (:203) is rebuilt from the Markdown files *before* they're regenerated from XML (:207). A new class is missing from the navigation until the script runs a second time. Swap the two steps. — Nit
- **(#99)** [doc] doc/tools/graph_nodes_doc.py:272-273 — `module_class_names` is used on :272 and only assigned on :273, so running the script raises `NameError`. It does so after it has already rewritten `editor/graph/graph_nodes_doc_data.h` (:268), so `doc/source/graph_nodes.md` is never regenerated, and the two outputs drift apart. Swap the lines. — Minor (tooling bug)
- [doc] doc/tools/graph_nodes_doc.py:205-215, :235 — the C++ literal only escapes `"`. A description containing a backslash produces a different C++ string, and names and categories aren't escaped at all. :268 and :275 open files without `encoding='utf-8'`, so on Windows a non-ASCII description is written in the locale code page. :259-262 are cwd-relative paths. — Nit
- [doc] doc/tools/xml_to_markdown.py:656-657 — in "Method Descriptions", the qualifiers are appended to `signature`, a leftover variable from the summary loop (:554), instead of to `out`. `const`, `virtual` and `vararg` therefore never appear in the per-method headings. 46 class XMLs carry qualifiers. — Nit (doc output)
- [doc] doc/tools/xml_to_markdown.py:341-350 vs :401-473 — `ClassFormatter` defines `make_default_value`, `make_parameter_list` and `make_constants` twice. The first set delegates to module-level functions that don't exist, and Python silently keeps the second set, so the first is dead code that would raise `NameError` if it were ever reached. :685 opens each output in append mode and never closes it; use `with open(..., 'w')`. :117-118 and :234 assume `.text` is never `None` (an empty `<brief_description/>` crashes `textwrap.dedent`). — Clean code
- [doc] doc/tools/bbcode.py:141-160, :114-115 — inside a tag, any character other than a name, space or `]` *raises*, which aborts the whole doc build. So ordinary prose like "[a, b]" or "[x:y]" in a description crashes it. A description ending in `[` raises `IndexError` (`text[pos]` at `len(text)`). Treat a malformed tag as text, the way the `key is None` path already does. — Nit (latent: no current XML trips it)
- [doc] doc/tools/bbcode_to_markdown.py:18, :119-137 — `_extract_member_and_class` raises with `bb_node.name`, but `bb_node` isn't in scope, so the intended error becomes a `NameError`. Only `[i]` is mapped, so `[b]`, `[param x]`, `[kbd]`, `[br]` and `[codeblocks]` would pass through as literal BBCode with a console warning. None appear in today's XML, but `[param]` is standard in Godot 4 docs. markdown.py:12-43 doesn't escape `|` in table cells. — Nit

### CI and project files (.github/workflows, doc/mkdocs.yml, misc/fuzzer_config.txt, project/, shaders/dev/*.gd)

The checks: the mkdocs navigation, `doc/source/api/*.md` and `doc/classes/*.xml` are in sync, with no file missing or extra. Every workflow was read in full, comments included. `misc/voxel.natvis` matches the current `Span` and `SmallVector` fields.

- **(#98)** [ci] .github/workflows/*.yml with common.py:9-10, register_types.cpp:432-439 — no workflow runs the module's own tests. — Moderate (process; known: mono.yml:267 has "TODO Enhancement: Run tests?")
  - The engine builds all pass `tests=no` and leave `voxel_tests` at its default, `False`.
  - extension_ci.yml builds the extension with `voxel_tests=yes` (extension_builds.yml:132) but never launches it.
  - project/tests/runner.gd would call `VoxelEngine.run_tests`, but nothing invokes it. It also never quits, so it couldn't report an exit code.
  - The fuzzer is the only runtime check, and the `tests/` cases are only compile-checked. Some of the test bugs found in this pass (`dst_scale` in test_voxel_instancer.cpp, for example) may only show up once the tests actually run.
  - Fix: add one Linux job that builds an editor with `voxel_tests=yes`, runs `--headless --run_voxel_tests`, and fails on a non-zero exit.
- **(#98)** [ci] misc/fuzzer_config.txt:5-60 — the fuzzer's class list is stale, so the fuzzer never runs most of the newer code. — Minor (process)
  - 22 registered classes are missing. Among them are `VoxelAStarGrid3D`, where this pass found an out-of-bounds write, every `VoxelBlockyAttribute*` and `VoxelBlockyType*` class, `VoxelBlockyFluid`, `VoxelGeneratorMultipassCB`, `VoxelGraphFunction`, `VoxelStreamMemory`, `VoxelTerrainMultiplayerSynchronizer` and `ZN_SpotNoise`.
  - It still lists `VoxelMesherDMC`, which no longer exists.
  - Fix: generate the list from `doc/classes` in CI.
- [ci] .github/workflows/fuzzer.yml:131-138, :227-230 — the Vulkan fuzzer pass probably never uses Vulkan. — Minor (Plausible on what the Vulkan fallback does)
  - The SwiftShader download is gated on `${{ matrix.tests }}`, but this job has no matrix, so the step never runs.
  - "Run fuzzer Vulkan" then points `VK_ICD_FILENAMES` at a JSON file that doesn't exist.
  - The fuzzer also builds Godot 4.2 (:15) with Qarminer 4.1 (:122), while every other workflow targets 4.7. That pin is known (:14 "TODO Poke qarmin"), but it means the sanitizer runs cover an engine several releases older than the supported one.
- [ci] .github/workflows/extension_ci.yml:10, extension_release.yml:11, :21 — two problems with how the extension workflows are wired. — Minor
  - Both call the reusable workflow as `Zylann/godot_voxel/.github/workflows/extension_builds.yml@master`. A PR that edits extension_builds.yml is therefore built with master's copy, not its own. Use `./.github/workflows/extension_builds.yml`.
  - The release builds against `godot-cpp` `master` (extension_release.yml:21, explained in :13-19), while CI pins a commit (extension_ci.yml:15). The released binary is built against a different godot-cpp than the one CI tested.
- [ci] project/addons/zylann.voxel/voxel.gdextension-release:29-30 — the release package ships with no custom class icons. — Minor
  - The `<generated-icons>` block in the release `.gdextension` is empty. The dev file lists 15 icons.
  - misc/generate_gdextension_icons.py:51-54 fills both files, but nothing runs it: not SCons, and not extension_release.yml, which only renames the release file (extension_release.yml:55-58).
  - Fix: run the script in the release workflow, or commit its output.
- [ci] Small workflow notes. — Nit
  - extension_builds.yml:125: the cache key uses `${{matrix.with_tests}}`, which doesn't exist (the input is `inputs.with_tests`). Builds with and without tests share one cache entry.
  - extension_builds.yml:102 uses the 2023.08 buildroot; linux.yml:160 uses 2026.05.
  - extension_strip_checks.yml:51 passes `matrix.target.platform` from a matrix that has no `target`.
  - windows.yml:141 passes `strict_checks=yes` twice.
  - mono.yml:14 builds `4.7-stable` while the other workflows build `4.7.2-stable`.
  - doc/requirements.txt has `mkdocs>=1.1.2` unpinned, so a new MkDocs major can silently change or break the hosted docs.
- [dev] shaders/dev/main.gd and text_to_cpp.gd are covered in the shaders section (their tag names are stale). shaders/dev/dilate/dilate.gd is a manual test scene; nothing found.

Not reviewed as code: `.clang-format`, the `.gitignore`/`.gitattributes` files, `misc/suppressions.supp`, `misc/sources.list`, `doc/source/css/extra.css`, the generated `doc/source/api/*.md`, and the vendored `shaders/dev/fast_noise_lite/fast_noise_lite.gdshaderinc` (byte-compared with its embedded copy, not audited).

---

## Coverage of this review

| Area | Depth |
|---|---|
| Every C++ source and header outside `thirdparty/`: `constants`, `engine`, `storage`, `streams`, `edition`, `modifiers`, `generators`, `meshers`, `terrain`, `util`, `tests`, `editor`, `register_types` | Read in full, line by line (the third pass finished what the first two had sampled) |
| `shaders/` (GLSL sources, their embedded `.h` copies, `text2cpp.py`, the `dev/` GDScript tools) | Read in full. The embedded copies were compared with their sources, and all match |
| Build: `SConstruct`, `SCsub`, `common.py`, `voxel_version.py`, `generate_gdextension_icons.py` | Read in full |
| `doc/tools/*.py`, `doc/mkdocs.yml` | Read in full. The mkdocs nav, `doc/source/api/*.md` and `doc/classes/*.xml` were checked against each other and are in sync |
| `.github/workflows/*.yml`, `misc/fuzzer_config.txt`, `project/` (the `.gdextension` files, test scenes), `misc/voxel.natvis` | Read in full. The natvis matches the current `Span` and `SmallVector` fields |
| `thirdparty/` (FastNoise2, FastNoiseLite, lz4, meshoptimizer, sqlite, and the others) | Not reviewed: vendored upstream code |
| `.clang-format`, `.gitignore`, `.gitattributes`, `misc/suppressions.supp`, `misc/sources.list`, `doc/source/css/extra.css`, the generated `doc/source/api/*.md`, the vendored `fast_noise_lite.gdshaderinc` | Not reviewed as code. The shader include was compared byte for byte with its embedded copy, not audited |

**Not done:** building, running the test suite, profiling, TSan or ASan. Every finding was judged by reading the code. The runtime effects marked Confirmed (code), Plausible or Likely are the ones a build would confirm first. TSan would confirm #11, #24, #34, #60, #74, #75 and #87 directly, and a corrupt-input fuzzer over the stream and resource loaders would exercise #6, #7, #37, #48, #53 and #59.

**Suggested order:**
1. **Crashes and memory corruption reachable from a script, a file or a property.** Each of these is a small, local fix: #43, #53, #57, #59, #61, #63, #65, #68, #79, #86, then #90 and #102. Then the robustness group from the first passes: #20, #5, #6, #7, #37.
2. **Use after free and data loss.** #71 and #80 (dangling pointers on ordinary operations). #47, #51 and #88 (saved data silently lost). #48 and #49 (old or converted worlds unreadable), and the blocky ID map in #70. #46.
3. **The trivial fixes from every pass.** #24 first (a live data race), then #1, #2 (with its test), #3, #4, #11, #17, #18, #26, #27, #28, #29, #30, #34, #36, #42, #45, #52, #56, #62, #69 and #100.
4. **Edits that come out wrong.** #54 (SDF channels other than 16-bit), #55, #58, #67, #38, and the instancer as one change: #25 as a single conversion helper, with a test at mesh block size 32, then #40, #81-#84 and #101.
5. **VoxelLodTerrain state.** #72 (the wait that does not wait), then #73, #74, #75 and #76, and #87 in the shared task tracker.
6. **Concurrency and frame time, behind a measurement.** #8 and #9 together, then #12, #1b, #10, #33, #92 (`std::shared_mutex` is a one-line change worth measuring first) and #41.
7. **Range analysis (#66), and CPU against GPU agreement.** One test that runs each graph node on both paths and compares the results would cover #62, #97 and the CPU/GPU items in the cross-cutting list.
8. **Process.** A CI job that runs the test suite, and a current fuzzer class list (#98). Several findings above, the expression parser crash (#86) among them, sit beside a test that just misses them; the coverage gaps are listed under "tests/util" in the appendix.
9. **The region file redesign (#13 and #14),** as one change with a format version bump, together with #49 and #50.
