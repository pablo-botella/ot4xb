//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
#include <ot4xb_api.h>
#include <sddl.h>
// -----------------------------------------------------------------------------------------------------------------
BEGIN_EXTERN_C
// -----------------------------------------------------------------------------------------------------------------
// Named pipes, both sides, as a stream of bytes. The name is the whole one: "\\.\pipe\name". Each instance serves
// one client at a time: a server has as many as clients at once, all with the same name, usually one per thread.
// The handles are opened for overlapped I/O, so they are only for the functions below.
// -----------------------------------------------------------------------------------------------------------------
// Ends an operation that was started with po: 1 when it is done, 0 when ms went by first, and then it is cancelled,
// -1 on error. It never returns while the system can still write to po or to the buffer of the operation.
static int pipe_io_end( HANDLE h, OVERLAPPED* po, BOOL bStarted, DWORD ms, DWORD* pcb )
{
   BOOL bCancelled = FALSE;

   if( !bStarted && GetLastError() != ERROR_IO_PENDING ){ return -1; }
   if( WaitForSingleObject( po->hEvent, ms ) != WAIT_OBJECT_0 )
   {
      bCancelled = TRUE;
      CancelIoEx( h, po );
   }
   if( GetOverlappedResult( h, po, pcb, TRUE ) ){ return 1; }     // also when it ended just before the cancel
   return ( bCancelled && GetLastError() == ERROR_OPERATION_ABORTED ) ? 0 : -1;
}
static BOOL pipe_io_init( OVERLAPPED* po )
{
   ZeroMemory( po, sizeof( OVERLAPPED ) );
   po->hEvent = CreateEvent( 0, TRUE, FALSE, 0 );
   return po->hEvent != 0;
}
static void pipe_io_free( OVERLAPPED* po )                        // the error of the operation is kept
{
   DWORD dwError = GetLastError();
   CloseHandle( po->hEvent );
   SetLastError( dwError );
}
static BOOL pipe_is_closed( void )
{
   DWORD dw = GetLastError();
   return dw == ERROR_BROKEN_PIPE || dw == ERROR_PIPE_NOT_CONNECTED || dw == ERROR_NO_DATA;
}
static DWORD pipe_time_left( ULONGLONG qwStart, int ms )
{
   ULONGLONG qwElapsed = GetTickCount64() - qwStart;
   return ( ms > 0 && qwElapsed < (ULONGLONG) ms ) ? (DWORD) ( (ULONGLONG) ms - qwElapsed ) : 0;
}
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_pipe_listen
            | syntax_: `HANDLE ot4xb_pipe_listen( LPSTR name, DWORD cbBuffer, BOOL bFirst )`
            | header: ot4xb_c_exported.h
            | category: c-api/pipe
            | mangled-name: ot4xb_pipe_listen
            | _kw_: ot4xb_pipe_listen, Function
   }}*/
/*{{|desc: Creates one instance of a named pipe server. An instance serves one client at a time: create as
      many as clients at once, all with the same name. Clients of other computers are refused. Any user of this
      computer may connect, read and write, as with a socket on the loopback address, but only the user of the
      server, the system and the administrators may create instances of the pipe.
    | params:
    - `name` LPSTR - Whole name of the pipe, such as `\\.\pipe\name`.
    - `cbBuffer` DWORD - Size in bytes of each of the two buffers of the instance, the one to read and the
      one to write.
    - `bFirst` BOOL - TRUE for the first instance of the server: it fails when the name is already in use.
      FALSE for the others.

    Returns HANDLE - The instance, or INVALID_HANDLE_VALUE when it fails. Release it with
      ot4xb_pipe_close(). }}*/
OT4XB_API HANDLE __cdecl ot4xb_pipe_listen( LPSTR name, DWORD cbBuffer, BOOL bFirst )
{
   // The owner, the system and the administrators, everything. Everyone else may connect, read and write, which
   // is all a client does: not create instances, which is how a program would pass for the server.
   SECURITY_ATTRIBUTES sa = { sizeof( SECURITY_ATTRIBUTES ), 0, FALSE };
   HANDLE h      = INVALID_HANDLE_VALUE;
   DWORD  dwError = 0;

   if( !ConvertStringSecurityDescriptorToSecurityDescriptorA( "D:(A;;GA;;;OW)(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x12019b;;;WD)",
                                                              SDDL_REVISION_1, &sa.lpSecurityDescriptor, 0 ) )
   {
      return INVALID_HANDLE_VALUE;
   }
   h = CreateNamedPipeA( name, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | ( bFirst ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0 ),
                         PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                         PIPE_UNLIMITED_INSTANCES, cbBuffer, cbBuffer, 0, &sa );
   dwError = GetLastError();
   LocalFree( sa.lpSecurityDescriptor );
   SetLastError( dwError );
   return h;
}
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_pipe_accept
            | syntax_: `int ot4xb_pipe_accept( HANDLE h, int ms )`
            | header: ot4xb_c_exported.h
            | category: c-api/pipe
            | mangled-name: ot4xb_pipe_accept
            | _kw_: ot4xb_pipe_accept, Function
   }}*/
/*{{|desc: Waits for a client on an instance of a named pipe server. A client that came and left before
      the call is skipped.
    | params:
    - `h` HANDLE - Instance made with ot4xb_pipe_listen().
    - `ms` int - Milliseconds to wait; 0 or less does not wait.

    Returns int - 1 when there is a client, 0 when there was none, -1 on error. }}*/
OT4XB_API int __cdecl ot4xb_pipe_accept( HANDLE h, int ms )
{
   OVERLAPPED o = { 0 };
   DWORD      cb = 0;
   int        result = 0;

   if( !pipe_io_init( &o ) ){ return -1; }
   result = ConnectNamedPipe( h, &o ) ? 1 : 0;
   while( !result && GetLastError() == ERROR_NO_DATA )             // one came and left before the call: the next
   {
      DisconnectNamedPipe( h );
      result = ConnectNamedPipe( h, &o ) ? 1 : 0;
   }
   if( !result )
   {
      if( GetLastError() == ERROR_PIPE_CONNECTED ){ result = 1; }  // it came before the call
      else { result = pipe_io_end( h, &o, FALSE, ( ms > 0 ) ? (DWORD) ms : 0, &cb ); }
   }
   pipe_io_free( &o );
   return result;
}
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_pipe_connect
            | syntax_: `HANDLE ot4xb_pipe_connect( LPSTR name, int ms )`
            | header: ot4xb_c_exported.h
            | category: c-api/pipe
            | mangled-name: ot4xb_pipe_connect
            | _kw_: ot4xb_pipe_connect, Function
   }}*/
/*{{|desc: Connects to a named pipe server. The server can know who the user of the client is, but not act
      in its name.
    | params:
    - `name` LPSTR - Whole name of the pipe, such as `\\.\pipe\name`.
    - `ms` int - Milliseconds to wait for a free instance when all of them are busy. When there is no such
      server it fails at once.

    Returns HANDLE - The connection, or INVALID_HANDLE_VALUE when it fails. Release it with
      ot4xb_pipe_close(). }}*/
OT4XB_API HANDLE __cdecl ot4xb_pipe_connect( LPSTR name, int ms )
{
   ULONGLONG qwStart = GetTickCount64();

   for( ;; )
   {
      DWORD  dwLeft = 0;
      HANDLE h = CreateFileA( name, GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING,
                              FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, 0 );
      if( h != INVALID_HANDLE_VALUE )
      {
         if( GetFileType( h ) == FILE_TYPE_PIPE ){ return h; }
         CloseHandle( h );
         return INVALID_HANDLE_VALUE;
      }
      if( GetLastError() != ERROR_PIPE_BUSY ){ return INVALID_HANDLE_VALUE; }
      dwLeft = pipe_time_left( qwStart, ms );
      if( dwLeft == 0 || !WaitNamedPipeA( name, dwLeft ) ){ return INVALID_HANDLE_VALUE; }
   }
}
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_pipe_wait
            | syntax_: `int ot4xb_pipe_wait( HANDLE h, int ms )`
            | header: ot4xb_c_exported.h
            | category: c-api/pipe
            | mangled-name: ot4xb_pipe_wait
            | _kw_: ot4xb_pipe_wait, Function
   }}*/
/*{{|desc: Waits until there is something to read, and reads nothing.
    | params:
    - `h` HANDLE - Pipe, of either side.
    - `ms` int - Milliseconds to wait; 0 or less reports the current state.

    Returns int - 1 when there is something to read, 0 when there is nothing yet, -1 when the other side
      closed or on error. }}*/
OT4XB_API int __cdecl ot4xb_pipe_wait( HANDLE h, int ms )
{
   OVERLAPPED o = { 0 };
   DWORD      cb = 0;
   BYTE       none = 0;
   BOOL       bStarted = FALSE;
   int        result = 0;

   if( !pipe_io_init( &o ) ){ return -1; }
   bStarted = ReadFile( h, &none, 0, 0, &o );                     // a read of no bytes ends when there is data
   result = pipe_io_end( h, &o, bStarted, ( ms > 0 ) ? (DWORD) ms : 0, &cb );
   pipe_io_free( &o );
   return result;
}
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_pipe_recv
            | syntax_: `int ot4xb_pipe_recv( HANDLE h, LPSTR p, int cb, int ms )`
            | header: ot4xb_c_exported.h
            | category: c-api/pipe
            | mangled-name: ot4xb_pipe_recv
            | _kw_: ot4xb_pipe_recv, Function
   }}*/
/*{{|desc: Receives exactly cb bytes from a pipe, in as many reads as it takes. It is ot4xb_sock_recv()
      for pipes.
    | params:
    - `h` HANDLE - Pipe, of either side.
    - `p` LPSTR - Destination buffer of at least cb bytes. When the result is not 1 it may hold a part of
      the data.
    - `cb` int - Number of bytes to receive.
    - `ms` int - Milliseconds for the whole block, not for each read; 0 takes only what has already
      arrived.

    Returns int - 1 when the cb bytes are in p, 0 when the other side closed before the first one, -1 when
      the time ran out, the connection was cut halfway or it failed. }}*/
OT4XB_API int __cdecl ot4xb_pipe_recv( HANDLE h, LPSTR p, int cb, int ms )
{
   ULONGLONG  qwStart = GetTickCount64();
   OVERLAPPED o = { 0 };
   int        nDone = 0;
   int        result = 1;

   if( !pipe_io_init( &o ) ){ return -1; }
   while( nDone < cb && result == 1 )
   {
      DWORD dw = 0;
      BOOL  bStarted = ReadFile( h, p + nDone, (DWORD) ( cb - nDone ), 0, &o );
      int   n = pipe_io_end( h, &o, bStarted, pipe_time_left( qwStart, ms ), &dw );
      if( n == 1 ){ nDone += (int) dw; }
      else { result = ( n < 0 && nDone == 0 && pipe_is_closed() ) ? 0 : -1; }
   }
   pipe_io_free( &o );
   return result;
}
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_pipe_send
            | syntax_: `BOOL ot4xb_pipe_send( HANDLE h, LPSTR p, int cb, int ms )`
            | header: ot4xb_c_exported.h
            | category: c-api/pipe
            | mangled-name: ot4xb_pipe_send
            | _kw_: ot4xb_pipe_send, Function
   }}*/
/*{{|desc: Sends cb bytes through a pipe.
    | params:
    - `h` HANDLE - Pipe, of either side.
    - `p` LPSTR - Data to send.
    - `cb` int - Number of bytes to send.
    - `ms` int - Milliseconds for the whole block, when the other side does not read and its buffer is
      full.

    Returns BOOL - TRUE when the whole block was sent. On FALSE a part of it may have been sent. }}*/
OT4XB_API BOOL __cdecl ot4xb_pipe_send( HANDLE h, LPSTR p, int cb, int ms )
{
   ULONGLONG  qwStart = GetTickCount64();
   OVERLAPPED o = { 0 };
   int        nDone = 0;
   BOOL       result = TRUE;

   if( !pipe_io_init( &o ) ){ return FALSE; }
   while( nDone < cb && result )
   {
      DWORD dw = 0;
      BOOL  bStarted = WriteFile( h, p + nDone, (DWORD) ( cb - nDone ), 0, &o );
      if( pipe_io_end( h, &o, bStarted, pipe_time_left( qwStart, ms ), &dw ) == 1 ){ nDone += (int) dw; }
      else { result = FALSE; }
   }
   pipe_io_free( &o );
   return result;
}
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_pipe_disconnect
            | syntax_: `void ot4xb_pipe_disconnect( HANDLE h )`
            | header: ot4xb_c_exported.h
            | category: c-api/pipe
            | mangled-name: ot4xb_pipe_disconnect
            | _kw_: ot4xb_pipe_disconnect, Function
   }}*/
/*{{|desc: Drops the client of an instance, which takes another one from then on: call ot4xb_pipe_accept()
      again. What the client had not read yet is lost, so the usual is that the client closes first.
    | params:
    - `h` HANDLE - Instance made with ot4xb_pipe_listen().

    Returns nothing. }}*/
OT4XB_API void __cdecl ot4xb_pipe_disconnect( HANDLE h )
{
   DisconnectNamedPipe( h );
   ot4xb_pipe_accept( h, 0 );                                     // Windows refuses clients until this is called
}
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-c-function}}*/
/*{{c-function_: ot4xb_pipe_close
            | syntax_: `void ot4xb_pipe_close( HANDLE h )`
            | header: ot4xb_c_exported.h
            | category: c-api/pipe
            | mangled-name: ot4xb_pipe_close
            | _kw_: ot4xb_pipe_close, Function
   }}*/
/*{{|desc: Closes a pipe, of either side. The other side can still read what it had not read.
    | params:
    - `h` HANDLE - Pipe to close; INVALID_HANDLE_VALUE is ignored.

    Returns nothing. }}*/
OT4XB_API void __cdecl ot4xb_pipe_close( HANDLE h ){ if( h != INVALID_HANDLE_VALUE ){ CloseHandle( h ); } }
/*{{end-c-function}}*/
// -----------------------------------------------------------------------------------------------------------------
END_EXTERN_C
