---
name: build-platform
description: Build, cook and package Skid Patrol 2219 for a target (Windows, Linux / Steam Deck, macOS) with RunUAT BuildCookRun, and report where the package landed. Explains what the web demo needs.
argument-hint: <Win64|Linux|Mac> [Development|Shipping]
allowed-tools: Read, Bash(pwsh -NoProfile -File scripts/unreal/*), PowerShell(pwsh -NoProfile -File scripts/unreal/*)
---
# Build a platform

Run `pwsh -NoProfile -File scripts/unreal/package.ps1 -Platform <Win64|Linux|Mac> -Config <Development|Shipping>`. Output goes to `Saved/Packages/<Platform>/`.

Targets (design doc, *Platforms*):
- **Windows (Win64)**: on the workstation; the reference build for tuning.
- **Linux**: cross-compiled from Windows with Epic's clang toolchain for UE 5.9 (`LINUX_MULTIARCH_ROOT`; `npm run check` reports it). The same build serves **Steam Deck**, which uses the Deck scalability preset (Lumen Lite and MegaLights reduced or off, 800p).
- **macOS**: needs a Mac with Xcode (the GitHub macOS runner or a registered Mac). It cannot be built from Windows; say so instead of trying.
- **Web**: experimental in 5.9; needs a source-built engine, a C++ project, WebAssembly + WebGPU and the mobile renderer, so it ships in Classic mode. Not buildable from the Launcher engine; report that it needs the source build.

If the build fails, report the first error with its file and line, not the whole log.
