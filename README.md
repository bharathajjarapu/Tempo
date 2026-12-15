# ArcType

A typing test for Windows 11 x64, built with C++20 and WinUI 3.
Choose 15, 30 or 60 seconds, or type 10, 25, 50 or 100 words.
ArcType draws from 1,000 English words and saves your best WPM separately
for each text mode and test length.

Choose **Repeat** to type the same passage again or **Continue** for new text.
In **Settings**, choose a theme, sound pack and volume. Adjust caret movement
from 50 to 300 ms (default 80 ms) or turn smoothing off.

WPM counts five correct characters, including spaces, as one word. Accuracy
counts every typed character, even mistakes you fix. The graph shows rolling
three-second speed after a two-second warmup. Your final WPM uses the full test.

## Setup

[Download ArcType.exe](https://github.com/bharathajjarapu/ArcType/releases/latest/download/ArcType.exe) for Windows 11 x64.
Install the x64 Windows App Runtime 2.7.2 or a compatible newer 2.x release.

```powershell
winget install --id Microsoft.WindowsAppRuntime.2 --exact --source winget
```

## Build

Requires MSVC x64 and the Windows 11 SDK. Run from the project root in PowerShell.

```powershell
.\build.ps1
```

The script builds `bin\ArcType.exe` and runs the typing and WinUI tests.
Use `-SkipWinUI` on build machines without the runtime.

## Shortcuts

| Key | Action |
| --- | --- |
| Tab, then Enter | Restart |
| Esc | Cancel a pending restart or start a new test |
| Backspace | Undo the last character |
| F6 | Switch between typing and controls |

Inspired by [Keypunch](https://github.com/bragefuglseth/keypunch). [GPL-3.0](LICENSE)
