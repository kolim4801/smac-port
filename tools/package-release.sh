#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu

if [ -d /srv/storage/tmp ] && [ -w /srv/storage/tmp ]; then
    tmp_root=${TMPDIR:-/srv/storage/tmp}
else
    tmp_root=${TMPDIR:-/tmp}
fi
case $tmp_root in /*) ;; *) tmp_root=$PWD/$tmp_root ;; esac
TMPDIR=$tmp_root
export TMPDIR
LC_ALL=C
export LC_ALL

fail() { printf 'package-release: %s\n' "$*" >&2; exit 1; }
usage() {
    cat <<'EOF'
Usage: tools/package-release.sh [options]
  --out-dir DIR     Output directory (default: private directory in selected temp root)
  --x86-bin PATH    Host binary (default: build-rel/smacport in the repository)
  --arm64-bin PATH  Optional binary (default: selected temp root/smac-build-arm64/smacport)
  --owner-dir DIR   Optional private data directory for an offline boot check
  --keep-artifacts  Keep output (also the default); temporary staging is removed
  --help           Show this help
EOF
}

root=$(CDPATH='' cd -P "$(dirname "$0")/.." && pwd)
out_dir=$tmp_root
out_explicit=0
x86_bin=$root/build-rel/smacport
arm64_bin=$tmp_root/smac-build-arm64/smacport
arm64_explicit=0
owner_dir=
while [ "$#" -gt 0 ]; do
    case $1 in
        --out-dir|--x86-bin|--arm64-bin|--owner-dir)
            if [ "$#" -lt 2 ] || [ -z "$2" ]; then
                fail "$1 needs a value"
            fi
            case $1 in
                --out-dir) out_dir=$2; out_explicit=1 ;;
                --x86-bin) x86_bin=$2 ;;
                --arm64-bin) arm64_bin=$2; arm64_explicit=1 ;;
                --owner-dir) owner_dir=$2 ;;
            esac
            shift 2 ;;
        --keep-artifacts) shift ;;
        --help|-h) usage; exit 0 ;;
        *) fail "unknown option: $1" ;;
    esac
done

# Resolve caller-supplied relative paths before entering the repository/staging.
case $out_dir in /*) ;; *) out_dir=$PWD/$out_dir ;; esac
case $x86_bin in /*) ;; *) x86_bin=$PWD/$x86_bin ;; esac
case $arm64_bin in /*) ;; *) arm64_bin=$PWD/$arm64_bin ;; esac
case $owner_dir in ''|/*) ;; *) owner_dir=$PWD/$owner_dir ;; esac

check_arch() {
    if command -v readelf >/dev/null 2>&1; then
        elf_header=$(readelf -h "$1" 2>/dev/null) || fail "invalid ELF binary: $1"
        printf '%s\n' "$elf_header" | grep -Eq "^[[:space:]]*Machine:[[:space:]]*$2[[:space:]]*$" ||
            fail "wrong ELF architecture: $1 (expected $2)"
    elif command -v file >/dev/null 2>&1; then
        elf_header=$(file -b -L "$1") || fail "cannot inspect binary: $1"
        printf '%s\n' "$elf_header" | grep -Eq "^ELF 64-bit .*, $3(,|$)" ||
            fail "wrong ELF architecture: $1 (expected $3)"
    else
        fail 'readelf or file is required to validate ELF architectures'
    fi
}

# Resolve symlinks in existing ancestors without creating output directories.
normalize_dir() (
    path=${1%/}
    [ -n "$path" ] || path=/
    if [ -d "$path" ]; then
        CDPATH='' cd -P "$path" && pwd
    else
        [ ! -e "$path" ] && [ ! -L "$path" ] || exit 1
        parent=$(normalize_dir "$(dirname "$path")") || exit 1
        case ${path##*/} in
            .) printf '%s\n' "$parent" ;;
            ..) dirname "$parent" ;;
            *) printf '%s/%s\n' "${parent%/}" "${path##*/}" ;;
        esac
    fi
)

if [ ! -f "$x86_bin" ] || [ ! -r "$x86_bin" ] || [ ! -x "$x86_bin" ]; then
    fail 'x86_64 binary must be a readable executable file'
fi
check_arch "$x86_bin" 'Advanced Micro Devices X86-64' 'x86-64'
if [ "$arm64_explicit" -eq 1 ] || [ -e "$arm64_bin" ] || [ -L "$arm64_bin" ]; then
    if [ ! -f "$arm64_bin" ] || [ ! -r "$arm64_bin" ] || [ ! -x "$arm64_bin" ]; then
        fail 'arm64 binary must be a readable executable file'
    fi
    check_arch "$arm64_bin" 'AArch64' 'ARM aarch64'
fi
check_out_dir() {
    [ ! -L "$out_dir" ] || fail 'output directory is a symlink'
    if [ -e "$out_dir" ]; then
        [ -d "$out_dir" ] || fail 'output path is not a directory'
        out_uid=$(stat -c '%u' "$out_dir") || fail 'cannot inspect output directory owner'
        [ "$out_uid" = "$(id -u)" ] || fail 'output directory belongs to another UID'
    fi
}
if [ "$out_explicit" -eq 1 ]; then
    # Strip trailing slashes so they cannot hide a final symlink.
    while [ "${out_dir%/}" != "$out_dir" ] && [ "$out_dir" != / ]; do
        out_dir=${out_dir%/}
    done
    check_out_dir
fi
out_dir=$(normalize_dir "$out_dir") || fail 'cannot resolve output directory'
if [ -n "$owner_dir" ]; then
    [ -d "$owner_dir" ] || fail 'owner directory does not exist'
    owner_dir=$(CDPATH='' cd -P "$owner_dir" && pwd)
    if [ "$out_explicit" -eq 1 ]; then
        case ${out_dir%/}/ in
            "${owner_dir%/}/"*) fail 'output and owner directories overlap' ;;
        esac
        case ${owner_dir%/}/ in
            "${out_dir%/}/"*) fail 'output and owner directories overlap' ;;
        esac
    fi
    staging_root=$(normalize_dir "$tmp_root") || fail 'cannot resolve staging root'
    case ${staging_root%/}/ in
        "${owner_dir%/}/"*) fail 'staging root is inside owner directory' ;;
    esac
fi

cd "$root"
shortsha=$(git rev-parse --short HEAD)
pkg_tmp=$(mktemp -d "${tmp_root%/}/smac-pkg-test.XXXXXX") ||
    fail 'cannot create private staging directory'
trap 'rm -rf "$pkg_tmp"' 0
trap 'exit 130' INT
trap 'exit 143' TERM

owner_snapshot() {
    # Do not change owner permissions or copy owner files into the package.
    find "$owner_dir" -type f -exec sha256sum {} + >"$pkg_tmp/owner-raw"
    sort "$pkg_tmp/owner-raw" >"$1"
}
if [ -n "$owner_dir" ]; then
    owner_snapshot "$pkg_tmp/owner-before"
fi
if [ "$out_explicit" -eq 0 ]; then
    out_dir=$(mktemp -d "${tmp_root%/}/smac-release.XXXXXX") ||
        fail 'cannot create private output directory'
else
    check_out_dir
    mkdir -p "$out_dir"
fi
check_out_dir
out_dir=$(CDPATH='' cd -P "$out_dir" && pwd)
check_out_dir
mkdir -m 0700 "$pkg_tmp/out"

src_name=smacport-src-$shortsha
x86_name=smacport-linux-x86_64-$shortsha
arm64_name=smacport-linux-aarch64-$shortsha
git archive --format=tar.gz --prefix="$src_name/" HEAD >"$pkg_tmp/out/$src_name.tar.gz"

package_binary() {
    pkg_name=$1
    pkg_bin=$2
    mkdir -p "$pkg_tmp/$pkg_name/bin" "$pkg_tmp/$pkg_name/tools/install" "$pkg_tmp/$pkg_name/manifests"
    cp "$pkg_bin" "$pkg_tmp/$pkg_name/bin/smacport"
    chmod 0755 "$pkg_tmp/$pkg_name" "$pkg_tmp/$pkg_name/bin" "$pkg_tmp/$pkg_name/bin/smacport"
    cp "$root/tools/install.sh" "$pkg_tmp/$pkg_name/tools/install.sh"
    cp "$root/tools/install/smacport-install.sh" "$pkg_tmp/$pkg_name/tools/install/smacport-install.sh"
    cp "$root/manifests/gog-1.1-pracx-ddraw-en-installed.sha256" "$pkg_tmp/$pkg_name/manifests/"
    chmod 0755 "$pkg_tmp/$pkg_name/tools" "$pkg_tmp/$pkg_name/tools/install" "$pkg_tmp/$pkg_name/manifests" "$pkg_tmp/$pkg_name/tools/install.sh" "$pkg_tmp/$pkg_name/tools/install/smacport-install.sh"
    chmod 0644 "$pkg_tmp/$pkg_name/manifests/gog-1.1-pracx-ddraw-en-installed.sha256"
    for doc in LICENSE LICENSE-docs LEGAL.md README.md; do
        cp "$root/$doc" "$pkg_tmp/$pkg_name/$doc"
        chmod 0644 "$pkg_tmp/$pkg_name/$doc"
    done
    tar -czf "$pkg_tmp/out/$pkg_name.tar.gz" -C "$pkg_tmp" "$pkg_name"
}

package_binary "$x86_name" "$x86_bin"
set -- "$src_name" "$x86_name"
if [ -f "$arm64_bin" ] && [ -r "$arm64_bin" ] && [ -x "$arm64_bin" ]; then
    package_binary "$arm64_name" "$arm64_bin"
    set -- "$@" "$arm64_name"
fi

for pkg_name do
    tar -tzf "$pkg_tmp/out/$pkg_name.tar.gz" >"$pkg_tmp/listing"
    for doc in LICENSE LICENSE-docs LEGAL.md README.md; do
        grep -Fx "$pkg_name/$doc" "$pkg_tmp/listing" >/dev/null ||
            fail "$pkg_name is missing $doc"
    done
    if [ "$pkg_name" != "$src_name" ]; then
        for member in tools/install.sh tools/install/smacport-install.sh manifests/gog-1.1-pracx-ddraw-en-installed.sha256; do
            grep -Fx "$pkg_name/$member" "$pkg_tmp/listing" >/dev/null ||
                fail "$pkg_name is missing $member"
        done
        tar -tvzf "$pkg_tmp/out/$pkg_name.tar.gz" >"$pkg_tmp/verbose-listing"
        awk -v prefix="$pkg_name/" '
            $NF == prefix "tools/install.sh" || $NF == prefix "tools/install/smacport-install.sh" {
                if ($1 != "-rwxr-xr-x") exit 1; scripts++
            }
            $NF == prefix "manifests/gog-1.1-pracx-ddraw-en-installed.sha256" {
                if ($1 != "-rw-r--r--") exit 1; manifests++
            }
            END { if (scripts != 2 || manifests != 1) exit 1 }
        ' "$pkg_tmp/verbose-listing" || fail "$pkg_name has incorrect installer permissions"
    fi
    # Check directory entries too; matching is case insensitive and path anchored.
    if grep -Ei '\.(pcx|cvr|wve|flc|mp3|wav|amb|ttf|sav|sc|mp|exe|dll)(/|$)' \
        "$pkg_tmp/listing"; then
        fail "forbidden archive member in $pkg_name"
    else
        scan_status=$?
        [ "$scan_status" -eq 1 ] || fail 'archive listing scan failed'
    fi
done

# Hash only this invocation's deliverables, even when the output directory is reused.
(
    cd "$pkg_tmp/out"
    for pkg_name do
        sha256sum "$pkg_name.tar.gz"
    done
) >"$pkg_tmp/out/SHA256SUMS"
(cd "$pkg_tmp/out" && sha256sum -c SHA256SUMS)

mkdir "$pkg_tmp/extracted"
tar -xzf "$pkg_tmp/out/$x86_name.tar.gz" -C "$pkg_tmp/extracted"
cd "$pkg_tmp/extracted/$x86_name"
./tools/install.sh --help || fail 'installer help failed'
./tools/install.sh --dry-run --source "$pkg_tmp/extracted/$x86_name" --skip-verify --dest "$pkg_tmp/dry-dest" ||
    fail 'installer dry run failed'
[ ! -e "$pkg_tmp/dry-dest" ] && [ ! -L "$pkg_tmp/dry-dest" ] || fail 'installer dry run wrote destination'
./bin/smacport --headless --replay 10 --render soft >"$pkg_tmp/replay.out" ||
    fail 'replay check failed'
grep -F 'digest=bd2acc471cbbc983 ok' "$pkg_tmp/replay.out" ||
    fail 'replay digest mismatch'
missing_dir=$pkg_tmp/nonexistent-owner-dir
if [ -e "$missing_dir" ] || [ -L "$missing_dir" ]; then
    fail 'missing-data test path already exists'
fi
if ./bin/smacport --headless --data-dir "$missing_dir" --ticks 1 --render soft; then
    fail 'missing owner data was accepted'
else
    smoke_status=$?
    [ "$smoke_status" -lt 126 ] || fail 'missing-data test did not exit cleanly'
fi

if [ -n "$owner_dir" ]; then
    owner_status=0
    ./bin/smacport --headless --data-dir "$owner_dir" --ticks 5 --render soft || owner_status=$?
    owner_snapshot "$pkg_tmp/owner-after"
    cmp "$pkg_tmp/owner-before" "$pkg_tmp/owner-after" || fail 'owner files changed'
    [ "$owner_status" -eq 0 ] || fail 'owner-data boot failed'
fi

publish_artifact() {
    name=$1
    [ ! -L "$out_dir/$name" ] || fail "artifact destination is a symlink: $name"
    [ ! -d "$out_dir/$name" ] || fail "artifact destination is a directory: $name"
    stage_dst=$(mktemp "$out_dir/.smac-stage.XXXXXX") || fail 'cannot stage artifact'
    cp "$pkg_tmp/out/$name" "$stage_dst"
    chmod 0644 "$stage_dst"
    mv -f "$stage_dst" "$out_dir/$name"
}
for pkg_name do
    publish_artifact "$pkg_name.tar.gz"
done
publish_artifact SHA256SUMS
(cd "$out_dir" && sha256sum -c SHA256SUMS)
printf 'package-release: verified release in %s\n' "$out_dir"
