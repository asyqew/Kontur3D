param(
    [Parameter(Mandatory)][string]$Occt,
    [Parameter(Mandatory)][string]$OcctSource,
    [switch]$StageOnly,
    [string]$Msys = 'C:\msys64\ucrt64',
    [string]$Nsis = "${env:ProgramFiles(x86)}\NSIS\makensis.exe",
    [string]$Destination = (Join-Path $PWD 'dist'),
    [string]$BuildDirectory = (Join-Path $env:TEMP ('k3d-' + [guid]::NewGuid().ToString('N').Substring(0, 8)))
)

$ErrorActionPreference = 'Stop'
$env:Path = "$(Join-Path $Msys 'bin');$env:Path"
$build = New-Item -ItemType Directory -Force $BuildDirectory
$out = New-Item -ItemType Directory -Force $Destination

$Occt = (Resolve-Path $Occt).Path
$OcctSource = (Resolve-Path $OcctSource).Path
cmake "-DKONTUR_OCCT_ROOT=$Occt" "-DKONTUR_OCCT_SOURCE=$OcctSource" -S $PSScriptRoot -B $build.FullName -G Ninja "-DCMAKE_PREFIX_PATH=$Msys" "-DCMAKE_CXX_COMPILER=$(Join-Path $Msys 'bin/g++.exe')" -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
cmake --build $build.FullName -j 8
if ($LASTEXITCODE -ne 0) { throw 'Compilation failed.' }

if (Test-Path "$build/payload") { throw 'Use an empty build directory.' }
$payload = New-Item -ItemType Directory -Force (Join-Path $build.FullName 'payload')
$licenses = New-Item -ItemType Directory -Force (Join-Path $payload.FullName 'licenses')
Copy-Item -LiteralPath (Join-Path $build.FullName 'Kontur3D.exe') -Destination $payload.FullName
foreach ($dll in @('libassimp-6', 'libminizip-1', 'libbz2-1', 'zlib1')) {
    Copy-Item -LiteralPath (Join-Path $Msys "bin/$dll.dll") -Destination $payload.FullName
}
$licenseFiles = @{
    'Assimp.txt' = 'assimp/LICENSE'
    'GCC-COPYING3.txt' = 'gcc-libs/COPYING3'
    'GCC-COPYING.RUNTIME.txt' = 'gcc-libs/COPYING.RUNTIME'
    'GCC-COPYING.LIB.txt' = 'gcc-libs/COPYING.LIB'
    'Winpthreads.txt' = 'libwinpthread/COPYING'
    'Minizip.txt' = 'minizip/LICENSE'
    'Bzip2.txt' = 'bzip2/LICENSE'
    'Zlib.txt' = 'zlib/LICENSE'
}
foreach ($file in $licenseFiles.GetEnumerator()) {
    Copy-Item -LiteralPath (Join-Path $Msys "share/licenses/$($file.Value)") -Destination (Join-Path $licenses.FullName $file.Key)
}

foreach ($name in 'libgcc_s_seh-1', 'libstdc++-6', 'libwinpthread-1') {
    Copy-Item "$Occt/bin/$name.dll" $payload.FullName
}
$step = New-Item -ItemType Directory "$payload/step"
foreach ($name in 'TKBO TKBRep TKCAF TKCDF TKDE TKDESTEP TKG2d TKG3d TKGeomAlgo TKGeomBase TKHLR TKLCAF TKMath TKMesh TKPrim TKShHealing TKTopAlgo TKV3d TKVCAF TKXCAF TKXSBase TKernel tbb12'.Split(' ')) {
    Copy-Item "$Occt/bin/lib$name.dll" $step.FullName
}
Copy-Item "$build/step/KonturStep.dll","$build/libTKService.dll" $step.FullName
Copy-Item "$build/KonturThumbnail.dll" "$payload/KonturThumbnail-1.1.0.dll"
Copy-Item "$Occt/share/licenses/opencascade/*.txt","$PSScriptRoot/docs/oneTBB.txt","$PSScriptRoot/docs/NOTICE.txt" $licenses.FullName
$commands = Get-ChildItem $payload -Recurse -File | ForEach-Object {
    'Delete "$INSTDIR\' + $_.FullName.Substring($payload.FullName.Length + 1) + '"'
}
$commands | Set-Content "$build/remove.nsh" -Encoding UTF8
if ($StageOnly) { return }

Push-Location $PSScriptRoot
try {
    $installer = Join-Path $build.FullName 'Kontur3D-1.1.0-win64-Setup.exe'
    & $Nsis /INPUTCHARSET UTF8 "/DOUTPUT=$installer" "/DPAYLOAD=$($payload.FullName)" installer.nsi
    if ($LASTEXITCODE -ne 0) { throw 'NSIS packaging failed.' }
    Copy-Item -LiteralPath $installer -Destination $out.FullName
} finally {
    Pop-Location
}

Write-Output ("Application files: " + $payload.FullName)
