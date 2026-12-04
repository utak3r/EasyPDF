param(
    [string]$BuildDir = "build-release",
    [string]$DeployDir = "deploy",
    [string]$QtDir = "C:\Users\piotr\devel\Qt\6.12.0\msvc2022_64",
    [string]$CMakeExe = "C:\Users\piotr\devel\CMake\bin\cmake.exe",
    [string]$VcvarsBat = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
)

$ErrorActionPreference = "Stop"

$WorkspaceRoot = Split-Path -Parent $PSScriptRoot
$BuildPath = Join-Path $WorkspaceRoot $BuildDir
$DeployPath = Join-Path $WorkspaceRoot $DeployDir

if (-not (Test-Path $CMakeExe)) {
    throw "CMake not found at '$CMakeExe'."
}
if (-not (Test-Path $VcvarsBat)) {
    throw "Visual Studio vcvars64.bat not found at '$VcvarsBat'."
}
if (-not (Test-Path $QtDir)) {
    throw "Qt6 directory not found at '$QtDir'."
}

Write-Host "==> Configuring and building Release in '$BuildPath'..." -ForegroundColor Cyan
$cmdLine = "`"$VcvarsBat`" && `"$CMakeExe`" -S `"$WorkspaceRoot`" -B `"$BuildPath`" -G Ninja -DCMAKE_BUILD_TYPE=Release `"-DCMAKE_PREFIX_PATH=$QtDir`" && `"$CMakeExe`" --build `"$BuildPath`" --target EasyPDF"
& cmd.exe /c $cmdLine
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

$ExePath = Join-Path $BuildPath "EasyPDF.exe"
if (-not (Test-Path $ExePath)) {
    throw "Expected executable not found at '$ExePath'."
}

Write-Host "==> Preparing clean deploy directory '$DeployPath'..." -ForegroundColor Cyan
if (Test-Path $DeployPath) {
    Remove-Item -Path $DeployPath -Recurse -Force
}
New-Item -ItemType Directory -Path $DeployPath | Out-Null

# Copy executable and all runtime DLLs (Qt6, PDFium, QPDF, MSVC runtime)
Copy-Item -Path $ExePath -Destination $DeployPath
Get-ChildItem -Path $BuildPath -Filter "*.dll" -File | Copy-Item -Destination $DeployPath

# Copy Qt6 plugin directories deployed by windeployqt
$PluginDirs = @("platforms", "styles", "imageformats")
foreach ($dir in $PluginDirs) {
    $srcDir = Join-Path $BuildPath $dir
    if (Test-Path $srcDir) {
        Copy-Item -Path $srcDir -Destination $DeployPath -Recurse
    }
}

$files = Get-ChildItem -Path $DeployPath -Recurse -File
$totalMb = [math]::Round((($files | Measure-Object -Property Length -Sum).Sum / 1MB), 2)
Write-Host "==> Deployed $($files.Count) files ($totalMb MB) to '$DeployPath'." -ForegroundColor Green
