# BeniMD Viewer

English | [日本語](README.ja.md)

**A lightweight Markdown viewer for Windows that opens instantly and keeps your files organized in tabs.**

It was made for reading the `.md` files that AI tools such as ChatGPT and Claude produce. There is no editor, so it opens as soon as you double-click a file.

![BeniMD Viewer in light and dark themes, with Find and the accent color setting](docs/bmdv120-ss1.png)

## Highlights

- **Lightweight**: a single exe of about 460 KB. No Electron, so it starts fast and stays light even with many files open. Light enough to keep open next to VS Code, Unity, Unreal Engine or Blender.
- **Tabs**: every file after the first opens in a tab. Drag a tab out of the window to give it its own window, or drop it onto another window to move it there.
- **No clutter**: files you open from Explorer are added as tabs to the window you used last.
- **Auto reload**: when an open file changes on disk, the view updates by itself.
- **Select and copy**: select any text and copy it. Code blocks have a one-click copy button.
- **No installer**: just unzip and run. Settings are saved next to the exe, so nothing is written elsewhere on your PC.

![Open Recent, the Settings menu with Reopen Files from Last Session, and collapsible details with math](docs/bmdv120-ss2.png)

## Features

- Headings, bold, italic, strikethrough, links, quotes, bullet and numbered lists, task lists (☐ / ☑)
- Tables (with column alignment)
- Syntax highlighting: Python, JavaScript / TypeScript, C / C++ / C# / Java, PHP, SQL, HTML, XML, CSS, JSON, YAML, PowerShell, Command Prompt (bat), bash, diff
- Math (`$...$`, `$$...$$`): common symbols are shown as text (α, ∑, x² and so on). It does not typeset full equations.
- Local images (PNG, JPEG, GIF, BMP and more)
- Common HTML tags found in READMEs: `<br>`, `<b>` `<i>` `<kbd>` `<sup>` and similar, `<p align="center">` / `<div align>`, `<img width>`, `<a href>`, and collapsible `<details>` / `<summary>`. Other tags (such as `<table>` and CSS) are shown as text.
- In-page links (jump from a table of contents to a heading)
- Find, print, zoom
- Recent files, and reopening the files from your last session (off by default). The window size is remembered.
- Themes (light / dark / follow Windows), fonts and accent color
- Languages: 日本語, English, Français, Deutsch, Italiano, 简体中文, Español
- Encodings: UTF-8, UTF-16 and Shift_JIS are detected automatically

## Requirements

- Windows 10 (version 1703 or later) / 11, 64-bit
- Runs smoothly even on older or low-cost PCs (tested on a Celeron N4120).

## Download and use

1. Download the latest zip file from the [Releases](https://github.com/benyred/BeniMDViewer/releases) page.
2. Right-click the zip and choose "Extract All" to unzip it into **any folder you like** (such as Documents or the desktop).
3. Double-click `BeniMDViewer.exe` to start it. Drag a `.md` file onto the window to open it.

### If you see "Windows protected your PC"

The app is not digitally signed, so this blue screen may appear the first time you run it. Click **"More info" → "Run anyway"** to start it. You won't see it again after that.

### To open `.md` files with a double-click

1. Right-click a `.md` file → "Open with" → "Choose another app"
2. Choose `BeniMDViewer.exe` (use "Choose an app on your PC" if it isn't listed)
3. Click "Always"

### Notes

- If you put the app in `C:\Program Files`, Windows won't let it save its settings. Use a normal folder such as Documents.
- To uninstall, just delete the folder.

## Keyboard shortcuts

| Keys | Action |
|---|---|
| Ctrl+O | Open a file |
| Ctrl+N | New window |
| Ctrl+W / Ctrl+F4 | Close tab |
| Ctrl+Shift+W | Close window |
| Ctrl+Shift+T | Reopen closed tab |
| Ctrl+Tab / Ctrl+Shift+Tab | Next tab / previous tab |
| Alt+1 to Alt+9 | Go to tab 1 to 9 |
| F5 | Reload |
| Ctrl+F | Find |
| F3 / Shift+F3 | Find next / find previous |
| Ctrl+C | Copy |
| Ctrl+A | Select all |
| Ctrl++ / Ctrl+- / Ctrl+0 | Zoom in / zoom out / reset zoom (Ctrl+mouse wheel also works) |
| Ctrl+P | Print |

Everything is also available from the menus, so you don't need to remember any keys.

## Bug reports and requests

Please open an [issue](https://github.com/benyred/BeniMDViewer/issues). English or Japanese is fine.

For anything else, please use the contact form at [beni-jake.com](https://beni-jake.com).

## Building from source

Written in C++ using only the Win32 API (GDI, Direct2D). No external libraries. For this reason, it runs on Windows only.

With Visual Studio ("Desktop development with C++") installed, run `build.bat`. It creates `build\BeniMDViewer.exe`.

## License

[MIT License](LICENSE). Free to use, modify and redistribute.
