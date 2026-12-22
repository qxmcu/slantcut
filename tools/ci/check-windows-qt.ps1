# Confirms that the installed Qt is the expected version, built for x64 with MSVC 2022.
param([string]$Version)
$ErrorActionPreference = "Stop"

$qt = "$env:USERPROFILE\Qt\$Version\msvc2022_64"
$found = & "$qt\bin\qmake.exe" -query QT_VERSION
$spec = & "$qt\bin\qmake.exe" -query QMAKE_XSPEC
$config = Get-Content "$qt\mkspecs\qconfig.pri" -Raw
function Get-Setting([string]$Name) {
    if ($config -notmatch "(?m)^\s*$Name\s*=\s*(\S+)") { throw "$Name is missing from qconfig.pri" }
    $Matches[1]
}
$processor = Get-Setting "QT_ARCH"
$compiler = [version]"$(Get-Setting 'QT_MSVC_MAJOR_VERSION').$(Get-Setting 'QT_MSVC_MINOR_VERSION')"
Write-Output "Qt $found, $spec, $processor, MSVC $compiler, in $qt"

if ($found -ne $Version) { throw "Expected Qt $Version" }
if ($spec -ne "win32-msvc" -or $processor -ne "x86_64") { throw "Expected the x64 MSVC build" }
# Visual Studio 2022 is compiler 19.30 to 19.49.
if ($compiler -lt [version]"19.30" -or $compiler -ge [version]"19.50") { throw "Expected MSVC 2022" }
