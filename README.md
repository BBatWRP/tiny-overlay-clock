# EdgeClock

A lightweight, minimal, and modern digital clock for Windows, designed to sit unobtrusively on the edge of your screen. 

EdgeClock blends seamlessly into your desktop environment, providing time without the clutter. Built with raw Win32 APIs for maximum performance, it features smart auto-hiding, deep RAM optimization, and a sleek configuration interface.

---

## 🚀 Features

* **Edge-Clinging Design**: Snaps to the bottom-right of your screen by default, blending into your current workflow.
* **Multi-Monitor Aware**: Automatically follows the monitor hosting your taskbar. A monitor you pick that is later unplugged is remembered and shown as "(not connected)" rather than silently reset.
* **Smart Auto-Hide**: Slides out of view on hover, when a raised taskbar would cover it (any edge), or when an app goes fullscreen **on the clock's own monitor** — a fullscreen video on another display leaves it alone, and it comes straight back when you alt-tab out of a game. Detected via the Windows shell (D3D games, F11 fullscreen, presentation mode) plus a check of the window actually covering that monitor; overlays and click-through windows never count.
* **Works With Any Taskbar**: With auto-hide the clock sits at the very edge; with an always-visible taskbar it sits right beside it instead of being hidden behind it.
* **Custom Time Format**: Pick a preset (24-hour, 12-hour, with seconds, with date) or write any `strftime` pattern yourself — the box turns red while the pattern is invalid.
* **Text Effects**: Outline, Soft Shadow, Glow, or a translucent Pill plate — with adjustable strength.
* **Any Corner, Any Monitor**: Place the clock in any of the four corners, on the monitor of your choice.
* **Opacity Control**: Blend the clock into your wallpaper at 20–100% opacity, with a fade on every slide.
* **Live Preview**: Every setting applies instantly as you change it; Cancel restores everything.
* **English / ไทย**: The interface follows your Windows language, or you can pick one from the tray menu. In Thai, day and month names in the clock (`%a`, `%b`, date presets) are Thai too.
* **Portable Settings**: Export and import your configuration from the tray menu.
* **Extreme Efficiency**:
  * Integrates with Windows EcoQoS to minimize CPU impact and battery drain.
  * Wakes only on the second/minute boundary the display can actually change on — not on a fixed poll.
  * Animation only moves and fades the picture the window already holds, so sliding and fading cost no drawing work.
  * While hidden it stops keeping time altogether — there is nothing on screen to keep current, so the clock redraws on the way back into view instead, and only if the time moved on. Hidden by the tray menu, it runs **no timers at all** and sleeps until you ask for it back.
  * Returns its memory to the OS immediately after every redraw, and releases the render surface itself while hidden, so the resident set sits around **0.8 MB**, private memory under **3 MB**, and the whole executable is only 95 KB.
  * Loads just the one font file it draws with instead of indexing every installed font, and re-shows itself after a hide without redrawing when the time has not changed.
  * Measured against v1.5: **~60% less CPU and ~90% less memory** while idle.
* **Modern Settings Interface**: A dark-themed configuration dialog that opens on the monitor you're using, scales correctly at any display scaling, and works fully from the keyboard.
* **Fully Customizable**:
  * **Typography**: Select any installed system font and tweak size easily.
  * **Colors**: Personalize the text and outline colors to match your wallpaper.
  * **Animation Control**: Adjust the slide duration — time-based easing stays smooth even under heavy CPU load.
  * **Positioning**: Fine-tune the X and Y offsets with a slider (±100 px) or type any value for precise alignment.
* **Automatic Updates**: Once a day EdgeClock checks GitHub for a new release and shows a notification; one click downloads and installs it (the clock restarts by itself). You can also pick **Check for Updates** in the tray menu. The check runs in a separate short-lived process, so the clock itself stays as light as before. Every release is digitally signed, and the updater only installs a file carrying EdgeClock's own signature, so a tampered or substituted download is refused.
* **Single Instance Lock**: Ensures only one clock process runs at a time to prevent resource overlap.
* **Zero Dependencies**: Built pure and statically linked—no heavy frameworks like .NET or Electron required.

---

## 🏗️ Architecture & Tech Stack

EdgeClock is designed to be as close to the metal as possible to guarantee unparalleled performance on all Windows machines.

**Tech Stack:**
* **Language**: C++ (C++11/C++14 target)
* **Graphics**: GDI+ (Rendering engine)
* **System API**: Native Win32 API
* **Build System**: MinGW (g++) / Inno Setup (for installers)

**Architecture Overview:**
```mermaid
graph TD
    A[WinMain Entry Point] --> B{Single Instance Check}
    B -- Exists --> C[Wake Existing Instance & Exit]
    B -- New --> D[Load Config from Registry]
    D --> E[Enable EcoQoS & RAM Trim]
    E --> F[Initialize GDI+ & System Tray]
    F --> G[Message Loop & Timers]
    
    G -->|Armed to next boundary| H[Update Time]
    G -->|Adaptive 120-1000ms| I[Check Window Status & Mouse Hover]
    G -->|Timer 16ms| J[Process Smooth Slide Animation]
    G -->|WinEvent hooks| I
    
    H --> K[Update Layered Window Content]
    I -- Collision Detected --> L[Trigger Slide Down]
    I -- Area Clear --> M[Trigger Slide Up]
    
    L --> S[Park: stop clock timer \n free surface]
    M --> T[Redraw only if the time changed]
    
    K --> N[SetProcessWorkingSetSize \n Trim RAM]
    
    O[System Tray Context Menu] --> P[Show Settings UI]
    P --> Q[Save Config to Registry]
    Q --> R[Recalculate Bounds & Redraw]
```

---

## 🛠️ Getting Started

### Installation Options

**Option 1: Windows Installer (Recommended)**
1. Navigate to the [Releases](https://github.com/BBatWRP/tiny-overlay-clock/releases) page.
2. Download `EdgeClockSetup_v1.8.0.exe` (or the newest `EdgeClockSetup_v*.exe`).
3. Follow the installation wizard. Upgrading? Just run it: the installer closes a running EdgeClock, updates it in place, starts it again, and keeps your settings.

**Option 2: Portable Executable**
1. Download `EdgeClock.exe` from [Releases](https://github.com/BBatWRP/tiny-overlay-clock/releases).
2. Place it anywhere on your system and run it.

### Usage

1. Launch `EdgeClock.exe`. The clock will appear smoothly in the bottom-right corner.
2. **Right-click** the EdgeClock system tray icon to access the menu, or **left-click** it to open Settings directly.
3. In **Settings** you can customize font, size, colors, time format, effects, opacity, corner, monitor, offsets, and animation speed — changes preview live as you adjust them.
4. Toggle **Run on Startup** to have EdgeClock launch automatically when you log into Windows.

---

## 💻 Building from Source

EdgeClock is simple to build with minimal dependencies. 

**Prerequisites:**
* MinGW (with `g++`) or MSVC.
* Inno Setup (if you wish to build the installer).

**Build Instructions (MinGW):**
```bat
# 1. Compile the resource file
windres EdgeClock.rc -o resource.o
# 2. Compile the executable
g++ -o EdgeClock.exe EdgeClock.cpp resource.o -Os -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections -Wl,--gc-sections -s -lgdi32 -luser32 -lgdiplus -lcomdlg32 -lole32 -luuid -mwindows -ldwmapi -lcomctl32 -luxtheme -static
```

Alternatively, just double-click `build.bat` included in the root directory.

**Checks:** run `check.bat` before a release. It runs two warning passes, a GDI handle-pairing audit, and `tests/selftest.cpp` (placement, taskbar overlap, time formats, Thai day names). It is offline and needs nothing beyond MinGW.

---

## 🤝 Contributing

Contributions are heavily encouraged! If you have an idea to improve performance, add new styling options, or fix a bug:
1. Fork the repository.
2. Create your feature branch (`git checkout -b feature/AmazingFeature`).
3. Commit your changes (`git commit -m 'Add some AmazingFeature'`).
4. Push to the branch (`git push origin feature/AmazingFeature`).
5. Open a Pull Request.

---

## 📜 License & Credits

**PolyForm Noncommercial License 1.0.0**  
Free for personal and non-commercial use.  
**NOT FOR RESALE.**  
[View Full License](LICENSE)

* **Concept & Development**: BBatWRP (Bat)
* **AI Assistance**: Code architecture, modern UI refactoring, registry logic, and extreme performance optimization (EcoQoS & RAM Trimming) provided by **Google Gemini** & Claude.
