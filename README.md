# Kontur 3D

A lightweight 3D viewer for Windows 10 and 11 (x64). Inspect meshes and CAD assemblies, play character animations, and compare Mixamo clips straight from a ZIP archive.

[**Download for Windows**](https://github.com/asyqew/Kontur3D/releases/download/v1.4.1/Kontur3D-1.4.1-win64-Setup.exe) · [Release notes](https://github.com/asyqew/Kontur3D/releases/latest) · [Download the Orbit sample](docs/Orbit.glb?raw=true)

![Orbit in Kontur 3D with the floor grid and geometry panel visible](docs/viewer.png)

| Format | What you can inspect |
| --- | --- |
| OBJ | Meshes, materials, and textures |
| FBX, GLB, glTF | Textured models, skeletal animation, and animated scene nodes |
| ZIP (Mixamo) | Compatible FBX clips on a shared character |
| PLY, STL | Meshes and PLY point clouds |
| STEP, STP | Assemblies, face boundaries, and dimensions in millimeters |

## Try animation playback

1. Drop an animated FBX, GLB, glTF, or a Mixamo ZIP into the viewer. Playback starts automatically.
2. Drag with the left mouse button to orbit while the animation plays. Pan and zoom work during playback too.
3. Press **Space** to pause, then use **Left** and **Right** to inspect individual frames. If there are multiple clips, pick another one beside the frame counter.

[Playback controls](#animation-playback) · [Opening ZIP packs in File Explorer](#mixamo-zip-packs) · [Mesh and CAD controls](#controls)

## Install or update

1. Download the installer and run it. If you already have Kontur 3D, close it and confirm the update. Setup uses the existing folder and preserves your default apps.
2. To open files by double-clicking, choose Kontur 3D under **Default apps** in Windows Settings for the extensions you want.
3. Launch Kontur 3D from Start and drop a file into the window. Keep linked materials, textures, and buffers in their original locations relative to OBJ and glTF files.

You can also open files using UNC paths, including WSL paths such as `\\wsl.localhost\Ubuntu\home\user\model.ply`.

The viewer and setup use Russian when the Windows display language is Russian and English otherwise. The viewer checks the language each time it starts.

The installer is unsigned. To check the download, run `Get-FileHash .\Kontur3D-1.4.1-win64-Setup.exe` in PowerShell and compare the hash with [SHA256SUMS.txt](https://github.com/asyqew/Kontur3D/releases/download/v1.4.1/SHA256SUMS.txt).

## Controls

| Action | Mouse or keyboard |
| --- | --- |
| Open a file | Ctrl+O |
| Orbit | Left drag |
| Pan | Right drag, middle drag, or Shift + left drag |
| Zoom | Mouse wheel |
| Fit to view | F |
| Toggle the floor grid | G |
| Toggle wireframe | W |
| Switch between textures and object colors | T |
| Copy the full file path | Click the path in the lower left |

Click **Vertices**, **Polygons**, or **Triangles** in the geometry panel to turn on wireframe and select an overlay. **Polygons** shows original face boundaries where available. Press **W** to hide or restore the selected overlay. The panel also shows dimensions in scene units and counts for points and lines when present.

For STEP models, **Faces** shows CAD surface boundaries. Kontur 3D tessellates curved surfaces for display, reads face colors, and reports dimensions in millimeters.

Turn off textures to distinguish objects by color. For single-object models, colors are assigned by material. The viewer uses directional lighting, base colors, vertex colors, and color textures. Normal, metallic, and roughness maps are not rendered.

## Animation playback

The first supported clip loops until you pause it. A standalone motion-only FBX plays as an animated skeleton. Static models keep the full viewport without playback controls.

| Action | Control |
| --- | --- |
| Play or pause | Click the playback icon or press Space |
| Jump to a frame | Click or drag along the timeline |
| Pause and step one frame | Left or Right arrow |

The counter includes both endpoints. A one-second clip sampled at 60 fps has 61 positions from 0 to 1 second. When the file supplies time values instead of a frame rate, the timeline uses 60 samples per second. If the file contains several supported clips, choose one from the list to the right of the frame counter. Switching clips resets the timeline to frame 1 and preserves the play or pause state. Morph targets are not supported.

## Mixamo ZIP packs

Open a ZIP with Ctrl+O or drop it onto Kontur 3D to preview FBX clips on the first character with matching joint names and parents. The clip picker uses the filenames. Only embedded textures are loaded from packs. Kontur 3D reads FBX entries in memory, leaves the ZIP unchanged, and does not register as a ZIP opener.

Double-clicking an FBX inside File Explorer may pass only a temporary file to the viewer. For the standard Windows temporary folder pattern, Kontur 3D checks for the same ZIP name in local Downloads and compares the selected member byte for byte before using the pack. If the match succeeds, the selected clip plays first. Otherwise, the viewer opens the extracted FBX on its own. For archives elsewhere, open the ZIP in the viewer to use the included character.

This feature targets single-character packs with compatible rigs. It does not retarget different skeletons. Encrypted entries are skipped. Limits are 128 FBX files, 64 MiB per file, 128 MiB of uncompressed FBX data, and 10,000 archive entries.

## File Explorer thumbnails

Setup registers thumbnail providers for the current user. Select large icons in File Explorer and make sure thumbnails are enabled.

A separate background process renders previews for all eight model extensions. ZIP archives keep their usual Explorer icons. For OBJ, FBX, GLB, and glTF, linked resources can be read from the model's folder or its subfolders on a local drive. STEP previews show geometry only. Explorer may show a generic icon for files over 48 MB or previews that take longer than 4.5 seconds.

## Build from source

Kontur 3D uses C++20, Win32, OpenGL, and Windows Imaging Component. The STEP module loads on demand. Building an installer requires PowerShell 7, CMake, Ninja, NSIS 3, and MSYS2 UCRT64 with GCC, Assimp 6, Minizip, Open CASCADE 7.9.3, and oneTBB.

Install compatible packages in an MSYS2 UCRT64 shell.

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,assimp,minizip,opencascade,tbb}
```

Extract the [OCCT 7.9.3 sources](https://github.com/asyqew/Kontur3D/releases/download/v1.1.0/OCCT-7.9.3.tar.gz). The headers, libraries, and sources must match. This release uses MSYS2 package version `7.9.3-3`. In PowerShell, point `-OcctSource` to the directory containing `src/TKService`.

```powershell
./build.ps1 -Occt C:/msys64/ucrt64 -OcctSource C:/dev/OCCT-7_9_3
```

The installer is written to `dist`. Use `-StageOnly` to skip packaging. For development, configure CMake with `KONTUR_OCCT_ROOT` and place OCCT dependencies next to `step/KonturStep.dll`. The release script rebuilds TKService without optional multimedia libraries.

To test a viewer language in the current PowerShell session, set `$env:KONTUR3D_LANG` to `en` or `ru` before launch. Remove the variable to restore automatic detection.

See [third-party notices](docs/NOTICE.txt). License texts are included in the installed application's `licenses` directory.
