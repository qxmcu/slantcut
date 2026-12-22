# Starts the packaged app without Qt on PATH and checks that its window appears.
param([string]$App, [string]$Screenshot)
$ErrorActionPreference = "Stop"

$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
$process = Start-Process -FilePath (Resolve-Path $App) -PassThru
try {
    for ($i = 0; $i -lt 100 -and $process.MainWindowTitle -ne "Slantcut"; $i++) {
        if ($process.HasExited) { throw "The app closed by itself with code $($process.ExitCode)" }
        Start-Sleep -Milliseconds 200
        $process.Refresh()
    }
    if ($process.MainWindowTitle -ne "Slantcut") { throw "The window did not open" }
    Start-Sleep -Seconds 1

    # The app is in "bin", next to the "plugins" folder.
    $folder = Split-Path (Split-Path (Resolve-Path $App))
    $outside = $process.Modules | Where-Object {
        $_.FileName -notlike "$folder\*" -and $_.FileName -notlike "$env:SystemRoot\*" }
    if ($outside) { throw "Files loaded from outside the app: $($outside.FileName -join ', ')" }
    $runtime = $process.Modules | Where-Object { $_.ModuleName -like "vcruntime140*" }
    if (-not $runtime -or -not ($process.Modules | Where-Object { $_.ModuleName -eq "Qt6Core.dll" })) {
        throw "Could not see which files the app loaded"
    }
    if ($runtime | Where-Object { $_.FileName -notlike "$folder\*" }) {
        throw "The Microsoft runtime came from the system, not from the app"
    }
    Write-Output "Window open: $($process.MainWindowTitle)"
    Write-Output "Qt and the Microsoft runtime were loaded from the app folder"

    Add-Type -AssemblyName System.Windows.Forms, System.Drawing
    $area = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $image = New-Object System.Drawing.Bitmap $area.Width, $area.Height
    [System.Drawing.Graphics]::FromImage($image).CopyFromScreen($area.Location, [System.Drawing.Point]::Empty, $area.Size)
    $image.Save((Join-Path (Get-Location) $Screenshot))
} finally {
    if (-not $process.HasExited) { $process.Kill() }
}
