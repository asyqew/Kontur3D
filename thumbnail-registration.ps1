param(
    [ValidateSet('Register', 'Unregister')]
    [string]$Action = 'Register',
    [string]$BuildDirectory = (Join-Path $PSScriptRoot '../build')
)

$ErrorActionPreference = 'Stop'
if (-not [Environment]::Is64BitProcess) { throw 'Use 64-bit PowerShell.' }
$classId = '{B3CE426E-97EF-46C8-A847-F183F2C37162}'
$pathClassId = '{71EF995A-ACE8-4561-B416-CC3E4650F319}'
$handlerId = '{E357FCCD-A995-4576-B01F-234630154E96}'
$extensions = 'obj', 'ply', 'stl', 'fbx', 'glb', 'gltf', 'step', 'stp'
$pathExtensions = 'obj', 'fbx', 'glb', 'gltf'
$classes = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey('Software\Classes')
$effective = [Microsoft.Win32.Registry]::ClassesRoot

function Read-Default($Base, [string]$Path) {
    $key = $Base.OpenSubKey($Path)
    if ($key) {
        try { return $key.GetValue('') } finally { $key.Dispose() }
    }
}

function Register-Handler([string]$TypeKey, [string]$Provider) {
    $target = "$TypeKey\ShellEx\$handlerId"
    $existing = Read-Default $effective $target
    if ($existing -and $existing -notin @($classId, $pathClassId)) {
        Write-Output "Preserved existing thumbnail provider for $TypeKey"
        return
    }
    $key = $classes.CreateSubKey($target)
    try { $key.SetValue('', $Provider) } finally { $key.Dispose() }
    Write-Output "Enabled thumbnail provider for $TypeKey"
}

try {
    if ($Action -eq 'Register') {
        $library = (Resolve-Path -LiteralPath (Join-Path $BuildDirectory 'KonturThumbnail.dll')).Path
        $null = Resolve-Path -LiteralPath (Join-Path $BuildDirectory 'Kontur3D.exe')
        foreach ($provider in $classId, $pathClassId) {
            $key = $classes.CreateSubKey("CLSID\$provider\InProcServer32")
            try {
                $key.SetValue('', $library)
                $key.SetValue('ThreadingModel', 'Apartment')
            } finally { $key.Dispose() }
        }
        # Path-aware initialization passes only the filename to the separate renderer.
        $key = $classes.CreateSubKey("CLSID\$pathClassId")
        try {
            $key.SetValue('DisableProcessIsolation', 1, [Microsoft.Win32.RegistryValueKind]::DWord)
        } finally { $key.Dispose() }
        foreach ($ext in $extensions) {
            $provider = if ($ext -in $pathExtensions) { $pathClassId } else { $classId }
            $progId = "Kontur3D.$ext"
            $viewerType = $effective.OpenSubKey($progId)
            if ($viewerType) {
                $viewerType.Dispose()
                Register-Handler $progId $provider
            }
            $directHandler = Read-Default $effective ".$ext\ShellEx\$handlerId"
            if (-not $directHandler -or $directHandler -in @($classId, $pathClassId)) {
                Register-Handler "SystemFileAssociations\.$ext" $provider
            }
        }
    } else {
        foreach ($ext in $extensions) {
            foreach ($type in "Kontur3D.$ext", "SystemFileAssociations\.$ext") {
                $target = "$type\ShellEx\$handlerId"
                if ((Read-Default $classes $target) -in @($classId, $pathClassId)) {
                    $classes.DeleteSubKey($target, $false)
                }
            }
        }
        foreach ($provider in $classId, $pathClassId) {
            $classes.DeleteSubKey("CLSID\$provider\InProcServer32", $false)
            $classes.DeleteSubKey("CLSID\$provider", $false)
        }
    }
} finally {
    $classes.Dispose()
}

if (-not ('KonturThumbnailShell' -as [type])) {
    Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class KonturThumbnailShell {
    [DllImport("shell32.dll")]
    public static extern void SHChangeNotify(int eventId, uint flags, IntPtr item1, IntPtr item2);
}
'@
}
[KonturThumbnailShell]::SHChangeNotify(0x08000000, 0, [IntPtr]::Zero, [IntPtr]::Zero)
