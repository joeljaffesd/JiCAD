@echo off
rem Runs on every pixi activation on Windows. wxWidgets' Edge webview backend loads WebView2Loader.dll at
rem runtime; put the copy from the WebView2 SDK (pixi run deps) on PATH next to the conda-forge DLLs.
set "PATH=%PIXI_PROJECT_ROOT%\.deps\webview2\build\native\x64;%PATH%"
