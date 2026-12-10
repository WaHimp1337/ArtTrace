# Art Trace

Art Trace is a lightweight Windows overlay for tracing reference images while drawing in another application, such as Gartic Phone.

## Features

- Load an image through the file picker or drag and drop.
- Keep the reference image above other windows.
- Adjust opacity and blur independently.
- Flip the reference horizontally or vertically.
- Temporarily hide the image or enable click-through mode with hotkeys.

## Build

Requirements:

- Windows 10 or later
- Visual Studio 2022 with the Desktop development with C++ workload

Open `ArtTrace.sln`, select `Release` and `x64`, then build the solution. The executable is written to `x64\\Release\\ArtTrace.exe`.

## Controls

The controls window exposes image loading, flipping, opacity, and blur. The source also registers global hotkeys for panic-hide, ghost mode, and image flipping; see `ArtTrace.cpp` for the current key bindings.

## Project status

This repository contains the native Win32/GDI+ implementation and Visual Studio project files. Build artifacts and Visual Studio user state are intentionally excluded from version control.
