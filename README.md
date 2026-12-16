# UninstallBai

Lightweight native Windows uninstaller and cleanup suite built with C++20, Win32, Direct3D 11, and Dear ImGui.

## Features
- Fast enumeration across HKLM (64/32-bit), HKCU, Microsoft Store (AppX), Steam, Epic, GOG, Riot, Xbox, Scoop, Chocolatey, and portable folders
- Installer-aware silent flags (MSI, Inno Setup, NSIS, WiX/Burn, InstallShield, Squirrel), WinGet `--purge`, and combined batch leftover cleanup
- Confidence-rated leftover scanner (files, registry keys with `.reg` backup, services, scheduled tasks) and delete-on-reboot fallback
- Persistent disk caching for folder sizes and app icons, full keyboard navigation, live multi-monitor DPI switching, and single-instance window guard
- Built-in Startup Manager, Browser Extensions cleaner, Real-time Install Tracer & Snapshots, Windows Optional Features & Provisioned AppX manager, Junk Sweeper, History & Undo, and headless CLI

## Cloud Build & Release (GitHub Actions)
Push a version tag to compile `UninstallBai.exe`, run the C++20 unit test suite via CTest, generate the SHA-256 checksum, and publish the GitHub Release:
```powershell
git add .
git commit -m "Release v1.3.0"
git push origin main
git tag v1.3.0
git push origin v1.3.0
```
