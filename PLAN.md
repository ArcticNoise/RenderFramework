# Plan

One task at a time. Each task starts with a failing test, then the minimum code, then a refactor. A task is done only when its check passes. Do not start the next task in the same change.

The design in `docs/design.md` wins. If a task needs a different shape, change the design first.

## 1. Foundation

CMake static libraries `Rendering.Core`, `Rendering.ECS`, and `Rendering.Backend.OpenGL`. Public skeleton under `include/rf/`. One GoogleTest per library. Style files, the pre-commit hook, the agent rules, this plan, and `docs/design.md`.

Check: Debug and Release, gcc and clang, warning-clean, with `-Wall -Wextra -Wpedantic -Werror`. MSVC flags `/W4 /WX /permissive-` are set for a Windows build. `ctest` is green. `clang-format --dry-run --Werror` and `tools/check_style.py` are clean. `tools/install_hooks.sh` installs `tools/githooks/pre-commit`, which checks staged C++ and then builds `rf_tests`.

## 2. Status and handles

Add `EStatus` and the four handle types from the design.

Check: generation 0 compares unequal to every issued handle. A destroyed handle returns `StaleHandle` from a small CPU-side slot table used as the test double. `operator<` orders by index then generation. 0, 1, and many live handles.

## 3. Materials and sprites

Add `MaterialDesc`, `SpriteInstance`, and caller-owned `RenderScene` storage.

Check: a material with an empty normal handle is `InvalidArgument`. Capacity 0 rejects the first sprite with `OutOfCapacity`. Counts 1 and many fill the arrays the caller provided. No heap allocation inside the fill.

## 4. Camera matrices

Add `Camera` and `camera_matrices`.

Check: center `(0, 0)`, `half_extent_y == 1`, `aspect == 1` matches the hand-computed orthographic bits exactly. `aspect == 0` and a zero viewport are `InvalidArgument`. The function is called twice and the bits match.

## 5. Sort keys

Add the sprite key and the draw `SortKey` pack and unpack.

Check: two sprites that share a layer and a material still order by entity index, then generation. The draw key's low 16 bits differ for two batches. A key round-trips through the documented bit fields. `operator<` is a member.

## 6. Single-thread command build

Add `build_commands` for `thread_count == 1`.

Check: an empty scene has a stable `command_hash` and no draws. One sprite produces one draw. Many sprites that share a material produce one draw. Two materials produce two draws, ordered by material index. A non-finite sprite float is `InvalidArgument`. `-0` and `+0` produce the same hash. A stale material handle is `StaleHandle`. Filling past `draw_capacity` is `OutOfCapacity`.

## 7. One thread versus N threads

This is the determinism gate. Write `CommandBuild.one_thread_matches_n_threads` before the parallel code. The first run fails if the parallel path is missing, or fails `ranges_used` if the build ignores `thread_count`.

Check: the same scene at `thread_count` 1 and at 8 yields equal command bytes and equal `command_hash`. A second pair of builds in the same process, after other allocations, still matches. `BuildStats::ranges_used` is 1 and 8. Sprite count in the test is greater than 8. No `unordered_*` container is used. The hash function runs on the calling thread only.

## 8. Frame ring

Add the CPU-side frame slot table.

Check: epoch 0 and epoch 1 select different slots when `frames_in_flight` is 2. Epoch 2 reuses slot 0 only after the test marks epoch 0's fence complete. A destroy recorded during epoch 0 is still live during epoch 0 and free at epoch 2. `frames_in_flight` of 0 and of 5 are `InvalidArgument`.

## 9. ECS components and extraction

Add `SpriteRenderer`, singleton `SceneBinding`, `ExtractSprites`, and `extract`. Register with `register_component`, `register_system`, `build`, then `update(dt)`. The system is `EPhase::Late`, with `Reads<SpriteRenderer, SceneBinding>` (a `singleton<T>()` read must be declared), empty `Writes<>`, and empty `DependsOn<>`.

Check: an empty world yields an empty scene and the empty-scene hash from task 6. One entity and many entities match a scene built by hand, including `command_hash`. A missing singleton leaves the scene empty. `extract(world, scene)` still fills the scene it is given. A destroyed entity does not appear. An index reused with a new generation contributes the new generation. A `DependsOn<>` cycle returns `ecs::EStatus::CycleDetected` and `last_error()` is the path. `state_hash()` matches across thread counts for the same world. `command_hash` is not that value. Components `static_assert` trivial copy and trivial destruction.

## 10. Platform types and a Linux window

Add `Window`, `Event`, and `GlContext` with the X11 implementation. No drawing yet.

Check: under `DISPLAY` or Xvfb, a hidden window opens, `poll` returns a resize or an empty list with `Ok`, and `destroy` is `Ok`. The public headers do not include `X11/` or `GL/`. `check_style.py` still passes. Win32 sources compile only as a syntax check when cross-compiling is unavailable; they are reviewed for `/W4 /WX /permissive-` on a Windows machine before merge of that task.

## 11. GL 4.1 context

Add context creation. Linux uses a GLX pbuffer when `offscreen` is set.

Check: `LIBGL_ALWAYS_SOFTWARE=1`, pbuffer 64x64, `make_current` returns `Ok`, `glGetString(GL_VERSION)` reports a core profile of at least 4.1, and `GL_RENDERER` contains `llvmpipe` on this VM. With `DISPLAY` unset and no Xvfb, create returns `BackendFailure` rather than crashing.

## 12. GL loader

Add `tools/gen_gl_loader.py`, the lock file, and the committed generated sources.

Check: the script, run twice, is deterministic. A known 4.1 entry point (`glCreateShader`) resolves after `make_current`. A 4.3-only name is not in the generated header. The build does not invoke the script.

## 13. Device wrappers

Implement `GlDevice` for textures, buffers, and pipelines.

Check: create, upload, destroy, and a second destroy of the same handle is `StaleHandle`. A zero-size texture is `InvalidArgument`. `glGetError` is clean after each `Ok`.

## 14. Clear golden

Submit a stream that only clears.

Check: `glReadPixels` matches the clear color exactly, on llvmpipe and on any other renderer.

## 15. One shaded sprite

Builtin forward shader, one directional light, one sprite with a constant albedo and a constant normal.

Check: under llvmpipe, the center pixel is within 1 level of the committed golden. A normal of `(0, 0, 1)` and a normal that faces the light differ in the expected direction. When `GL_RENDERER` is not llvmpipe, the golden comparison is skipped after the clear check.

## 16. Tile culling

Build per-tile point-light lists on the calling thread.

Check: 0, 1, and many lights. A light on a tile boundary follows the documented overlap test. Overflow keeps the 16 brightest and the lower `tie`. `clipped_lights` matches. Two builds hash equal. This stays single-threaded in v1, covered by the same `command_hash`.

## 17. Instanced submit

Submit a real batched stream.

Check: the GL draw count equals `draw_count`. Two materials produce two instanced draws. The llvmpipe image for a fixed eight-sprite scene matches its golden within tolerance. `command_hash` is unchanged by `submit`.

## 18. Performance harness

A separate binary, not a GoogleTest, times `build_commands` from the outside.

Check: the 100000-sprite scene from the design prints the median milliseconds and the hash. The hash equals the 1-thread hash. The run does not assert the 2 ms budget on a software-only VM. It records the host so a later desktop run can be compared.

## 19. CPU performance to budget

Profile `extract` and `build_commands` with the task 18 harness on its 100000-sprite scene, then remove the work that profile names. Command bytes stay the same at 1 thread and at N threads.

`extract` leaves an identity-ordered prefix in place and stable-sorts only a prefix that is not ordered. `build_commands` packs each sprite key once. It counting-sorts keys when they share a pass, a layer, and a pipeline, `lo` is already ordered, and the material index is below 256. Every other scene uses `std::stable_sort`. Instances are evaluated once, after that order, into scratch kept on the calling thread, then copied into the stream. `thread_count == 1` does the fill on the caller. A greater count fills sorted spans on `ranges_used` workers.

Check: `perf/rf_perf` prints one `command_hash` for 1 thread and for N threads, and that hash matches the harness scene from task 18. The 1-vs-N command tests stay green. The run does not assert the 2 ms budget. The pull request records the medians.

## 20. CPU performance, second pass

Cut the serial material gather and the instance copy on the task 18 scene. Command bytes and `command_hash` stay the same at 1 thread and at N threads.

When every rotation is zero, keys share a pass, a layer, and a pipeline, `lo` is already ordered, and every material index is below 256, workers count materials and write `out.instances` from a deterministic prefix. `rotation == 0` uses `cos = 1` and `sin = 0`. Every other scene still counting-sorts or stable-sorts into scratch and copies.

Check: `perf/rf_perf` prints one hash for 1 thread and for N, the task 18 hash. An axis-aligned scene matches at 1 thread and at N, including a gap in the material bins and a non-finite product that leaves the stream unchanged. The run does not assert the 2 ms budget. The pull request records the medians.

## 21. Realistic scene and the general path

The task 18 scene is one pass, one layer, one pipeline, rotation 0, and already in entity order. `rf_perf` also builds a fixed realistic scene: 32 materials, opaque and alpha, 8 layers, about half the sprites rotated, creation order shuffled, and the same lights. The default run reports both. Smoke runs both at a small count.

Profile `build_commands` on that scene. A faster general order stays only when its bytes match a stable sort at 1 thread and at N. The task 18 hash stays `8eee16baebc1bc4d`.

Check: both scenes print one hash at thread counts 1, 4, and 8. The 1-vs-N command tests stay green. The run does not assert the 2 ms budget. The pull request records both medians.

## 22. SoA sprite columns

The scene stores six caller-owned columns instead of an array of `SpriteInstance`. `fill_sprites` and `extract` write them. `angle` keeps the rotation bits. `cos_angle` and `sin_angle` are the pair the matrix multiplies, so `build_commands` does not call sine or cosine. Extract may fill those columns on more than one worker. The bytes match a serial fill, then the same entity order as before. Command bytes stay the task 18 hash and the task 21 realistic hash at 1 thread and at N.

Check: `perf/rf_perf` prints `8eee16baebc1bc4d` for the task 18 scene and `016df468a5e17436` for the realistic scene, at thread counts 1, 4, and 8. The realistic value is the `deterministic_sincos` pair. The 1-vs-N command tests stay green. The run does not assert the 2 ms budget. The pull request records both medians.
