#!/bin/sh
set -e

python3 - << 'PY'
from pathlib import Path

matches = list(Path(".").rglob("iokit/Kernel/arm/SweetFramebuffer.cpp"))
assert matches, "Could not locate iokit/Kernel/arm/SweetFramebuffer.cpp under current directory"
fb = matches[0]
root = fb.parents[3]
print(f"Patching XNU tree at: {root.resolve()}")

s = fb.read_text()

replacements = [
    (
        "fVig0 = (volatile uint32_t *)ml_io_map(0x05e05000, 0x1000);",
        "fVig0 = NULL; /* DDV: skip SM6225 MDP5 MMIO */",
        True,
    ),
    (
        "fCtl0 = (volatile uint32_t *)ml_io_map(0x05e02000, 0x1000);",
        "fCtl0 = NULL;",
        True,
    ),
    (
        "fIntf1 = (volatile uint32_t *)ml_io_map(0x05e6b000, 0x1000);",
        "fIntf1 = NULL;",
        True,
    ),
    (
        "fDsi = (volatile uint8_t *)ml_io_map(0x05e94000, 0x1000);",
        "fDsi = NULL;",
        False,
    ),
    (
        "fCons = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(kernel_task,\n\t\t    kIODirectionInOut | kIOMemoryPhysicallyContiguous, fsz, 0x00000000fffff000ull);",
        "fCons = NULL; /* DDV: keep console on physical 0x9D400000 */",
        True,
    ),
]

for old, new, required in replacements:
    if required:
        assert old in s, f"Missing expected pattern in SweetFramebuffer.cpp: {old!r}"
    s = s.replace(old, new)

fb.write_text(s)

serial = root / "pexpert/arm/pe_serial.c"
ps = serial.read_text()

old_nl = """static void
fbcon_newline(void)
{
\tfbcon_col = 0;
\tfbcon_row = (fbcon_row + 1) % fbcon_rows;
\tfbcon_clear_row(fbcon_row);
\tfbcon_clear_row((fbcon_row + 1) % fbcon_rows);
}"""

new_nl = """static void
fbcon_newline(void)
{
\tuint32_t row_px = 16 * FBCON_SCALE;
\tfbcon_col = 0;
\tif (fbcon_row + 1 < fbcon_rows) {
\t\tfbcon_row++;
\t} else {
\t\tfor (uint32_t y = 0; y < (fbcon_rows - 1) * row_px; y++) {
\t\t\tvolatile uint64_t *dst = (volatile uint64_t *)(fbcon_base + y * (fbcon_stride / 4));
\t\t\tvolatile uint64_t *src = (volatile uint64_t *)(fbcon_base + (y + row_px) * (fbcon_stride / 4));
\t\t\tfor (uint32_t x = 0; x < fbcon_width / 2; x++) {
\t\t\t\tdst[x] = src[x];
\t\t\t}
\t\t}
\t}
\tfbcon_clear_row(fbcon_row);
}"""

assert old_nl in ps, "Missing fbcon_newline in pexpert/arm/pe_serial.c"
serial.write_text(ps.replace(old_nl, new_nl, 1))
print("0160-ddv-direct-fbcon-scroll applied cleanly")
PY
