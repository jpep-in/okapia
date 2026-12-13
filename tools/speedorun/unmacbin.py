#!/usr/bin/env python3
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
"""unmacbin.py SRC.bin DESTDIR: a MacBinary file written as a native file (data fork, resource fork,
Finder type and creator) into DESTDIR, a folder of an HFS+ volume attached with
`hdiutil attach -imagekey diskimage-class=CRawDiskImage` (how speedorun goes into 8.6 and 9.2.2 cards;
scripts/build-speedorun.sh does HFS volumes with hfsutils)."""
import struct, subprocess, sys
d = open(sys.argv[1], 'rb').read()
name = d[2:2 + d[1]].decode('mac_roman')
ftype, creator = d[65:69], d[69:73]
flags = (d[73] << 8) | d[101]
dlen, rlen = struct.unpack('>II', d[83:91])
doff = 128
roff = doff + ((dlen + 127) // 128) * 128
path = sys.argv[2].rstrip('/') + '/' + name.replace('/', ':')
open(path, 'wb').write(d[doff:doff + dlen])
if rlen:
    open(path + '/..namedfork/rsrc', 'wb').write(d[roff:roff + rlen])
fi = ftype + creator + struct.pack('>H', flags & ~0x0100) + b'\0' * 6 + b'\0' * 16
subprocess.run(['xattr', '-wx', 'com.apple.FinderInfo', fi.hex(), path], check=True)
print(path, ftype, creator, dlen, rlen)
