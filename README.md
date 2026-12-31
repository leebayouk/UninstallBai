# UninstallBai

Lightweight native Windows uninstaller and cleanup suite built with C++20, Win32, Direct3D 11, and Dear ImGui.

## Features
- Fast enumeration across HKLM (64/32-bit), HKCU, Microsoft Store (AppX), Steam, Epic, GOG, Riot, Xbox, Scoop, Chocolatey, and portable folders
- Compact sidebar navigation and virtualized app cards with inline Uninstall and boundary-safe Force Removal buttons
- Installer-aware silent flags (MSI, Inno Setup, NSIS, WiX/Burn, InstallShield, Squirrel), WinGet `--purge`, and combined batch leftover cleanup
- Cross-app protected residual scanner (files, registry keys with `.reg` backup, services, scheduled tasks), Process Blocker, and delete-on-reboot fallback
- Merged Junk & Registry Cleaner (empty folders, dead shortcuts, broken App Paths, missing SharedDLLs, stale MuiCache), Startup Manager, Browser Extensions, Real-time Install Tracer & Snapshots, Windows Optional Features, History & Undo, and headless CLI
- Persistent disk caching for folder sizes and app icons, full keyboard navigation, live multi-monitor DPI switching, and single-instance window guard

## Cloud Build & Release (GitHub Actions)
Push a version tag to compile `UninstallBai.exe`, run the C++20 unit test suite via CTest, smoke-test CLI JSON export, generate the SHA-256 checksum, and publish the GitHub Release:
```powershell
git add .
git commit -m "Release v1.3.11"
git push origin main
git tag v1.3.11
git push origin v1.3.11
```
