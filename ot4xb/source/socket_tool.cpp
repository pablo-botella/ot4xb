//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// Plain C socket functions that complete the ones of ot4xb_socket.cpp: get_connected_socket, wsa_select,
// wsa_send_data, wsa_receive_data ...
// -----------------------------------------------------------------------------------------------------------------
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <ws2def.h>
#include <ws2tcpip.h>
#include <ot4xb_api.h>
// -----------------------------------------------------------------------------------------------------------------
BEGIN_EXTERN_C
// -----------------------------------------------------------------------------------------------------------------
// TCP. Sending is in ot4xb_socket.cpp
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_sock_startup
            | syntax_: `BOOL ot4xb_sock_startup( void )`
            | header: ot4xb_c_exported.h
            | category: c-api/socket
            | mangled-name: ot4xb_sock_startup
            | _kw_: ot4xb_sock_startup, Function
   }}*/
/*{{|desc: Initializes Winsock 2.2 for the process. Each successful call needs its own
      ot4xb_sock_cleanup().

    Returns BOOL - TRUE when Winsock is ready. }}*/
OT4XB_API BOOL __cdecl ot4xb_sock_startup( void ){ WSADATA wd; return WSAStartup( MAKEWORD( 2, 2 ), &wd ) == 0; }
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_sock_cleanup
            | syntax_: `void ot4xb_sock_cleanup( void )`
            | header: ot4xb_c_exported.h
            | category: c-api/socket
            | mangled-name: ot4xb_sock_cleanup
            | _kw_: ot4xb_sock_cleanup, Function
   }}*/
/*{{|desc: Undoes one successful call to ot4xb_sock_startup().

    Returns nothing. }}*/
OT4XB_API void __cdecl ot4xb_sock_cleanup( void ){ WSACleanup(); }
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_sock_close
            | syntax_: `void ot4xb_sock_close( SOCKET s )`
            | header: ot4xb_c_exported.h
            | category: c-api/socket
            | mangled-name: ot4xb_sock_close
            | _kw_: ot4xb_sock_close, Function
   }}*/
/*{{|desc: Closes a socket.
    | params:
    - `s` SOCKET - Socket to close; INVALID_SOCKET is ignored.

    Returns nothing. }}*/
OT4XB_API void __cdecl ot4xb_sock_close( SOCKET s ){ if( s != INVALID_SOCKET ){ closesocket( s ); } }
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_sock_listen
            | syntax_: `SOCKET ot4xb_sock_listen( LPSTR ip, int port, int backlog )`
            | header: ot4xb_c_exported.h
            | category: c-api/socket
            | mangled-name: ot4xb_sock_listen
            | _kw_: ot4xb_sock_listen, Function
   }}*/
/*{{|desc: Opens a TCP socket (IPv4 only) that listens for connections. No other process can take the same
      port while it is open, and child processes do not inherit it. The socket is non-blocking: take the
      connections with ot4xb_sock_accept().
    | params:
    - `ip` LPSTR - Dotted IP address to listen on: 127.0.0.1 for this computer alone, 0.0.0.0 for all its
      addresses. Host names are not resolved.
    - `port` int - TCP port, 0 to 65535; 0 takes a free one, see ot4xb_sock_port().
    - `backlog` int - How many connections may wait to be accepted, as in listen().

    Returns SOCKET - Listening socket, or INVALID_SOCKET when a parameter is wrong or the port is not
      available. Release it with ot4xb_sock_close(). }}*/
OT4XB_API SOCKET __cdecl ot4xb_sock_listen( LPSTR ip, int port, int backlog )
{
   sockaddr_in sa = { 0 };
   SOCKET      s = INVALID_SOCKET;
   BOOL        bExclusive = TRUE;
   u_long      nNonBlocking = 1;

   if( !ip || port < 0 || port > 65535 ){ return INVALID_SOCKET; }
   sa.sin_family      = AF_INET;
   sa.sin_port        = htons( (u_short) port );
   sa.sin_addr.s_addr = inet_addr( ip );
   if( sa.sin_addr.s_addr == INADDR_NONE ){ return INVALID_SOCKET; }

   s = socket( AF_INET, SOCK_STREAM, IPPROTO_TCP );
   if( s == INVALID_SOCKET ){ return INVALID_SOCKET; }
   SetHandleInformation( (HANDLE) s, HANDLE_FLAG_INHERIT, 0 );    // a child process must not keep the port
   // no other process can take the port; and accept() must not wait, see ot4xb_sock_accept()
   if( setsockopt( s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char*) &bExclusive, sizeof( bExclusive ) ) != 0 ||
       ioctlsocket( s, FIONBIO, &nNonBlocking ) != 0 ||
       bind( s, (sockaddr*) &sa, sizeof( sa ) ) != 0 || listen( s, backlog ) != 0 )
   {
      int nError = WSAGetLastError();                             // closesocket() forgets it
      closesocket( s );
      WSASetLastError( nError );
      return INVALID_SOCKET;
   }
   return s;
}
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_sock_port
            | syntax_: `int ot4xb_sock_port( SOCKET s )`
            | header: ot4xb_c_exported.h
            | category: c-api/socket
            | mangled-name: ot4xb_sock_port
            | _kw_: ot4xb_sock_port, Function
   }}*/
/*{{|desc: Gives the local port of a socket, to know which one was taken when it listens on port 0.
    | params:
    - `s` SOCKET - Socket to ask.

    Returns int - Local TCP port, 0 when it fails. }}*/
OT4XB_API int __cdecl ot4xb_sock_port( SOCKET s )
{
   sockaddr_in sa = { 0 };
   int cb = sizeof( sa );
   if( getsockname( s, (sockaddr*) &sa, &cb ) != 0 ){ return 0; }
   return ntohs( sa.sin_port );
}
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_sock_accept
            | syntax_: `int ot4xb_sock_accept( SOCKET s, int ms, SOCKET* ps )`
            | header: ot4xb_c_exported.h
            | category: c-api/socket
            | mangled-name: ot4xb_sock_accept
            | _kw_: ot4xb_sock_accept, Function
   }}*/
/*{{|desc: Waits for a connection on a listening socket. The new socket is blocking, sends small blocks
      without delay (TCP_NODELAY) and is not inherited by child processes. Several threads may wait on the
      same listening socket: when one takes the connection first, the others get 0.
    | params:
    - `s` SOCKET - Listening socket made with ot4xb_sock_listen().
    - `ms` int - Milliseconds to wait; 0 does not wait, and -1 skips the test and gives 0.
    - `ps` SOCKET* - Receives the new socket, or INVALID_SOCKET when there is none. Release it with
      ot4xb_sock_close().

    Returns int - 1 when there is a connection, 0 when there was none, -1 on error. }}*/
OT4XB_API int __cdecl ot4xb_sock_accept( SOCKET s, int ms, SOCKET* ps )
{
   u_long nNonBlocking = 0;
   BOOL   bNoDelay = TRUE;
   SOCKET sc = INVALID_SOCKET;
   int    n = 0;

   ps[0] = INVALID_SOCKET;
   n = wsa_select( s, ms, 1 );
   if( n <= 0 ){ return ( n < 0 ) ? -1 : 0; }
   sc = accept( s, 0, 0 );
   if( sc == INVALID_SOCKET )
   {
      n = WSAGetLastError();
      return ( n == WSAEWOULDBLOCK || n == WSAECONNRESET ) ? 0 : -1;
   }
   SetHandleInformation( (HANDLE) sc, HANDLE_FLAG_INHERIT, 0 );
   ioctlsocket( sc, FIONBIO, &nNonBlocking );                     // it took it from the listening one
   setsockopt( sc, IPPROTO_TCP, TCP_NODELAY, (char*) &bNoDelay, sizeof( bNoDelay ) );
   ps[0] = sc;
   return 1;
}
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_sock_connect
            | syntax_: `SOCKET ot4xb_sock_connect( LPSTR host, int port, int ms )`
            | header: ot4xb_c_exported.h
            | category: c-api/socket
            | mangled-name: ot4xb_sock_connect
            | _kw_: ot4xb_sock_connect, Function
   }}*/
/*{{|desc: Connects to a TCP server, trying every address of the host in turn. The socket is blocking, sends
      small blocks without delay (TCP_NODELAY) and is not inherited by child processes.
    | params:
    - `host` LPSTR - Name or address of the server, IPv4 or IPv6.
    - `port` int - TCP port.
    - `ms` int - Milliseconds for all the addresses. The resolution of a name is not covered by it.

    Returns SOCKET - The connection, or INVALID_SOCKET when it fails: WSAGetLastError() gives WSAETIMEDOUT or
      the error. Release it with ot4xb_sock_close(). }}*/
OT4XB_API SOCKET __cdecl ot4xb_sock_connect( LPSTR host, int port, int ms )
{
   ULONGLONG qwStart = GetTickCount64();
   addrinfo  hints = { 0 };
   addrinfo* pFirst = 0;
   addrinfo* p = 0;
   char      szPort[ 16 ] = { 0 };
   BOOL      bNoDelay = TRUE;
   SOCKET    s = INVALID_SOCKET;
   int       nError = 0;

   hints.ai_family   = AF_UNSPEC;
   hints.ai_socktype = SOCK_STREAM;
   hints.ai_protocol = IPPROTO_TCP;
   wsprintfA( szPort, "%i", port );
   nError = getaddrinfo( host, szPort, &hints, &pFirst );
   if( nError != 0 ){ WSASetLastError( nError ); return INVALID_SOCKET; }
   nError = WSAHOST_NOT_FOUND;
   for( p = pFirst; p && s == INVALID_SOCKET; p = p->ai_next )
   {
      ULONGLONG qwElapsed = GetTickCount64() - qwStart;
      int       nLeft = ( ms > 0 && qwElapsed < (ULONGLONG) ms ) ? ms - (int) qwElapsed : 0;
      u_long    nNonBlocking = 1;

      s = socket( p->ai_family, p->ai_socktype, p->ai_protocol );
      if( s == INVALID_SOCKET ){ nError = WSAGetLastError(); continue; }
      SetHandleInformation( (HANDLE) s, HANDLE_FLAG_INHERIT, 0 );
      ioctlsocket( s, FIONBIO, &nNonBlocking );
      nError = ( connect( s, p->ai_addr, (int) p->ai_addrlen ) == 0 ) ? 0 : WSAGetLastError();
      if( nError == WSAEWOULDBLOCK )
      {
         int n = wsa_select( s, nLeft, 2 | 4 );             // writable: connected. error: refused
         int cb = sizeof( nError );
         if( n < 0 ){ nError = WSAGetLastError(); }
         else if( n == 0 ){ nError = WSAETIMEDOUT; }
         else if( getsockopt( s, SOL_SOCKET, SO_ERROR, (char*) &nError, &cb ) != 0 ){ nError = WSAGetLastError(); }
      }
      if( nError != 0 ){ closesocket( s ); s = INVALID_SOCKET; continue; }
      nNonBlocking = 0;
      ioctlsocket( s, FIONBIO, &nNonBlocking );
      setsockopt( s, IPPROTO_TCP, TCP_NODELAY, (char*) &bNoDelay, sizeof( bNoDelay ) );
   }
   freeaddrinfo( pFirst );
   if( s == INVALID_SOCKET ){ WSASetLastError( nError ); }
   return s;
}
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_sock_recv
            | syntax_: `int ot4xb_sock_recv( SOCKET s, LPSTR p, int cb, int ms )`
            | header: ot4xb_c_exported.h
            | category: c-api/socket
            | mangled-name: ot4xb_sock_recv
            | _kw_: ot4xb_sock_recv, Function
   }}*/
/*{{|desc: Receives exactly cb bytes from a socket, in as many reads as it takes. Unlike
      wsa_receive_data() it tells a closed connection from a time out.
    | params:
    - `s` SOCKET - Connected socket to read from.
    - `p` LPSTR - Destination buffer of at least cb bytes. When the result is not 1 it may hold a part of
      the data.
    - `cb` int - Number of bytes to receive.
    - `ms` int - Milliseconds for the whole block, not for each read; 0 takes only what has already
      arrived.

    Returns int - 1 when the cb bytes are in p, 0 when the peer closed before the first one, -1 when the
      time ran out, the connection was cut halfway or it failed: WSAGetLastError() gives WSAETIMEDOUT,
      WSAECONNRESET or the error. }}*/
OT4XB_API int __cdecl ot4xb_sock_recv( SOCKET s, LPSTR p, int cb, int ms )
{
   ULONGLONG qwStart = GetTickCount64();
   int       nDone = 0;

   while( nDone < cb )
   {
      ULONGLONG qwElapsed = GetTickCount64() - qwStart;
      int       nLeft = ( ms > 0 && qwElapsed < (ULONGLONG) ms ) ? ms - (int) qwElapsed : 0;
      int       n = wsa_select( s, nLeft, 1 );
      if( n == 0 ){ WSASetLastError( WSAETIMEDOUT ); }
      if( n <= 0 ){ return -1; }
      n = recv( s, p + nDone, cb - nDone, 0 );
      if( n == 0 && nDone ){ WSASetLastError( WSAECONNRESET ); return -1; }
      if( n == 0 ){ return 0; }
      if( n < 0 )
      {
         if( WSAGetLastError() == WSAEWOULDBLOCK ){ continue; }
         return -1;
      }
      nDone += n;
   }
   return 1;
}
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_sock_send_timeout
            | syntax_: `BOOL ot4xb_sock_send_timeout( SOCKET s, DWORD ms )`
            | header: ot4xb_c_exported.h
            | category: c-api/socket
            | mangled-name: ot4xb_sock_send_timeout
            | _kw_: ot4xb_sock_send_timeout, Function
   }}*/
/*{{|desc: Sets how long each send on the socket may wait for a peer that does not read (SO_SNDTIMEO).
    | params:
    - `s` SOCKET - Connected socket.
    - `ms` DWORD - Milliseconds; 0 waits for ever, which is the default of Windows.

    Returns BOOL - TRUE when it was set. }}*/
OT4XB_API BOOL __cdecl ot4xb_sock_send_timeout( SOCKET s, DWORD ms )
{
   return setsockopt( s, SOL_SOCKET, SO_SNDTIMEO, (char*) &ms, sizeof( ms ) ) == 0;
}
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
END_EXTERN_C
