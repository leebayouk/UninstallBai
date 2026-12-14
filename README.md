# SweepBai

Lightweight native Windows uninstaller built with C++20, Win32, Direct3D 11, and Dear ImGui.

## Features
- Fast registry enumeration across HKLM (64-bit), HKLM (32-bit WOW6432Node), HKCU, and Windows Store (AppX) packages
- Orphaned entry detection for broken installations
- Multi-select batch uninstall queue
- Multi-threaded deep leftover scanner (files, folders, AppData, Start Menu, Desktop, registry keys) with Recycle Bin safety
- Built-in GitHub Releases auto-updater with SHA-256 verification
- Smooth 60fps spring-animated dark slate UI with near-zero idle CPU usage

## Cloud Build & Release (GitHub Actions)
Push a version tag to build `SweepBai.exe` automatically on GitHub's Windows runner:
```powershell
git add .
git commit -m "Release v1.0.1"
git push origin main
git tag v1.0.1
git push origin v1.0.1
```
