# ZroovMusic engine. Needs libmpv, libsystemd, json-c, libcurl.
CC ?= gcc
CFLAGS ?= -O2 -g
CFLAGS += -Wall -Wextra -std=gnu11
PREFIX ?= /usr/local

all: zroovd sources/zroov-source-yt sources/zroov-source-deezer sources/zroov-source-itunes sources/zroov-source-audius

zroovd: zroovd.c
	$(CC) $(CFLAGS) -o $@ $< $(shell pkg-config --cflags --libs mpv libsystemd json-c)

sources/zroov-source-yt: sources/zroov-source-yt.c
	$(CC) $(CFLAGS) -o $@ $< $(shell pkg-config --cflags --libs libcurl json-c)

sources/zroov-source-deezer: sources/zroov-source-deezer.c
	$(CC) $(CFLAGS) -o $@ $< $(shell pkg-config --cflags --libs libcurl json-c)

sources/zroov-source-itunes: sources/zroov-source-itunes.c
	$(CC) $(CFLAGS) -o $@ $< $(shell pkg-config --cflags --libs libcurl json-c)

sources/zroov-source-audius: sources/zroov-source-audius.c
	$(CC) $(CFLAGS) -o $@ $< $(shell pkg-config --cflags --libs libcurl json-c)

install: all
	install -Dm755 zroovd $(DESTDIR)$(PREFIX)/bin/zroovd
	install -Dm755 sources/zroov-source-yt $(DESTDIR)$(PREFIX)/lib/zroovmusic/sources/zroov-source-yt
	install -Dm755 sources/zroov-source-deezer $(DESTDIR)$(PREFIX)/lib/zroovmusic/sources/zroov-source-deezer
	install -Dm755 sources/zroov-source-itunes $(DESTDIR)$(PREFIX)/lib/zroovmusic/sources/zroov-source-itunes
	install -Dm755 sources/zroov-source-audius $(DESTDIR)$(PREFIX)/lib/zroovmusic/sources/zroov-source-audius

clean:
	rm -f zroovd sources/zroov-source-yt sources/zroov-source-deezer sources/zroov-source-itunes sources/zroov-source-audius

.PHONY: all install clean
