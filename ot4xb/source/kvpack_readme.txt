kvpack source folder:

The kvpack folder contains the C writer and reader of kvpack,
kvpack.c and kvpack.h, copied from the capi/ folder of its
repository:

https://github.com/pablo-botella/kvpack

kvpack.c and kvpack.h are the ones of the working copy of the
repository on 2026-12-11, later than tag v0.0.5 and not yet
released: they add the service id of a command (kvp_service,
kvp_set_service, KVP_SERVICE, KVP_NUMBER, KVP_COMMAND).
dyn_buffer.c and dyn_buffer.h, which the kvrpc client and the
server of ot4xb_kvrpc.cpp need (see kvrpc_readme.txt), are those
of tag v0.0.5. The optional kvp_arena files and the Harbour wrapper
of capi/ are not needed here. No file was modified, except that
line endings were converted from LF to CRLF, which is this
project's convention. When the files change in the repository they
are copied here again, whole.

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
