#!/usr/bin/env bash
# Tidy the ~/nokia72-xnu workspace: MOVE (never delete) stale build leftovers to _old/.
#
#   tools/ddv-workspace-tidy.sh [--root DIR] [--keep N]          dry run (default)
#   tools/ddv-workspace-tidy.sh [--root DIR] [--keep N] --apply  actually move
#
# Moves:  images/shim-boot-ddv-*.img older than the newest N (default 3, -latest excluded),
#         top-level k-* and repos/k-* kernel dirs except k-latest,
#         repos/ddv-shim/out/payload-*.bin except payload-latest.bin.
# Never touches: ios16-root.img, gpt-*-backup.bin, twrp-*.img, repos/ios-topaz, repos/ddv-shim
#         sources, dtb, host-bin, ipsw-*, fetch-pack.sh, repack.sh.
# Undo any move with:  mv _old/<path> <path>
set -euo pipefail
shopt -s nullglob

ROOT="$HOME/nokia72-xnu"; KEEP=3; APPLY=0
while [ $# -gt 0 ]; do
	case "$1" in
	--apply) APPLY=1 ;;
	--keep) KEEP="${2:?--keep needs a number}"; shift ;;
	--root) ROOT="${2:?--root needs a directory}"; shift ;;
	-h | --help) sed -n '2,15p' "$0"; exit 0 ;;
	*) echo "unknown argument: $1" >&2; exit 2 ;;
	esac
	shift
done
[ -d "$ROOT" ] || { echo "no such directory: $ROOT" >&2; exit 1; }
cd "$ROOT"

cands=()
imgs=()
for f in $(ls -1t images/shim-boot-ddv-*.img 2>/dev/null || true); do
	case "$f" in *-latest.img) ;; *) imgs+=("$f") ;; esac
done
for ((i = KEEP; i < ${#imgs[@]}; i++)); do cands+=("${imgs[$i]}"); done
for d in k-* repos/k-*; do
	[ -d "$d" ] && [ "$d" != "k-latest" ] && cands+=("$d")
done
for p in repos/ddv-shim/out/payload-*.bin; do
	[ "$p" != "repos/ddv-shim/out/payload-latest.bin" ] && cands+=("$p")
done

if [ ${#cands[@]} -eq 0 ]; then echo "nothing to tidy"; exit 0; fi
echo "$([ $APPLY -eq 1 ] && echo MOVING || echo "WOULD MOVE (dry run, add --apply)") to $ROOT/_old/:"
du -shc -- "${cands[@]}" | sed 's/^/  /'
if [ $APPLY -eq 1 ]; then
	for c in "${cands[@]}"; do
		mkdir -p "_old/$(dirname "$c")"
		mv -- "$c" "_old/$c"
	done
	echo "done. Delete _old/ yourself once you are sure."
fi
