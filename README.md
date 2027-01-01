# InkDesk

Draw on top of anything on your Mac, keep endless whiteboards, and take notes on PDFs.
InkDesk lives in the menu bar and makes no network connections.

Built with C++17 and Qt 6.

## Features

- **Quick draw:** temporary ink on a transparent layer over your screen.
- **Whiteboard:** an endless board with themes, patterns and adjustable opacity,
  saved as `.inkboard`.
- **PDF notes:** write on a book one or two pages at a time. Your ink is saved in a
  separate `.inknotes` file and the PDF itself is not changed.
- **Tools:** brush, pen, pencil, highlighter, shapes, number stamps, text, laser
  pointer, fade pen and eraser.
- Select, move and resize what you drew, paste screenshots, undo and redo.

## Requirements

- macOS 14 or later (developed on Apple Silicon, M1)
- Xcode command line tools: `xcode-select --install`
- [Homebrew](https://brew.sh)
- CMake 3.21 or later, Ninja and Qt 6

## Build and run

```sh
brew install cmake ninja qt
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/inkdesk
```

The app starts in the menu bar. Press Option+Cmd+A to start drawing.

To run the tests: `ctest --test-dir build --output-on-failure`

## Shortcuts

| Keys | Action |
|---|---|
| Option+Cmd+A | Show or hide InkDesk (works from any app) |
| Cmd+E | Show or hide the background, whiteboard or PDF (works from any app) |
| Cmd+T | Show or hide the tools |
| Cmd+N / Cmd+O / Cmd+S | New whiteboard / open / save |
| Cmd+W | Close the whiteboard or PDF |
| Cmd+Z / Shift+Cmd+Z | Undo / redo |
| Cmd+K | Clear |
| Cmd+Q | Quit |
| P | Next brush type: brush, pen, pencil, fade pen |
| B, N, H, E | Brush, pencil, highlighter, eraser |
| A, R, D, O, S | Arrow, rectangle, diamond, oval, number stamp |
| T, L, V | Text, laser, select |
| 7 / 8 | Next colour / next width |

The first two can be changed in Settings (Cmd+,).

## Project layout

| Folder | Contents |
|---|---|
| `src/app` | Start-up, menu bar menu, global shortcuts |
| `src/ui` | Overlay window, toolbar, panels, icons |
| `src/model` | Strokes, shapes, undo history, tiles |
| `src/io` | Zip and board files |
| `src/pdf` | PDF pages |
| `src/platform/mac` | macOS window settings |
| `tests` | Tests driven by made-up pen and key events |

## Status

A learning project, still in progress. Pen tablet pressure and some trackpad
gestures have not been fully tested yet. PDF notes are being reworked.

## Credits

The toolbar design and many features were inspired by
[DrawPen](https://github.com/DmytroVasin/DrawPen) by Dmytro Vasin (MIT License).
InkDesk is a separate project, written in C++ and Qt, and is not affiliated with DrawPen.
DrawPen's licence is in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Uses the [Qt](https://www.qt.io) framework.
