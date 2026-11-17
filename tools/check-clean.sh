#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# check-clean -- clean-room gate (AGENTS.md rule 1, LEGAL.md). Scans the
# working tree (tracked + untracked, minus .git/build/tooling dirs) for:
#   1. artefacts: binary extensions, renamed PE/ELF binaries (magic bytes),
#      oversized files (> 1 MiB — manifests are text, nothing needs to be big)
#   2. original game assets: magic-byte table starts growing with
#      docs/formats/*.md at L1 once the first containers are documented
#   3. decompiler/disassembly identifiers in text files
#   4. C++ / Python sources (family rules: C11 only, no Python anywhere)
# Exits nonzero with the offender list. usage: check-clean.sh [repo-root]
set -eu

ROOT=${1:-${SMAC_SOURCE_DIR:-.}}
cd "$ROOT"

status=0
fail() { echo "check-clean: $*"; status=1; }

# Never scan nothing: outside a git work tree (or on git failure) the file
# list would be empty and the scan would report a vacuous "clean". Fail hard.
if ! git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
  echo "check-clean: $ROOT is not a git work tree — refusing to scan nothing"
  exit 1
fi

# tracked + untracked files, minus VCS/build/session-tooling trees. The list
# stays NUL-separated on disk: a newline inside a filename would otherwise
# split it into two bogus paths and skip the file entirely (gate bypass), so
# any newline/NUL count mismatch fails closed. Listing/filter errors abort
# the scan (never a vacuous "clean"); scratch files live under
# /srv/storage/tmp, never /tmp (AGENTS.md rule 9).
tmp_dir=${TMPDIR:-/srv/storage/tmp}
mkdir -p "$tmp_dir" || {
  echo "check-clean: cannot create scratch dir $tmp_dir"; exit 1; }
tmp_raw=$(mktemp "$tmp_dir/smac-check-clean.raw.XXXXXX")
tmp_all=$(mktemp "$tmp_dir/smac-check-clean.all.XXXXXX")
tmp=$(mktemp "$tmp_dir/smac-check-clean.XXXXXX")
trap 'rm -f "$tmp_raw" "$tmp_all" "$tmp"' EXIT INT TERM

# single listing call (tracked + untracked), exit status checked directly —
# a pipeline would only surface the last stage's failure and could pass a
# partial list as "clean".
if ! git ls-files -z --cached --others --exclude-standard >"$tmp_raw"; then
  echo "check-clean: git file listing failed — refusing to scan an incomplete list"
  exit 1
fi
if ! sort -z -u "$tmp_raw" >"$tmp_all"; then
  echo "check-clean: file sort failed — refusing to scan an incomplete list"
  exit 1
fi

# grep exit 1 (nothing survived the filter) is fine; anything else aborts.
set +e
grep -z -v -E '^(\.git/|\.v2c/|\.video_agent/|build(-[^/]+)?/|dist/|Testing/|notes-private/)' \
  <"$tmp_all" >"$tmp"
rc=$?
set -e
if [ "$rc" -ne 0 ] && [ "$rc" -ne 1 ]; then
  echo "check-clean: file filter failed (rc=$rc) — refusing to scan an incomplete list"
  exit 1
fi

n_all=$(tr -dc '\0' <"$tmp_all" | wc -c | tr -d ' ')
if [ "$n_all" -eq 0 ]; then
  echo "check-clean: empty file list — refusing to scan nothing"
  exit 1
fi

n_entries=$(tr -dc '\0' <"$tmp" | wc -c | tr -d ' ')
n_lines=$(tr '\0' '\n' <"$tmp" | wc -l | tr -d ' ')
if [ "$n_lines" != "$n_entries" ]; then
  echo "check-clean: filename with embedded newline present — refusing to scan a splittable list"
  exit 1
fi
files=$(tr '\0' '\n' <"$tmp")

# decompiler-derived identifiers (isleforge family regex)
dec_regex='\bFUN_[0-9a-fA-F]{6,}|\bDAT_00[0-9a-fA-F]+|\bundefined[1248]\b|\b__thiscall\b|\b(sub|byte|word|dword|qword|unk|loc|off)_[0-9a-fA-F]{4,}\b|(^|[ \t])(0x)?[0-9a-fA-F]{6,8}:?[ \t]+(mov|push|pop|call|jmp|jne|je|jz|jnz|lea|add|sub|xor|test|cmp|ret|retn|int3|nop)\b'

OLDIFS=$IFS
IFS='
'
set -f  # no globbing: a repo file like "[a].c" must not expand to "a.c"
for f in $files; do
  [ -f "$f" ] || continue

  if [ "$(wc -c <"$f")" -gt 1048576 ]; then
    fail "oversized (> 1 MiB): $f"
  fi

  case "$f" in
    *.py) fail "python source (no Python, AGENTS.md): $f" ;;
    *.cpp|*.cc|*.cxx|*.hpp|*.hh|*.hxx) fail "C++ source (C11 only, AGENTS.md): $f" ;;
    *.exe|*.dll|*.so|*.so.*|*.a|*.o|*.obj|*.bin|*.dylib|*.lib)
      fail "binary artefact: $f" ;;
  esac

  # renamed binaries by magic bytes (od prints a leading space: anchor to it);
  # "--" guards filenames that start with a dash
  h=$(od -An -tx1 -N4 -- "$f" 2>/dev/null | tr -s ' ')
  case "$h" in
    " 4d 5a "*) fail "magic MZ (PE binary): $f" ;;
    " 7f 45 4c 46"*) fail "magic ELF: $f" ;;
  esac

  case "$f" in
    *.c|*.h|*.md|*.txt|*.sh|*.cmake|*.ini|*.json|*.yml|*.yaml|LICENSE*|Makefile*)
      if grep -qE "$dec_regex" -- "$f" 2>/dev/null; then
        fail "decompiler-derived identifier: $f"
      fi ;;
  esac
done
IFS=$OLDIFS
set +f

if [ "$status" -ne 0 ]; then
  echo "check-clean: FAILED (see above)"
  exit 1
fi
echo "check-clean: clean"
