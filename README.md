# ToastMessage

[![build](https://github.com/Electrocharge/Toast-message/actions/workflows/build.yml/badge.svg)](https://github.com/Electrocharge/Toast-message/actions/workflows/build.yml)

A LeviLauncher native mod for Minecraft Bedrock on Android that shows a brief
**Hello World** toast once the game comes up.

## How it works

1. `PLGetModRegistration` hands the preloader a lifecycle table (load/enable/
   disable/unload), built without linking the SDK so the `.so` has no hard
   dependency on preloader internals.
2. `load()` starts an installer thread that detours two exported JNI entry points in
   `libminecraftpe.so` — `nativeResize` and `nativeWaitCrashManagementSetupComplete` —
   retrying for up to 60 s, since the mod can load before the game library is mapped.
   Two targets mean capture still happens if one is absent or unreached.
3. `src/detour.S` is a signature-agnostic AArch64 shim: it saves `x0-x8`, `q0-q7`
   and `LR`, calls the capture hook with `x0/x1` untouched (`JNIEnv*`, `jobject`),
   restores the frame and branches to the hook trampoline. Because no prototype is
   assumed, a wrong guess about the JNI method's C signature cannot corrupt arguments.
4. The capture hook checks the `jobject` with `IsInstanceOf(..., android/content/Context)`
   and keeps a global ref. That object is the Activity. The first callback to carry a
   `Context` wins; later calls are cheap no-ops.
5. A worker thread attaches, calls `Looper.prepare()`, builds
   `Toast.makeText(activity, "Hello World", LENGTH_SHORT)` and shows it, then runs
   `Looper.loop()` so the Toast's handler is serviced.
6. `enable()` also registers a **Testing** module through `pl::modmenu` (the same
   API BedrockTools uses). Enabling the module, or pressing its *Show test toast*
   button, fires the same toast on demand so the startup toast is not the only
   signal.

Failure is contained: if the preloader hook symbol, the target symbol, or a
`Context` instance is unavailable, the mod logs and does nothing rather than
crashing the game.

## Build

Requires the Android NDK. Without preloader headers the mod builds without the
Testing module:

```sh
NDK=/path/to/android-ndk ./build.sh
```

For the Testing module, point `MODMENU_INCLUDE` at a preloader-android checkout's
`include/` (CI pins `cc08b40a31471d3e2dedb267f5f17b28da2b0604`):

```sh
NDK=/path/to/android-ndk \
MODMENU_INCLUDE=/path/to/preloader-android/include ./build.sh
```

That build links `libc++_shared` to match the preloader, since `std::string` and
`std::function` cross the DSO boundary.

or with CMake and the NDK toolchain file:

```sh
cmake -B build -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
      -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24
cmake --build build
```

## CI

`.github/workflows/build.yml` builds on every push to `main`, every pull request and
on demand, then runs the export/dependency checks and uploads
`toast-message-arm64-v8a` (the `.levipack` and `.so`). Pushing a `v*` tag also
publishes those files as release assets.

## Install

A prebuilt package is committed under `dist/` (`toast_message-1.1.0-arm64-v8a.levipack`)
(arm64-v8a, NDK r27c). Import it into LeviLauncher (Mods → Add mod), or place the
`toastmessage/` folder from the archive into the launcher's native mod directory.
`dist/libToastMessage.so` is the same library if you prefer to assemble the folder
by hand. Logcat tag: `ToastMessage`.

## Notes and limits

- The trigger is the game surface being created/sized, so the toast appears as the
  game comes up rather than on world load.
- Trigger and hook depend on `pl::memory::hook` being exported by the preloader and
  on at least one of the JNI symbol names above existing in the target build. The
  hook symbol is a weak import, so a preloader without it leaves the mod inert
  rather than stopping it from loading.
- `ToastModContext` mirrors preloader 0.2.2: `ModContext` begins with the `JavaVM*`.
  Rebuild against newer headers if that layout ever changes.
- Not yet exercised on a device; the log tag reports each failure stage. The build is
  statically verified only: exports, weak imports, 16 KB page alignment, dependency
  list and detour frame balance.
- The Testing module passes a `pl::modmenu::ModuleInfo` built from pinned preloader
  headers. If the launcher's bundled preloader changes that struct, opening the menu
  can misbehave; the mod still loads because both preloader symbols are weak.
- Menu builds need `libc++_shared.so` in the game process, which the preloader
  provides; a plain build without the Testing module keeps libc++ static.
