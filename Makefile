export PKG_CONFIG_PATH := /opt/X11/lib/pkgconfig:$(PKG_CONFIG_PATH)
CPPFLAGS += -D_DEFAULT_SOURCE
CPPFLAGS += $(shell PKG_CONFIG_PATH="$(PKG_CONFIG_PATH)" pkg-config --cflags x11 xtst xinerama)
CFLAGS += -std=c11 -O2 -Wall -Wextra -Wpedantic
LDLIBS += $(shell PKG_CONFIG_PATH="$(PKG_CONFIG_PATH)" pkg-config --libs x11 xtst xinerama)
APPS = k-assist-manager k-packages k-cards k-background k-clock k-terminal k-files k-notes
all: ematewm $(APPS)
.PHONY: all
ematewm: root_background.h ematewm.c launch.h draw.h paint.h monitors.h desktop.h icons.h pointer.h windows.h font.h sprites.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ ematewm.c $(LDLIBS)
desktop_test: desktop_test.c
test: test.c
.PHONY: regenerate-assets
regenerate-assets:
	python3 icons.py
	python3 font.py
	python3 extract.py
check: all desktop_test test 0.pgm check-ink check-greenbox
	sh check.sh --reference
	python3 check-cards.py
	python3 check-apps.py
clean:
	rm -f $(VT_OBJS) $(APPS) ematewm desktop_test test desktop.ppm settings.ppm floating.ppm client.ppm idle.ppm keyboard.ppm
.PHONY: check clean

.PHONY: check-display
check-display: all
	sh check-display.sh

APPFLAGS = -D_DARWIN_C_SOURCE -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L
APPDEPS = apps/app.h draw.h font.h icons.h sprites.h launch.h
k-notes: apps/notes.c apps/assist.h apps/note_selection.h apps/scrub.h apps/enote.h apps/note_shapes.h recognition/ink.h recognition/shape.h recognition/ink.c recognition/shape.c $(APPDEPS)
	$(CC) $(CPPFLAGS) $(APPFLAGS) $(CFLAGS) -o $@ apps/notes.c recognition/ink.c recognition/shape.c $(LDLIBS) -lm
k-files: apps/assist.h apps/package_drag.h apps/xdnd.h
k-cards: apps/card_drop.h apps/xdnd.h apps/card_image.h apps/card_install.h
k-assist-manager k-terminal k-notes k-files: apps/assist_backend.h
k-terminal: apps/assist.h
k-clock k-files k-cards k-packages k-assist-manager: k-%: apps/%.c $(APPDEPS)
	$(CC) $(CPPFLAGS) $(APPFLAGS) $(CFLAGS) -o $@ $< $(LDLIBS) -lm

VT = third_party/libvterm
VT_OBJS = $(patsubst %.c,%.o,$(wildcard $(VT)/src/*.c))
$(VT)/src/%.o: $(VT)/src/%.c
	$(CC) -O2 -std=c11 $(APPFLAGS) -I$(VT)/include -c $< -o $@
k-terminal: apps/terminal.c apps/minico.h $(APPDEPS) $(VT_OBJS)
	$(CC) $(CPPFLAGS) $(APPFLAGS) $(CFLAGS) -I$(VT)/include -o $@ $< $(VT_OBJS) $(LDLIBS) -lutil

ifeq ($(shell uname),Darwin)
IMAGE_LIBS = -framework CoreFoundation -framework CoreGraphics -framework ImageIO
endif
k-background: apps/background.c root_background.h apps/raster.c $(APPDEPS)
	$(CC) $(CPPFLAGS) $(APPFLAGS) $(CFLAGS) -o $@ apps/background.c apps/raster.c $(LDLIBS) $(IMAGE_LIBS) -lm

# Local research fixtures are separate from the desktop build.
.PHONY: check-recognition check-ink
check-recognition: check-ink
	python3 recognition/noise.py
	cd .. && ruby wm/recognition/trace.rb
	python3 recognition/captures.py
check-ink:
	@set -e; probe=$$(mktemp); trap 'rm -f "$$probe"' EXIT; \
	$(CC) $(CFLAGS) recognition/ink.c recognition/shape.c recognition/check.c -lm -o "$$probe"; "$$probe"

# Optional. Uses the locally installed MCP demo in a disposable X11 session.
.PHONY: check-assist-mcp
check-assist-mcp: all
	python3 check-apps.py --mcp

.PHONY: check-greenbox
check-greenbox:
	@set -eu; out=$$(K_NEWTON_BIN=/bin/echo K_GREENBOX_STATE=$$(mktemp -d) ./greenbox --headless 1); \
	case "$$out" in *"--display 480x320"*"--store "*"--headless 1") ;; \
	*) echo "greenbox launcher argument test failed: $$out" >&2; exit 1 ;; esac
	@echo "GreenBox launcher argument and store-path check passed"
