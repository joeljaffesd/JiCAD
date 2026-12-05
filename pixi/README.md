# Building KiCad with Pixi (macOS arm64, Windows x64)

A project-local, hash-locked development environment using [Pixi](https://pixi.sh) and conda-forge.
Nothing is installed system-wide: packages go to `.pixi/`, the two dependencies conda-forge cannot
supply go to `.deps/`, and the build goes to `build/`. Remove the three folders to undo everything.

```
pixi install          # conda-forge deps into .pixi/ (pinned by pixi.lock)
pixi run deps         # build KiCad's patched wxWidgets 3.2 and ngspice into .deps/  (one time, ~30 min)
pixi run configure    # cmake -G Ninja into build/  (KICAD_BUILD_TYPE=Release|Debug|RelWithDebInfo, default RelWithDebInfo)
pixi run build        # ninja
pixi run install      # KiCad.app into build/install/
pixi run app          # launch it
```

Extra CMake flags can be appended: `pixi run configure -- -DKICAD_USE_OCC=OFF`.

## What comes from where

| Source | Packages |
|---|---|
| conda-forge (pinned in `pixi.lock`) | the clang/clang++ toolchain and libc++, cmake 3.31, ninja, ccache, swig, bison, flex, autotools, gettext, python 3.13, boost, cairo, pixman, glew, glm, harfbuzz, freetype, fontconfig, occt 7.9, protobuf, nng, libgit2, zstd, zlib, curl, llvm-openmp, unixodbc, libjpeg-turbo, libpng, expat |
| built from source by `pixi run deps` | **wxWidgets** from KiCad's fork (`gitlab.com/kicad/code/wxWidgets`, branch `kicad/macos-wx-3.2`, with the configure line kicad-mac-builder uses) and **ngspice 45.2** (`--with-ngshared`), because conda-forge has only unpatched wx 3.3 and no Apple Silicon ngspice |
| the system | only the macOS SDK from Xcode or the command line tools (Cocoa, OpenGL, ... frameworks); `pixi/activate.sh` exports `SDKROOT` |

`MACOSX_DEPLOYMENT_TARGET` is set to 12.0 by the environment activation; conda-forge osx-arm64 packages target 11.0, so they are compatible.

## Why the conda-forge compilers
conda-forge libraries link conda-forge's libc++. Building KiCad with Apple clang links Apple's libc++ into some
binaries, and two C++ runtimes in one process abort at runtime. Using the conda-forge toolchain for KiCad and for
the wxWidgets build keeps everything on one libc++. `configure.sh` also passes `-D_LIBCPP_DISABLE_AVAILABILITY`,
conda-forge's documented remedy for newer libc++ marking `<chrono>` time zone support as macOS 15.4+.

## Notes
- `pixi run install` stages a self-contained `KiCad.app` in `build/install/` (nothing is installed system-wide); it relies
  on `KICAD_APPLE_RUNTIME_DEP_DIRS` so the @rpath-named conda-forge dylibs are copied into the bundle.
- `pixi run app` stages the bundle first (the build-tree bundle has no icons/resources, only `build/install/` is runnable) and
  runs the binary directly instead of `open`. `pixi run install` also unregisters the dev bundles from LaunchServices, because
  macOS registers every .app it sees and the dev build shares KiCad's bundle id
  under KiCad's bundle id (which could make Finder open projects with the dev build).
- wxPython scripting is off (`KICAD_SCRIPTING_WXPYTHON=OFF`), as are i18n, QA tests and Sentry, to keep the first build small. Turn them on via extra flags.
- The `git describe` warnings during configure are harmless on a shallow or fork checkout.
- `osx-arm64` and `win-64` are declared in `pixi.toml`. Adding `linux-64` should be a matter of listing the platform and letting conda-forge supply wx/ngspice there directly, as on Windows.

## Windows

Requires Visual Studio 2022 (any edition, or the Build Tools) with the *Desktop development with C++* workload;
`vs2022_win-64` activates its MSVC inside the pixi environment. Run the commands from any shell (PowerShell, cmd, Git Bash):

```
pixi install          # conda-forge deps, including wxWidgets 3.3 and ngspice
pixi run deps         # fetch the WebView2 SDK into .deps\webview2\ (one time, a few MB, hash-checked)
pixi run configure    # pixi/configure.ps1: cmake -G Ninja with MSVC into build\
pixi run build
pixi run install      # build\install\
pixi run app          # launch build\install\bin\kicad.exe
```

- Nothing has to be built from source: conda-forge's win-64 wxWidgets 3.3 is an MSVC DLL build, matching the
  wxWidgets 3.3 that upstream KiCad's own Windows (vcpkg) builds use, and `ngspice-lib` provides `ngspice.dll`.
- `pixi run deps` only downloads the Microsoft WebView2 SDK NuGet package (pinned version and SHA-256 in
  `pixi/fetch_webview2.ps1`). conda-forge's wx uses the Edge webview backend but ships neither `WebView2.h`, which
  `libs/kiplatform` needs at compile time, nor `WebView2Loader.dll`, which wx loads at runtime; `pixi/activate.bat`
  puts the SDK's loader DLL on `PATH`.
- protobuf is pinned to 5.29 on Windows. From 6.30 on, the type of protobuf's exported `fixed_address_empty_string`
  depends on whether `std::string` is constexpr, which under MSVC depends on the C++ standard; conda-forge builds
  protobuf as C++17 and KiCad builds as C++20, so `kiapi.dll` fails to link against newer versions.
- The installed tree is not self-contained: the conda-forge DLLs stay in `.pixi\envs\default\Library\bin`, which is on
  `PATH` inside the pixi environment. Launch with `pixi run app` (or from `pixi shell`).
- ccache is macOS-only here; MSVC's default `/Zi` debug info doesn't cache.
- The checkout path may contain spaces. Pixi's task shell splits unquoted variables, so keep `"$KICAD_BUILD_DIR"`
  quoted in `pixi.toml` tasks. pkg-config is disabled on Windows (`PKG_CONFIG_EXECUTABLE=pkg-config-disabled` in
  `pixi/configure.ps1`): conda's `.pc` files hold the prefix unquoted, so pkg-config splits it at the spaces, and
  the find modules locate everything through `CMAKE_PREFIX_PATH` anyway. After moving the checkout, delete `build\`
  and rerun `pixi run configure`: a CMake build tree can't be relocated.
