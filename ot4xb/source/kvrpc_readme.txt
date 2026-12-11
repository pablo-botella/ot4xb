kvrpc source folder:

The kvrpc folder contains the C client of kvrpc, kvrpccli.c and
kvrpccli.h, copied from the kvrpccli/c/ folder of its repository:

https://github.com/pablo-botella/kvrpc

The copy was taken on 2026-11-24 from the working copy of the
repository, before those files were first committed (its only
commit then was 17984e6, "Initial commit"): there is no tag to
point at yet. Line endings were converted from LF to CRLF, which
is this project's convention.

The copy was changed here on 2026-12-02, so it is not the file of
the repository any more: the clock of a call is GetTickCount64()
and its values are ULONGLONG (it was GetTickCount(), which wraps),
timeout_ms is a LONGLONG (it was a long), and the local fd_set,
timeval and digits are zero-initialised. The repository took the
same corrections afterwards in portable form (a uint64_t clock;
timeout_ms is still a long there). Compare before copying again.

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
