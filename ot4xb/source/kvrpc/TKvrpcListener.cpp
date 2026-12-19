//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// What waits for the clients of kvrpc, at a socket or at a named pipe
// -----------------------------------------------------------------------------------------------------------------
#include <winsock2.h>
#include <ws2def.h>
#include <ws2tcpip.h>
#include <ot4xb_api.h>
#include "kvrpc.h"
// -----------------------------------------------------------------------------------------------------------------
#define PIPE_BUFFER   65536             // bytes, each way
#define FAILED_WAIT   50                // ms that accept() stops after an error, so that a loop does not spin
#define CLOSE_WAIT    1000              // ms that the end gives to the clients that were waiting
// -----------------------------------------------------------------------------------------------------------------
TKvrpcListener::TKvrpcListener( void )
{
   m_h            = INVALID_HANDLE_VALUE;
   m_bPipe        = FALSE;
   m_szPath[0]    = 0;
   m_szAddress[0] = 0;
   m_sys_error    = 0;
   m_nIdle        = 0;
   InitializeCriticalSection( &m_cs );
}
// -----------------------------------------------------------------------------------------------------------------
TKvrpcListener::~TKvrpcListener( void )
{
   // a client that connected and nobody attended may have sent a call: it has to know that it was not executed
   ULONGLONG qwStart = GetTickCount64();
   SOCKET    s       = INVALID_SOCKET;
   HANDLE    h       = INVALID_HANDLE_VALUE;
   while( m_nIdle )
   {
      h = m_idle[ --m_nIdle ];
      if( ot4xb_pipe_accept( h , 0 ) > 0 ){ dismiss( h ); }
      else { ot4xb_pipe_close( h ); }
   }
   while( m_h != INVALID_HANDLE_VALUE && !m_bPipe && GetTickCount64() - qwStart < CLOSE_WAIT &&
          ot4xb_sock_accept( (SOCKET) m_h , 0 , &s ) > 0 )
   {
      ot4xb_sock_startup();
      dismiss( (HANDLE) s );
   }
   if( m_h != INVALID_HANDLE_VALUE )
   {
      if( m_bPipe ){ ot4xb_pipe_close( m_h ); }
      else { ot4xb_sock_close( (SOCKET) m_h ); ot4xb_sock_cleanup(); }
   }
   DeleteCriticalSection( &m_cs );
}
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvrpcListener::open( LPSTR pAddress )
{
   char  sz[ KVRPC_MAX_ADDRESS ] = { 0 };
   LPSTR pIp   = sz;
   int   nPort = 0;

   if( m_h != INVALID_HANDLE_VALUE ){ m_sys_error = ERROR_ALREADY_EXISTS; return FALSE; }
   m_sys_error = ERROR_INVALID_PARAMETER;
   m_bPipe     = kvrpc_is_pipe( pAddress );
   if( m_bPipe )
   {
      if( !kvrpc_pipe_path( pAddress , m_szPath ) ){ return FALSE; }
      m_h = ot4xb_pipe_listen( m_szPath , PIPE_BUFFER , TRUE );
      if( m_h == INVALID_HANDLE_VALUE ){ m_sys_error = GetLastError(); return FALSE; }
      // This one takes no clients. While it is there the name is ours and the server exists: a client that comes when
      // every thread is at work waits for its turn, instead of being told that there is no server
      DisconnectNamedPipe( m_h );
      wsprintfA( m_szAddress , "%s" , pAddress );
   }
   else
   {
      if( !kvrpc_split_address( pAddress , sz , &nPort ) ){ return FALSE; }
      if( sz[0] == 0 ){ pIp = "0.0.0.0"; }
      else if( lstrcmpiA( sz , "localhost" ) == 0 ){ pIp = "127.0.0.1"; }
      if( !ot4xb_sock_startup() ){ m_sys_error = WSANOTINITIALISED; return FALSE; }
      WSASetLastError( ERROR_INVALID_PARAMETER );
      m_h = (HANDLE) ot4xb_sock_listen( pIp , nPort , SOMAXCONN );
      if( m_h == INVALID_HANDLE_VALUE ){ m_sys_error = GetLastError(); ot4xb_sock_cleanup(); return FALSE; }
      wsprintfA( m_szAddress , "%s:%i" , pIp , ot4xb_sock_port( (SOCKET) m_h ) );
   }
   m_sys_error = 0;
   return TRUE;
}
// -----------------------------------------------------------------------------------------------------------------
HANDLE TKvrpcListener::take_instance( void )
{
   HANDLE h = INVALID_HANDLE_VALUE;
   EnterCriticalSection( &m_cs );
   if( m_nIdle ){ h = m_idle[ --m_nIdle ]; }
   LeaveCriticalSection( &m_cs );
   if( h == INVALID_HANDLE_VALUE ){ h = ot4xb_pipe_listen( m_szPath , PIPE_BUFFER , FALSE ); }
   return h;
}
// -----------------------------------------------------------------------------------------------------------------
void TKvrpcListener::leave_instance( HANDLE h )
{
   EnterCriticalSection( &m_cs );
   if( m_nIdle < sizeof( m_idle ) / sizeof( m_idle[0] ) ){ m_idle[ m_nIdle++ ] = h; h = INVALID_HANDLE_VALUE; }
   LeaveCriticalSection( &m_cs );
   ot4xb_pipe_close( h );
}
// -----------------------------------------------------------------------------------------------------------------
void TKvrpcListener::dismiss( HANDLE h )
{
   TKvrpcConnection c;
   c.m_h       = h;
   c.m_bPipe   = m_bPipe;
   c.m_bServer = TRUE;
   c.bye( KVRPC_S_CLOSING );
}
// -----------------------------------------------------------------------------------------------------------------
TKvrpcConnection* TKvrpcListener::accept( int ms )
{
   TKvrpcConnection* pc = 0;
   HANDLE            h  = INVALID_HANDLE_VALUE;
   SOCKET            s  = INVALID_SOCKET;
   int               n  = -1;

   if( m_h == INVALID_HANDLE_VALUE ){ return 0; }
   if( m_bPipe )
   {
      h = take_instance();
      if( h != INVALID_HANDLE_VALUE ){ n = ot4xb_pipe_accept( h , ms ); }
      if( n < 0 ){ m_sys_error = GetLastError(); ot4xb_pipe_close( h ); }
      if( n == 0 ){ leave_instance( h ); }
   }
   else
   {
      n = ot4xb_sock_accept( (SOCKET) m_h , ms , &s );
      if( n < 0 ){ m_sys_error = GetLastError(); }
      if( n > 0 ){ ot4xb_sock_startup(); h = (HANDLE) s; }  // each connection has its own, see link_close()
   }
   if( n < 0 ){ Sleep( ms < FAILED_WAIT ? ms : FAILED_WAIT ); }
   if( n > 0 )
   {
      pc            = new TKvrpcConnection;
      pc->m_h       = h;
      pc->m_bPipe   = m_bPipe;
      pc->m_bServer = TRUE;
   }
   return pc;
}
// -----------------------------------------------------------------------------------------------------------------
