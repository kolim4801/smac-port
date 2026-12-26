#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
LC_ALL=C
export LC_ALL

SELF_DIR=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd -P)
REPO_ROOT=$(CDPATH='' cd -- "$SELF_DIR/../.." && pwd -P)
SOURCE=
DEST=${XDG_DATA_HOME:-$HOME/.local/share}/smacport
BINDIR=$HOME/.local/bin
MANIFEST=$REPO_ROOT/manifests/gog-1.1-pracx-ddraw-en-installed.sha256
PREBUILT=0 SKIP=0 DRY=0 UNINSTALL=0 YES=0 FULLSCREEN=0
WIDTH=1024 HEIGHT=768 GRAPHICS=2
STAGE=
CLEAN_MANIFEST=
STAGE_DATA=
INSTALL_DONE=0
CREATED_GAMEDATA=0 CREATED_INI=0 CREATED_LAUNCH=0 CREATED_BIN=0 CREATED_MARKER=0
cleanup() {
    [ -z "$STAGE" ] || rm -rf -- "$STAGE"
    [ -z "$CLEAN_MANIFEST" ] || rm -f -- "$CLEAN_MANIFEST"
    [ -z "$STAGE_DATA" ] || rm -rf -- "$STAGE_DATA"
    if [ "$INSTALL_DONE" -eq 0 ]; then
        [ "$CREATED_GAMEDATA" -eq 0 ] || rm -rf -- "$DEST/gamedata"
        [ "$CREATED_INI" -eq 0 ] || rm -f -- "$DEST/smacport.ini"
        [ "$CREATED_LAUNCH" -eq 0 ] || rm -f -- "$DEST/launch.sh"
        [ "$CREATED_MARKER" -eq 0 ] || rm -f -- "$DEST/.smacport-marker"
        [ "$CREATED_BIN" -eq 0 ] || rm -f -- "$BINDIR/smacport"
    fi
}
trap cleanup 0
trap 'exit 130' INT
trap 'exit 143' TERM
fail() { printf 'smacport-install: %s\n' "$*" >&2; exit 1; }
check_dest_conflicts() {
    if [ "$PREBUILT" -eq 1 ]; then
        case "$DEST/" in
            "$BINDIR/smacport/"*) fail 'destination overlaps binary target' ;;
        esac
        case "$BINDIR/smacport/" in
            "$DEST/"*) fail 'binary target overlaps destination' ;;
        esac
    fi
    [ ! -e "$DEST/gamedata" ] && [ ! -L "$DEST/gamedata" ] || fail 'destination gamedata already exists'
    [ ! -e "$DEST/launch.sh" ] && [ ! -L "$DEST/launch.sh" ] || fail 'destination launcher already exists'
    [ ! -e "$DEST/.smacport-marker" ] && [ ! -L "$DEST/.smacport-marker" ] || fail 'destination marker already exists'
    [ "$PREBUILT" -eq 0 ] || { [ ! -e "$BINDIR/smacport" ] && [ ! -L "$BINDIR/smacport" ]; } || fail 'destination binary already exists'
}
get_tmp_root() {
    if [ -n "${TMPDIR:-}" ] && [ -d "$TMPDIR" ] && [ -w "$TMPDIR" ]; then
        printf '%s\n' "${TMPDIR%/}"
    elif [ -d /srv/storage/tmp ] && [ -w /srv/storage/tmp ]; then
        printf '%s\n' /srv/storage/tmp
    else
        printf '%s\n' /tmp
    fi
}
usage() {
    cat <<'USAGE'
Usage: install.sh --source PATH [options]
       install.sh --uninstall [options]
  --source PATH       Offline installer or unpacked game directory
  --dest DIR          Data directory (default: $XDG_DATA_HOME/smacport)
  --bindir DIR        Binary directory (default: ~/.local/bin)
  --prebuilt          Install the bundled binary
  --manifest FILE     SHA-256 manifest override
  --skip-verify       Install without manifest verification
  --resolution WxH    Window size (default: 1024x768)
  --graphics MODE     classic, enhanced, or ultra (default: ultra)
  --fullscreen        Enable fullscreen
  --dry-run           Validate and print planned actions
  --uninstall         Remove installed data, preserving settings and saves
  --yes, -y           Skip confirmation
  --help, -h          Show this help
USAGE
}
while [ "$#" -gt 0 ]; do
    case $1 in
        --source|--dest|--bindir|--manifest|--resolution|--graphics)
            [ "$#" -ge 2 ] && [ -n "$2" ] || fail "$1 needs a value"
            case $1 in
                --source) SOURCE=$2 ;; --dest) DEST=$2 ;; --bindir) BINDIR=$2 ;;
                --manifest) MANIFEST=$2 ;;
                --resolution)
                    case $2 in *x*) WIDTH=${2%%x*}; HEIGHT=${2#*x} ;; *) fail 'invalid resolution' ;; esac ;;
                --graphics)
                    case $2 in classic) GRAPHICS=0 ;; enhanced) GRAPHICS=1 ;; ultra) GRAPHICS=2 ;; *) fail 'invalid graphics mode' ;; esac ;;
            esac
            shift 2 ;;
        --prebuilt) PREBUILT=1; shift ;; --skip-verify) SKIP=1; shift ;;
        --dry-run) DRY=1; shift ;; --uninstall) UNINSTALL=1; shift ;;
        --fullscreen) FULLSCREEN=1; shift ;; --yes|-y) YES=1; shift ;;
        --help|-h) usage; exit 0 ;; *) fail "unknown option: $1" ;;
    esac
done
case $WIDTH in ''|*[!0-9]*) fail 'invalid width' ;; esac
case $HEIGHT in ''|*[!0-9]*) fail 'invalid height' ;; esac
case $WIDTH in *[1-9]*) ;; *) fail 'invalid width' ;; esac
case $HEIGHT in *[1-9]*) ;; *) fail 'invalid height' ;; esac
# Resolve existing ancestors to prevent overlap and dangerous uninstall aliases.
normalize() (
    p=${1%/}; [ -n "$p" ] || p=/
    if [ -d "$p" ]; then CDPATH='' cd -P -- "$p" && pwd -P
    else
        [ ! -e "$p" ] && [ ! -L "$p" ] || exit 1
        parent=$(normalize "$(dirname -- "$p")") || exit 1
        case ${p##*/} in .) printf '%s\n' "$parent" ;; ..) dirname -- "$parent" ;; *) printf '%s/%s\n' "${parent%/}" "${p##*/}" ;; esac
    fi
)
DEST=$(normalize "$DEST") || fail 'invalid destination'
BINDIR=$(normalize "$BINDIR") || fail 'invalid binary directory'
HOME_DIR=$(CDPATH='' cd -P -- "$HOME" && pwd -P) || fail 'invalid HOME'
[ "$DEST" != / ] && [ "$DEST" != "$HOME_DIR" ] || fail 'unsafe destination'
confirm() {
    [ "$YES" -eq 1 ] && return
    printf '%s [y/N] ' "$1" >&2
    IFS= read -r answer || fail 'confirmation required'
    case $answer in y|Y|yes|YES) ;; *) fail 'cancelled' ;; esac
}
if [ "$UNINSTALL" -eq 1 ]; then
    [ -f "$DEST/.smacport-marker" ] && [ ! -L "$DEST/.smacport-marker" ] || fail 'invalid installation marker'
    binary=$(awk '
        NR == 1 { if ($0 !~ /^smacport-[0-9]+\.[0-9]+\.[0-9]+$/) invalid = 1; next }
        NR == 2 {
            if ($0 !~ /^binary=\/.*\/smacport$/ || $0 ~ /\/\.\.(\/|$)/) invalid = 1
            binary = substr($0, 8); next
        }
        { invalid = 1 }
        END { if (invalid || NR < 1 || NR > 2) exit 1; print binary }
    ' "$DEST/.smacport-marker") || fail 'invalid installation marker'
    if [ -n "$binary" ]; then
        if [ "$binary" != "$BINDIR/smacport" ]; then
            fail "marker records binary $binary; pass --bindir $(dirname -- "$binary") to uninstall"
        fi
        [ ! -L "$binary" ] || fail 'invalid recorded binary'
    fi
    if [ "$DRY" -eq 1 ]; then
        printf 'Would remove %s/gamedata, launch.sh and marker\n' "$DEST"
        [ -z "$binary" ] || printf 'Would remove %s\n' "$binary"
        exit 0
    fi
    confirm "Remove installed data from $DEST?"
    rm -rf -- "$DEST/gamedata"
    if [ -n "$binary" ] && [ -f "$binary" ] && [ ! -L "$binary" ]; then
        rm -f -- "$binary"
    fi
    rm -f -- "$DEST/launch.sh" "$DEST/.smacport-marker"
    exit 0
fi
[ -n "$SOURCE" ] || fail '--source is required'
[ "$PREBUILT" -eq 0 ] || { [ -f "$REPO_ROOT/bin/smacport" ] && [ -r "$REPO_ROOT/bin/smacport" ] && [ -x "$REPO_ROOT/bin/smacport" ]; } || fail 'bundled executable is missing'
if [ "$SKIP" -eq 0 ]; then
    [ -f "$MANIFEST" ] && [ -r "$MANIFEST" ] || fail 'manifest is missing or unreadable'
    # Comments are permitted by the supplied manifest; all other lines are entries.
    awk '
        /^#/ || /^[[:space:]]*$/ { next }
        { if (length($0) < 67 || substr($0, 1, 64) !~ /^[[:xdigit:]]+$/ || substr($0, 65, 1) != " " || substr($0, 66, 1) !~ /^[ *]$/) exit 1
          p = substr($0, 67)
          if (p == "" || p ~ /^\// || p ~ /(^|\/)\.\.($|\/)/) exit 1
          count++ }
        END { if (!count) exit 1 }
    ' "$MANIFEST" || fail 'invalid manifest'
    if command -v sha256sum >/dev/null 2>&1; then HASH=sha256sum
    elif command -v shasum >/dev/null 2>&1; then HASH=shasum
    else fail 'sha256sum or shasum is required'; fi
fi
select_source_dir() {
    if [ "$SKIP" -eq 0 ]; then
        first_file=$(awk '!/^#/ && NF { print substr($0, 67); exit }' "$MANIFEST")
        if [ ! -f "$SOURCE/$first_file" ] && [ -f "$SOURCE/app/$first_file" ]; then
            SOURCE=$SOURCE/app
        fi
    elif [ -d "$SOURCE/app" ] && [ -r "$SOURCE/app" ] && [ -x "$SOURCE/app" ] &&
         [ -z "$(find "$SOURCE" -maxdepth 1 -type f -name '*.txt' -print)" ] &&
         [ -n "$(find "$SOURCE/app" -maxdepth 1 -type f -name '*.txt' -print)" ]; then
        SOURCE=$SOURCE/app
    fi
    SOURCE=$(CDPATH='' cd -P -- "$SOURCE" && pwd -P) || fail 'unreadable source'
}
if [ -d "$SOURCE" ]; then
    SOURCE=$(CDPATH='' cd -P -- "$SOURCE" && pwd -P) || fail 'unreadable source'
    [ -r "$SOURCE" ] && [ -x "$SOURCE" ] || fail 'unreadable source'
    select_source_dir
    [ -r "$SOURCE" ] && [ -x "$SOURCE" ] || fail 'unreadable source'
    [ -n "$(find "$SOURCE/." ! -name . -prune -print)" ] || fail 'empty source'
    case "$DEST/" in "$SOURCE/"*) fail 'destination overlaps source' ;; esac
    case "$SOURCE/" in "$DEST/"*) fail 'destination overlaps source' ;; esac
    case "$BINDIR/smacport" in "$SOURCE/"*) [ "$PREBUILT" -eq 0 ] || fail 'binary destination overlaps source' ;; esac
elif [ -f "$SOURCE" ] && [ -r "$SOURCE" ]; then
    case $SOURCE in *.[eE][xX][eE]) ;; *) fail 'source file must be an .exe installer' ;; esac
    command -v innoextract >/dev/null 2>&1 || fail 'innoextract is required'
    SOURCE=$(CDPATH='' cd -P -- "$(dirname -- "$SOURCE")" && pwd -P)/$(basename -- "$SOURCE")
    case $SOURCE in "$DEST/"*) fail 'destination overlaps source' ;; esac
    [ "$PREBUILT" -eq 0 ] || [ "$SOURCE" != "$BINDIR/smacport" ] || fail 'binary destination overlaps source'
    if [ "$DRY" -eq 1 ]; then
        check_dest_conflicts
        printf 'Would extract and validate %s\n' "$SOURCE"
        printf 'Would install game data to %s/gamedata\n' "$DEST"
        exit 0
    fi
    tmp_root=$(get_tmp_root)
    STAGE=$(mktemp -d "${tmp_root%/}/smacport-install.XXXXXX") || fail 'cannot create staging directory'
    innoextract --silent --extract --output-dir "$STAGE" "$SOURCE" || fail 'extraction failed'
    SOURCE=$STAGE
    select_source_dir
    [ -r "$SOURCE" ] && [ -x "$SOURCE" ] && [ -n "$(find "$SOURCE/." ! -name . -prune -print)" ] || fail 'empty or unreadable source'
else fail 'source is missing or unreadable'; fi
if [ -n "$(find "$SOURCE" -type l -print | head -n 1)" ]; then
    fail 'source directory contains symbolic links'
fi
if [ "$SKIP" -eq 0 ]; then
    tmp_root=$(get_tmp_root)
    CLEAN_MANIFEST=$(mktemp "${tmp_root%/}/smacport-manifest.XXXXXX") || fail 'cannot create temporary manifest'
    CLEAN_MANIFEST=$(CDPATH='' cd -P -- "$(dirname -- "$CLEAN_MANIFEST")" && pwd -P)/$(basename -- "$CLEAN_MANIFEST")
    awk '/^#/ || /^[[:space:]]*$/ { next } { print }' "$MANIFEST" >"$CLEAN_MANIFEST" || fail 'cannot prepare manifest'
    if [ "$HASH" = sha256sum ]; then (cd "$SOURCE" && sha256sum -c "$CLEAN_MANIFEST" >/dev/null) || fail 'verification failed'
    else (cd "$SOURCE" && shasum -a 256 -c "$CLEAN_MANIFEST" >/dev/null) || fail 'verification failed'; fi
    printf 'Verified %s files\n' "$(awk 'END { print NR }' "$CLEAN_MANIFEST")"
fi
if [ "$DRY" -eq 1 ]; then
    check_dest_conflicts
    printf 'Would copy %s to %s/gamedata and write settings, launcher and marker\n' "$SOURCE" "$DEST"
    [ "$PREBUILT" -eq 0 ] || printf 'Would install binary to %s/smacport\n' "$BINDIR"
    exit 0
fi
confirm "Install game data to $DEST?"
check_dest_conflicts
mkdir -p -- "$DEST"
STAGE_DATA=$(mktemp -d "$DEST/.smacport-data.XXXXXX")
cp -RP -- "$SOURCE/." "$STAGE_DATA/"
mv -- "$STAGE_DATA" "$DEST/gamedata"
STAGE_DATA=''
CREATED_GAMEDATA=1
if [ ! -e "$DEST/smacport.ini" ] && [ ! -L "$DEST/smacport.ini" ]; then
    CREATED_INI=1
    printf '[video]\nwidth = %s\nheight = %s\nfullscreen = %s\ngraphics_mode = %s\n' "$WIDTH" "$HEIGHT" "$FULLSCREEN" "$GRAPHICS" >"$DEST/smacport.ini"
fi
if [ "$PREBUILT" -eq 1 ]; then
    mkdir -p -- "$BINDIR"
    CREATED_BIN=1
    cp -- "$REPO_ROOT/bin/smacport" "$BINDIR/smacport"
    chmod 0755 "$BINDIR/smacport"
fi
# The launcher uses its own directory, so data paths need no shell quoting.
CREATED_LAUNCH=1
cat >"$DEST/launch.sh" <<'LAUNCH'
#!/bin/sh
DIR=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd -P)
binary=$(sed -n 's/^binary=//p' "$DIR/.smacport-marker")
exec "${binary:-smacport}" --data-dir "$DIR/gamedata" --settings "$DIR/smacport.ini" "$@"
LAUNCH
chmod 0755 "$DEST/launch.sh"
CREATED_MARKER=1
{
    printf '%s\n' 'smacport-1.0.0'
    [ "$PREBUILT" -eq 0 ] || printf 'binary=%s/smacport\n' "$BINDIR"
} >"$DEST/.smacport-marker"
INSTALL_DONE=1
printf 'Installed to %s\n' "$DEST"
