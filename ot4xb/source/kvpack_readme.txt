kvpack source folder:

The kvpack folder contains the C writer and reader of kvpack,
kvpack.c and kvpack.h, copied from the capi/ folder of its
repository:

https://github.com/pablo-botella/kvpack

The copy corresponds exactly to tag v0.0.5 (commit
8e21bb4f0fd30dbcfec1ac809157c249773b95c0 of 2026-11-12). Only
kvpack.c and kvpack.h were taken at first; dyn_buffer.c and
dyn_buffer.h, of the same tag, were added later because the kvrpc
client and the server of ot4xb_kvrpc.cpp need them (see kvrpc_readme.txt). The optional
kvp_arena files and the Harbour wrapper of capi/ are not needed
here. No file was modified, except that line endings were
converted from LF to CRLF, which is this project's convention.

---------
kvpack:

kvpack is a tiny binary format that packs the data of a call (a
request or its reply) between programs in Go, C, Harbour and
Xbase++: a command number plus a flat list of typed key/value
items, with a crc32 over the payload. The C implementation is
ANSI C (C89) with 64-bit integers and does no allocation.

kvpack is copyright (c) 2026 Pablo Botella Navarro and licensed
under the MIT License.

Repository:
https://github.com/pablo-botella/kvpack
