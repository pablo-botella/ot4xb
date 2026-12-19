//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// TKvrpcConnection as an Xbase++ class. The object holds the pointer to the C++ one and its two limits
// -----------------------------------------------------------------------------------------------------------------
#include <ot4xb_api.h>
#include "../kvp/kvpack.h"
#include "kvrpc.h"
// -----------------------------------------------------------------------------------------------------------------
// The methods, called with XbFpCall. The first parameter is the pointer, 0 when there is no connection
// -----------------------------------------------------------------------------------------------------------------
namespace tkvrpcconnection_ns
{
   static TKvrpcConnection* self( TXppParamList & xpp ){ return (TKvrpcConnection*) xpp[1]->GetLong(); }
   // ---------------------------------------------------------------------------------
   static void limits( TKvrpcConnection* p , TXbCPItem* pMax , TXbCPItem* pTimeout )
   {
      p->m_cbMax = pMax->GetLong() > 0 ? (DWORD) pMax->GetLong() : 1048576;
      if( pTimeout ){ p->m_msTimeout = pTimeout->GetLong() > 0 ? pTimeout->GetLong() : 10000; }
   }
   // ---------------------------------------------------------------------------------
   static void close( XppParamList pl )         // 1pointer
   {
      TXppParamList     xpp( pl , 1 );
      TKvrpcConnection* p = self( xpp );
      if( p ){ delete p; }
   }
   // ---------------------------------------------------------------------------------
   // the server
   // ---------------------------------------------------------------------------------
   static void read( XppParamList pl )          // 1pointer , 2nMs , 3nMaxSize , 4nTimeout -> 1 , 0 , -1
   {
      TXppParamList     xpp( pl , 4 );
      TKvrpcConnection* p = self( xpp );
      int n = -1;
      if( p ){ limits( p , xpp[3] , xpp[4] ); n = p->read( kvrpc_milliseconds( xpp[2] ) ); }
      xpp[0]->PutLong( n );
   }
   // ---------------------------------------------------------------------------------
   static void reply( XppParamList pl )         // 1pointer , 2cMessage -> lSent
   {
      TXppParamList     xpp( pl , 2 );
      TKvrpcConnection* p  = self( xpp );
      ULONG             cb = 0;
      LPSTR             ps = xpp[2]->LockStr( &cb );
      xpp[0]->PutBool( p && p->reply( (LPBYTE) ps , cb ) );
   }
   // ---------------------------------------------------------------------------------
   static void reject( XppParamList pl )        // 1pointer , 2nStatus , 3cText -> lSent
   {
      TXppParamList     xpp( pl , 3 );
      TKvrpcConnection* p  = self( xpp );
      ULONG             cb = 0;
      LPSTR             ps = xpp[3]->LockStr( &cb );
      xpp[0]->PutBool( p && p->reject( xpp[2]->GetWord() , ps , cb ) );
   }
   // ---------------------------------------------------------------------------------
   static void bye( XppParamList pl )           // 1pointer , 2nStatus
   {
      TXppParamList     xpp( pl , 2 );
      TKvrpcConnection* p = self( xpp );
      if( p ){ p->bye( xpp[2]->CheckType( XPP_NUMERIC ) ? xpp[2]->GetWord() : KVRPC_S_CLOSING ); }
   }
   // ---------------------------------------------------------------------------------
   // the client
   // ---------------------------------------------------------------------------------
   static void connect( XppParamList pl )       // 1@pointer , 2cAddress , 3nMs -> lOk
   {
      TXppParamList     xpp( pl , 3 );
      TKvrpcConnection* p = self( xpp );
      if( !p ){ p = new TKvrpcConnection; xpp[1]->PutLong( (LONG) p ); }
      xpp[0]->PutBool( p->connect( xpp[2]->LockStr() , kvrpc_milliseconds( xpp[3] ) ) );
   }
   // ---------------------------------------------------------------------------------
   static void call( TXppParamList & xpp , TKvrpcConnection* p , int n )      // from n on: cMessage , nMs , nMaxSize
   {
      ULONG cb = 0;
      LPSTR ps = xpp[n]->LockStr( &cb );
      limits( p , xpp[n + 2] , 0 );
      if( p->call( (LPBYTE) ps , cb , kvrpc_milliseconds( xpp[n + 1] ) ) )
      {
         xpp[0]->PutStrLen( (LPSTR) p->m_pMessage , p->m_cbMessage );
         p->free_message();
      }
   }
   static void call( XppParamList pl )          // 1pointer , 2cMessage , 3nMs , 4nMaxSize -> cMessage , NIL when it failed
   {
      TXppParamList     xpp( pl , 4 );
      TKvrpcConnection* p = self( xpp );
      if( p ){ call( xpp , p , 2 ); }
   }
   // ---------------------------------------------------------------------------------
   static void ping( XppParamList pl )          // 1pointer , 2nMs -> lOk
   {
      TXppParamList     xpp( pl , 2 );
      TKvrpcConnection* p = self( xpp );
      xpp[0]->PutBool( p && p->ping( kvrpc_milliseconds( xpp[2] ) ) );
   }
   // ---------------------------------------------------------------------------------
   // the properties
   // ---------------------------------------------------------------------------------
   static void is_open( XppParamList pl )       // 1pointer
   {
      TXppParamList     xpp( pl , 1 );
      TKvrpcConnection* p = self( xpp );
      xpp[0]->PutBool( p && p->is_open() );
   }
   static void error( XppParamList pl )         // 1pointer
   {
      TXppParamList     xpp( pl , 1 );
      TKvrpcConnection* p = self( xpp );
      xpp[0]->PutLong( p ? p->m_error : KVRPC_E_ARGUMENT );
   }
   static void idle( XppParamList pl )          // 1pointer
   {
      TXppParamList     xpp( pl , 1 );
      TKvrpcConnection* p = self( xpp );
      ULONGLONG         q = p ? GetTickCount64() - p->m_qwSince : 0;
      xpp[0]->PutLong( q < KVRPC_NO_LIMIT ? (LONG) q : KVRPC_NO_LIMIT );
   }
   static void sys_error( XppParamList pl )     // 1pointer
   {
      TXppParamList     xpp( pl , 1 );
      TKvrpcConnection* p = self( xpp );
      xpp[0]->PutLong( p ? (LONG) p->m_sys_error : 0 );
   }
   static void status( XppParamList pl )        // 1pointer
   {
      TXppParamList     xpp( pl , 1 );
      TKvrpcConnection* p = self( xpp );
      xpp[0]->PutLong( p ? p->m_status : 0 );
   }
   static void executed( XppParamList pl )      // 1pointer
   {
      TXppParamList     xpp( pl , 1 );
      TKvrpcConnection* p = self( xpp );
      xpp[0]->PutBool( p && p->m_bExecuted );
   }
   static void service( XppParamList pl )       // 1pointer
   {
      TXppParamList     xpp( pl , 1 );
      TKvrpcConnection* p = self( xpp );
      if( p && p->m_pMessage ){ xpp[0]->PutLong( ( (KVP_HEADER*) p->m_pMessage )->wservice ); }
   }
   static void command( XppParamList pl )       // 1pointer
   {
      TXppParamList     xpp( pl , 1 );
      TKvrpcConnection* p = self( xpp );
      if( p && p->m_pMessage ){ xpp[0]->PutLong( ( (KVP_HEADER*) p->m_pMessage )->wcommand ); }
   }
   static void message( XppParamList pl )       // 1pointer
   {
      TXppParamList     xpp( pl , 1 );
      TKvrpcConnection* p = self( xpp );
      if( p && p->m_pMessage ){ xpp[0]->PutStrLen( (LPSTR) p->m_pMessage , p->m_cbMessage ); }
   }
   // ---------------------------------------------------------------------------------
   static LPSTR status_text( WORD status )
   {
      switch( status )
      {
         case KVRPC_S_BUSY:            { return "the server is busy"; }
         case KVRPC_S_UNKNOWN_SERVICE: { return "unknown service"; }
         case KVRPC_S_UNKNOWN_COMMAND: { return "unknown command"; }
         case KVRPC_S_BAD_REQUEST:     { return "bad request"; }
         case KVRPC_S_TOO_LARGE:       { return "the request is too large"; }
         case KVRPC_S_CLOSING:         { return "the server is closing"; }
         case KVRPC_S_NO_REPLY:        { return "the service did not reply"; }
         case KVRPC_S_FAILED:          { return "the service failed"; }
      }
      return status < 256 ? "rejected, not executed" : "no reply, executed";
   }
   // ---------------------------------------------------------------------------------
   static void error_text( XppParamList pl )    // 1pointer -> cText , NIL when there is no error
   {
      TXppParamList     xpp( pl , 1 );
      TKvrpcConnection* p = self( xpp );
      switch( p ? p->m_error : KVRPC_E_ARGUMENT )
      {
         case KVRPC_OK:          { break; }
         case KVRPC_E_ARGUMENT:  { xpp[0]->PutStr( "invalid argument, or not connected" ); break; }
         case KVRPC_E_CONNECT:   { xpp[0]->PutStr( "there is no connection with the server" ); break; }
         case KVRPC_E_TIMEOUT:   { xpp[0]->PutStr( "the time ran out" ); break; }
         case KVRPC_E_REPLY:     { xpp[0]->PutStr( "what came back is not the reply" ); break; }
         case KVRPC_E_TOO_LARGE: { xpp[0]->PutStr( "the message is too large" ); break; }
         case KVRPC_E_REJECTED:  { xpp[0]->PutStr( p->m_szText[0] ? p->m_szText : status_text( p->m_status ) ); break; }
         default:                { xpp[0]->PutStr( "the connection failed" ); break; }
      }
   }
}
// -----------------------------------------------------------------------------------------------------------------
int kvrpc_milliseconds( TXbCPItem* p )
{
   int ms = p->CheckType( XPP_NUMERIC ) ? p->GetLong() : KVRPC_NO_LIMIT;
   return ms < 0 ? 0 : ms;
}
// -----------------------------------------------------------------------------------------------------------------
// Those of TKvrpcClient: the connection is made when it is needed
// -----------------------------------------------------------------------------------------------------------------
static TKvrpcConnection* client_of( TXppParamList & xpp )
{
   TKvrpcConnection* p = (TKvrpcConnection*) xpp[1]->GetLong();
   if( !p ){ p = new TKvrpcConnection; xpp[1]->PutLong( (LONG) p ); }
   p->set_address( xpp[2]->LockStr() );                     // a wrong one is the error of what comes after
   return p;
}
void __cdecl kvrpc_connection_call( XppParamList pl )
{
   TXppParamList     xpp( pl , 5 );
   TKvrpcConnection* p = client_of( xpp );
   ::tkvrpcconnection_ns::call( xpp , p , 3 );
}
void __cdecl kvrpc_connection_ping( XppParamList pl )
{
   TXppParamList     xpp( pl , 3 );
   TKvrpcConnection* p = client_of( xpp );
   xpp[0]->PutBool( p->ping( kvrpc_milliseconds( xpp[3] ) ) );
}
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-class}}*/
/*{{class-name_: TKvrpcConnection
            | _slug_: tkvrpcconnection
            | class-function: TKVRPCCONNECTION
            | category: kvrpc
            | desc: One kvrpc connection, over a TCP socket or a named pipe. In a server it comes from
              {{ilink: <class TKvrpcListener> TKvrpcListener}} and gives the calls one by one with ::read(); in a client
              it starts with ::connect() and makes them with ::call(). It carries whole kvpack messages: the ones of the
              methods get_message() and set_message() of the requests and the responses.
            | note: It has no loop and makes no thread. An object is for one thread at a time, and holds memory that must
              be released with ::close().
            | note: In a server ::read() gives only right calls. It answers by itself what is not for the program: the
              questions of whether the server is alive, the requests that are too large and the ones that are not a
              kvpack message.
            | _kw_: TKvrpcConnection, Class
   }}*/
_XPP_REG_FUN_( TKVRPCCONNECTION )
{
   ContainerHandle conco = _conClsObj( "TKvrpcConnection" );
   // ---------------------------------------------------------------------------------
   if( conco == NULLCONTAINER )
   {
      TXbClass * pc = new TXbClass;
      pc->ClassName( "TKvrpcConnection" );
      /*{{|:**BEGIN CLASS  TKvrpcConnection** }}*/
      pc->EXPORTED();
      /*{{|method_: - `CLASS METHOD initClass()` | return: Self | desc_: Does nothing. Xbase++ calls it for a class that inherits. }}*/
      pc->ClassMethodCB( "initClass" , "{|s| s}" );
      pc->Var( "_m__pt_" );             // the C++ object, opaque
      /*{{|ivar_: - VAR nMaxSize | type: Numeric | desc_: The largest message that is taken, in bytes. 1 MB by default. }}*/
      pc->Var( "nMaxSize" );
      /*{{|ivar_: - VAR nTimeout | type: Numeric | desc_: In a server, the milliseconds given to the rest of a request that
                 began to arrive, and to a client to take its reply. 10000 by default. }}*/
      pc->Var( "nTimeout" );
      // ---------------------------------------------------------------------------------
      /*{{|method_: - `METHOD new()` | return: Self | desc_: A client, not connected yet. }}*/
      pc->MethodCB( "init" , "{|s,p| s:_m__pt_ := iif( p == NIL , 0 , p ), s:nMaxSize := 1048576, s:nTimeout := 10000, s}" );
      /*{{|method_: - `METHOD close()` | return: NIL | desc_: Closes the connection and releases the memory. In a server, a
                 call with no answer is rejected first with the status 256. It can be called twice, and a client can
                 ::connect() again. }}*/
      pc->Method_cbbs( "close" , "{|s,p| p := s:_m__pt_, s:_m__pt_ := 0, XbFpCall(%i,p), NIL}" , ::tkvrpcconnection_ns::close );
      /*{{|property_: - PROPERTY lOpen | type: Logical | desc_: Read-only. Whether there is a connection. }}*/
      pc->ROProperty_cbbs( "lOpen" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvrpcconnection_ns::is_open );
      // ---------------------------------------------------------------------------------
      /*{{|method_: - `METHOD read( [nMs] )` | return: Numeric | desc_: Server. Waits for a call up to nMs milliseconds, or
                 with no limit without nMs. 1: there is one, in ::n_service, ::n_command and ::c_message; 0: nothing yet;
                 -1: the connection is over. A call that was not answered is rejected before with the status 256. }}*/
      pc->Method_cbbs( "read" , "{|s,n| XbFpCall(%i,s:_m__pt_,n,s:nMaxSize,s:nTimeout)}" , ::tkvrpcconnection_ns::read );
      /*{{|method_: - `METHOD reply( cMessage )` | return: Logical | desc_: Server. Answers the call with a kvpack message.
                 It goes with the id of the service that was called. .F. when it was not sent. }}*/
      pc->Method_cbbs( "reply" , "{|s,c| XbFpCall(%i,s:_m__pt_,c)}" , ::tkvrpcconnection_ns::reply );
      /*{{|method_: - `METHOD reject( nStatus , [cText] )` | return: Logical | desc_: Server. Answers that the call has no
                 reply. Below 256 it says that it was not executed: 1 busy, 2 unknown service, 3 unknown command, 4 bad
                 request. From 256 on it was: 257 failed. cText, in UTF-8 and up to 255 bytes, is for a log. }}*/
      pc->Method_cbbs( "reject" , "{|s,n,c| XbFpCall(%i,s:_m__pt_,n,c)}" , ::tkvrpcconnection_ns::reject );
      /*{{|method_: - `METHOD bye( [nStatus] )` | return: NIL | desc_: Server. Tells the client that no more calls are taken,
                 by default because the server is closing (6), waits up to half a second until it has heard it, and closes
                 the connection. ::close() is still to be called. }}*/
      pc->Method_cbbs( "bye" , "{|s,n| XbFpCall(%i,s:_m__pt_,n), NIL}" , ::tkvrpcconnection_ns::bye );
      /*{{|property_: - PROPERTY n_service | type: Numeric/NIL | desc_: Read-only. Server: the service that is called. }}*/
      pc->ROProperty_cbbs( "n_service" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvrpcconnection_ns::service );
      /*{{|property_: - PROPERTY n_command | type: Numeric/NIL | desc_: Read-only. Server: the command that is called. }}*/
      pc->ROProperty_cbbs( "n_command" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvrpcconnection_ns::command );
      /*{{|property_: - PROPERTY c_message | type: Character/NIL | desc_: Read-only. Server: the whole request. }}*/
      pc->ROProperty_cbbs( "c_message" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvrpcconnection_ns::message );
      /*{{|property_: - PROPERTY nIdle | type: Numeric | desc_: Read-only. Server: the milliseconds since the last answer, or
                 since the client came when there was none. }}*/
      pc->ROProperty_cbbs( "nIdle" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvrpcconnection_ns::idle );
      // ---------------------------------------------------------------------------------
      /*{{|method_: - `METHOD connect( cAddress , [nMs] )` | return: Logical | desc_: Client. Connects to "host:port" or to
                 "pipe:name", in nMs milliseconds at most. }}*/
      pc->Method_cbbs( "connect" , "{|s,a,n| XbFpCall(%i,@s:_m__pt_,a,n)}" , ::tkvrpcconnection_ns::connect );
      /*{{|method_: - `METHOD call( cMessage , [nMs] )` | return: Character/NIL | desc_: Client. Sends a request and returns
                 the reply, all in nMs milliseconds at most. NIL when there is none: see ::nError. The connection stays
                 open for the next one; when the server closed it meanwhile, it connects again. A call is never sent
                 twice. }}*/
      pc->Method_cbbs( "call" , "{|s,c,n| XbFpCall(%i,s:_m__pt_,c,n,s:nMaxSize)}" , (void (*)(XppParamList)) ::tkvrpcconnection_ns::call );
      /*{{|method_: - `METHOD ping( [nMs] )` | return: Logical | desc_: Client. Whether the server answers. }}*/
      pc->Method_cbbs( "ping" , "{|s,n| XbFpCall(%i,s:_m__pt_,n)}" , ::tkvrpcconnection_ns::ping );
      /*{{|property_: - PROPERTY lExecuted | type: Logical | desc_: Read-only. Client: .F. when it is certain that the last
                 call was not executed, and it can be made again. .T. when it was, or when nobody knows. }}*/
      pc->ROProperty_cbbs( "lExecuted" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvrpcconnection_ns::executed );
      /*{{|property_: - PROPERTY nStatus | type: Numeric | desc_: Read-only. Client: why the server gave no reply, when
                 ::nError is -8. The numbers are the ones of ::reject(); 5 is too large and 6 closing. }}*/
      pc->ROProperty_cbbs( "nStatus" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvrpcconnection_ns::status );
      // ---------------------------------------------------------------------------------
      /*{{|property_: - PROPERTY nError | type: Numeric | desc_: Read-only. The error of the last method, 0 when there was
                 none: -1 wrong argument or not connected, -2 no connection, -3 the time ran out, -4 the connection failed,
                 -5 what came is not the reply, -6 too large, -8 rejected by the server. }}*/
      pc->ROProperty_cbbs( "nError" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvrpcconnection_ns::error );
      /*{{|property_: - PROPERTY nSysError | type: Numeric | desc_: Read-only. The error of Windows that caused it, 0 when
                 there was none. }}*/
      pc->ROProperty_cbbs( "nSysError" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvrpcconnection_ns::sys_error );
      /*{{|property_: - PROPERTY cError | type: Character/NIL | desc_: Read-only. The same as ::nError and ::nStatus, as a
                 text: the one of the server if it gave any, in UTF-8. NIL when there is no error. }}*/
      pc->ROProperty_cbbs( "cError" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvrpcconnection_ns::error_text );
      /*{{|:**END CLASS** }}*/
      // ---------------------------------------------------------------------------------
      conco = pc->Create();
      delete pc;
      if( conco == NULLCONTAINER ){ _ret( pl ); return; }
   }
   _conReturn( pl , conco );
   _conRelease( conco );
}
/*{{end-class}}*/
// -----------------------------------------------------------------------------------------------------------------
