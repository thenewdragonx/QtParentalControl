# Проверка основных флагов PE32+ без сторонних модулей.
import struct, sys
from pathlib import Path
b = Path(sys.argv[1]).read_bytes()
def u16(i): return struct.unpack_from('<H', b, i)[0]
def u32(i): return struct.unpack_from('<I', b, i)[0]
p = u32(60)
assert b[:2] == b'MZ' and b[p:p+4] == b'PE\0\0'
assert u16(p+4) == 0x8664 and u16(p+24) == 0x20b
assert u16(p+24+68) == 2, 'Not GUI'
f = u16(p+24+70)
assert f & 0x160 == 0x160, 'Missing ASLR/NX/high entropy'
if sys.argv[2] == 'msvc':
    assert f & 0x4000, 'Missing CFG flag'
    assert u32(p+24+112+10*8), 'Missing load configuration'
print(f'PE32+ GUI, DLL characteristics: {f:#06x}')
