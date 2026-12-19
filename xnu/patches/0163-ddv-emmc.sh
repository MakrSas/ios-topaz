#!/bin/bash
set -euo pipefail

[[ "${MACHINE_CONFIG:-}" == SWEET ]] || exit 0

python3 - << 'PY'
from pathlib import Path

for rel in ('bsd/dev/arm/conf.c', 'bsd/dev/arm64/conf.c'):
    p = Path(rel)
    if p.exists():
        conf = p.read_text()
        if '/* SWEET_EMMC_SLOTS */' not in conf:
            idx = conf.index('struct bdevsw')
            end = conf.index('};', idx)
            extra = '\t/* SWEET_EMMC_SLOTS */\n' + '\tNO_BDEVICE,\n' * 4
            conf = conf[:end] + extra + conf[end:]
            p.write_text(conf)
            print(f'Added 4 NO_BDEVICE slots to {rel}')
        break
else:
    raise SystemExit('conf.c not found under bsd/dev/arm{,64}')
PY
