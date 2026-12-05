# Fetch the Microsoft WebView2 SDK into $PIXI_PROJECT_ROOT\.deps\webview2 (Windows only).
# conda-forge's wxWidgets is built with the Edge (WebView2) backend but ships neither WebView2.h, which
# libs/kiplatform/port/wxmsw/webview.cpp includes, nor WebView2Loader.dll, which wx loads at runtime.
# vcpkg builds get both from its webview2 port; here they come from the pinned, hash-checked NuGet package.
$ErrorActionPreference = 'Stop'

$version = '1.0.2903.40'
$sha256  = 'EF128016DD1E51C59178C827ED5B8AA3322C57AFA8675D930F8109505542AD74'
$dest    = Join-Path $env:PIXI_PROJECT_ROOT '.deps\webview2'

if (Test-Path (Join-Path $dest 'build\native\include\WebView2.h')) {
    Write-Host "WebView2 SDK already at $dest"
    exit 0
}

New-Item -ItemType Directory -Force (Split-Path $dest) | Out-Null
$pkg = Join-Path (Split-Path $dest) "webview2-$version.zip"
Invoke-WebRequest -UseBasicParsing -Uri "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/$version" -OutFile $pkg

$actual = (Get-FileHash -Algorithm SHA256 $pkg).Hash
if ($actual -ne $sha256) {
    Remove-Item $pkg
    throw "WebView2 SDK checksum mismatch: expected $sha256, got $actual"
}

Expand-Archive -Path $pkg -DestinationPath $dest -Force
Remove-Item $pkg
Write-Host "WebView2 SDK $version installed to $dest"
