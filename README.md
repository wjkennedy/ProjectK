# ProjectK

A stacking Xlib window manager with eMate-inspired controls. The desktop fills the X screen and follows root size changes. Applications open in separate floating windows by default. The root is a plain gray desktop. The menu and dock are separate X11 windows. Maximized clients respect the space they reserve, and fullscreen clients hide them until you exit fullscreen.

GreenBox opens installed Newton applications in individual X11 windows. K Files installs packages and browses the active Newton store. [Build and use GreenBox](greenbox.md).

![A 1280×800 desktop with all four native applications](session.png)

## Demo and Debian build

Run `sh demo.sh --windowed` for a nested Project K desktop with Files, K Cards, GreenBox Calculator, and the GreenBox package browser. The demo copies `~/Code/Newton/GamesCard.pccard` into a temporary directory and mounts that copy. Set `K_DEMO_CARD` to use another PC card image. If no card image exists, the demo formats a fresh flash card and opens the package browser on its internal store, which contains the RPN calculator fixture. The separate K Cards window shows a raw ATA image for card mastering. The temporary stores and images are removed when the nested desktop exits. `sh demo.sh --reference` keeps the smaller reference display.

From the `wm` directory, build the Debian container with the local `newton-re-reference` checkout and run its Xvfb smoke check.

```sh
docker build --build-context newton=../../newton-re-reference -f container/Dockerfile -t project-k-debian .
docker run --rm project-k-debian
```

The container compiles the Xlib apps and GreenBox host from source. Its smoke run creates and inspects a raw K Cards ATA image, formats a separate flash PC card, mounts it in GreenBox, installs a package in the internal store, and checks the package browser and X11 windows. This image is for build and runtime testing ahead of packaging.

## Applications

The Xlib applications install alongside the manager in `~/.local/bin`. The existing `ematewm` executable and settings path are retained for compatibility. Press **K** in the top left for Preferences.

| Program | Use |
| --- | --- |
| `k-clock` | [Analog and digital clock, alarm, timer and stopwatch](apps/clock.md). Leave Clock open for alerts. |
| `k-terminal` | Interactive shell on a PTY using [libvterm 0.3.3](third_party/libvterm/README.md). Scroll with the wheel or Shift+Page Up/Down. Drag to select, Ctrl+Shift+C/V to copy and paste. Pasted line breaks become spaces. Click **Minico** to cycle bitmap sizes when the [local font](#minico) is installed. |
| `k-files [directory]` | Double-click to open. Ctrl+L enters a path, Ctrl+N creates a folder, F2 renames, Ctrl+C/V copies a file. Right-click an item for Open, Copy, Rename, Paste, New folder, and Assist. Right-click a Newton .pkg to install or remove it. GreenBox opens the installed-package registry. Terminal opens a shell in the current folder. Select an image and press Ctrl+B to preview it. |
| `k-notes [file.enote]` | Choose Shapes (Ctrl+G) for fitted SVG. [Markdown notes, scribble erase and Assist](apps/notes.md). Right-drag for precise erasing. Ctrl+Z undoes, Ctrl+S saves, Ctrl+Shift+S saves a named copy. Text and ink autosave together in `~/K Notes` after 400 ms of idle time or at a stroke boundary after two seconds of continuous writing. Leaving the window or closing it also saves changes. Open from Files or use Ctrl+O. Text uses printable ASCII. |
| `k-cards [image.ata]` | [Create, inspect and repack Newton ATA card images](apps/cards.md). Double-click an .ata image in Files, select a store, then drop trusted Newton packages onto Cards. |
| `k-background [image]` | Open the background panel. Also available under Preferences and from Files. |
| `greenbox [options]` | Open a Newton app by symbol or .pkg, or use --install, --list, --open-name and --remove-name. K_GREENBOX_STORE selects the persistent store. |

## Minico

K Terminal reads printable ASCII from Michael Peay’s plain and bold Minico bitmaps directly from the original [PT100 Minico package on UNNA](https://www.unna.org/unnasearch/entry.php?pkey=437). The font is not bundled. Place a local copy of `minico.pkg` (32,900 bytes) in `~/.local/share/project-k/`. No emulator is required for Terminal. The standard X font handles other characters and is the fallback when the package is missing.

Click **Minico** in the toolbar to cycle 9, 10, 12 and 18 point sizes. Their cells measure 4×9, 5×10, 6×12 and 7×18 pixels. Set `K_MINICO_SIZE=12` before launch for a denser grid, or `K_MINICO_SIZE=0` for the X font. The default is 18.

## Backgrounds

Apply sets the X11 root pixmap. Set default also stores a private grayscale source and settings in `~/.project-k-background` for startup and screen changes. Full size opens a temporary layer behind X windows until clicked or closed. Rootless XQuartz can hide the X root. Use Full size or a nested desktop to see the result without changing the macOS wallpaper.

The photo path carries the entire signed rounding error rightward and resets at every row. Ordered uses an 8×8 Bayer matrix between adjacent grays. Mono uses two levels. The five binary fills select ink at 0, 25, 50, 75 or 100 percent. The two gray indices run from 0 (black) to 15 (white). These are implementations of the supplied algorithms. No exact ROM pattern phase is assumed.

```sh
./k-background --pattern Gray --fg 11 --bg 12 --apply
./k-background photo.jpg --mode photo --fit cover --save
./k-background art.png --mode ordered --size 1280x800 --output art.pgm
./k-background scan.pgm --mode mono --output mono.pgm
```

PGM export is headless and refuses to overwrite existing files. Cover, contain, tile and stretch are available. PGM is decoded directly. Other formats use system ImageIO on macOS and the ImageMagick magick command on Linux.

## Run

**Dedicated X11 session** — Run `./session.sh` on an unmanaged X display. The manager owns that screen's root, adopts existing clients and restores them on SIGTERM. It refuses a screen already owned by another manager. On a Linux Xorg machine configured for startx, run `startx "$PWD/session.sh"` from this directory on a free virtual terminal. This starts a new X session. On an existing display, set DISPLAY to that server before starting session.sh.

**Primary XQuartz session** — Run `./install-xquartz.sh` to set up `~/.xinitrc`. The installer backs up an existing startup file and prints its location. The installed copy lives at `~/.local/bin/ematewm`, outside the protected Documents folder. Run `./install-xquartz.sh` after a rebuild, then quit and reopen XQuartz after saving client work. Check `~/Library/Logs/X11/ematewm.log` for startup errors. A failed launch opens a recovery terminal. Xinerama screen zero hosts the dock, menu and new clients. Drag floating windows to another display to move them there.

To revert, quit XQuartz and restore your saved startup file. The included `restore-workspace.sh` targets the original development machine only. When XTEST is absent the keyboard uses XSendEvent. Applications may reject simulated keys.

**Nested preview on macOS** — Run `./demo.sh` to start a full-screen Xephyr desktop. This manages the nested X11 screen and leaves the Mac window manager in place. The launcher prints the nested DISPLAY for starting other X clients. **Alt+Shift+Q** ends the nested session and disconnects its applications. Save work first.

* `./demo.sh --windowed` starts a resizable preview at 1024×768.
* `./demo.sh --reference` opens the original 480×320 pixel reference.
* `./demo.sh --new xclock` changes the New command.

Build with C11, make, pkg-config, Xlib, libXinerama and libXtst. Run `make` to build from the included UI headers. Only `make regenerate-assets` requires the original ROM and LCD recording from the research workspace. The demo uses Xephyr, the tests use Xvfb, and automated input tests need XTEST. XQuartz tools under /opt/X11 are supported.

The dock is directly below the menu bar by default. If hidden, click **Show dock** at the top right or press **Alt+D**. Clear **Dock at top** to place it along the bottom. The first four buttons launch Terminal, Files, Clock and Notes. Wide displays also have xcalc and Windows. Cards appears at 640 pixels and above. Click a task to raise or restore it, or click the active one to minimize it. Windows lists all workspaces, including overflow tasks. A dash beside the workspace number means minimized.

**Settings** (Alt+P) controls dock visibility and position, clock, pointer size, initial window mode and pointer focus. **GreenBox** selects the Newton guest display size for the next GreenBox session, including 1024×768. If a prior session saved the filled-window preference, turn on **Open in floating windows** or choose **Defaults**. Desktop changes save immediately in `~/.ematewmrc`. Defaults resets the six desktop switches. Use `./demo.sh --reference` for the original Notes capture with fixed clock and no saved preferences.

![Preferences](settings.png)

| Control | Action |
| --- | --- |
| Windows or right-click the desktop | Pick a window |
| Alt+Tab | Cycle windows on this workspace, including minimized ones |
| Alt+1 through Alt+4 or numbered tab | Switch workspace. Hold Shift to bring the active window |
| Alt+W | Open the all-window list |
| Alt+D / Alt+P | Toggle dock / open preferences |
| Alt+M / Alt+Space / Alt+F | Minimize / toggle floating / toggle fullscreen |
| Drag title bar / frame edge | Move / resize a floating window. The square title button fills the work area. Use Alt+Space to restore |
| Alt+left drag / Alt+right drag | Hold Alt (Option on XQuartz) and drag anywhere inside a window to move / resize it. Maximized windows become floating. Fullscreen clients and Xephyr receive the drag directly. |
| K | Open Preferences |
| Edit | Send Ctrl-based editing shortcuts. Applications may interpret them differently |
| Keys | Type into the focused client. Shift and Option apply to one key. Caps toggles. The book opens the window list |
| New or Alt+Return | Launch a program |
| X or Alt+F4 | Request WM_DELETE_WINDOW. For legacy clients without it, XKillClient ends their connection and can close multiple windows |
| Alt+Escape | Dismiss a panel |

## Evidence and verification

Run `make check-display` for direct root ownership, full-screen sizing and a live resolution change with xclock. This requires Xephyr, Xvfb, xclock, xrandr, xprop and xwininfo.

Run `make check`. The test uses a private 24-bit Xvfb screen, a frozen clock via `--reference`, XGetImage and XTEST. It compares all idle pixels with LCD frame 0, checks the keyboard region, types q, checks transient placement and withdrawal, switches between two clients, requests close and checks shutdown. Normal mode follows local time. A second suite uses a temporary HOME and checks settings across restarts, window geometry, title dragging, click delivery, Alt drags, fullscreen, minimization, task buttons and workspace switching.

* The [dock artwork](icons.md) uses five ROM bitmaps. The computer icon has a repaired bezel. The [pointer](pointer.md) uses the ROM drawing-tool arrow with an added outline and tip hotspot. X clients may set their own cursor.
* The dock, workspaces, settings and [floating decorations](floating.png) extend the original interface. EWMH support includes active window, client list, work area, desktops, fullscreen, hidden state and close requests.

* Frame 0 in ../assets/rom-assets/session.lcd supplies the tab, page, folder, envelope, caret and status controls. extract.py crops those parts. paint.h draws lines and renders the clock, tab label and date or client title independently. The idle PGM is test-only.
* font.py reads ASCII strikes at offsets 0x35fd39 and 0x35f1f1 of ../assets/emate300.rom (SHA-256 5d374ee71773fec7830f02540ff0be49dc747e458359b5ba81266fb88a872635). It checks eight text runs against frames 0 and 1440. Unsupported title bytes render as question marks.
* keyboard.gray is the 353×133 crop at (63,168) of frame 149 from ../build/wm-kbd/session.raw. Headless Einstein used a private Freckles flash copy, opened paperRoll at frame 4, pressed (64,310) at frame 70 and released at 74. Run `python3 extract.py ../build/wm-kbd/session.raw` to refresh. The stored crop suffices for builds.
* REA's Binwalk provider required Linux and produced no firmware findings on this Mac. These observations come from direct ROM reads and LCD captures.

See [desktop](desktop.png), [Terminal](terminal.png) and the separate reference-mode captures of [Notes](idle.png) and the [keyboard](keyboard.png). The window list, editing menu, shortcuts and transient behavior are adaptations. Application interiors belong to X11 clients. This build omits handwriting recognition, Newton applications, alternate keyboard artwork, full ICCCM/EWMH support and physical LCD tint. Pixel equality covers the tested states only.

## Pen input research

[Recognition evidence, replay tests and proposed K-wide input path](recognition/README.md)

The K button and desktop right-click open the same menu, including Extras,
Restart K and Exit K. Cards is in Extras. **Add to dock** toggles extra native
application launchers, with as many shown as the display can accommodate.
These choices persist between sessions.

Drag Keys by the white handle across its top edge. Keys invert while pressed.
Settings offers White, Green and Indiglo backlights, preset swatches, and RGB
controls for a custom tint. The palette affects native K window and application
drawing and the root desktop, including applied dithered bitmaps. Changing
the backlight recolors the original grayscale raster without changing the image
or saved background settings. Third-party applications retain their own colors. Reopen existing native applications after installing an update to
enable their live palette support.
