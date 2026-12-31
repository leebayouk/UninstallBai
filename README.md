<div align="center">

# UninstallBai

**Fast, portable native Windows uninstaller and cleanup suite built with C++20, Win32, Direct3D 11, and Dear ImGui.**

[![Latest Release](https://img.shields.io/github/v/release/leebayouk/UninstallBai?style=flat-square&color=3b9eff)](https://github.com/leebayouk/UninstallBai/releases/latest)
[![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-1f2937?style=flat-square)](https://github.com/leebayouk/UninstallBai/releases/latest)
[![Stack](https://img.shields.io/badge/C%2B%2B20-Win32%20%2B%20D3D11%20%2B%20ImGui-1f2937?style=flat-square)](CMakeLists.txt)
[![Tests](https://img.shields.io/badge/CTest-162%20checks-22c55e?style=flat-square)](tests/logic_tests.cpp)

<br>

<img src="docs/preview.png" alt="UninstallBai UI Preview" width="900">

</div>

## About

UninstallBai is a single-executable, zero-bloat Windows uninstaller designed for speed, safety, and clean residual removal. It scans every major Windows install source, runs silent or standard uninstallers, cleans leftover files and registry entries with automatic `.reg` backups, and bundles everyday system cleanup utilities into one compact Dark Slate interface.

## Key Features

| Area | Capabilities |
| :--- | :--- |
| **Multi-Storefront Detection** | Enumerates Win32 (`HKLM` 64/32-bit, `HKCU`), Microsoft Store (AppX), Steam, Epic Games, GOG Galaxy, Riot Games, Xbox / PC Game Pass, Scoop, Chocolatey, and custom portable folders. |
| **Boundary-Safe Force Removal** | Deep residual scan for install directories, AppData, ProgramData, Start Menu, Desktop shortcuts, registry keys, services, and scheduled tasks with cross-app ownership protection and automatic `.reg` backups. |
| **Smart Uninstalling** | Installer-aware silent flags (MSI, Inno Setup, NSIS, WiX/Burn, InstallShield, Squirrel), WinGet `--purge` fallback, batch queue with combined leftover cleanup, running-process blocker, and delete-on-reboot queue for locked files. |
| **Junk & Registry Cleaner** | Finds and removes empty folders, dead `.lnk` shortcuts, broken `App Paths`, missing `SharedDLLs`, and stale `MuiCache` entries with one-click `.reg` restore in History. |
| **System Utilities** | Built-in Startup Manager, Browser Extensions cleaner (Chrome, Edge, Brave, Vivaldi, Opera, Firefox), Pre/Post Install Snapshots + Real-Time Install Tracer, Windows Optional Features & Provisioned AppX manager, and History & Undo. |
| **Native Performance** | Portable single `.exe` with persistent icon and folder-size disk caches, `ImGuiListClipper` virtualized views, live multi-monitor Per-Monitor V2 DPI scaling, single-instance guard, and SHA-256 verified auto-updates. |

## Quick Start

1. Download `UninstallBai.exe` from the [Latest Release](https://github.com/leebayouk/UninstallBai/releases/latest).
2. Run it directly from any folder. No installation or runtime dependencies required.
3. Settings (`uninstallbai.ini`), registry backups (`uninstallbai_backups/`), and caches are stored alongside the executable.
4. Click **Elevate** in the top bar whenever you want to modify system-wide apps, services, or Windows Optional Features.

## Keyboard Shortcuts

- `Ctrl + F` : Focus search bar (filters the active view)
- `Ctrl + 1` to `Ctrl + 7` : Switch sidebar workspaces
- `Up` / `Down` / `Home` / `End` / `PgUp` / `PgDn` : Navigate installed apps
- `Space` / `Ctrl + Click` : Toggle batch selection (`Ctrl + A` selects or clears filtered apps)
- `Delete` : Uninstall selected app
- `F5` : Refresh active view
- `Esc` : Clear search or close details drawer

## Headless CLI

```powershell
UninstallBai.exe --help
UninstallBai.exe --list --json
UninstallBai.exe --export apps.json
```

## Build from Source

Requires Windows 10/11 x64, CMake 3.22+, and Visual Studio 2022 or 2026 (MSVC C++20).

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The release binary is output to `build\Release\UninstallBai.exe`.

## Cloud Build & Release

Pushing a version tag triggers GitHub Actions to compile `UninstallBai.exe`, run all C++20 unit tests via CTest, smoke-test CLI JSON export, generate `UninstallBai.exe.sha256`, and publish the GitHub Release:

```powershell
git add .
git commit -m "Release v1.3.11"
git push origin main
git tag v1.3.11
git push origin v1.3.11
```
