# Configure KiCad on Windows against the pixi environment: MSVC (activated by vs2022_win-64) and the
# conda-forge win-64 packages, which keep their headers, import libraries and DLLs under $CONDA_PREFIX\Library.
# Extra CMake flags are passed through: pixi run configure -- -DKICAD_USE_OCC=OFF
$ErrorActionPreference = 'Stop'

$root  = $env:PIXI_PROJECT_ROOT
$build = Join-Path $root 'build'
$lib   = Join-Path $env:CONDA_PREFIX 'Library'
$webview2 = Join-Path $root '.deps\webview2\build\native\include'
if (-not (Test-Path (Join-Path $webview2 'WebView2.h'))) {
    throw "WebView2 SDK not found at $webview2; run 'pixi run deps' first"
}
$buildType = if ($env:KICAD_BUILD_TYPE) { $env:KICAD_BUILD_TYPE } else { 'RelWithDebInfo' }

# CMake wants forward slashes in cache paths
function ConvertTo-CMakePath([string] $p) { $p -replace '\\', '/' }

$cmakeArgs = @(
    '-S', (ConvertTo-CMakePath $root), '-B', (ConvertTo-CMakePath $build), '-G', 'Ninja',
    "-DCMAKE_BUILD_TYPE=$buildType",
    '-DCMAKE_C_COMPILER=cl', '-DCMAKE_CXX_COMPILER=cl',
    "-DCMAKE_PREFIX_PATH=$(ConvertTo-CMakePath $lib)",
    "-DCMAKE_INSTALL_PREFIX=$(ConvertTo-CMakePath (Join-Path $build 'install'))",
    # conda-forge's wxWidgets is an MSVC DLL build in the standard Library\lib\vc_x64_dll layout
    "-DwxWidgets_ROOT_DIR=$(ConvertTo-CMakePath $lib)",
    "-DwxWidgets_LIB_DIR=$(ConvertTo-CMakePath (Join-Path $lib 'lib\vc_x64_dll'))",
    # WebView2.h for libs/kiplatform; a standard include dir keeps CMake's default MSVC flags intact
    "-DCMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES=$(ConvertTo-CMakePath $webview2)",
    "-DNGSPICE_INCLUDE_DIR=$(ConvertTo-CMakePath (Join-Path $lib 'include'))",
    "-DNGSPICE_LIBRARY=$(ConvertTo-CMakePath (Join-Path $lib 'lib\ngspice.lib'))",
    "-DOCC_INCLUDE_DIR=$(ConvertTo-CMakePath (Join-Path $lib 'include\opencascade'))",
    "-DOCC_LIBRARY_DIR=$(ConvertTo-CMakePath (Join-Path $lib 'lib'))",
    "-DPython3_EXECUTABLE=$(ConvertTo-CMakePath (Join-Path $env:CONDA_PREFIX 'python.exe'))",
    "-DPYTHON_EXECUTABLE=$(ConvertTo-CMakePath (Join-Path $env:CONDA_PREFIX 'python.exe'))",
    # Keep pkg-config out of the Windows build, as upstream's vcpkg builds do. conda's .pc files hold the prefix
    # unquoted, so with a space in the checkout path pkg-config splits it and CMake feeds the fragments (e.g. curl's
    # CFLAGS_OTHER) to cl as source files. Every find module falls back to CMAKE_PREFIX_PATH. A name that doesn't
    # exist fails FindPkgConfig's --version probe, which leaves pkg_check_modules defined but finding nothing.
    '-DPKG_CONFIG_EXECUTABLE=pkg-config-disabled',
    '-DKICAD_SCRIPTING_WXPYTHON=OFF', '-DKICAD_BUILD_I18N=OFF', '-DKICAD_BUILD_QA_TESTS=OFF', '-DKICAD_USE_SENTRY=OFF'
) + $args

& cmake @cmakeArgs
exit $LASTEXITCODE
