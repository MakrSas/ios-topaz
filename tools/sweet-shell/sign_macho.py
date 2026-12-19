#!/usr/bin/env python3
"""Convert an ld64.lld arm64 binary with self-contained __TEXT into a static,
ad-hoc signed Mach-O executable (LC_UNIXTHREAD + LC_CODE_SIGNATURE, no dyld)."""
import hashlib, struct, sys

MH_MAGIC_64, CPU_TYPE_ARM64, MH_EXECUTE, MH_NOUNDEFS = 0xfeedfacf, 0x0100000c, 2, 1
LC_SEGMENT_64, LC_SYMTAB, LC_UNIXTHREAD, LC_CODE_SIGNATURE = 0x19, 0x2, 0x5, 0x1d
ARM_THREAD_STATE64, ARM_THREAD_STATE64_COUNT = 6, 68
VM_PROT_R, VM_PROT_X = 1, 4
BASE = 0x100000000
CS_PAGE_SHIFT = 12
IDENT = b'org.sweet.shell\0'


def align_up(v, a):
    return (v + a - 1) & ~(a - 1)


def segment(name, vmaddr, vmsize, fileoff, filesize, prot, sections=b''):
    nsects = len(sections) // 80
    hdr = struct.pack('<II16sQQQQIIII', LC_SEGMENT_64, 72 + len(sections), name.encode(),
                      vmaddr, vmsize, fileoff, filesize, prot, prot, nsects, 0)
    return hdr + sections


def code_signature(image, code_limit, text_size):
    page = 1 << CS_PAGE_SHIFT
    hashes = b''.join(
        hashlib.sha256(image[o:min(o + page, code_limit)]).digest()
        for o in range(0, code_limit, page)
    )
    nslots = len(hashes) // 32
    hdr_len = 88
    ident_off = hdr_len
    hash_off = ident_off + len(IDENT)
    cd_len = hash_off + len(hashes)
    cd = struct.pack(
        '>9I4BI', 0xfade0c02, cd_len, 0x20400, 0x2,
        hash_off, ident_off, 0, nslots, code_limit,
        32, 2, 0, CS_PAGE_SHIFT, 0
    )
    cd += struct.pack('>III', 0, 0, 0)
    cd += struct.pack('>QQQQ', 0, 0, text_size, 1)
    assert len(cd) == hdr_len
    cd += IDENT + hashes
    sb_hdr = 12 + 8
    return struct.pack('>3I', 0xfade0cc0, sb_hdr + len(cd), 1) + struct.pack('>II', 0, sb_hdr) + cd


def main():
    raw = open(sys.argv[1], 'rb').read()
    magic, cpu, _, ftype, ncmds, sizeofcmds, _, _ = struct.unpack_from('<8I', raw, 0)
    assert magic == MH_MAGIC_64 and cpu == CPU_TYPE_ARM64 and ftype == MH_EXECUTE

    off = 32
    text_vmaddr = text_vmsize = text_fileoff = text_filesize = 0
    text_sections = b''
    min_sect_off = None
    symtab = None

    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', raw, off)
        if cmd == LC_SEGMENT_64:
            seg = raw[off + 8:off + 24].split(b'\0')[0].decode()
            vmaddr, vmsize, fileoff, filesize, _, _, nsects, _ = struct.unpack_from('<QQQQIIII', raw, off + 24)
            if seg == '__TEXT':
                text_vmaddr, text_vmsize, text_fileoff, text_filesize = vmaddr, vmsize, fileoff, filesize
                text_sections = raw[off + 72:off + 72 + 80 * nsects]
                for i in range(nsects):
                    s = off + 72 + 80 * i
                    _, _, soff = struct.unpack_from('<QQI', raw, s + 32)
                    if soff and (min_sect_off is None or soff < min_sect_off):
                        min_sect_off = soff
            elif seg in ('__DATA', '__DATA_CONST'):
                assert vmsize == 0, f'unexpected writable segment {seg}'
        elif cmd == LC_SYMTAB:
            symtab = struct.unpack_from('<4I', raw, off + 8)
        off += size

    assert text_vmaddr == BASE and symtab and min_sect_off is not None
    symoff, nsyms, stroff, _ = symtab
    entry_pc = None
    for i in range(nsyms):
        strx, ntype, _, _, value = struct.unpack_from('<IBBHQ', raw, symoff + 16 * i)
        if raw[stroff + strx:].split(b'\0')[0] == b'_start' and (ntype & 1):
            entry_pc = value
            break
    assert entry_pc is not None, '_start symbol not found'

    sig_size = len(code_signature(bytes(text_filesize), text_filesize, text_vmsize))
    le_vmsize = align_up(sig_size, 0x4000)

    thread = struct.pack('<IIII', LC_UNIXTHREAD, 16 + 4 * ARM_THREAD_STATE64_COUNT,
                         ARM_THREAD_STATE64, ARM_THREAD_STATE64_COUNT)
    state = [0] * 33
    state[32] = entry_pc
    thread += struct.pack('<33QII', *state, 0, 0)

    cmds = [
        segment('__PAGEZERO', 0, BASE, 0, 0, 0),
        segment('__TEXT', BASE, text_vmsize, 0, text_filesize, VM_PROT_R | VM_PROT_X, text_sections),
        segment('__LINKEDIT', BASE + text_vmsize, le_vmsize, text_filesize, sig_size, VM_PROT_R),
        thread,
        struct.pack('<4I', LC_CODE_SIGNATURE, 16, text_filesize, sig_size),
    ]
    lc = b''.join(cmds)
    assert 32 + len(lc) <= min_sect_off, f'header ({32 + len(lc)}) overlaps first section ({min_sect_off})'

    header = struct.pack('<8I', MH_MAGIC_64, CPU_TYPE_ARM64, 0, MH_EXECUTE, len(cmds), len(lc), MH_NOUNDEFS, 0)
    image = bytearray(raw[text_fileoff:text_fileoff + text_filesize])
    image[:min_sect_off] = b'\0' * min_sect_off
    image[:32 + len(lc)] = header + lc

    sig = code_signature(bytes(image), text_filesize, text_vmsize)
    assert len(sig) == sig_size
    out = bytes(image) + sig
    open(sys.argv[2], 'wb').write(out)
    print(f'Built static {sys.argv[2]}: {len(out)} bytes (entry=0x{entry_pc:x}, text=0x{text_filesize:x}, sig={sig_size})')


if __name__ == '__main__':
    main()
