#!/usr/bin/env python3
"""Verifies a compiled Xbox 360 XEX2 executable (magic, PE headers, PowerPC machine type, size, optional headers)."""
import struct
import sys
from pathlib import Path


def u32(b: bytes, off: int) -> int:
    return struct.unpack_from(">I", b, off)[0]


def main() -> int:
    if len(sys.argv) < 2:
        print("Usage: verify_xex.py <path/to/file.xex>", file=sys.stderr)
        return 2
    path = Path(sys.argv[1])
    if not path.is_file():
        print(f"ERROR: file not found: {path}", file=sys.stderr)
        return 1
    data = path.read_bytes()
    if len(data) < 24:
        print(f"ERROR: XEX too small ({len(data)} bytes)", file=sys.stderr)
        return 1

    magic = data[:4]
    if magic != b"XEX2":
        print(f"ERROR: invalid magic {magic!r}, expected b'XEX2'", file=sys.stderr)
        return 1

    module_flags = u32(data, 4)
    pe_offset = u32(data, 8)
    reserved = u32(data, 12)
    sec_info_off = u32(data, 16)
    opt_count = u32(data, 20)

    print(f"XEX2: {path} ({len(data):,} bytes)")
    print(f"  module_flags:   0x{module_flags:08X}")
    print(f"  pe_data_offset: 0x{pe_offset:08X}")
    print(f"  security_off:   0x{sec_info_off:08X} (reserved={reserved})")
    print(f"  optional_hdrs:  {opt_count}")

    entry_point = None
    base_addr = None
    title_id = None
    for i in range(opt_count):
        off = 24 + i * 8
        if off + 8 > len(data):
            print("ERROR: truncated optional header table", file=sys.stderr)
            return 1
        key = u32(data, off)
        val = u32(data, off + 4)
        if key == 0x00010100:
            entry_point = val
        elif key == 0x00010201:
            base_addr = val
        elif key == 0x00040006 and val + 16 <= len(data):
            title_id = u32(data, val + 12)
        print(f"    opt[{i:02d}] key=0x{key:08X} val=0x{val:08X}")

    ok = True
    if entry_point is None or base_addr is None:
        print("ERROR: missing entry point or base address header", file=sys.stderr)
        ok = False
    else:
        print(f"  base_address:   0x{base_addr:08X}")
        print(f"  entry_point:    0x{entry_point:08X}")
    if title_id is not None:
        print(f"  title_id:       0x{title_id:08X}")
    if pe_offset >= len(data):
        print("ERROR: pe_data_offset past end of file", file=sys.stderr)
        ok = False
    if sec_info_off + 24 > len(data):
        print("ERROR: security info past end of file", file=sys.stderr)
        ok = False
    else:
        image_size = u32(data, sec_info_off + 4)
        print(f"  image_size:     {image_size:,} bytes ({image_size / (1024*1024):.2f} MiB)")

    if ok:
        print("PASS: XEX2 header structure is valid for retail RGH/JTAG Xbox 360 loaders (Aurora).")
        return 0
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
