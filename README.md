# UninstallBai

Lightweight native Windows uninstaller and cleanup suite built with C++20, Win32, Direct3D 11, and Dear ImGui.

## Features
- Fast enumeration across HKLM (64/32-bit), HKCU, Microsoft Store (AppX), Steam, Epic Games, and portable folders
- Confidence-rated leftover scanner (files, registry keys with `.reg` backup, services, scheduled tasks) and delete-on-reboot fallback
- Hunter Mode, Drag & Drop targeting, Running-Process Killer, Authenticode verification, and WinGet upgrade/uninstall fallback
- Built-in Startup Manager, Browser Extensions cleaner, Pre/Post Install Snapshot tracer, Junk Sweeper, and History & Undo
- SHA-256 verified GitHub Releases auto-updater and headless CLI (`--list`, `--json`, `--export`)

## Cloud Build & Release (GitHub Actions)
Push a version tag to compile `UninstallBai.exe`, run the C++20 unit test suite via CTest, generate the SHA-256 checksum, and publish the GitHub Release:
```powershell
git add .
git commit -m "Release v1.2.0"
git push origin main
git tag v1.2.0
git push origin v1.2.0
```
