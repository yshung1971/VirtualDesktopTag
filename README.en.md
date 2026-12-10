# Virtual Desktop Tag

[![Build Windows binary](https://github.com/yshung1971/VirtualDesktopTag/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/yshung1971/VirtualDesktopTag/actions/workflows/build.yml)

[繁體中文](README.md) | English

A lightweight Windows tray utility written in Pure C + Win32 that displays
the current virtual desktop number, counted from left to right.

## Features

- Shows the current desktop number directly in the tray icon.
- Left-click opens Windows Task View, equivalent to `Win+Tab`.
- Right-click opens a menu with `Task View`, `Settings...`, `About...`, and
  `Exit`.
- Optionally shows the desktop name when switching desktops.
- The desktop name overlay fades in, uses a translucent background, and stays
  visible for 2 seconds by default.
- The overlay is a borderless, titleless window sized to one sixth of the
  current screen width and height.
- Supports both switch overlays and a permanent overlay.
- Configurable duration, fade animation, transparency, and all-monitor mode.
- Fade-in and fade-out each use a 350 ms timing curve.
- Translucent mode uses 40% opacity.
- All overlay panels have rounded corners.
- The permanent overlay is a 60 x 60 px desktop-number panel at the
  top-left corner, 10 px from each screen edge.
- Optional startup with Windows.
- Settings provides `Save`, `Apply`, and `Cancel`.
- The executable, Settings, and About dialogs share the same multi-size app
  icon.

## Requirements

- Windows 10 or Windows 11
- x64 Windows
- Zig 0.14 or newer inside WSL Debian for building

## Build

Run from WSL Debian:

```bash
cd "/mnt/c/Users/Allen Hung/Documents/Codex-projects/VirtualDesktopTag"
./build.sh
```

Outputs:

```text
dist/VirtualDesktopTag.exe
dist/settings.ini
```

`build/` and `dist/` contain local build products and are not committed to
the Git repository.

GitHub Actions builds the Windows x64 executable when `main` is updated or
the workflow is dispatched manually. It uploads `VirtualDesktopTag.exe` as
the `VirtualDesktopTag-windows-x64` artifact.

## Usage

Run `dist/VirtualDesktopTag.exe`. The program stays in the Windows
notification area and does not require administrator privileges.

- Left-click the icon: open Task View.
- Right-click the icon: open the application menu.
- `Settings...`: configure overlays and startup behavior.
- `About...`: view the version, build date, and app icon.
- `Exit`: stop the program.

## Desktop Number Detection

Windows Explorer stores virtual desktop data under this registry key:

```text
HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\VirtualDesktops
```

- `VirtualDesktopIDs`: GUIDs in left-to-right desktop order.
- `CurrentVirtualDesktop`: the GUID of the current desktop.
- `Desktops\{GUID}\Name`: the name of an individual desktop.

The program only reads these values and uses `RegNotifyChangeKeyValue` to
watch for Explorer updates. It does not modify virtual desktop registry
contents.

This is the registry format currently used by Windows and has been verified
on Windows 11. If Windows changes the format in the future, the program will
display `?` rather than attempt to modify system settings.

## Configuration

Settings are stored beside the executable:

```text
dist/settings.ini
```

The main options control:

- Whether the desktop name overlay appears when switching desktops.
- Overlay duration.
- Fade animation.
- Translucent background.
- All-monitor display.
- Permanent overlay.
- Whether a left-click opens Task View.

## Startup with Windows

`Startup with Windows` is disabled by default. When enabled, the program
writes this value:

```text
HKCU\Software\Microsoft\Windows\CurrentVersion\Run\VirtualDesktopTag
```

The value is the fully quoted path to the executable. Clearing the checkbox
removes the value. No administrator privileges are required.

## Reserved Features

Settings already reserves the following items, but they are currently
disabled:

- Overlay position presets
- Desktop number hotkeys

## Layout Prototype

`src/prototype.c` is a standalone dialog spacing tool and does not modify the
production Settings dialog:

- `Row spacing`: vertical distance between control rows.
- `Section spacing`: distance between sections.
- `Padding`: content padding.
- Settings/About previews update immediately.
- `Save values` writes the values to `dist/prototype-layout.ini`.

Build it with:

```bash
./build-prototype.sh
```

## Repository Layout

```text
src/                  Pure C Win32 source
res/                  Dialog resources and app icon
tools/                App icon generation tool
build.sh              Production build script
build-prototype.sh    Layout prototype build script
README.md             Chinese documentation
README.en.md          English documentation
```

## Known Limitations

- Virtual desktop state comes from an internal Explorer registry format that
  may change in a future Windows update.
- Multi-monitor paths are implemented, but primary validation has been done
  on a single-monitor system.
- There is no installer; run the EXE directly from the output directory.
