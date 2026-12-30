"""Проверка имени и CRC32 GNU debuglink в PE, без сторонних модулей."""
import argparse
import struct
import zlib
from pathlib import Path

def verify(exe, debug):
    b = exe.read_bytes()
    if b[:2] != b'MZ': raise ValueError('Not MZ')
    p, = struct.unpack_from('<I', b, 60)
    if b[p:p+4] != b'PE\0\0': raise ValueError('Not PE')
    count = struct.unpack_from('<H', b, p+6)[0]
    sym, nsym = struct.unpack_from('<II', b, p+12)
    opt = struct.unpack_from('<H', b, p+20)[0]
    strings = sym + 18*nsym
    for i in range(count):
        off = p+24+opt+40*i
        name = b[off:off+8].split(b'\0')[0]
        if name.startswith(b'/'):
            pos = strings + int(name[1:])
            name = b[pos:b.index(b'\0',pos)]
        if name != b'.gnu_debuglink': continue
        size, start = struct.unpack_from('<II', b, off+16)
        data = b[start:start+size]
        end = data.index(0)
        crc, = struct.unpack_from('<I', data, (end+4)&~3)
        if data[:end] != debug.name.encode('utf-8') or crc != zlib.crc32(debug.read_bytes()):
            raise ValueError('Debuglink name or CRC mismatch')
        return crc
    raise ValueError('Missing .gnu_debuglink')

if __name__ == '__main__':
    p = argparse.ArgumentParser(); p.add_argument('exe',type=Path); p.add_argument('debug',type=Path)
    a = p.parse_args(); print(f'Debuglink CRC32: {verify(a.exe,a.debug):08x}')
