//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// One connection of kvrpc, of the server or of the client, over a socket or a named pipe
// -----------------------------------------------------------------------------------------------------------------
#include <winsock2.h>
#include <ws2def.h>
#include <ws2tcpip.h>
#include <ot4xb_api.h>
#include "../kvp/kvpack.h"
#include "kvrpc.h"
// -----------------------------------------------------------------------------------------------------------------
#define BYE_WAIT   500                  // ms a client is given to hear that the server leaves
// -----------------------------------------------------------------------------------------------------------------
static int time_left( ULONGLONG qwStart , int ms )
{
   ULONGLONG qwElapsed = GetTickCount64() - qwStart;
   return ( ms > 0 && qwElapsed < (ULONGLONG) ms ) ? ms - (int) qwElapsed : 0;
}
// -----------------------------------------------------------------------------------------------------------------
static BOOL is_timeout( DWORD dw )
{
   return dw == ERROR_OPERATION_ABORTED || dw == ERROR_SEM_TIMEOUT || dw == ERROR_PIPE_BUSY || dw == WSAETIMEDOUT;
}
// -----------------------------------------------------------------------------------------------------------------
static BOOL frame_is_right( KVRPC_FRAME* pf )
{
   if( pf->magic[0] != 'K' || pf->magic[1] != 'V' || pf->magic[2] != 'R' ){ return FALSE; }
   if( pf->version != 1 || pf->reserved != 0 ){ return FALSE; }
   switch( pf->type )
   {
      case KVRPC_CALL: case KVRPC_REPLY: { return TRUE; }
      case KVRPC_REJECT: { return pf->size <= KVRPC_MAX_TEXT; }
      case KVRPC_BYE: case KVRPC_PING: case KVRPC_PONG: { return pf->size == 0; }
   }
   return FALSE;
}
// -----------------------------------------------------------------------------------------------------------------
// the header only: what follows it is checked by TKvpReader
static BOOL message_is_right( LPBYTE p , DWORD cb )
{
   KVP_HEADER* ph = (KVP_HEADER*) p;
   return p && cb >= sizeof( KVP_HEADER ) && ph->magic[0] == 'K' && ph->magic[1] == 'V' && ph->magic[2] == 'P' &&
          ph->version == 2 && ph->reserved_1 == 0 && ( ph->size & 7 ) == 0 && ph->size == cb - sizeof( KVP_HEADER );
}
// -----------------------------------------------------------------------------------------------------------------
BOOL kvrpc_is_pipe( LPSTR pAddress ){ return pAddress && strncmp( pAddress , "pipe:" , 5 ) == 0; }
// -----------------------------------------------------------------------------------------------------------------
BOOL kvrpc_pipe_path( LPSTR pAddress , LPSTR pPath )
{
   static const char start[] = "\\\\.\\pipe\\";
   int cb = 0;
   if( !kvrpc_is_pipe( pAddress ) ){ return FALSE; }
   pAddress += 5;
   cb = (int) strlen( pAddress );
   if( cb < 1 || cb > 256 - 9 || strchr( pAddress , '\\' ) ){ return FALSE; }
   _bcopy( (LPBYTE) pPath , (LPBYTE) start , 9 );
   _bcopy( (LPBYTE) pPath + 9 , (LPBYTE) pAddress , cb + 1 );
   return TRUE;
}
// -----------------------------------------------------------------------------------------------------------------
// The port is what follows the last colon. An IPv6 address goes between brackets
BOOL kvrpc_split_address( LPSTR pAddress , LPSTR pHost , int* pnPort )
{
   LPSTR pColon  = pAddress ? strrchr( pAddress , ':' ) : 0;
   LPSTR p       = pColon;
   int   cb      = 0;
   int   nPort   = 0;
   int   nDigits = 0;
   if( !pColon || kvrpc_is_pipe( pAddress ) || strlen( pAddress ) >= KVRPC_MAX_ADDRESS ){ return FALSE; }
   for( p++; *p; p++ )
   {
      if( *p < '0' || *p > '9' || ++nDigits > 5 ){ return FALSE; }
      nPort = nPort * 10 + ( *p - '0' );
   }
   if( nDigits == 0 || nPort > 65535 ){ return FALSE; }
   cb = (int) ( pColon - pAddress );
   if( cb > 1 && pAddress[0] == '[' && pAddress[ cb - 1 ] == ']' ){ pAddress++; cb -= 2; }
   if( cb > 0 ){ _bcopy( (LPBYTE) pHost , (LPBYTE) pAddress , cb ); }
   pHost[ cb ] = 0;
   pnPort[0]   = nPort;
   return TRUE;
}
// -----------------------------------------------------------------------------------------------------------------
TKvrpcConnection::TKvrpcConnection( void )
{
   m_h            = INVALID_HANDLE_VALUE;
   m_bPipe        = FALSE;
   m_bServer      = FALSE;
   m_szAddress[0] = 0;
   m_error        = KVRPC_OK;
   m_sys_error    = 0;
   m_status       = 0;
   m_szText[0]    = 0;
   m_bExecuted    = FALSE;
   m_pMessage     = 0;
   m_cbMessage    = 0;
   m_nCall        = 0;
   m_bPending     = FALSE;
   m_msTimeout    = 10000;
   m_cbMax        = 1048576;
   m_qwSince      = GetTickCount64();
}
TKvrpcConnection::~TKvrpcConnection( void ){ close(); free_message(); }
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvrpcConnection::is_open( void ){ return m_h != INVALID_HANDLE_VALUE; }
// -----------------------------------------------------------------------------------------------------------------
void TKvrpcConnection::close( void )
{
   if( m_bPending ){ reject( KVRPC_S_NO_REPLY , 0 , 0 ); }
   link_close();
}
// -----------------------------------------------------------------------------------------------------------------
void TKvrpcConnection::free_message( void )
{
   if( m_pMessage ){ _xfree( m_pMessage ); }
   m_pMessage  = 0;
   m_cbMessage = 0;
}
// -----------------------------------------------------------------------------------------------------------------
LONG TKvrpcConnection::fail( LONG nError , DWORD dwSys )
{
   m_error     = nError;
   m_sys_error = dwSys;
   return nError;
}
// -----------------------------------------------------------------------------------------------------------------
// The socket or the pipe
// -----------------------------------------------------------------------------------------------------------------
// 1 when there is something to read, 0 when there is nothing yet, -1 when the other side closed or it failed
int TKvrpcConnection::link_wait( int ms )
{
   char one = 0;
   int  n   = 0;
   if( m_bPipe ){ return ot4xb_pipe_wait( m_h , ms ); }
   n = wsa_select( (SOCKET) m_h , ms , 1 );
   if( n <= 0 ){ return n; }
   return recv( (SOCKET) m_h , &one , 1 , MSG_PEEK ) > 0 ? 1 : -1;
}
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvrpcConnection::link_recv( LPBYTE p , DWORD cb , int ms )
{
   int   n  = 0;
   DWORD dw = 0;
   if( cb == 0 ){ return TRUE; }
   if( m_bPipe ){ n = ot4xb_pipe_recv( m_h , (LPSTR) p , (int) cb , ms ); }
   else { n = ot4xb_sock_recv( (SOCKET) m_h , (LPSTR) p , (int) cb , ms ); }
   if( n == 1 ){ return TRUE; }
   dw = ( n == 0 ) ? 0 : GetLastError();
   fail( is_timeout( dw ) ? KVRPC_E_TIMEOUT : KVRPC_E_IO , dw );
   return FALSE;
}
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvrpcConnection::link_send( LPBYTE p , DWORD cb , int ms )
{
   BOOL  ok = FALSE;
   DWORD dw = 0;
   if( m_bPipe ){ ok = ot4xb_pipe_send( m_h , (LPSTR) p , (int) cb , ms ); }
   else
   {
      ot4xb_sock_send_timeout( (SOCKET) m_h , ms > 0 ? (DWORD) ms : 1 );     // 0 would be for ever
      ok = wsa_send_data( (SOCKET) m_h , (LPSTR) p , (int) cb , 0 );
   }
   if( ok ){ return TRUE; }
   dw = GetLastError();
   fail( is_timeout( dw ) ? KVRPC_E_TIMEOUT : KVRPC_E_IO , dw );
   return FALSE;
}
// -----------------------------------------------------------------------------------------------------------------
void TKvrpcConnection::link_close( void )
{
   if( is_open() )
   {
      if( m_bPipe ){ ot4xb_pipe_close( m_h ); }
      else { ot4xb_sock_close( (SOCKET) m_h ); ot4xb_sock_cleanup(); }
   }
   m_h        = INVALID_HANDLE_VALUE;
   m_bPending = FALSE;
}
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvrpcConnection::link_open( int ms )
{
   char  sz[ KVRPC_MAX_ADDRESS ] = { 0 };
   int   nPort = 0;
   DWORD dw    = 0;
   m_bPipe = kvrpc_is_pipe( m_szAddress );
   if( m_bPipe )
   {
      if( !kvrpc_pipe_path( m_szAddress , sz ) ){ fail( KVRPC_E_ARGUMENT , 0 ); return FALSE; }
      m_h = ot4xb_pipe_connect( sz , ms );
      dw  = GetLastError();
   }
   else
   {
      if( !kvrpc_split_address( m_szAddress , sz , &nPort ) || sz[0] == 0 || nPort == 0 ){ fail( KVRPC_E_ARGUMENT , 0 ); return FALSE; }
      if( !ot4xb_sock_startup() ){ fail( KVRPC_E_CONNECT , 0 ); return FALSE; }
      m_h = (HANDLE) ot4xb_sock_connect( sz , nPort , ms );
      dw  = GetLastError();
      if( !is_open() ){ ot4xb_sock_cleanup(); }
   }
   if( is_open() ){ return TRUE; }
   fail( is_timeout( dw ) ? KVRPC_E_TIMEOUT : KVRPC_E_CONNECT , dw );
   return FALSE;
}
// -----------------------------------------------------------------------------------------------------------------
// The envelope
// -----------------------------------------------------------------------------------------------------------------
// the header and what follows it go in one write: two would wait for each other in the network
BOOL TKvrpcConnection::say( BYTE type , WORD status , DWORD nCall , LPBYTE p , DWORD cb , int ms )
{
   LPBYTE       pb = (LPBYTE) _xgrab( sizeof( KVRPC_FRAME ) + cb + 1 );
   KVRPC_FRAME* pf = (KVRPC_FRAME*) pb;
   BOOL         ok = FALSE;
   pf->magic[0] = 'K';
   pf->magic[1] = 'V';
   pf->magic[2] = 'R';
   pf->version  = 1;
   pf->type     = type;
   pf->status   = status;
   pf->call     = nCall;
   pf->size     = cb;
   if( cb ){ _bcopy( (LPBYTE) ( pf + 1 ) , p , cb ); }
   // a reply goes with the id of the service that was called, whatever the one in the message
   if( type == KVRPC_REPLY ){ ( (KVP_HEADER*) ( pf + 1 ) )->wservice = ( (KVP_HEADER*) m_pMessage )->wservice; }
   ok = link_send( pb , sizeof( KVRPC_FRAME ) + cb , ms );
   _xfree( pb );
   return ok;
}
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvrpcConnection::recv_frame( KVRPC_FRAME* pf , int ms )
{
   if( !link_recv( (LPBYTE) pf , sizeof( KVRPC_FRAME ) , ms ) ){ return FALSE; }
   if( frame_is_right( pf ) ){ return TRUE; }
   fail( KVRPC_E_REPLY , 0 );
   return FALSE;
}
// -----------------------------------------------------------------------------------------------------------------
// the next one for the client. The server may ask before whether it is still there
BOOL TKvrpcConnection::recv_answer( KVRPC_FRAME* pf , ULONGLONG qwStart , int ms )
{
   while( recv_frame( pf , time_left( qwStart , ms ) ) )
   {
      if( pf->type != KVRPC_PING ){ return TRUE; }
      if( !say( KVRPC_PONG , 0 , pf->call , 0 , 0 , time_left( qwStart , ms ) ) ){ return FALSE; }
   }
   return FALSE;
}
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvrpcConnection::recv_message( DWORD cb , int ms )
{
   free_message();
   m_pMessage  = (LPBYTE) _xgrab( cb + 8 );
   m_cbMessage = cb;
   return link_recv( m_pMessage , cb , ms );
}
// -----------------------------------------------------------------------------------------------------------------
// The server
// -----------------------------------------------------------------------------------------------------------------
int TKvrpcConnection::read( int ms )
{
   KVRPC_FRAME f       = { 0 };
   ULONGLONG   qwStart = 0;
   int         n       = 0;

   if( m_bPending ){ reject( KVRPC_S_NO_REPLY , 0 , 0 ); }
   free_message();
   if( !is_open() || !m_bServer ){ return -1; }
   fail( KVRPC_OK , 0 );
   n = link_wait( ms );
   if( n == 0 ){ return 0; }
   if( n < 0 ){ link_close(); return -1; }

   qwStart = GetTickCount64();
   if( !recv_frame( &f , m_msTimeout ) ){ link_close(); return -1; }
   if( f.type == KVRPC_PONG ){ return 0; }
   if( f.type == KVRPC_PING )
   {
      if( say( KVRPC_PONG , 0 , f.call , 0 , 0 , m_msTimeout ) ){ return 0; }
      link_close();
      return -1;
   }
   if( f.type != KVRPC_CALL || f.call == 0 )                // not for a client to say
   {
      fail( KVRPC_E_IO , 0 );
      link_close();
      return -1;
   }
   if( f.size > m_cbMax )
   {
      // what is left of it is not worth reading: the connection goes with it
      if( say( KVRPC_REJECT , KVRPC_S_TOO_LARGE , f.call , 0 , 0 , m_msTimeout ) ){ bye( KVRPC_S_TOO_LARGE ); }
      link_close();
      fail( KVRPC_E_TOO_LARGE , 0 );
      return -1;
   }
   if( !recv_message( f.size , time_left( qwStart , m_msTimeout ) ) )
   {
      link_close();
      free_message();
      return -1;
   }
   if( !message_is_right( m_pMessage , m_cbMessage ) )
   {
      free_message();
      if( say( KVRPC_REJECT , KVRPC_S_BAD_REQUEST , f.call , 0 , 0 , m_msTimeout ) ){ return 0; }
      link_close();
      return -1;
   }
   m_nCall    = f.call;
   m_bPending = TRUE;
   return 1;
}
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvrpcConnection::reply( LPBYTE p , DWORD cb )
{
   if( !m_bPending || !message_is_right( p , cb ) ){ fail( KVRPC_E_ARGUMENT , 0 ); return FALSE; }
   m_bPending = FALSE;
   m_qwSince  = GetTickCount64();
   if( say( KVRPC_REPLY , 0 , m_nCall , p , cb , m_msTimeout ) ){ return TRUE; }
   link_close();
   return FALSE;
}
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvrpcConnection::reject( WORD status , LPSTR pText , DWORD cbText )
{
   if( !m_bPending || status == 0 ){ fail( KVRPC_E_ARGUMENT , 0 ); return FALSE; }
   m_bPending = FALSE;
   m_qwSince  = GetTickCount64();
   if( !pText ){ cbText = 0; }
   if( cbText > KVRPC_MAX_TEXT )
   {
      cbText = KVRPC_MAX_TEXT;
      while( cbText && ( (BYTE) pText[ cbText ] & 0xC0 ) == 0x80 ){ cbText--; }       // not half a character of UTF-8
   }
   if( say( KVRPC_REJECT , status , m_nCall , (LPBYTE) pText , cbText , m_msTimeout ) ){ return TRUE; }
   link_close();
   return FALSE;
}
// -----------------------------------------------------------------------------------------------------------------
// It waits a while for the client to close: closing with bytes that were not read may destroy what was sent before
void TKvrpcConnection::bye( WORD status )
{
   ULONGLONG qwStart = 0;
   char      junk[ 4096 ];

   if( m_bPending ){ reject( KVRPC_S_NO_REPLY , 0 , 0 ); }
   if( !is_open() || !m_bServer ){ return; }
   if( say( KVRPC_BYE , status , m_nCall , 0 , 0 , BYE_WAIT ) )
   {
      if( !m_bPipe ){ shutdown( (SOCKET) m_h , SD_SEND ); }
      qwStart = GetTickCount64();
      while( time_left( qwStart , BYE_WAIT ) > 0 && link_wait( time_left( qwStart , BYE_WAIT ) ) == 1 )
      {
         DWORD cb = 0;
         if( !m_bPipe )
         {
            if( recv( (SOCKET) m_h , junk , sizeof( junk ) , 0 ) <= 0 ){ break; }
         }
         else
         {
            if( !PeekNamedPipe( m_h , 0 , 0 , 0 , &cb , 0 ) ){ break; }
            if( cb > sizeof( junk ) ){ cb = sizeof( junk ); }
            if( cb && ot4xb_pipe_recv( m_h , junk , (int) cb , 0 ) != 1 ){ break; }
         }
      }
   }
   link_close();
}
// -----------------------------------------------------------------------------------------------------------------
// The client
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvrpcConnection::set_address( LPSTR pAddress )
{
   int cb = pAddress ? (int) strlen( pAddress ) : 0;
   if( cb && strcmp( pAddress , m_szAddress ) == 0 ){ return TRUE; }
   close();
   free_message();
   fail( KVRPC_OK , 0 );
   m_bServer      = FALSE;
   m_bExecuted    = FALSE;
   m_status       = 0;
   m_szText[0]    = 0;
   m_szAddress[0] = 0;
   if( cb == 0 || cb >= KVRPC_MAX_ADDRESS ){ fail( KVRPC_E_ARGUMENT , 0 ); return FALSE; }
   _bcopy( (LPBYTE) m_szAddress , (LPBYTE) pAddress , cb + 1 );
   return TRUE;
}
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvrpcConnection::connect( LPSTR pAddress , int ms )
{
   close();
   m_szAddress[0] = 0;
   return set_address( pAddress ) && link_open( ms );
}
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvrpcConnection::call( LPBYTE p , DWORD cb , int ms )
{
   if( message_is_right( p , cb ) ){ return run( KVRPC_CALL , p , cb , ms ); }
   free_message();
   m_bExecuted = FALSE;
   m_status    = 0;
   m_szText[0] = 0;
   fail( KVRPC_E_ARGUMENT , 0 );
   return FALSE;
}
BOOL TKvrpcConnection::ping( int ms ){ return run( KVRPC_PING , 0 , 0 , ms ); }
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvrpcConnection::run( BYTE type , LPBYTE p , DWORD cb , int ms )
{
   ULONGLONG qwStart = GetTickCount64();
   BOOL      bKeep   = FALSE;
   BOOL      ok      = FALSE;

   free_message();
   fail( KVRPC_OK , 0 );
   m_bExecuted = FALSE;
   m_status    = 0;
   m_szText[0] = 0;
   if( m_bServer || m_szAddress[0] == 0 ){ fail( KVRPC_E_ARGUMENT , 0 ); return FALSE; }
   // Whatever waits to be read between two calls is the server leaving. Nothing was sent yet: to connect again is no
   // second try
   if( is_open() && link_wait( 0 ) != 0 ){ link_close(); }
   ok = is_open() || link_open( ms );
   if( ok ){ ok = exchange( type , p , cb , qwStart , ms , &bKeep ); }
   if( !bKeep ){ link_close(); }                            // whatever is left in it belongs to this call
   if( !ok ){ free_message(); }
   return ok;
}
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvrpcConnection::rejected( KVRPC_FRAME* pf , int ms )
{
   m_bExecuted = pf->status >= 256;
   m_status    = pf->status;
   if( pf->size && !link_recv( (LPBYTE) m_szText , pf->size , ms ) ){ m_szText[0] = 0; return FALSE; }
   m_szText[ pf->size ] = 0;
   fail( KVRPC_E_REJECTED , 0 );
   return TRUE;
}
// -----------------------------------------------------------------------------------------------------------------
// The call, over a connection already open. pbKeep says whether it can take another one after it
BOOL TKvrpcConnection::exchange( BYTE type , LPBYTE p , DWORD cb , ULONGLONG qwStart , int ms , BOOL* pbKeep )
{
   KVRPC_FRAME f        = { 0 };
   BOOL        bLeaving = FALSE;
   BOOL        bSent    = FALSE;

   pbKeep[0] = FALSE;
   if( ++m_nCall == 0 ){ m_nCall = 1; }                     // 0 is no call
   m_bExecuted = ( type == KVRPC_CALL );                    // from here on it may have been
   bSent = say( type , 0 , m_nCall , p , cb , time_left( qwStart , ms ) );
   if( !bSent && m_error == KVRPC_E_TIMEOUT ){ return FALSE; }
   if( !bSent )
   {
      // a write that failed is not the last word: the server may have said why it stopped reading
      DWORD dw = m_sys_error;
      if( !recv_answer( &f , qwStart , ms ) || ( f.type != KVRPC_REJECT && f.type != KVRPC_BYE ) )
      {
         fail( KVRPC_E_IO , dw );
         return FALSE;
      }
   }
   else if( !recv_answer( &f , qwStart , ms ) ){ return FALSE; }

   if( f.type == KVRPC_BYE )
   {
      if( f.call != m_nCall ){ rejected( &f , 0 ); return FALSE; }            // not accepted: not executed
      bLeaving = TRUE;                                                        // accepted: the answer is on its way
      if( !recv_answer( &f , qwStart , ms ) ){ return FALSE; }
   }
   if( f.call == m_nCall && f.type == KVRPC_REJECT )
   {
      // after a request that is too large the server leaves
      pbKeep[0] = rejected( &f , time_left( qwStart , ms ) ) && !bLeaving && m_status != KVRPC_S_TOO_LARGE;
      return FALSE;
   }
   if( f.call == m_nCall && f.type == KVRPC_PONG && type == KVRPC_PING )
   {
      pbKeep[0] = !bLeaving;
      return TRUE;
   }
   if( f.call == m_nCall && f.type == KVRPC_REPLY && type == KVRPC_CALL )
   {
      if( f.size > m_cbMax ){ fail( KVRPC_E_TOO_LARGE , 0 ); return FALSE; }
      if( !recv_message( f.size , time_left( qwStart , ms ) ) ){ return FALSE; }
      if( !message_is_right( m_pMessage , m_cbMessage ) ){ fail( KVRPC_E_REPLY , 0 ); return FALSE; }
      pbKeep[0] = !bLeaving;
      return TRUE;
   }
   fail( KVRPC_E_REPLY , 0 );
   return FALSE;
}
// -----------------------------------------------------------------------------------------------------------------
