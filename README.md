# Virtual Desktop Tag

[![Build Windows binary](https://github.com/yshung1971/VirtualDesktopTag/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/yshung1971/VirtualDesktopTag/actions/workflows/build.yml)

繁體中文 | [English](README.en.md)

一個以 Pure C + Win32 製作的輕量 Windows tray 常駐程式，用來顯示目前
virtual desktop 由左至右的編號。

## 功能

- tray icon 直接顯示目前桌面編號。
- 左鍵點擊 tray icon 開啟 Windows Task View，效果同 `Win+Tab`。
- 右鍵選單提供 `Task View`、`Settings...`、`About...` 與 `Exit`。
- 切換桌面時可顯示桌面名稱，預設淡入、半透明並停留 2 秒。
- 桌面名稱視窗為無邊框、無標題列的純色方塊，尺寸為目前螢幕的
  `1/6` 寬與 `1/6` 高。
- 支援切換 overlay 與 permanent overlay。
- 可調整顯示時間、淡入淡出、透明度與多螢幕顯示。
- 淡入與淡出各使用 `350 ms` 時間曲線。
- 半透明模式使用 40% opacity。
- 所有 overlay 顯示區皆為圓角。
- Permanent overlay 是左上角的 `60 × 60 px` VD 編號方塊，距螢幕邊緣
  `10 px`。
- 可選擇是否隨 Windows 啟動。
- Settings 提供 `Save`、`Apply` 與 `Cancel`。
- 執行檔、Settings 與 About 共用同一個多尺寸 app icon。

## 系統需求

- Windows 10 或 Windows 11
- x64 Windows
- 建置時需要 WSL Debian 內的 Zig 0.14 或更新版本

## 建置

在 WSL Debian 中執行：

```bash
cd "/mnt/c/Users/Allen Hung/Documents/Codex-projects/VirtualDesktopTag"
./build.sh
```

輸出：

```text
dist/VirtualDesktopTag.exe
dist/settings.ini
```

`build/` 與 `dist/` 都是本機建置產物，不納入 Git repository。

GitHub Actions 會在 push 到 `main` 或手動 dispatch 時建置 Windows x64
執行檔，並將 `VirtualDesktopTag.exe` 上傳為
`VirtualDesktopTag-windows-x64` artifact。

## 使用方式

直接執行 `dist/VirtualDesktopTag.exe`。程式會常駐在 Windows notification
area，不需要管理員權限。

- 左鍵點擊圖示：開啟 Task View。
- 右鍵點擊圖示：開啟功能選單。
- `Settings...`：調整 overlay 與啟動行為。
- `About...`：查看版本、建置日期與 app icon。
- `Exit`：結束程式。

## 桌面編號原理

Windows Explorer 使用下列 registry key 保存 virtual desktop 資料：

```text
HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\VirtualDesktops
```

- `VirtualDesktopIDs`：依左到右順序串接的 GUID 清單。
- `CurrentVirtualDesktop`：目前桌面的 GUID。
- `Desktops\{GUID}\Name`：個別桌面名稱。

程式只讀取上述資料，並使用 `RegNotifyChangeKeyValue` 監聽 Explorer 更新。
它不會修改 virtual desktop 的 registry 內容。

這是目前 Windows 使用的資料格式，已在 Windows 11 上驗證。若未來 Windows
變更格式，程式會顯示 `?`，不會嘗試修改系統設定。

## 設定

設定儲存在執行檔同目錄的 `settings.ini`：

```text
dist/settings.ini
```

主要設定包含：

- 切換桌面時是否顯示名稱 overlay。
- overlay 顯示時間。
- 是否使用淡入淡出。
- 是否使用半透明背景。
- 是否在所有螢幕顯示。
- 是否顯示 permanent overlay。
- 左鍵點擊是否開啟 Task View。

## Startup with Windows

`Startup with Windows` 預設關閉。啟用後會寫入：

```text
HKCU\Software\Microsoft\Windows\CurrentVersion\Run\VirtualDesktopTag
```

值是目前執行檔的完整 quoted path。取消勾選時會移除該值，不需要管理員
權限。

## 預留功能

Settings 已預留以下項目，但目前停用：

- Overlay position presets
- Desktop number hotkeys

## Layout Prototype

`src/prototype.c` 是可獨立建置的 dialog 行距調整工具，不會修改正式
Settings：

- `Row spacing`：控制項列間距。
- `Section spacing`：設定分區間距。
- `Padding`：內容邊距。
- Settings/About preview 會即時更新。
- `Save values` 會將數值寫入 `dist/prototype-layout.ini`。

建置方式：

```bash
./build-prototype.sh
```

## Repository 結構

```text
src/                  Pure C Win32 原始碼
res/                  Dialog resource 與 app icon
tools/                App icon 產生工具
build.sh              正式版本建置腳本
build-prototype.sh    Layout prototype 建置腳本
README.md             中文說明
README.en.md          英文說明
```

## 已知限制

- Virtual desktop 狀態來自 Explorer 的內部 registry 格式，Windows 更新後
  可能改變。
- 多螢幕顯示邏輯已實作，但目前只在單螢幕環境完成主要驗證。
- 目前沒有 installer；直接執行輸出目錄中的 EXE 即可。
