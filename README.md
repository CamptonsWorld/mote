# Mote

A small frosted emoji picker for Windows that opens at your cursor.

Press `Alt + E`, type a word, press `Enter`. The emoji lands in the app you were typing in.

**[Try it in your browser](https://camptonsworld.github.io/mote/)** · **[Download for Windows](https://github.com/CamptonsWorld/mote/releases/latest/download/MoteSetup.exe)**

![Mote open under the text cursor in a text box](docs/screenshot.png)

On Windows 11 with transparency on, the panel is frosted glass. This picture comes from the automated test machine, which draws it solid.

## Install

Download `MoteSetup.exe`, open it and press **Install**. It needs no admin rights, and the same file updates an older copy.

Or run this in PowerShell. It checks the download against its published checksum before installing:

```powershell
irm https://raw.githubusercontent.com/CamptonsWorld/mote/main/install.ps1 | iex
```

Mote isn't code-signed yet, so Windows may show "Windows protected your PC". If you're happy to run it, choose **More info**, then **Run anyway**.

To remove it, go to Windows Settings > Apps > Installed apps > Mote. You choose whether to keep your favorites and words.

## Use

| Do this | What happens |
|---|---|
| `Alt + E` | Opens at your text cursor, or at the mouse if it can't find one |
| `Ctrl + right-click` | Opens at the mouse |
| Type, then `Enter` or click | Inserts the emoji |
| `Shift + click` or `Shift + Enter` | Collects several. `Enter` inserts them together |
| Right-click an emoji | Add to favorites, give it your own word, or copy it |
| `Ctrl + C` | Copies the selected emoji |
| `⋯` | Change the shortcut, turn off `Ctrl + right-click` or startup, or quit |

Your words live in `%APPDATA%\Mote\shortcuts.txt`, one per line. They can stand for any text:

```
ship = 🚀
party = 🎉🥳
sig = Thanks, Sam
```

## Limits

- Made for 64-bit Windows 11. It should also run on Windows 10, where the panel is solid instead of frosted.
- Windows blocks normal apps from typing into apps that run as administrator. Mote copies the emoji there so you can paste it.
- Windows draws country flags as letters. The real flag is still inserted.
- The picker has no screen reader support yet.

## Privacy

Mote has no networking code. Favorites, recent emoji and words are plain text files in `%APPDATA%\Mote`.

## Build

You need Python 3 on Linux, macOS or WSL. The compiler comes from pip:

```sh
pip install ziglang==0.17.1
sh build.sh        # writes MoteSetup.exe
```

`src/core.h` holds search and layout, `src/main.cpp` the Windows app. `gen.py` rebuilds the emoji data, and `site/build.py` rebuilds the website in `docs/`.

Every push builds Mote and runs `tests/windows_test.ps1` on Windows. The test installs it, inserts emoji with both shortcuts, updates it and uninstalls it. To publish a release, update the version in `src/main.cpp` and `src/app.rc`, then run the workflow from the Actions tab with a tag such as `v1.2.0`. It publishes only if the tests pass.

## License

[MIT](LICENSE). Emoji names and tags come from [emojibase](https://github.com/milesj/emojibase), also MIT. See [THIRD_PARTY.txt](THIRD_PARTY.txt).
