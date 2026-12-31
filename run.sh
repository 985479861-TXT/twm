#!/bin/sh

set -e 

CC="${CC:-cc}"
PREFIX="${PREFIX:-/usr/local}"
BIN="txwm"
SRC="txwm.c"

LIBS="xcb xcb-keysyms xcb-icccm xcb-ewmh xcb-util xcb-randr xcb-cursor x11"

if ! command -v pkg-config >/dev/null 2>&1; then
    echo "Error: pkg-config is required to build $BIN." >&2
    exit 1
fi

for lib in $LIBS; do
    if ! pkg-config --exists "$lib"; then
        echo "Error: Missing development library '$lib'." >&2
        exit 1
    fi
done

CFLAGS="-std=c99 -O2 -Wall -Wextra -pedantic $(pkg-config --cflags $LIBS)"
LDFLAGS="$(pkg-config --libs $LIBS)"

case "$1" in
    install)
        "$0"
        echo "Installing $BIN to $PREFIX/bin..."
        mkdir -p "$DESTDIR$PREFIX/bin"
        install -m 755 "$BIN" "$DESTDIR$PREFIX/bin/$BIN"
        echo "Done."
        ;;
    uninstall)
        echo "Removing $BIN from $PREFIX/bin..."
        rm -f "$DESTDIR$PREFIX/bin/$BIN"
        ;;
    clean)
        rm -f "$BIN"
        ;;
    config)
        echo "config file at ~/.config/txwm/config. VIM? (y/n)"
        read x
        case "$x" in
            [Yy]*) vim ~/.config/twm/config 
            ;;
        esac
        ;;
    *)
        echo "Compiling $BIN..."
        $CC $CFLAGS "$SRC" -o "$BIN" $LDFLAGS
        echo "Build successful: ./$BIN"
        ;;
esac
