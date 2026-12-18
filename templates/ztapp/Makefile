# Minimal incremental Makefile for a ztOS Metro app using ZrnMetroCore.
# Defaults assume building inside the repo (../../ztmetro-src); override CORE_ROOT if needed.

CORE_ROOT ?= ../../ztmetro-src
CC ?= cc
CFLAGS ?= -O2 -g
WARN = -std=c11 -Wall -Wno-unused-parameter
APP_PKGS = xkbcommon wayland-client wayland-egl egl glesv2 cairo pangocairo gdk-pixbuf-2.0
IAL_FLAGS := $(shell pkg-config --exists ztos-ial 2>/dev/null && echo -DHAVE_ZTOS_IAL $$(pkg-config --cflags ztos-ial))
IAL_LIBS := $(shell pkg-config --exists ztos-ial 2>/dev/null && pkg-config --libs --static ztos-ial)
DM_WRAP_LDFLAGS = -Wl,--wrap=cairo_fill,--wrap=cairo_fill_preserve,--wrap=cairo_stroke,--wrap=cairo_stroke_preserve,--wrap=cairo_paint

CORE_SRCS = $(CORE_ROOT)/core/zrnmetrocore.c \
            $(CORE_ROOT)/core/zrnmetrogpu.c \
            $(CORE_ROOT)/core/xdg-shell-protocol.c \
            $(CORE_ROOT)/core/viewporter-protocol.c \
            $(CORE_ROOT)/retro/dotmatrix.c \
            $(CORE_ROOT)/retro/dm-chrome.c \
            $(CORE_ROOT)/retro/dm-wrap.c

CORE_OBJS = obj/zrnmetrocore.o \
            obj/zrnmetrogpu.o \
            obj/xdg-shell-protocol.o \
            obj/viewporter-protocol.o \
            obj/dotmatrix.o \
            obj/dm-chrome.o \
            obj/dm-wrap.o

INCS = -I$(CORE_ROOT) -I$(CORE_ROOT)/core $(shell pkg-config --cflags $(APP_PKGS)) $(IAL_FLAGS)
LIBS = $(DM_WRAP_LDFLAGS) $(shell pkg-config --libs $(APP_PKGS)) $(IAL_LIBS) -lm

ztapp: obj/main.o $(CORE_OBJS)
	$(CC) -o $@ obj/main.o $(CORE_OBJS) $(LIBS)

obj/main.o: main.c
	@mkdir -p obj
	$(CC) $(CFLAGS) $(WARN) $(INCS) -c -o $@ $<

obj/zrnmetrocore.o: $(CORE_ROOT)/core/zrnmetrocore.c
	@mkdir -p obj
	$(CC) $(CFLAGS) $(WARN) $(INCS) -c -o $@ $<

obj/zrnmetrogpu.o: $(CORE_ROOT)/core/zrnmetrogpu.c
	@mkdir -p obj
	$(CC) $(CFLAGS) $(WARN) $(INCS) -c -o $@ $<

obj/xdg-shell-protocol.o: $(CORE_ROOT)/core/xdg-shell-protocol.c
	@mkdir -p obj
	$(CC) $(CFLAGS) $(WARN) $(INCS) -c -o $@ $<

obj/viewporter-protocol.o: $(CORE_ROOT)/core/viewporter-protocol.c
	@mkdir -p obj
	$(CC) $(CFLAGS) $(WARN) $(INCS) -c -o $@ $<

obj/dotmatrix.o: $(CORE_ROOT)/retro/dotmatrix.c
	@mkdir -p obj
	$(CC) $(CFLAGS) $(WARN) $(INCS) -c -o $@ $<

obj/dm-chrome.o: $(CORE_ROOT)/retro/dm-chrome.c
	@mkdir -p obj
	$(CC) $(CFLAGS) $(WARN) $(INCS) -c -o $@ $<

obj/dm-wrap.o: $(CORE_ROOT)/retro/dm-wrap.c
	@mkdir -p obj
	$(CC) $(CFLAGS) $(WARN) $(INCS) -c -o $@ $<

clean:
	rm -rf ztapp obj
