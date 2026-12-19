# BeniMD Viewer

English | [日本語](README.ja.md)

### Behaves like the '90s. Looks like today.
**A portable, offline Markdown viewer for Windows: fast, lightweight and tabbed.**

It was made for reading the `.md` files that AI tools such as ChatGPT and Claude produce. There is no editor. It does one thing, showing files, so a double-click opens the file you want right away.

<br>

![BeniMD Viewer in light and dark themes, with Find and the accent color setting](docs/bmdv120-ss1.png)

## Highlights

- **Light on its feet**: a single exe of about 460 KB. No Electron or WebView2, so it starts fast and stays light even with lots of files open.<br>Keep it open next to VS Code, Unity, Unreal Engine or Blender while your AI agent works, and it won't steal their resources.
- **Good manners**: nothing runs in the background. Minimized windows and hidden tabs do nothing; only the tab on screen checks whether its file has changed. Close it and nothing is left behind.
- **Over the shoulder**: when an open file is rewritten, the view updates by itself. Whether you or an AI tool such as Claude Code is doing the writing, you can read along as it happens.
- **Sharp dresser**: the UI combines a polished custom design, drawn with Direct2D from SVG embedded in the exe, with lightweight native Windows dialogs from Common Controls 6. It stays crisp on high-DPI displays. Light and dark themes, and an accent color of your choice.
- **Tidy by nature**: every file after the first opens in a tab. Files you open from Explorer are added as tabs to the window you used last, so windows don't pile up. Drag a tab out to give it its own window, or onto another window to move it there.
- **Keeps to itself**: no network access, so it works offline too (clicking a web link in a file opens your browser). Safe to use with internal documents.
- **Travels light**: just unzip and run. Settings are saved in `settings.ini` next to the exe, so nothing else on your PC is touched. It even fits on a floppy disk, and yes, it runs from one.

<br>

![Open Recent, the Settings menu with Reopen Files from Last Session, and collapsible details with math](docs/bmdv120-ss2.png)

## Features

- Headings, bold, italic, strikethrough, links, quotes, bullet and numbered lists, task lists (☐ / ☑)
- Tables (with column alignment). Copy a table and paste it straight into Excel, and it lands in separate cells
- Copying selected text, and one-click copy for code blocks
- Syntax highlighting: Python, JavaScript / TypeScript, C / C++ / C# / Java, PHP, SQL, HTML, XML, CSS, JSON, YAML, PowerShell, Command Prompt (bat), bash, diff
- Math (`$...$`, `$$...$$`): common symbols are shown as text (α, ∑, x² and so on). It does not typeset full equations.
- Local images (PNG, JPEG, GIF, BMP and more)
- Common HTML tags found in READMEs: `<br>`, `<b>` `<i>` `<kbd>` `<sup>` and similar, `<p align="center">` / `<div align>`, `<img width>`, `<a href>`, and collapsible `<details>` / `<summary>`. Other tags (such as `<table>` and CSS) are shown as text.
- In-page links (jump from a table of contents to a heading)
- Find, print, zoom
- Recent files, and reopening the files from your last session (off by default)
- Themes (light / dark / follow Windows), fonts, accent color, and remembering the window size
- Languages: 日本語, English, Français, Deutsch, Italiano, 简体中文, Español
- Encodings: UTF-8, UTF-16 and Shift_JIS are detected automatically, so text never comes out garbled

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
