# Tempo

A Typing Test for Windows 11 x64, built with C++20 and WinUI 3.

Type for 15, 30 or 60 seconds, or choose 10, 25, 50 or 100 words.
Practice with 1,000 English Words*, with Punctuation and Numbers.

See your WPM, Accuracy and Personal Best for Each Mode and Test Length.

## Install

[Download Tempo.exe](https://github.com/bharathajjarapu/Tempo/releases/latest/download/Tempo.exe)

Tempo requires the x64 Windows App Runtime 2.7.2 or a compatible newer 2.x release.

```powershell
winget install --id Microsoft.WindowsAppRuntime.2 --exact --source winget
```

## Shortcuts

| Key | Action |
| --- | --- |
| Tab, then Enter | Start a new test |
| Esc | Cancel a pending restart or start a new test |
| Backspace | Undo the last character |
| F6 | Switch between typing and controls |

## Build

Requires MSVC x64 and the Windows 11 SDK. From the project root, run

```powershell
.\build.ps1
```

The script builds `bin\Tempo.exe` and runs the typing and WinUI tests.

Inspired by [Keypunch](https://github.com/bragefuglseth/keypunch). [GPL-3.0](LICENSE)

Made by [Bharath](https://github.com/bharathajjarapu) with ❤️ and 💻