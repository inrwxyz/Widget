<div align="center">

# Widget

**Lightweight native Windows desktop widgets built with C++20, Win32, and Direct2D.**

![Platform](https://img.shields.io/badge/Windows-10%20%7C%2011-0078D6?style=flat-square&logo=windows)
![Language](https://img.shields.io/badge/C%2B%2B-20-00599C?style=flat-square&logo=cplusplus)
![Renderer](https://img.shields.io/badge/UI-Direct2D%20%2B%20DirectWrite-512BD4?style=flat-square)
![Version](https://img.shields.io/badge/version-1.0.0-brightgreen?style=flat-square)
![License](https://img.shields.io/badge/license-GPLv3-blue?style=flat-square)

</div>

---

## Overview

**Widget** is a pure native Windows desktop widget host and settings app written in modern C++20 without Electron, WebView2, or JS runtimes. Desktop widgets are rendered to per-pixel alpha layered Win32 windows (`UpdateLayeredWindow`) via Direct2D and DirectWrite, and the background host trims its working set when idle.

---

## Widgets Included

- **Countdown** — Perforated coupon / tear-off desk calendar cards with one-time or yearly leap-year-safe cycles, daily tear-off animation, Day-Zero sweep animation, and local or online poster artwork lookup via WinHTTP.
- **CPU Monitor** — Live processor load percentage, core count, and 24-sample history via `GetSystemTimes`.
- **RAM Monitor** — Physical memory usage percentage and used/total GB via `GlobalMemoryStatusEx`.
- **Disk Monitor** — Used/free space monitoring with selectable logical drive (`C:\`, `D:\`, etc.) via `GetDiskFreeSpaceExW`.
- **Laptop Battery** — System battery level and charging/AC state via `GetSystemPowerStatus`.
- **Bluetooth Battery** — Connected Bluetooth accessory battery percentage via Windows SetupAPI PnP device properties, with selectable device.

---

## Customization & Host Features

- **4 Widget Styles** — `Coupon Top` / telemetry card, `Desk Pad` / gauge rings, `Liquid Glass` translucent animated wave fill, and `Compact Strip`.
- **Theme Presets & Custom RGB** — `Matte Obsidian`, `Crimson Ticket`, `Cobalt Ink`, `Forest Moss`, `Amber Kraft`, `Plum Velvet`, `Warm Ivory`, `Liquid Glass`, `Transparent`, plus an inline HSV/RGB color picker.
- **Scale & Opacity** — Configurable widget opacity (`15%–100%`) and scale (`0.60x–1.60x`) with minimum readable font floors at compact sizes.
- **Auto Layout** — One-click preset arrangement for selected system widgets with `Liquid Glass` or `Obsidian Dark` theme selection and 4-corner layout preview.
- **Drag on Desktop & Grid Snap** — Per-widget desktop drag placement with optional magnetic edge/center/gap alignment snapping (`Shift` temporarily bypasses snap).
- **In-App Auto Updater** — Native WinHTTP check against GitHub Releases (`inrwxyz/Widget`), optional startup auto-update toggle (`Settings -> Placement & Host`), manual check/install from `Settings -> About`, PE header verification, and silent Inno Setup upgrade.
- **Tray & Startup** — System tray menu, pin-behind-apps (`HWND_BOTTOM`) mode, and optional Windows logon startup (`--minimized`) via `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`.

---

## Project Structure

- `src/main.cpp` — Single-instance mutex, tray host, widget window orchestration, background telemetry & startup update timer.
- `src/core/`
  - `types.hpp` — Widget kinds, styles, theme palettes, and `AppConfig` state.
  - `json_store.hpp/.cpp` — Self-contained UTF-8 JSON parser/serializer and `%LOCALAPPDATA%\Widget\config.json` storage.
  - `countdown_math.hpp/.cpp` — C++20 `<chrono>` date calculations and yearly leap-year handling.
  - `sys_telemetry.hpp/.cpp` — Native Win32 CPU, RAM, Disk, Battery, and Bluetooth battery samplers.
  - `poster_search.hpp/.cpp` — Async `std::jthread` + WinHTTP artwork search and local poster cache.
  - `updater.hpp/.cpp` — Native WinHTTP GitHub Releases API checker, semver comparison, and installer downloader.
  - `startup.hpp/.cpp` — `HKCU\...\Run` startup registration helper.
  - `memory_trim.hpp/.cpp` — Process working-set trimming helper (`SetProcessWorkingSetSizeEx`).
  - `win_raii.hpp` — RAII wrappers for Win32 handles, GDI objects, registry keys, WinHTTP handles, and COM.
- `src/render/`
  - `d2d_context.hpp/.cpp` — Direct2D 1.1, DirectWrite, WIC image decoding, and programmatic multi-size icon helper.
  - `coupon_renderer.hpp/.cpp` — Desktop widget card and telemetry renderer.
  - `settings_renderer.hpp/.cpp` — Native Direct2D borderless Settings UI renderer.
- `src/windows/`
  - `widget_window.hpp/.cpp` — Layered per-pixel alpha widget windows, drag placement, and magnetic snapping.
  - `settings_window.hpp/.cpp` — Borderless settings window (`Widgets`, `Auto Layout`, `Style & Color`, `Placement & Host`, `About`).
  - `tray_icon.hpp/.cpp` — System tray notification icon and context menu.
- `installer/WidgetSetup.iss` — Per-user Inno Setup 6 installer script.
- `tests/core_tests.cpp` — CTest unit suite (`ParseSemver`, `IsNewerVersion`, `ParseGithubLatestReleaseJson`, countdown math, JSON round-trip).

---

## Build from Source

**Requirements:** Windows 10/11, Visual Studio (MSVC x64 toolset with C++20), CMake 3.24+, Ninja, and optionally Inno Setup 6 (`ISCC.exe`) for building `WidgetSetup.exe`.

```powershell
# Run inside an MSVC x64 Developer Command Prompt / PowerShell (vcvars64.bat loaded)
cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

To build the installer (`build\WidgetSetup.exe`) after compiling `build\Widget.exe`:

```powershell
iscc installer\WidgetSetup.iss
```

---

## License

Licensed under the **GNU General Public License v3.0** — see [LICENSE](LICENSE).
