"""Give a MacBinary file another Mac name (the build system cannot name a target with spaces).
Usage: mbname.py in.bin out.bin "New Name" [--custom-icon] """
import binascii, sys

src, dst, name = sys.argv[1:4]
data = bytearray(open(src, "rb").read())
encoded = name.encode("mac-roman")
assert len(data) >= 128 and 0 < len(encoded) <= 31
data[1] = len(encoded)
data[2:65] = encoded.ljust(63, b"\0")
if "--custom-icon" in sys.argv[4:]:
    data[73] |= 0x04                                    # Finder flag kHasCustomIcon
data[124:126] = binascii.crc_hqx(bytes(data[:124]), 0).to_bytes(2, "big")   # MacBinary II header check
open(dst, "wb").write(data)
