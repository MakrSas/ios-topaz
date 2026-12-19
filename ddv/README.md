# ddv-sprout handoff: XNU port to Nokia 7.2 (SDM660)

Written 2026-12-15 (evening) by Claude for the next agent (Gemini, Qwen, or Claude again).
Read this first, then `NOTES.md` (long, mostly about the older Redmi Note 10 Pro "sweet" port).
Everything below is marked **verified** (seen in the repo/CI/user's output) or **unverified**
(a lead). Do not treat leads as facts.

## 1. What this is

- Device: Nokia 7.2 (`ddv`, Qualcomm SDM660). Kernel: XNU 8796 (macOS 13.5), `MACHINE_CONFIG=SWEET`.
- Boot chain: Android ABL -> `ddv-shim` (bare-metal loader, separate repo
  `MichuuMichuu18/ddv-shim`) -> `kernel.development.sweet` -> PID 1 = `tools/sweet-shell`
  (static Mach-O, TCP shell on `192.168.7.2:2323` over USB CDC-ECM: `nc 192.168.7.2 2323`).
- Kernel changes are `xnu/patches/NNNN-*.patch` (+ optional `.sh` stagers), applied in CI by
  `.github/workflows/xnu.yml`. The ddv series is 0160-0163: direct fbcon scroll, USB ECM,
  OSM cpufreq, eMMC.
- **Verified** state: the eMMC driver (`bsd/dev/sweet_emmc.c`, created by `0163-ddv-emmc.patch`,
  plus stager `0163-ddv-emmc.sh`) works: `/dev/disk0` and 68 GPT slices register.
  Last green CI run: `49629257371` on commit `89cf85e`.

## 2. Which command to run when

The user runs commands himself in a Linux `toolbx` at `~/nokia72-xnu`; agents write the code and
give copy-pasteable commands.

| I changed...                                  | Do this                                                     |
|-----------------------------------------------|-------------------------------------------------------------|
| anything in `xnu/patches/**` (kernel)         | `git push` ddv-sprout, then `~/nokia72-xnu/fetch-pack.sh`   |
| `tools/sweet-shell/*` (shell / ramdisk only)  | `~/nokia72-xnu/repack.sh` (no CI)                           |
| boot args only                                | `CMDLINE="..." ~/nokia72-xnu/repack.sh` (no CI)             |
| docs or other `tools/*`                       | just commit; CI does not run                                |

- `repack.sh` reuses the cached kernel in `~/nokia72-xnu/k-latest/`, so run `fetch-pack.sh` once first.
- CI runs only for pushes touching `xnu/patches/**` or the workflow file (or manual
  `workflow_dispatch`). A newer push **cancels** a running build (`cancel-in-progress`).
- `fetch-pack.sh` waits for a successful run on the latest commit that touched `xnu/`, downloads
  the `xnu-kernel` artifact, builds the shell, runs `tools/mkpayload.py`, and builds the image
  `~/nokia72-xnu/images/shim-boot-ddv-latest.img`.
- CI also uploads `xnu-buildtree` (7 days): the fully patched XNU sources. Use
  `gh run download <run> -R MichuuMichuu18/ios-topaz -n xnu-buildtree` to read the *final*
  files instead of replaying patches by hand.

## 3. Tooling map (check before writing a new script!)

**Current (used by the Nokia flow, verified by grep):**
- `fetch-pack.sh`, `repack.sh`, shim sources, `ddv-mkadt.py` (in the `ddv-shim` repo; I did not
  read `ddv-mkadt.py`).
- `tools/mkpayload.py` (imports `tools/adt.py`) packs kernel + ADT (+ ramdisk) for the shim.
- `tools/sweet-shell/` (`build.sh`, `sign_macho.py`, `start.S`, `sweet-shell.c`).
  `build.sh [DEST]` takes an absolute destination (default
  `$SHIM_OUT/ramdisk-init.macho`, `SHIM_OUT` defaults to `~/nokia72-xnu/ddv-shim/out`).
- `tools/sweet-usbnet.sh`: host side of the USB network and live kernel log (UDP 5140).
- `tools/review-changes.py`: read-only audit of recent commits + uncommitted changes
  (patch hunk counts, `__DATA` in the shell, risk flags, CI per commit). Run
  `python3 tools/review-changes.py --repo . --last 15 --ci` **before every push of a patch**.
- `tools/ddv-workspace-tidy.sh`: moves (never deletes) stale images / kernel dirs / payloads to
  `~/nokia72-xnu/_old/`. Dry run by default.

**Legacy (inherited from upstream's UFS-based Redmi "sweet" port; nothing in CI or the ddv
scripts references them; kept to avoid upstream merge conflicts):**
`kbuild.sh` (hardcodes another repo, no references anywhere), `mkiosroot.sh`,
`sweet-root-tweaks.py`, `sweet-log-pull.sh` + `sweet-log.py` (read a UFS-resident log ring
through recovery), `mkadt.py` (Redmi ADT), `mkinit.py` + `sweet-init.S`, `qemu-sweet.py`,
`remotezip.py`, `patch-launchd-plist.py`, `sparsediff.py`, `unpack_bootv2.py`, `build-local.sh`,
`check-exports.py`, `sweet-crash.py`, `xnu-cc.py` (local single-file compile helper; may still
work with the `xnu-buildtree` artifact, untested by me). Do not use these without checking
they apply to the Nokia.

## 4. Hard constraints and pitfalls

1. **Patch hunk counts must be exact.** `git apply` stops reading a hunk at the declared count:
   extra changed lines are silently dropped (this truncated `sweet_emmc.c`, 1084 declared vs
   1086 real lines, causing several red CI runs today). Too-small bodies are rejected. Run
   `tools/review-changes.py` (it prints the corrected `@@` header).
2. **Patch numbering.** The workflow runs `rm -f dxb/patches/014*.patch dxb/patches/015*.patch
   dxb/patches/09*.patch` *after* copying ours. A patch numbered 0140-0159 (or named 09xx) is
   silently deleted from the build. Next free number: **0164**.
3. **`sweet-shell.c`** is a static freestanding Mach-O; `sign_macho.py` asserts `__DATA` and
   `__DATA_CONST` `vmsize == 0`. No non-const globals/statics; use stack or runtime
   allocation. No libc. `tools/review-changes.py` checks this by compiling with clang `-S`.
4. **Warnings:** XNU builds with `-Weverything -Werror` (flag list lives in XNU's makefiles, not
   in this repo). The user says `-Wdeclaration-after-statement` is enforced, but CI is green
   with mid-block declarations (patch `0047`, and `sweet_emmc.c` line ~624 in `0163`). Unverified
   either way; declaring at the top of blocks is still the safe choice.
5. **Boot args:** defaults are in `fetch-pack.sh` (`CMDLINE`, e.g. `sweetusb=2`, `rd=md0`,
   `cpus=1`). An unreviewed `ignition_level=3 rootless=0 cs_enforcement_disable=1` experiment
   (Qwen) was reverted; do not reintroduce without a reason.
6. **Fake writes (commit `89cf85e`):** `sweet_emmc_strategy` now reports `B_WRITE` success
   without writing, so HFS journal init gets past the read-only driver. Anything that writes to
   `/dev/disk0*` believes it succeeded. Recommendation (not done): gate it behind a sysctl or
   boot-arg defaulting to off (return `EROFS`).
7. Preserve the GPT backups (`~/nokia72-xnu/gpt-{head,tail}-backup.bin`) and `ios16-root.img`.
   Confirm every destructive step with the user.

## 5. What happened on 2026-12-15 (so you do not redo it)

**Timeline**
- eMMC bring-up all day: ~25 small `ddv:`/`fix:` commits, all editing one big patch
  (`0163-ddv-emmc.patch` changed in 12 of the last 15 commits). Several CI runs failed on
  hunk counts, a `bsd_init.c` stager issue, and a PAN fault in `sweet_emmc_read` (fixed by
  using `uiomove`/opaque uio accessors instead of `physio`/`buf_map`).
- Task handed to Claude: (a) `dmesg` prints nothing, (b) early boot logs are lost from the UDP
  stream. Claude read `NOTES.md`, patches 0047/0067/0077/0112/0161, the workflow and
  `sweet-shell.c`, then the user said to drop it (see section 6; **unfinished**).
- Instead: repo quality review. Wrote and tested `tools/review-changes.py`; ran it on the
  user's machine. Result: tree healthy (0 FAIL); only `89cf85e` clearly risky (point 6 above);
  `b97d03f` (512-line refactor) worth a read.
- The user's working tree had stray uncommitted Qwen edits to `tools/kbuild.sh` and
  `tools/mkiosroot.sh` (boot-arg change and a broken find-and-replace in a comment). Reverted.
- Tooling review: `repack.sh` (untracked in `ddv-shim`) used `$K` but never defined it, so it
  died under `set -u` right after building the shell; the `-latest` image was therefore older
  than the shell binary. Fix: `K="$HOME/nokia72-xnu/k-latest/kernel.development.sweet"`.
  `fetch-pack.sh` can wait forever (it keys on the last `xnu/` commit, so a manual dispatch
  after a `tools/`-only commit never matches, nor does an unpushed commit), and it `rm -rf`s
  the cached kernel before downloading. Images are overwritten as `-latest` with no manifest.
- This commit: added the review/tidy scripts, `build.sh` destination argument, AGENTS.md pointer,
  and this file.

## 6. Open leads (UNVERIFIED, unfinished)

**`dmesg` empty.** `cmd_dmesg` in `sweet-shell.c` reads sysctl `kern.msgbuf`. In public XNU
mirrors (other versions; xnu-8796 itself was not reachable from the sandbox) `kern.msgbuf` is
an **int** handler (`sysctl_kern_msgbuf` via `sysctl_io_number`): reading it returns the buffer
*size*, writing resizes the buffer. The contents are exposed through `/dev/klog` and the
`proc_info` kernel-message-buffer call (what `proc_kmsgbuf()` uses), not through that sysctl. A
4-byte little-endian size such as `00 10 00 00` starts with a NUL, so printing it as a C
string yields nothing, which matches the symptom. Commit `3839d73` ("handle NULs in dmesg")
touched this area, so check what it changed. Next step: read `proc_info.h` in the build tree
for the exact call number, and implement `dmesg` with that syscall or add a SWEET sysctl that
returns the ring as a string.

**Early logs lost.** `0047` hooks `_cnputs` (`osfmk/console/serial_console.c`) so every console
byte goes into a 4 MiB ring `sweet_log_ring` from the first printf, independent of USB. `0077`
streams that ring over UDP from `ud_log_thread`, starting at `total - 64 KiB` ("so the boot is
included"). So early lines should only be lost if more than 64 KiB were printed before USB
came up, or if the ring is not present/hooked in ddv builds. The ring lives in `bsd/dev/sweet_ufs.c`
(the UFS driver; its flush-to-UFS thread is irrelevant on the eMMC Nokia). **I could not
confirm** the final patched state of `sweet_ufs.c`/`sweet_usb.c` for ddv builds (my manual
patch replay failed halfway). Download `xnu-buildtree` and read the real files. Cheap idea:
start the stream at ring start instead of `total - 64 KiB`. Persistent-RAM/pstore across reboots
is unexplored.

**Other TODOs:** gate the fake-write (point 6); apply the `fetch-pack.sh` fixes (timeout,
download-then-swap, tagged images + manifest); consider squashing the `0163` history.

## 7. Rules for agents

- Update this file (and `NOTES.md`) when you change workflow or add tools.
- Distinguish observations from guesses; cite commit / CI run IDs.
- Run `tools/review-changes.py` before pushing patches; generate patches with a script and
  verify hunk counts, never hand-edit counts.
- Commit completed work only; do not leave experiments uncommitted in the tree.
