# EdgeClock

## Overview
EdgeClock is a lightweight, single-file Win32 desktop clock application written in C++. It displays the current time (HH:MM) in the bottom-right corner of the screen with a transparent, outlined text overlay. The clock auto-hides when fullscreen apps are detected or the taskbar is raised, using smooth slide animations.

## Architecture
This is a **single-file Win32 application** (`EdgeClock.cpp`, ~3,100 lines). All logic resides in one `.cpp` file with no external dependencies beyond the Windows SDK and GDI+.

### Key Components
Line numbers drift with every change — search for the name instead.

| Component | Purpose |
|---|---|
| `Defaults` / `Config` namespaces | Factory defaults (the only copy) and live settings |
| `ClampConfig` | Repairs out-of-range / NaN values; used by load, import and the Settings dialog |
| `SaveConfig` / `LoadConfig` | Persist settings to `HKCU\Software\EdgeClock` (typed `RegGetValue` reads) |
| `IsStartupEnabled` / `SetStartup` | Manage "Run on Startup" via `HKCU\...\Run` registry key |
| `BuildClockPath` / `RenderClock` / `UploadClock` / `PresentClock` | Glyph path once per update → DIB → one content upload; frames move/fade with `hdcSrc = NULL` |
| `HookTray` / `PauseTrayHook` / `ResumeTrayHookIfIdle` | Taskbar `LOCATIONCHANGE` hook, lifted while the pointer moves over the bar |
| `RecalculateAll` / `RefreshClockText` | The only draw path, and the only correct way to request one |
| `ShowContextMenu` | System tray right-click menu |
| `SettingsWndProc` / `DoSettingsDialog` | Dark-themed modal settings dialog with live preview |
| `LoadControls` | Config → every dialog control (open, Defaults, preset, Import); preview off while filling |
| `FormatSettings` / `ParseSettings` | key=value text shared by Export/Import and presets |
| `ListPresets` / `SavePreset` / `LoadPreset` / `DeletePreset` | Named presets in `HKCU\Software\EdgeClock\Presets` |
| `EvaluateVisibility` | Auto-hide logic (hover, taskbar, fullscreen) |
| `WindowProc` | Main window procedure: timers, animation |
| `EnableEfficiencyMode` | Enables EcoQoS / IDLE priority for power efficiency |
| `WinMain` | Entry point: single-instance mutex, init, message loop |

### Timer System
- **Timer 1** (120/500/1000ms, adaptive — `ArmLogicTimer`): visibility safety net
  behind the WinEvent hooks. Snappy near the cursor, relaxed otherwise, stopped
  entirely while manually hidden.
- **Timer 2** (boundary-armed — `ArmClockTimer`): clock text. Armed for the next
  second/minute boundary rather than polled, and **killed outright while
  hidden** — nothing is on screen to keep current, so the redraw happens on the
  way back in instead (`StartSlide` → `RefreshClockText`).
- **Timer 3** (16ms, `Config::refreshRate`): animation tick. USER timers round up
  to the 15.6 ms tick, and under IDLE + EcoQoS SetTimer(16) measured 28-29 ms
  (~35 fps, ~8 frames per 200 ms slide). 15 would give ~60 fps for twice the
  frame wakeups; left at 16 on purpose.
- **Timer 4** (100ms, only during exit): `RequestQuit` retry while a modal is
  being closed. Never armed otherwise.
- **Timer 5** (60 s after start, then 24 h): update check. Only spawns
  `EdgeClock.exe /checkupdate`; one wakeup a day.

While manually hidden all three timers are off: the process sleeps in
`GetMessage` until a tray click or a WinEvent.

### The one rule for the clock text
`RecalculateAll` is the only function that draws, so it is the only function
that writes `g_lastRendered` — the string in the bitmap the window holds. Do not
keep a second "last time I saw" copy at a call site; that is what the pre-v1.7
code did and the two drifted. `RefreshClockText()` is the only correct way to ask
for an update: it renders when the string changed **or** nothing valid was ever
uploaded, and is a no-op otherwise. The window keeps its bitmap while parked
hidden, so a hide/show in the same minute costs no render.

### Configuration Storage
All settings stored in Windows Registry at `HKEY_CURRENT_USER\Software\EdgeClock`. Startup auto-run registered at `HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Run`.

## Build
```bat
windres EdgeClock.rc -o resource.o
g++ -o EdgeClock.exe EdgeClock.cpp resource.o -Os -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections -Wl,--gc-sections -s -lgdi32 -luser32 -lgdiplus -lcomdlg32 -lole32 -luuid -mwindows -ldwmapi -lcomctl32 -luxtheme -static
```
Or run `build.bat` (the line above without its warning flags). For a release
run `package.bat`: build + signed installer in `Output\`. Requires MinGW with `g++` and `windres`.

`build.bat` compiles with `-Wall -Wextra` and the tree is warning-clean, so any
warning that appears is new and worth reading.

### Build flags are load-bearing (all measured)
| Flag | Why |
|---|---|
| `-Os` | The build previously had **no** `-O` flag at all. Smaller code means fewer resident pages *and* faster execution — it paid for the aggressive trim on its own. |
| `-fno-exceptions -fno-rtti` | Nothing here throws, catches, or uses `typeid`/`dynamic_cast`. Drops most of the static C++ runtime: 270 KB → 166 KB. |
| `-ffunction-sections -fdata-sections -Wl,--gc-sections -s` | Discards unreferenced code and symbols. |

Exe size across the three steps: **688 KB → 270 KB → 166 KB** (−76%).
v1.7.3 measured 123,392 bytes; v1.8 is 94,720 (printf engine removed, see below).

**printf family: msvcrt forms only.** libstdc++'s `os_defines.h` forces
`__USE_MINGW_ANSI_STDIO=1` (`-D...=0` is a no-op), which routes `fprintf` and the
C++ `swprintf`/`_stprintf` overloads to MinGW's own formatter (pformat + gdtoa):
~36 KB, 29% of the exe. Use `FormatTo` (wide) or `_snprintf` (narrow).
`check.bat` fails the build if `__mingw_pformat`/`__gdtoa` get linked back in.
msvcrt rounds exact halves up (`%.1f` of 0.25 → "0.3").

**Measured, no gain:** `-Oz` −1 KB, `-flto` 0, `-fno-ident`/`-fmerge-all-constants`/
`--build-id=none` 0. Dropping unwind tables saves 1 KB but loses x64 stack walking
for crash dumps — rejected. GNU ld has no `--icf`.

### Memory strategy (measured, do not "optimise" further without re-measuring)
`SetProcessWorkingSetSize(-1, -1)` runs immediately after every render (inside
`RecalculateAll`) and when the clock goes hidden. Because a render happens at
most once a minute, the pages it returns are only faulted back once a minute.
Exception: formats that show seconds (`FormatHasSeconds`: `%S`, `%X`, `%c`)
render every second, so they skip the per-render trim and only trim on park.

**The price of the per-render trim (re-measured v1.8, kept anyway):** a redraw
right after a trim costs ~4.2 Mcycles and ~500 soft faults; without the trim it
is ~1.5 Mcycles and ~1 fault, but the working set settles at ~2.0–2.4 MB instead
of < 1 MB. That is ~2.7 Mcycles/min, roughly 5–10% of idle-visible CPU. The
sub-1 MB target was kept deliberately; this is the number to weigh if it changes.

**Where the CPU actually goes (measured v1.8 with a WH_GETMESSAGE probe):**
idle-visible, the only wakeup is timer 1 (2/s). Each tick costs ~3 context
switches, of which ~2 are the platform floor for any timer wakeup on this
machine; the clock's own per-tick work is a few µs. Active use dominates:
slides, hide/show cycles and pointer motion over the taskbar (see v1.8).

**Font loading (v1.8):** `new FontFamily(name)` makes GDI+ enumerate every
installed font (~1,100 here): ~85 ms warm / ~1.1 s cold at startup and ~1.4 MB
commit never released. `GetFontFamily` now loads only the configured face file
into a `PrivateFontCollection` (`FindFaceFile`: DirectWrite GDI interop, dwrite
via GetProcAddress) when that exact face exists — same GDI family name, weight
and slant, no simulation, one local file — else it falls back to the installed
collection exactly as before. `FontStyleFor` skips `IsStyleAvailable` for the
private family (it would claim every style). Verified: 13 fonts × 4 weights ×
digits/Thai = 104 outline comparisons against the old path, 0 differ. Glyph
fallback still works (GDI+ then builds the full index itself, today's cost).
Measured: first family 9 ms / +540 KB; live private bytes 4.3 → 2.9 MB, peak
WS 18.8 → 14.4 MB.

**Rejected after measurement:** shutting GDI+ down between renders
(`GdiplusShutdown` + restart per minute). It saved only ~90 KB — the trim already
returns GDI+'s heap pages — while nearly doubling CPU (78 ms → 141 ms per 150 s).
`GdiplusEnsure()` remains as a one-time lazy init; there is deliberately no
matching release.

**Re-measured v1.14.1 (2026-12-11), visible, 65 s at 1 Hz:** private working
set (Task Manager's "Memory") min 96 / avg 167 / max 576 KB (the max is the
minute render, trimmed at once); WS 712 KB is mostly shared DLL pages; commit
2.7 MB is trimmed out, not resident. Nothing left to cut without the GDI trade
below. On this machine Windhawk injects windhawk.dll + libc++/libunwind (and
its threads) into every process: exclude them before blaming EdgeClock.

**CPU re-measured v1.14.1 (same day), visible, cursor mid-screen:** 17-58
Mcycles/min (QueryProcessCycleTime, three 60 s runs; ~0.01-0.03% of one core),
main thread ~4 context switches/s, the other threads 0. Cost is timer 1's
500 ms hover poll + the per-minute render/trim. Both remaining cuts are trades,
not wins: a longer far-poll (hover-hide reacts later to a fast flick toward
the clock; distance-scaled intervals only help when the cursor is > ~1200 px
away), or dropping the per-render trim (-2.7 Mcycles/min, RAM ~167 KB ->
~2 MB). Hover needs polling: there is no cheap cursor event (see v1.8 flood).

**Untried, and a real trade-off:** replacing GDI+ with plain GDI
(`BeginPath`/`StrokeAndFillPath`). It would remove gdiplus.dll's resident heap
entirely, but GDI does not antialias paths the way GDI+ does, so glyph quality
would drop unless rendering at 4× and downsampling — which spends back the CPU
and memory saved. Soft Shadow/Glow would need reimplementing with `ExtCreatePen`.

### Checks before a release
Run `check.bat` (`check.bat --no-pause` when scripted; `build.bat` takes the
same switch). It is free, deterministic and offline — four stages:
1. `-Wall -Wextra` syntax pass
2. stricter pass: `-Wshadow -Wformat=2 -Wnull-dereference -Wcast-align` at `-O2`
   (`-Wnull-dereference` needs optimisation to see the data flow)
3. GDI/handle pairing audit (`GetDC`/`ReleaseDC`, `CreateCompatibleDC`/`DeleteDC`,
   `CreatePopupMenu`/`DestroyMenu` — the last may legitimately differ because
   `DestroyMenu` recursively frees attached submenus)
   …plus the printf-engine guard (builds with `build.bat`'s flags — without
   `--gc-sections` unused inline wrappers stay linked — and greps `nm`).
4. `tests/selftest.cpp` — `#include`s the real `EdgeClock.cpp` and asserts the
   logic that has regressed before: work-area placement, taskbar overlap,
   time-format validation, Thai day names, clamping, the Run-key read. Add a
   case when touching any of these. Built with `-O1 -D_FORTIFY_SOURCE=2
   -fstack-protector-strong` and UBSan in trap mode, so an overrun aborts the
   test instead of passing (that is how the `IsStartupEnabled` overflow was found).

Notes: `g++ -fanalyzer` is a no-op here — GCC's static analyzer only supports C,
not C++. Extra analysers live outside the repo in `D:\Tools` (not in `check.bat`):
- cppcheck 2.13: `D:\Tools\msys-extra\mingw64\bin` (needs `C:\msys64\mingw64\bin` on PATH)
- clang-tidy 23 and ASan: `D:\Tools\llvm-mingw-20261117-ucrt-x86_64\bin`.
  LLVM 18's ASan cannot hook ntdll on Windows build 26300; 23 can. Under ASan,
  private bytes climb because of the 256 MB free quarantine — run with
  `ASAN_OPTIONS=quarantine_size_mb=0` before calling anything a leak.
- Dr. Memory 2.6 crashes on build 26300 even for hello world — not usable here.
Measured 2026-11-25 (v1.8 + Run-key fix): cppcheck and clang-tidy
(analyzer/bugprone/cert) report only false positives and style; an ASan+UBSan
harness (270k time formats, 3,000 hostile registry configs, 44k renders) is clean,
with GDI/USER handles and private bytes flat. Keep both `.bat` files pure ASCII
with CRLF endings: a UTF-8 em dash in a `REM` line once made `cmd` print
`'M' is not recognized`.

### Linked Libraries
`gdi32`, `user32`, `gdiplus`, `comdlg32`, `ole32`, `uuid`, `dwmapi`, `comctl32`, `uxtheme` — all statically linked; each is actually used.

## Key Files
| File | Purpose |
|---|---|
| `EdgeClock.cpp` | Entire application source |
| `EdgeClock.rc` | Resource script (icon, manifest, version info) |
| `EdgeClock.exe.manifest` | Application manifest for Common Controls v6 |
| `EdgeClock.iss` | Inno Setup installer script |
| `build.bat` | One-click build script |
| `check.bat` | Pre-release checks (4 stages, see above) |
| `sign.bat` | Authenticode-signs one file with the EdgeClock key (skips if the key is absent) |
| `package.bat` | Release build: signed exe, then signed installer + uninstaller |
| `EdgeClock_codesign.cer` | Public half of the signing key (for checking signatures; no private key) |
| `tests/selftest.cpp` | Offline logic self-test, run by `check.bat` |
| `clock_23989.ico` | Application icon — 16/20/24/32/40/48/64/128 px, so the tray gets an exact size at every DPI. 16–32 px are uncompressed 32bpp DIB (AND mask from alpha), 40+ PNG: user32 decodes PNG frames through WIC, which loaded IconCodecService + WindowsCodecs for the life of the process (~170 KB). Keep the small frames DIB. |

## Important Patterns
- **Layered Window**: Uses `WS_EX_LAYERED | WS_EX_TRANSPARENT` for click-through transparent overlay
- **GDI+ GraphicsPath**: Text rendered as outlined path (not plain DrawString) for border effect
- **Single Instance**: Uses a named mutex `EdgeClock_GlobalInstance_Mutex`
- **RAM Trimming**: Calls `SetProcessWorkingSetSize(-1, -1)` after init, each minute redraw, and when the clock parks hidden

## Known Issues / Limitations
- Font weight is limited to the styles GDI+ exposes (Regular/Bold/Italic/Bold Italic); Light/Thin requires picking a separate family such as "Segoe UI Light"
- Fade during slide is always on (not configurable)
- Localization covers English and Thai only

## Recent Fixes
- Log path is `%LOCALAPPDATA%\EdgeClock\EdgeClock_Log.txt`, timestamped (next to the exe failed silently under Program Files)
- Startup registry path is now quoted for paths with spaces
- `IsStartupEnabled` checks the stored path contains `edgeclock.exe` (substring check, not a full path match against the current exe). Reads with `RegGetValue(RRF_RT_REG_SZ)`: a non-terminated REG_SZ that filled the buffer used to overrun the stack
- Settings dialog GDI resources properly nulled after deletion (was use-after-free)
- Settings class brush uses stock object (was leaked)
- Size presets now persist to registry via `SaveConfig()`
- `WM_ENDSESSION` handler for graceful shutdown/logoff cleanup
- Mutex handle properly closed on exit
- Manifest declares PerMonitorV2 DPI awareness
- Settings dialog GDI brushes/font freed in `WM_DESTROY` (was `WM_CLOSE`, leaked on Save/Cancel)
- "Defaults" button only updates temp/UI state — Cancel after Defaults no longer mutates live config
- Save clamps font size (4–200) and outline width (0–50) against invalid input
- Slide animation distance includes `offsetY` so duration matches the configured value

## Recent Improvements (2026-07)
- **Multi-monitor**: clock positions on the monitor hosting the taskbar (`UpdateScreenMetrics`)
- **Fullscreen detection**: `SHQueryUserNotificationState` (D3D fullscreen / presentation / F11) + per-monitor rect fallback
- **Taskbar edge-aware**: only a bottom taskbar triggers auto-hide (`ABM_GETTASKBARPOS`)
- **Custom time format**: `Config::timeFormat` (strftime, validated) — supports seconds, 12h, date
- **Opacity setting**: `Config::opacity` (20–100%) via `SourceConstantAlpha`
- **Live preview**: settings apply instantly; Cancel/X restores a snapshot taken at dialog open
- **Time-based animation**: wall-clock progress + ease-out cubic (immune to timer jitter under IDLE priority)
- **Tray icon survives Explorer restart** (`TaskbarCreated` re-registration)
- **Left-click tray icon opens Settings**; `WM_DPICHANGED` handled
- Removed auto-recreation of Start Menu shortcut (installer owns it)
- `WM_DRAWITEM` button painting deduplicated into `DrawDarkButton`

## v1.6 — Performance rework + UX (2026-07-25)
**Rendering core** — the expensive GDI+ work is separated from presentation:
- `BuildClockPath` builds the glyph outline **once** per update; both sizing and
  drawing use it, and `GetBounds` gives an exact fit (the old code measured with
  a point-size font but drew with pixel em sizes, so windows were oversized)
- The rendered text lives in a cached 32bpp DIB (`EnsureSurface`/`RenderClock`);
  `PresentClock` is a single `UpdateLayeredWindow` that moves, resizes and
  blends in one call — so slide + fade cost **no** GDI+ work per frame
- `FontFamily` is cached and rebuilt only when the font name changes

**Wakeups** — `ArmClockTimer` schedules the text timer for the next second/minute
boundary instead of polling every 1000 ms (60 wakeups/min → 1), drops to
once-a-minute while hidden, and the logic tick no longer makes cross-process
shell calls (taskbar edge is derived geometrically; `SHQueryUserNotificationState`
is throttled to foreground changes or every 5th tick). Timer 1 stops entirely
while manually hidden. Working set is trimmed when going hidden, after the
Settings dialog closes, and every 10th minute — not every minute.
Measured vs v1.5.0, both hidden for 60 s: **CPU 125 ms → 47 ms, working set
5.2 MB → 0.5 MB**.

**Features**: Pill effect mode, font weight, effect intensity (`fxIntensity`),
corner selection (4 corners), explicit monitor selection, fade during slide,
English/Thai localization (`ApplyLanguage`/`L()`), settings export/import
(UTF-16 key=value file via the tray menu).

**Settings dialog**: DPI-scaled (`QueryDpi`/`DS()` — required because the
manifest declares PerMonitorV2, so Windows does not scale it for us), two-column
layout with section headers and separator lines, full keyboard navigation
(`WS_TABSTOP` + `IsDialogMessage`, Enter→Save, Esc→Cancel, focus rectangles).

**Other**: log file rotates at 32 KB; `ClampConfig` centralises range checks;
`WM_APP+1` from a second instance now un-hides the clock.

## v1.7 — stale-time fix + idle footprint (2026-08-03)
**The bug**: after any hidden period the clock slid back in showing the time
from when it hid, for up to a full minute. v1.6 moved the text timer to
boundary-arming, and `StartSlide(STATE_SLIDING_UP)` only *armed* that timer —
animation frames re-blit the cached surface, so nothing redrew until the next
boundary. Fixed by rendering on the way in (`RefreshClockText`), not scheduling.

**Leap second could freeze the clock for 24 days**: `ArmClockTimer` computed
`(60 - st.wSecond) * 1000 - st.wMilliseconds` in `UINT`. Windows reports
`wSecond == 60` during a leap second when leap-second support is enabled, so the
expression wrapped to ~4.29e9 ms and `SetTimer` clamped it to
`USER_TIMER_MAXIMUM` (24.8 days). Now computed signed and clamped to
[50, 61000] — the largest legitimate value is 60035, so the clamp only ever
catches a slip.

**Idle footprint**: timer 2 is killed while hidden (was 1 pointless wakeup/min),
and the surface DIB is freed when the clock parks hidden and rebuilt on the way
in. The DIB is `w * h * 4` — ~7 KB at the default 24 px, ~400 KB at the 200 px
maximum, so this scales with font size. The boundary guard also went 20 ms → 35 ms
(past the ~15.6 ms timer granularity) so an early fire no longer costs a
re-arm tick.

**Ordering that mattered** (obsolete since v1.8, where frames never read the
DIB): the park cleanup (`FreeSurface`) had to run *after* the final
`PresentClock` of the slide-down, or that call was a no-op and stranded the
clock one frame short of hidden.

**Also**: `WM_POWERBROADCAST` (`PBT_APMRESUMEAUTOMATIC`/`PBT_APMRESUMESUSPEND`)
corrects the text on resume instead of waiting for a timer armed against
pre-sleep ticks — the sibling of the existing `WM_TIMECHANGE` handler.

**Deliberately not done**: unhooking the WinEvent hooks while manually hidden.
`EvaluateVisibility` early-returns in two compares in that state, so the saving
is noise, and it adds a way for the clock to never come back.

## v1.7.2 — review fixes (2026-11-22)
**Placement is anchored to the work area** (`g_work`), not the monitor rect.
Identical with an auto-hide taskbar (verified: work area == monitor here). With
an always-visible taskbar the clock now sits beside it; before, the bar counted
as "raised" forever and a bottom-corner clock never appeared.

**Taskbar hide is one overlap test** (`TrayCoversClock`): the bar's rect,
shrunk by `taskbarThreshold` so the auto-hidden 1-2 px sliver does not count,
intersected with the clock's visible rect. Covers every docking edge — a raised
right-hand bar over a right-corner clock used to be ignored.

**Fullscreen is scoped to the clock's monitor.** `CoversClockMonitor` (exact
`EqualRect` with `g_mon` — "contains" would match every maximised window, which
overhangs by its border) runs per tick on the foreground window. The throttled
slot (foreground change / every 5th tick) adds `SHQueryUserNotificationState`
— D3D only counts if the foreground window is on our monitor; presentation
mode stays global; `QUNS_BUSY` is ignored (measured: Windows keeps reporting
it while a fullscreen game sits minimised, so the clock stayed hidden after
alt-tabbing out; the rect checks catch real borderless fullscreen) — and `TopWindowCoversClockMonitor`, a z-order walk for a
fullscreen window on our monitor while focus is elsewhere. It uses rect tests,
not `WindowFromPoint` (which sends `WM_NCHITTEST` cross-process and can stall
on a hung app), and skips tool/no-activate/click-through/cloaked windows so
overlays never count. Measured: no CPU change at the 15.6 ms resolution.

**Settings dialog**: created on the cursor's monitor (DPI is read in
`WM_CREATE`, so `CW_USEDEFAULT` on the primary gave the wrong scale) and
hidden until laid out; handles `WM_DPICHANGED` by rescaling every child by
new/old (combos use their list height) and resizing via
`AdjustWindowRectExForDpi`. Custom format box: `EM_LIMITTEXT 31`, red when
invalid (`g_fmtInvalid`). Font picker: no `CF_EFFECTS` (its options were
ignored); face only (`FontFaceOnlyHook` hides style/size/script,
which duplicated Weight and Size; `CF_NOSIZESEL` only clears a selection). Monitor combo entries
carry the monitor number as item data, so an unplugged saved monitor is listed
as "(not connected)" instead of silently becoming Auto on Save.

**Other**: tray icon via `LoadImage` at `SM_CXSMICON` (not `LoadIconMetric`:
static-linking it stops the exe loading without comctl32 v6 — measured
`STATUS_ENTRYPOINT_NOT_FOUND`). Thai mode sets `LC_TIME` to
`Thai_Thailand.874` (msvcrt rejects `th-TH`; English must be `"C"`, it rejects
`en-US` too) — `LC_NUMERIC` is deliberately untouched so `_wtof` keeps `.`.
`g_uiBusy` blocks tray clicks while Import/Export dialogs are up. Installer
removes the Run value on uninstall even when the app (not the installer task)
created it.

**Found by driving the real UI** (after the review fixes above):
- `TrayCoversClock` intersects the clock with `g_mon` first. A negative
  `offsetY` pushes the window past the screen edge, and that invisible strip
  "touched" the auto-hidden sliver, so the clock never came back. Covered by
  a self-test case.
- Arrowing onto "Custom…" in the Format list moved focus into the box and
  closed the list, so the next Enter hit Save. Focus now moves on
  `CBN_CLOSEUP` via `SetFocus` (`WM_NEXTDLGCTL` does nothing here: this is a
  plain window, not a dialog, so there is no dialog manager to handle it).
- `ImportSettings` returns 1/0/-1; a cancelled picker used to return true and
  announce "Settings imported."
- The Settings dialog may open without focus when another app holds the
  foreground lock (posted command, not a click): Windows refuses
  `SetForegroundWindow`. Harmless; a tray click is user input and is allowed.

## v1.7.3 — upgrade without closing the clock (2026-11-23)
**The flaw**: `AppMutex` made Setup stop with "EdgeClock is currently
running… close it, then OK" before the wizard opened, and a silent install
simply aborted (`CloseApplications` never got a chance: the mutex check comes
first).

**Installer** (`[Code]` in `EdgeClock.iss`): no `AppMutex`. `PrepareToInstall`
(after the user clicks Install, so cancelling the wizard leaves the clock
alone) posts `WM_COMMAND ID_MENU_EXIT` — the tray's own Exit, which every
version handles — and waits up to 5 s for the mutex. `[Run]` restarts it when
it was running (`ClockWasRunning`, silent installs too, `runasoriginaluser` so
it is not elevated); a fresh install keeps the usual checkbox. If it will not
close, Setup stops on the Preparing page with a message, before touching files.

**Uninstaller**: `unins000.dat` keeps the `AppMutex` of every earlier install,
so dropping the directive does not reach existing installs. The clock is closed
in `CurUninstallStepChanged(usAppMutexCheck)`, which runs after "Are you
sure?" (verified: answering No leaves it running) and just before that stale
check; `Abort` there if it will not close.

**App**: `ID_MENU_EXIT` goes through `RequestQuit`. Destroying the main window
under a running modal loop (Settings, a font/colour/file picker, a message
box) unwound that loop into a dead window after `GdiplusShutdown`. Now the
innermost modal gets `WM_CLOSE` (= Cancel; Settings reverts its preview) and
timer 4 retries until none is left. `EndMenu` cancels a tracking tray menu.

**Verified on a real install**: 1.7.2 running → 1.7.3 silent (back as 1.7.3,
not elevated); upgrade with Settings open, with the font picker over Settings,
with the Import dialog open (all closed cleanly, nothing left behind); not
running → not started; uninstall while running (closed in 300 ms, Run value
removed); reinstall. No crash/hang events. Note for scripted tests:
`Start-Process -Wait` also waits for the relaunched clock (a child), so use
`$p.WaitForExit()`; and PowerShell passes `$null` to a `string` P/Invoke
parameter as `""`, so `FindWindowW(class, $null)` never matches a titled window.

## v1.8 — measured performance pass (2026-11-24)
Found by probing the live clock (WH_GETMESSAGE/WH_CALLWNDPROC counting hook,
per-thread context switches, QueryProcessCycleTime) and a harness that
`#include`s the real `EdgeClock.cpp` and drives its render/park paths on a
private off-screen window. Idle-visible was already at the floor; active use
was not.

**Show after a park no longer re-renders.** The park cleanup freed the DIB and
cleared `g_lastRendered`, so every show after a hide longer than the 200 ms
slide (every taskbar raise, every hover) did a full cold GDI+ render right after
the park trim: 4.6-7.6 Mcycles, ~525 faults. The window keeps its own bitmap, so
now: `UploadClock` sends content once per render, `PresentClock` moves/fades
with `hdcSrc = NULL` (MSDN: allowed when shape and content do not change;
~20% cheaper per frame), and parking frees the DIB but keeps `g_lastRendered`.
Show with the same text: **0.4-0.5 Mcycles, ~38 faults**. Live hover cycle:
**~47 -> ~16 Mcycles, ~805 -> ~217 faults**. The DIB stays cached while
visible: freeing it after every upload made each redraw 6-22% dearer.

**Cursor-event flood over the taskbar.** The tray-thread `LOCATIONCHANGE` hook
also gets `OBJID_CURSOR` for every pointer move over a taskbar window (cursor
events belong to the thread under the pointer; no hook filter excludes them).
Measured: 60-125 moves/s cost **5.5-12 Mcycles/s, 10-25x idle**. The first
cursor event now unhooks (`PauseTrayHook`), timer 1 runs at 120 ms meanwhile
and watches the bar, and `ResumeTrayHookIfIdle` re-hooks once the pointer is at
rest between two ticks. Live: **flat ~2.0-2.4 Mcycles/s at any rate**, 35-41
instead of 175-367 context switches/s. Moving the pointer elsewhere on screen
never produced cursor events (verified).

**Slow-path throttle by time.** The every-5th-evaluation
`SHQueryUserNotificationState` (54 us + 1.5 context switches) also counted
120 ms ticks and taskbar event bursts, so it ran every 600 ms near the clock. Now 5th call AND >= 2.5 s.

**Exe 123,392 -> 94,720 bytes** (printf engine removed; the icon adds 4.6 KB,
font loading 2 KB), **WIC no longer loaded** (icon small frames as DIB), **one
font file loaded instead of the installed-font index** (see Memory strategy).
Private bytes of a fresh start 4.3-5.2 MB -> 2.9 MB; peak WS 18.8 -> 14.4 MB.

**Checked and rejected:** SetCoalescableTimer on timer 1 (no fewer wakeups);
ABN_FULLSCREENAPP appbar instead of SHQUNS (same signal as the rect checks,
spurious on desktop focus, needs ABM_REMOVE on every exit); ImmDisableIME (IME
risk in the Settings edit box for ~0 KB resident); SuppressBackgroundThread on
GDI+ (0 switches measured); delay-loading comdlg32 (~0.1 MB, needs a dlltool
step). Leaks: none; handles/GDI/USER flat over 4.8 h uptime.

## v1.9 — named presets, General section, face-only font picker (2026-12-08)
Exe 94,720 → 101,888 bytes (presets, dialog sections, shared settings text).

Settings layout (after a UI pass the same day): a **top bar** for whole
configurations — Preset [name] [Save as] [Delete] ··· [Import…] [Export…] —
then two columns (TEXT/EFFECT | POSITION/BEHAVIOR/GENERAL), then a **footer**
with Defaults on the left and Save, Cancel right-aligned (primary first).
Reasons: presets and settings files both load/save everything, so they sit
together above the per-setting controls; the preset button says "Save as" so
there is only one "Save"; Defaults no longer sits between Save and Cancel.
All content spans `LX .. RE` (`RE = RCX + RCW`) so both margins are 16 px.
Checked in English and Thai (the longer Thai labels fit).
- Preset combo is editable (`CBS_DROPDOWN`, 31 chars): picking a name loads it
  as a live preview (Cancel reverts); typing a name + Save stores the dialog's
  current look via "Save as" (same name overwrites); Delete removes the typed/selected name.
  Enter while typing a name saves the preset, not the dialog. Each preset is
  one REG_SZ under `HKCU\Software\EdgeClock\Presets`, holding the Export text
  **without** `Language` (a look should not switch the UI language). The tray
  gets a "Presets" submenu (ids `ID_PRESET_FIRST`+, at most `kMaxPresets` = 32)
  that loads and saves in one click.
- GENERAL: Run on Startup, Language. Startup and language
  take effect on Save only. Import from the dialog is a preview
  (`ImportSettings(owner, false)`: Config only, no `SaveConfig`/`ApplyLanguage`),
  so Cancel reverts it; `g_cfgSnapshot` now includes `language` for that.
  The tray keeps its own items unchanged.
- `LoadControls` replaced the per-control value setting in `WM_CREATE` and the
  Defaults button. It must clear `g_settingsReady` while filling: each
  `SetWindowText` fires `EN_CHANGE`, and a preview mid-fill reads the controls
  not yet filled and writes their old values back over Config.
- The startup checkbox is unthemed (`SetWindowTheme(h, L"", L"")`): a themed
  checkbox ignores `WM_CTLCOLORSTATIC` text colour and drew black on dark.
- Verified by driving the real dialog: save → registry value written; type
  20 → pick preset → 32.0 back; delete → gone; Cancel → registry unchanged.

**Card look (unreleased, exe 105,472 bytes).** Each group is a rounded card
(`AddCard`/`g_cards`, painted in `PaintSettingsBackground` with GDI+
`RoundFill`) on a darker background; headings sit above their card in
`hFontHeader` (semibold). Palette is the `kUi*` constants — change colours
there only. Edits are borderless, inset in a rounded field (`FieldRect`) whose
underline turns accent on focus (`InvalidateField` on EN_SET/KILLFOCUS) and
red when the format is invalid. Buttons, swatches, the startup toggle
(`DrawToggle`, state in `GWLP_USERDATA`) and the trackbars (`DrawSlider` at
CDDS_PREPAINT) are all custom drawn; Save is the accent-filled primary.
Gotchas: `WS_CLIPCHILDREN` is required or the background paint wipes the
children; a **disabled** edit sends `WM_CTLCOLORSTATIC`, not `...EDIT`, so the
Custom box needs the field brush there too; the title bar uses
`DWMWA_CAPTION_COLOR`/`BORDER_COLOR` (Windows 11) so the system accent
colour does not paint a blue bar over the dark window.

**Themes (unreleased).** GENERAL has Theme (Follow Windows / Dark / Light,
`Config::uiTheme`) and Accent (Windows accent / Blue / Teal / Purple / Pink /
Orange, `Config::uiAccent`). Both are app preferences like Language: saved
with Save, in Export, **never in a preset**, previewed on the dialog itself
and reverted by Cancel. `FillPalette` is the only place colours are set
(`g_ui`; no hard-coded RGB in the painters); `ApplyUiTheme` rebuilds the
brushes, re-themes combos (`DarkMode_CFD` or default), sets the DWM caption
and repaints — also on `WM_SETTINGCHANGE`/`WM_DWMCOLORIZATIONCOLORCHANGED`
when following Windows. Follow Windows reads `AppsUseLightTheme`; the
Windows accent comes from `Explorer\Accent\AccentPalette` (Light2 for dark,
Dark1 for light — the shades Windows uses), fixed accents carry a darker
light-theme shade for contrast. Clock colour themes (`kClockThemes`, combo
beside the text colour) set text + effect colour together; the combo shows
"Custom" when the colours match none.

## v1.12 — offset sliders (2026-12-11)
Offset X / Y each get a row: slider (`kOffsetSlide` = ±100 px) + edit box (still
any value up to ClampConfig's ±5000). Slider → `WM_HSCROLL` writes the box, whose
`EN_CHANGE` previews; box → `TBM_SETPOS` (runs before the `g_settingsReady`
check so `LoadControls` syncs it; sends no `WM_HSCROLL`, so no loop). Signed
range needs `TBM_SETRANGEMIN/MAX`: `MAKELPARAM(-100, 100)` overflows.
v1.12.1: the mapping is quadratic (`OffsetFromSlider`/`SliderFromOffset`, integer px):
linear skipped -2, -3 while dragging (201 positions on ~90 px). The box→slider sync
leaves the thumb alone if it already maps to the value, or dragging jitters. Self-tested.

## v1.13 — automatic updates (2026-12-11)
For people the clock is shared with. **All network work is in a child process**
(`RunUpdateChild`, selected in `WinMain` by a `/` command line before the
mutex): urlmon/WinINet/TLS never load into the clock, which only arms timer 5
and calls `SpawnSelf`. Child modes:
- `/checkupdate [manual]`: deletes old `%TEMP%\EdgeClockSetup_v*.exe`, fetches
  `api.github.com/repos/BBatWRP/tiny-overlay-clock/releases/latest` (query
  string defeats the WinINet cache), parses `tag_name` (`ParseVersionTag`),
  posts `WM_APP_UPD_RESULT` (wParam = packed version or 0, lParam = manual).
- `/update <packed>`: downloads `EdgeClockSetup_vX.Y.Z.exe` from the release,
  checks `MZ` + size, runs it `/SILENT` (admin, so UAC asks; the installer's
  own close/restart handles the running clock).
Clock side: `OnUpdateResult` shows a balloon once per version (click =
`StartUpdate`, `NIN_BALLOONUSERCLICK`); the tray item reads "Update to vX" or
"Check for Updates". Own version comes from the exe's VS_FIXEDFILEINFO
(`OwnVersion`, no version.dll). Portable copy (no `unins000.exe` beside it):
opens the release page instead. Release asset names must stay
`EdgeClockSetup_vX.Y.Z.exe` and tags `vX.Y.Z`, or every installed copy stops
updating. Installer is unsigned: integrity rests on HTTPS to github.com.

## v1.14 — signed releases (2026-12-11)
`EdgeClock.exe`, the setup and its uninstaller are Authenticode-signed
(SHA-256, DigiCert RFC 3161 timestamp) by a **self-issued** key,
`CN=EdgeClock (BBatWRP)`, SHA-1 thumbprint `70B5BE01…743B`, valid to 2041. Its
private key exists only in this Windows user's store (`Cert:\CurrentUser\My`):
**lose it and installed copies can never update again** (they only accept
that key). Back it up as a password-protected PFX kept off this machine.
Because Windows does not trust the root, UAC/SmartScreen still say "Unknown
publisher"; a CA-issued certificate is the only fix for that.
The updater (`VerifyInstallerSignature`, wintrust/crypt32 loaded in the child
only) accepts a file only if its signature verifies (`WinVerifyTrust` gives
success or an untrusted-root/chaining error, never a bad digest) **and** the
signer's SHA-256 is in `kUpdSigners`. A Windows-trusted chain alone is not
accepted. To change keys: ship a release signed with the old key whose
`kUpdSigners` lists both, then switch. Verified: good → accept; one flipped
byte, unsigned, and a look-alike key with the same subject → reject.
Inno quoting gotcha: `cmd /c` strips the first and last quote, so the sign
tool is `cmd /c $q$q…sign.bat$q $f$q`. Scripts call siblings via `%~dp0`:
`cmd` here does not search the current directory.
