#!/bin/bash
set -euo pipefail

[[ "${MACHINE_CONFIG:-}" == SWEET ]] || exit 0
[[ -f bsd/dev/arm64/conf.c && -f bsd/kern/bsd_init.c ]] || exit 1

python3 - << 'PY'
from pathlib import Path

# 1. Add 4 spare NO_BDEVICE slots to bdevsw[] so md0 + disk0 coexist
conf_path = Path('bsd/dev/arm64/conf.c')
conf = conf_path.read_text()
if '/* SWEET_EMMC_SLOTS */' not in conf:
    idx = conf.index('struct bdevsw')
    end = conf.index('};', idx)
    extra = '\t/* SWEET_EMMC_SLOTS */\n' + '\tNO_BDEVICE,\n' * 4
    conf = conf[:end] + extra + conf[end:]
    conf_path.write_text(conf)

# 2. Initialize internal eMMC right after vfsinit() so /dev/disk0* exists even with sweethw=0
bsd_path = Path('bsd/kern/bsd_init.c')
bsd = bsd_path.read_text()
if 'sweet_emmc_init' not in bsd:
    needle = 'sweet_hfs_register();\n#endif\n'
    assert needle in bsd, 'sweet_hfs_register() anchor not found in bsd_init.c'
    hook = (
        needle +
        '\n#if defined(ARM64_BOARD_CONFIG_SWEET)\n'
        '\textern int sweet_emmc_init(void);\n'
        '\t(void)sweet_emmc_init();\n'
        '#endif\n'
    )
    bsd = bsd.replace(needle, hook, 1)
    bsd_path.write_text(bsd)
PY
