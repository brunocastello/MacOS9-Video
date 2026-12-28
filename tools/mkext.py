"""mkext.py LOADER.flt SUPPORT.pef OUT.bin NAME VERSION [DRIVER.pef ...] : the extension as a MacBinary II file (type INIT, resources only)."""
import binascii, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import icon
loader, pef, out, name, version = sys.argv[1:6]
driver = [(b'ndrv', 128 + i, 0, open(p, 'rb').read()) for i, p in enumerate(sys.argv[6:])]       # Monitor Support
part_type, creator, about = (b'MonP', b'MonS', ', screen driver for the iBook G4') if driver else \
                            (b'SlpP', b'SlpS', ', sleep for Macs without official Mac OS 9 support')
code, part = open(loader, 'rb').read(), open(pef, 'rb').read()
assert len(code) > 32 and part[:12] == b'Joy!peffpwpc'
text = lambda s: bytes([len(s)]) + s.encode('mac_roman')
SYS_LOCKED = 0x40 | 0x10
stage = bytes([0x20, int(version[-1])]) if 'd' in version else bytes([0x80, 0])         # 1.0d3, development; 1.0, final
vers = lambda long: bytes([1, 0]) + stage + struct.pack('>H', 0) + text(version) + text(long)
icons = [(kind, -16455, 0, body) for kind, body in icon.resources(icon.monitor if driver else icon.zzz)]
items = [(b'INIT', 0, SYS_LOCKED, code), (part_type, 128, 0, part), *driver, *icons,
         (b'vers', 1, 0, vers(version + about)), (b'vers', 2, 0, vers('Mac OS 9 on newer Macs'))]
data, refs = b'', {}
for kind, number, flags, body in items:
    refs.setdefault(kind, []).append((number, flags, len(data)))
    data += struct.pack('>I', len(body)) + body
types, lists, at = b'', b'', 2 + 8 * len(refs)
for kind, group in refs.items():
    types += kind + struct.pack('>HH', len(group) - 1, at + len(lists))
    for number, flags, place in group:
        lists += struct.pack('>hhII', number, -1, flags << 24 | place, 0)
body = struct.pack('>H', len(refs) - 1) + types + lists
table = bytes(16 + 4 + 2) + struct.pack('>HHH', 0, 28, 28 + len(body)) + body
head = struct.pack('>IIII', 256, 256 + len(data), len(data), len(table))
fork = head + bytes(240) + data + head + table[16:]
h = bytearray(128)
h[1:2 + len(name)] = text(name)
h[65:73] = b'INIT' + creator
h[73] = 0x04                                    # Finder: it has its own icon
struct.pack_into('>II', h, 83, 0, len(fork))
struct.pack_into('>II', h, 91, 0xE5F6A000, 0xE5F6A000)
h[122] = h[123] = 129
struct.pack_into('>H', h, 124, binascii.crc_hqx(bytes(h[:124]), 0))
open(out, 'wb').write(bytes(h) + fork + bytes(-len(fork) % 128))
print(out, 'loader', len(code), 'PowerPC part', len(part))
