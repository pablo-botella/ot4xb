kvrpc source folder:

The kvrpc folder contains the C client of kvrpc, kvrpccli.c and
kvrpccli.h, copied from the kvrpccli/c/ folder of its repository:

https://github.com/pablo-botella/kvrpc

The copy is the one of the working copy of the repository on
2026-12-11, not yet released (there is no tag to point at). No
file was modified, except that line endings were converted from LF
to CRLF, which is this project's convention. When the files change
in the repository they are copied here again, whole: nothing is
corrected in this copy.

It needs dyn_buffer.c and dyn_buffer.h of kvpack, which are in the
kvpack folder (see kvpack_readme.txt); the project compiles it with
that folder in its include path. It links ws2_32 (a #pragma comment
in the .c file).

The C server of kvrpc (kvrpcsrv.c) is not here: the KVRPCSRV class
has a server of its own in ot4xb_kvrpc.cpp, whose threads are
Xbase++ threads that live as long as the server, which is not how
the C server works (it asks the application for a thread for each
connection).

---------
kvrpc:

kvrpc carries kvpack messages over a TCP socket and nothing else:
a client connects, writes one message and reads one message back,
over a connection that stays open for the next call. The header of
a kvpack message says how long it is, so nothing else frames it.
There is no authentication and no encryption in it. The C client
and server are ANSI C (C89), for Winsock and BSD sockets.

kvrpc is copyright (c) 2026 Pablo Botella Navarro and licensed
under the MIT License.

Repository:
https://github.com/pablo-botella/kvrpc
