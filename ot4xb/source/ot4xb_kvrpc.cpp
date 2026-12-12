//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
#include <winsock2.h>
#include <ws2tcpip.h>
#include <ot4xb_api.h>
#include <stdlib.h>
#include "kvpack/kvpack.h"
#include "kvpack/dyn_buffer.h"
#include "kvrpc/kvrpccli.h"
// -----------------------------------------------------------------------------------------------------------------
// kvrpc carries kvpack messages over a TCP socket: the client writes one message and reads one back, over a
// connection that stays open; the server reads each message, hands it to the application and writes the
// reply.
//
// The client is the C client of kvrpc (kvrpc/kvrpccli.c): the KVRPC class only keeps its state and talks to
// Xbase++. That state (a kvrpccli) lives in an Xbase++ Character instance variable holding the bytes of the C
// struct; every call locks it, passes it to kvrpc and unlocks it. The struct holds no pointer into itself, so
// the Character may move between calls.
//
// The server is written here, on Winsock: its threads are Xbase++ threads that live as long as it does, which
// is not how the C server of kvrpc works (it asks for a thread for each connection). See "server" below.
// -----------------------------------------------------------------------------------------------------------------
BEGIN_NAMESPACE( kvrpc )
// ---------------------------------------------------------------------------------
// The client struct in the Character of xpp item pi, write-locked (unlocked by TXppParamList); NULL when the
// item holds none.
static kvrpccli* cli_lock( TXbCPItem* pi )
{
   ULONG cb = 0;
   LPSTR p = pi->LockStr( &cb, TRUE );
   if( !p || ( cb != sizeof( kvrpccli ) ) ) { return NULL; }
   return (kvrpccli*) p;
}
// ---------------------------------------------------------------------------------
// cli_open( 1 @cCli, 2 cHost, 3 nPort ) -> lOk
// Closes the client held, if any, and prepares a new one; nothing is connected until the first call.
static void cli_open( XppParamList pl )
{
   TXppParamList xpp( pl, 3 );
   kvrpccli* c = cli_lock( xpp[ 1 ] );
   LPSTR pHost;
   ULONG cbHost = 0;
   int rc;
   if( c ) { kvrpccli_close( c ); }
   xpp[ 1 ]->UnlockStr();                                    // released before the Character is replaced
   xpp[ 1 ]->PutEmptyData( XPP_CHARACTER, (LONG) sizeof( kvrpccli ), 0 );
   c = cli_lock( xpp[ 1 ] );
   if( !c ) { xpp[ 0 ]->PutBool( FALSE ); return; }
   pHost = xpp[ 2 ]->StrDupA( &cbHost );
   rc = kvrpccli_init( c, pHost ? pHost : "", (unsigned int) xpp[ 3 ]->GetLong() );
   if( pHost ) { _xfree( (void*) pHost ); }
   xpp[ 0 ]->PutBool( rc == KVRPCCLI_OK );
}
// ---------------------------------------------------------------------------------
// cli_close( 1 @cCli ) -> NIL
static void cli_close( XppParamList pl )
{
   TXppParamList xpp( pl, 1 );
   kvrpccli* c = cli_lock( xpp[ 1 ] );
   if( c ) { kvrpccli_close( c ); }
}
// ---------------------------------------------------------------------------------
// cli_call( 1 @cCli, 2 cRequest, 3 @nError ) -> cReply | NIL
// One call: sends the whole message cRequest and returns the whole reply. nError is the kvrpccli error
// (KVRPCCLI_*), 0 when a reply came back (an error reply of the server is a reply too).
static void cli_call( XppParamList pl )
{
   TXppParamList xpp( pl, 3 );
   kvrpccli* c = cli_lock( xpp[ 1 ] );
   ULONG cbReq = 0;
   LPSTR pReq = xpp[ 2 ]->LockStr( &cbReq );
   kvp_buffer io;
   int rc;
   if( !c || !pReq || ( cbReq < KVP_HEADER_SIZE ) ) { xpp[ 3 ]->PutLong( KVRPCCLI_E_ARGUMENT ); return; }
   kvp_buffer_init( &io, malloc, free, 0, 0 );
   if( kvp_buffer_append( &io, pReq, (size_t) cbReq ) != KVP_OK )
   {
      c->error = KVRPCCLI_E_MEMORY;
      c->sys_error = 0;
      xpp[ 3 ]->PutLong( KVRPCCLI_E_MEMORY );
      return;
   }
   rc = kvrpccli_call( c, &io );
   if( rc == KVRPCCLI_OK ) { xpp[ 0 ]->PutStrLen( (LPSTR) io.data, (ULONG) io.size ); }
   kvp_buffer_free( &io );
   xpp[ 3 ]->PutLong( rc );
}
// ---------------------------------------------------------------------------------
// cli_get( 1 @cCli, 2 nWhat, 3 xNew ) -> by nWhat: 1 nTimeoutMs, 2 nMaxSize, 3 nError, 4 nSysError, 5 cHost,
// 6 nPort, 7 lOpen. For 1 and 2 a Numeric xNew is set, after the old value is taken.
static void cli_get( XppParamList pl )
{
   TXppParamList xpp( pl, 3 );
   kvrpccli* c = cli_lock( xpp[ 1 ] );
   LONG nWhat = xpp[ 2 ]->GetLong();
   if( nWhat == 7 )
   {
      xpp[ 0 ]->PutBool( c && ( c->host[ 0 ] != 0 ) );
   }
   else if( c )
   {
      BOOL bSet = xpp[ 3 ]->CheckType( XPP_NUMERIC );
      switch( nWhat )
      {
         case 1:
         {
            xpp[ 0 ]->PutLong( (LONG) c->timeout_ms );
            if( bSet ) { c->timeout_ms = (long) xpp[ 3 ]->GetLong(); }
            break;
         }
         case 2:
         {
            xpp[ 0 ]->PutDouble( (double) c->max_size );
            if( bSet ) { c->max_size = (size_t) xpp[ 3 ]->GetDouble(); }
            break;
         }
         case 3:
         {
            xpp[ 0 ]->PutLong( (LONG) c->error );
            break;
         }
         case 4:
         {
            xpp[ 0 ]->PutLong( (LONG) c->sys_error );
            break;
         }
         case 5:
         {
            xpp[ 0 ]->PutStr( c->host );
            break;
         }
         case 6:
         {
            xpp[ 0 ]->PutLong( atol( c->port ) );
            break;
         }
      }
   }
}
// ---------------------------------------------------------------------------------
// mc_cli_error_text( 1 nError ) -> cText
static void mc_cli_error_text( XppParamList pl )
{
   TXppParamList xpp( pl, 1 );
   xpp[ 0 ]->PutStr( (LPSTR) kvrpccli_error_text( (int) xpp[ 1 ]->GetLong() ) );
}
// ---------------------------------------------------------------------------------
/*{{begin-class}}*/
/*{{class-name_: kvrpc
            | _slug_: kvrpc
            | class-function: KVRPC
            | category: serialization/kvpack
            | desc: Client of a kvrpc server (github.com/pablo-botella/kvrpc): kvpack messages over a TCP
              socket. Each call writes one whole message and reads one whole message back, over a
              connection that stays open for the next call.
            | note: Nothing is connected until the first call. After a failed call the connection is dropped
              and the next call opens a new one; a failed call is not retried, because the server may have
              served it. A call blocks the thread until the reply comes or the timeout goes by.
            | note: There is no authentication and no encryption in kvrpc: use it on a trusted network, or
              through a tunnel.
            | note: A client belongs to one thread at a time. close() closes the connection; an object
              dropped without close() keeps its socket open until the process ends.
            | note: The __m__* instance variables are internal state, not meant to be manipulated outside the
              class; they are registered EXPORTED only because Xbase++ does not allow HIDDEN or PROTECTED
              instance or class variables to be manipulated from outside the class scope, where the code-block
              methods run.
            | example: ```
              local oRpc := kvrpc():new( "127.0.0.1", 7000 )
              local oReq := kvpack():new()
              local oReply, nError

              oRpc:timeout( 10000 )
              oReq:MsgStart( 1 )
              oReq:add_text( 1, "bob" )
              oReply := oRpc:call( oReq:MsgEnd(), @nError )
              if oReply == NIL
                 ? "transport:", oRpc:error_text()
              elseif oReply:is_error()
                 ? "server:", oReply:error_text()
              else
                 ? oReply:get( 1 )
              endif
              oRpc:close()
              ```
   | _kw_: kvrpc, Class
   }}*/
static void create_client_class( XppParamList pl )
{
   ContainerHandle conco = _conClsObj( "KVRPC" );
   if( conco == NULLCONTAINER )
   {
      TXbClass* pc = new TXbClass; pc->ClassName( "KVRPC" );
      /*{{|:**BEGIN CLASS  kvrpc** }}*/
      pc->EXPORTED();
      /*{{|ivar_: - VAR __m__cli__
               | desc_: The state of the C client (a kvrpccli) as the bytes of a Character; NIL before open().
               | note: Internal state, not meant to be manipulated outside the class.
      }}*/
      pc->Var( "__m__cli__" );
      /*{{|method_: - `METHOD new( [cHost], [nPort] )`
               | return: oKvrpc
               | desc_: Calls kvrpc_init: with cHost and nPort the client is opened at once.
      }}*/
      pc->MethodCB( "init", "{|s,h,p| s:kvrpc_init( h , p ) , s }" );
      /*{{|method_: - `METHOD kvrpc_init( [cHost], [nPort] )`
               | return: Self
               | desc_: Leaves the object closed, or opened on cHost and nPort when they are given.
      }}*/
      pc->MethodCB( "kvrpc_init", "{|s,h,p| s:__m__cli__ := NIL , iif( h == NIL , NIL , s:open( h , p ) ) , s }" );
      /*{{|method_: - `METHOD open( cHost, nPort )`
               | return: lOk
               | desc_: Closes the client, if open, and prepares a client of the server at cHost (a name or
                 an address) and TCP port nPort. Nothing is connected until the first call. .F. when cHost or
                 nPort are not valid (error() says why).
      }}*/
      pc->Method_cbbs( "open", "{|s,h,p| XbFpCall(%i,@s:__m__cli__,h,p) }", cli_open );
      /*{{|method_: - `METHOD close()`
               | return: NIL
               | desc_: Closes the connection, if any, and ends the client; open() starts it again.
      }}*/
      pc->Method_cbbs( "close", "{|s| XbFpCall(%i,@s:__m__cli__) }", cli_close );
      /*{{|method_: - `METHOD is_open()` | return: lOpen | desc_: .T. between open() and close(). }}*/
      pc->Method_cbbs( "is_open", "{|s| XbFpCall(%i,@s:__m__cli__,7) }", cli_get );
      /*{{|method_: - `METHOD call_bytes( cRequest, [@nError] )`
               | return: `cReply | NIL`
               | desc_: Sends the whole kvpack message cRequest (the bytes MsgEnd() returns) and returns the
                 whole reply as it came. NIL when the transport failed, with the KVRPCCLI_* error in nError
                 (0 when a reply came back; an error reply of the server is a reply too).
      }}*/
      pc->Method_cbbs( "call_bytes", "{|s,c,e| XbFpCall(%i,@s:__m__cli__,c,@e) }", cli_call );
      /*{{|method_: - `METHOD call( cRequest, [@nError] )`
               | return: `oKvpack | NIL`
               | desc_: Sends the whole kvpack message cRequest and returns the reply parsed, as a KVPACK object
                 to read: is_error() and error_text() tell an error reply of the server. NIL when there is no
                 reply: nError is KVP_E_CALL (-12) when the transport failed (error() and error_text() say
                 why), or the kvpack error of a reply that is not a valid message; 0 on success.
      }}*/
      pc->MethodCB( "call", "{|s,c,e,r| r := s:call_bytes( c , @e ) ,"
                            " iif( r == NIL , ( e := -12 , NIL ) , KVPACK():parse( r , @e ) ) }" );
      /*{{|method_: - `METHOD timeout( [nMs] )`
               | return: nOldMs
               | desc_: Returns the bound of each call in milliseconds, connecting included (0, the default,
                 is none), and sets it to nMs when given. It does not cover the resolution of a host name.
      }}*/
      pc->Method_cbbs( "timeout", "{|s,n| XbFpCall(%i,@s:__m__cli__,1,n) }", cli_get );
      /*{{|method_: - `METHOD max_size( [nBytes] )`
               | return: nOldBytes
               | desc_: Returns the largest reply accepted (0, the default, is 1 MB) and sets it to nBytes
                 when given.
      }}*/
      pc->Method_cbbs( "max_size", "{|s,n| XbFpCall(%i,@s:__m__cli__,2,n) }", cli_get );
      /*{{|method_: - `METHOD error()`
               | return: nError
               | desc_: The KVRPCCLI_* result of the last call or open(): 0, or a negative error.
      }}*/
      pc->Method_cbbs( "error", "{|s| XbFpCall(%i,@s:__m__cli__,3) }", cli_get );
      /*{{|method_: - `METHOD sys_error()`
               | return: nSysError
               | desc_: The code of the system for the last error (WSAGetLastError()), or 0.
      }}*/
      pc->Method_cbbs( "sys_error", "{|s| XbFpCall(%i,@s:__m__cli__,4) }", cli_get );
      /*{{|method_: - `METHOD error_text( [nError] )`
               | return: cText
               | desc_: A short English text for nError, or for error() when nError is not given.
      }}*/
      pc->MethodCB( "error_text", "{|s,n| KVRPC():error_str( iif( n == NIL , s:error() , n ) ) }" );
      /*{{|method_: - `METHOD host()` | return: `cHost | NIL` | desc_: The host given to open(). }}*/
      pc->Method_cbbs( "host", "{|s| XbFpCall(%i,@s:__m__cli__,5) }", cli_get );
      /*{{|method_: - `METHOD port()` | return: `nPort | NIL` | desc_: The port given to open(). }}*/
      pc->Method_cbbs( "port", "{|s| XbFpCall(%i,@s:__m__cli__,6) }", cli_get );
      /*{{|class-method_: - CLASS METHOD error_str( nError )
               | return: cText
               | desc_: A short English text for a KVRPCCLI_* error.
      }}*/
      pc->ClassMethod_cbbs( "error_str", "{|s,n| XbFpCall(%i,n) }", mc_cli_error_text );
      /*{{|:**END CLASS** }}*/
      conco = pc->Create();
      delete pc;
      if( conco == NULLCONTAINER )
      {
         _ret( pl );
         return;
      }
   }
   _conReturn( pl, conco );
   _conRelease( conco );
}
/*{{end-class}}*/
// ---------------------------------------------------------------------------------
// ----- multiplexer
// ---------------------------------------------------------------------------------
// The command of a call is two numbers of 16 bits: the id of its service in the high ones (0 for a service with
// no id) and the number of the command in the low ones. A service, the class kvpack generates from a .kvp
// declaration, knows its commands by their number alone. The multiplexer is what stands above the services: it
// reads the id, takes it out of the message and hands the call to the service registered under it, with a new
// object of the handler class of that service.
// ---------------------------------------------------------------------------------
// An error reply of dwCommand: pText under key 0. NULLCONTAINER when it cannot be built.
static ContainerHandle mux_error_reply( DWORD dwCommand, LPCSTR pText )
{
   BYTE buf[ 256 ];
   kvp_writer w;
   size_t len = 0;
   kvp_begin( &w, buf, sizeof( buf ), (uint32_t) dwCommand );
   kvp_add_text( &w, KVP_KEY_ERROR, pText );
   if( kvp_end( &w, &len ) != KVP_OK ) { return NULLCONTAINER; }
   return _conPutCL( NULLCONTAINER, (LPSTR) buf, (ULONG) len );
}
// ---------------------------------------------------------------------------------
// A copy of the cb bytes of the message p with wService as the id of its service (bytes 6 and 7 of the header:
// the crc32 covers the items, not the header).
static ContainerHandle mux_with_service( LPSTR p, ULONG cb, WORD wService )
{
   ContainerHandle con = _conPutCL( NULLCONTAINER, p, cb );
   LPSTR q = 0;
   ULONG cbq = 0;
   if( ot4xb_conWLockC( con, &q, &cbq ) == 0 )
   {
      if( q && ( cbq >= KVP_HEADER_SIZE ) )
      {
         q[ 6 ] = (char) ( wService & 0xFF );
         q[ 7 ] = (char) ( ( wService >> 8 ) & 0xFF );
      }
      ot4xb_conUnlockC( con );
   }
   return con;
}
// ---------------------------------------------------------------------------------
// ::RegisterService( 1 oServiceClass, 2 oHandlerClass, 3 [nServiceId] ) -> lOk
static void mux_register( TXbClsParams* px )
{
   ContainerHandle conSvc = px->GetParam( 1 );
   ContainerHandle conHandler = px->GetParam( 2 );
   ContainerHandle cona;
   ContainerHandle conItem;
   ContainerHandle conId;
   LONG nId = -1;
   ULONG n, nLen;
   px->PutReturnBool( FALSE );
   if( !px->CheckParamType( 1, XPP_OBJECT ) || !px->CheckParamType( 2, XPP_OBJECT ) ) { return; }
   if( px->CheckParamType( 3, XPP_NUMERIC ) )
   {
      nId = px->GetParamLong( 3 );
   }
   else
   {
      ContainerHandle pcon[ 1 ] = { 0 };
      ContainerHandle conr = _conNew( NULLCONTAINER );
      pcon[ 0 ] = conSvc;
      _conCallMethodPa( conr, "ServiceId", 1, pcon );
      if( _conCheckType( conr, XPP_NUMERIC ) ) { _conGetLong( conr, &nId ); }
      _conRelease( conr );
   }
   if( ( nId < 0 ) || ( nId > 0xFFFF ) ) { return; }
   cona = px->GetMember( "aServices" );
   if( !_conCheckType( cona, XPP_ARRAY ) ) { _conRelease( cona ); return; }
   nLen = _conGetArrayLen( cona );
   for( n = 1; n <= nLen; n++ )
   {
      if( _conArrayGetNL( cona, n, 1, 0 ) == nId ) { _conRelease( cona ); return; }   // the id is taken
   }
   conItem = _conNewArray( 1, 3 );
   conId = _conPutNL( NULLCONTAINER, nId );
   _conArrayPut( conItem, conId, 1, 0 );
   _conArrayPut( conItem, conSvc, 2, 0 );
   _conArrayPut( conItem, conHandler, 3, 0 );
   _conResizeA( cona, nLen + 1 );
   _conArrayPut( cona, conItem, nLen + 1, 0 );
   px->PutMember( "aServices", cona );
   _conReleaseM( conId, conItem, cona, 0 );
   px->PutReturnBool( TRUE );
}
// ---------------------------------------------------------------------------------
// ::Serve( 1 cRequest, 2 [oCtx] ) -> cReply | NIL
// One call: the service of the request is found by its id, the id is taken out, the request parsed and handed to
// the service with a new object of its handler class. The reply goes back with the id of the request. NIL when
// cRequest is not one whole kvpack message, or the service says to drop the call.
static void mux_serve( TXbClsParams* px )
{
   ULONG cb = 0;
   LPSTR p = px->ParamLockStr( 1, &cb );
   kvp_message hdr;
   ContainerHandle cona;
   ContainerHandle conSvc = NULLCONTAINER;
   ContainerHandle conHandlerClass = NULLCONTAINER;
   ContainerHandle conBytes = NULLCONTAINER;
   ContainerHandle conKvpack = NULLCONTAINER;
   ContainerHandle conReq = NULLCONTAINER;
   ContainerHandle conHandler = NULLCONTAINER;
   ContainerHandle conCtx = NULLCONTAINER;
   ContainerHandle conr = NULLCONTAINER;
   ContainerHandle conReply = NULLCONTAINER;
   ContainerHandle pcon[ 4 ] = { 0 };
   DWORD dwCommand;
   WORD wService;
   ULONG n, nLen, nFound = 0, nType = 0;
   char sz[ 48 ];
   px->PutReturn();                                           // NIL: no reply
   if( !p || ( cb < KVP_HEADER_SIZE ) ) { return; }
   if( ( kvp_header( p, (size_t) cb, &hdr ) != KVP_OK ) || ( hdr.len != (size_t) cb ) ) { px->ParamUnlockStr( 1 ); return; }
   dwCommand = (DWORD) hdr.command;
   wService = (WORD) ( dwCommand >> 16 );
   cona = px->GetMember( "aServices" );
   nLen = _conCheckType( cona, XPP_ARRAY ) ? _conGetArrayLen( cona ) : 0;
   for( n = 1; ( n <= nLen ) && !nFound; n++ )
   {
      if( _conArrayGetNL( cona, n, 1, 0 ) == (LONG) wService ) { nFound = n; }
   }
   if( !nFound )
   {
      BOOL bMessage = ( kvp_parse( p, (size_t) cb, &hdr ) == KVP_OK );   // no service is there to verify it
      px->ParamUnlockStr( 1 );
      _conRelease( cona );
      if( !bMessage ) { return; }                             // not a message: nothing to answer here either
      wsprintf( sz, "unknown command %lu", (ULONG) dwCommand );
      conReply = mux_error_reply( dwCommand, sz );
      px->PutReturn( conReply );
      if( conReply ) { _conRelease( conReply ); }
      return;
   }
   conSvc = _conArrayGet( cona, NULLCONTAINER, nFound, 2, 0 );
   conHandlerClass = _conArrayGet( cona, NULLCONTAINER, nFound, 3, 0 );
   _conRelease( cona );
   conBytes = mux_with_service( p, cb, 0 );                   // the service knows the command by its number alone
   px->ParamUnlockStr( 1 );
   conKvpack = px->GetMember( "__m__kvpack__" );
   conReq = _conNew( NULLCONTAINER );
   pcon[ 0 ] = conKvpack;
   pcon[ 1 ] = conBytes;
   _conCallMethodPa( conReq, "parse", 2, pcon );
   if( _conCheckType( conReq, XPP_OBJECT ) )
   {
      conHandler = _conNew( NULLCONTAINER );
      pcon[ 0 ] = conHandlerClass;
      _conCallMethodPa( conHandler, "new", 1, pcon );         // a handler of its own for each call
      conCtx = ( px->PCount() >= 2 ) ? _conNew( px->GetParam( 2 ) ) : _conNew( NULLCONTAINER );
      conr = _conNew( NULLCONTAINER );
      pcon[ 0 ] = conSvc;
      pcon[ 1 ] = conReq;
      pcon[ 2 ] = conHandler;
      pcon[ 3 ] = conCtx;
      _conCallMethodPa( conr, "Serve", 4, pcon );
      _conType( conr, &nType );
      if( nType & XPP_CHARACTER )
      {
         LPSTR q = 0;
         ULONG cbq = 0;
         if( ot4xb_conRLockC( conr, &q, &cbq ) == 0 )
         {
            kvp_message m;
            if( q && ( kvp_parse( q, (size_t) cbq, &m ) == KVP_OK ) ) { conReply = mux_with_service( q, cbq, wService ); }
            ot4xb_conUnlockC( conr );
         }
         // bytes sent as they came would leave the client reading the rest as the reply of its next call
         if( conReply == NULLCONTAINER ) { conReply = mux_error_reply( dwCommand, "invalid reply" ); }
      }
      else if( nType & XPP_NUMERIC )
      {
         LONG nErr = 0;
         _conGetLong( conr, &nErr );
         if( nErr == KVP_E_NOT_FOUND )
         {
            wsprintf( sz, "unknown command %lu", (ULONG) dwCommand );
            conReply = mux_error_reply( dwCommand, sz );
         }
         else if( nErr == KVP_E_MISSING ) { conReply = mux_error_reply( dwCommand, "missing required field" ); }
         else if( nErr >= 0 ) { conReply = mux_error_reply( dwCommand, "no reply" ); }
         // any other negative: the call is dropped, with no reply
      }
      else
      {
         conReply = mux_error_reply( dwCommand, "no reply" );
      }
   }
   // not a message after all (crc, items): nothing to answer
   px->PutReturn( conReply );
   _conReleaseM( conBytes, conKvpack, conReq, conSvc, conHandlerClass, 0 );
   if( conHandler ) { _conRelease( conHandler ); }
   if( conCtx ) { _conRelease( conCtx ); }
   if( conr ) { _conRelease( conr ); }
   if( conReply ) { _conRelease( conReply ); }
}
// ---------------------------------------------------------------------------------
/*{{begin-class}}*/
/*{{class-name_: kvrpcmux
            | _slug_: kvrpcmux
            | class-function: KVRPCMUX
            | category: serialization/kvpack
            | desc: The multiplexer of the services a server offers. The command of a kvpack call holds two
              numbers of 16 bits: the id of its service in the high ones (0 for a service with no id) and the
              number of the command in the low ones. Each service is registered with two class objects: the
              service class kvpack generates from its .kvp declaration (`kvpack gen -xb`), which knows the
              commands, and the handler class of the application, which serves them. For each call the
              multiplexer finds the service by its id, takes the id out of the message, creates a new object
              of the handler class and hands both to the service.
            | note: A {{ilink: <slug kvrpcsrv> KVRPCSRV}} server has one of its own, in its `oMux` variable,
              and its RegisterService() registers there: an application that serves over kvrpc never creates a
              multiplexer. The class stands alone for whoever receives the messages some other way: Serve()
              takes the bytes of a request and returns those of its reply.
            | note: A handler object lives for one call. What the calls of a service share lives in the class
              variables of its handler class, or wherever the application keeps it, and is the application's
              to protect when several threads serve at once. Register every service before the first call:
              the list is read with no lock.
            | example: ```
              local oMux := kvrpcmux():new()

              oMux:RegisterService( ApiServer() , MyApiHandler()  )           // the id of its .kvp
              oMux:RegisterService( ShopServer(), MyShopHandler(), 0x0020 )   // or one given here
              cReply := oMux:Serve( cRequest )
              ```
   | _kw_: kvrpcmux, Class
   }}*/
static void create_mux_class( XppParamList pl )
{
   ContainerHandle conco = _conClsObj( "KVRPCMUX" );
   if( conco == NULLCONTAINER )
   {
      TXbClass* pc = new TXbClass; pc->ClassName( "KVRPCMUX" );
      /*{{|:**BEGIN CLASS  kvrpcmux** }}*/
      pc->EXPORTED();
      /*{{|ivar_: - VAR aServices
               | desc_: The services registered: an array of `{ nServiceId, oServiceClass, oHandlerClass }`.
                 Read it; change it only with RegisterService().
      }}*/
      pc->Var( "aServices" );
      /*{{|ivar_: - VAR __m__kvpack__
               | desc_: The KVPACK class object, which parses the requests.
               | note: Internal state, not meant to be manipulated outside the class.
      }}*/
      pc->Var( "__m__kvpack__" );
      /*{{|method_: - `METHOD new()` | return: oKvrpcmux | desc_: A multiplexer with no service. }}*/
      pc->MethodCB( "init", "{|s| s:aServices := {} , s:__m__kvpack__ := KVPACK() , s }" );
      /*{{|method_: - `METHOD RegisterService( oServiceClass, oHandlerClass, [nServiceId] )`
               | return: lOk
               | desc_: Registers a service: oServiceClass is the class object of the class kvpack generated
                 for it (`ApiServer()`), oHandlerClass the class object of the class that serves its commands
                 (`MyHandler()`, with a method On<Command>( oMsg, oCtx ) per command). nServiceId is the id the
                 calls of the service carry, 0 to 65535; when it is not given, the one of its declaration,
                 oServiceClass:ServiceId(). .F. when an argument is not valid or a service is already
                 registered under that id.
      }}*/
      pc->Method( "RegisterService", mux_register, 3 );
      /*{{|method_: - `METHOD Serve( cRequest, [oCtx] )`
               | return: `cReply | NIL`
               | desc_: Serves one call. cRequest is the bytes of one whole kvpack message. The service is found
                 by the id in its command; the request, with the id taken out, is parsed and handed to it as
                 oServiceClass:Serve( oRequest, oHandlerClass:new(), oCtx ), which calls the method of the
                 command in the handler. oCtx is passed on as it comes. The reply the handler returned comes
                 back with the id of the request in its command.
               | note: The multiplexer answers by itself, with an error reply (text under key 0): "unknown
                 command N" when no service has that id or the service has no such command, "missing required
                 field", "no reply" when the handler returned no bytes, and "invalid reply" when what it
                 returned is not one whole message. NIL when cRequest is not a whole message, or the service
                 returned a negative number other than those two errors: there is nothing to answer, and a
                 transport closes the connection.
      }}*/
      pc->Method( "Serve", mux_serve, 2 );
      /*{{|:**END CLASS** }}*/
      conco = pc->Create();
      delete pc;
      if( conco == NULLCONTAINER )
      {
         _ret( pl );
         return;
      }
   }
   _conReturn( pl, conco );
   _conRelease( conco );
}
/*{{end-class}}*/
// ---------------------------------------------------------------------------------
// ----- server
// ---------------------------------------------------------------------------------
// A server is an Xbase++ Thread whose object is also a structure: KVRPCSRV inherits from THREAD and from the GWST
// class KVRPCSRV_ST, so the object holds a KVRPCSRV_ST that Xbase++ code reads and writes as member variables
// and C code as a struct. The structure is in memory of its own from Create() to Destroy(): its address does not
// change while the object is in use, and the loop of the server runs in C with it.
//
// A class created at run time cannot call the init of Thread, so these classes have no init: new() runs the one
// of Thread, the first parent, and Create() does the rest and returns the object: KVRPCSRV():New():Create().
//
// The connections are served by threads of the same kind, KVRPCSRVCONN, each with its own KVRPCSRVCONN_ST. They
// are all created when the server starts and end when it ends: Xbase++ never gives back everything a thread
// took, so none is created or released while the server works. A connection thread waits for a socket, serves
// its calls until the connection closes, and waits for the next one.
//
// Every one of these threads is an Xbase++ thread, started by Thread:start(): they call the Xbase++ API, and a
// thread created outside Xbase++ would crash on the first call.
// ---------------------------------------------------------------------------------
#define SRV_DEFAULT_THREADS       16
#define SRV_MAX_THREADS           1024
#define SRV_DEFAULT_MAX_SIZE      1048576       // largest request: 1 MB
#define SRV_DEFAULT_SEND_TIMEOUT  10000         // ms a client is given to take a reply
#define SRV_BUSY_WAIT             200           // ms a connection waits for a connection thread when every one is busy
#define SRV_REJECT_WAIT           300           // ms a refused connection is given to send its request
#define SRV_START_WAIT            60000         // ms start() waits for the server to listen
#define SRV_IO_CHUNK              0x40000000    // the most one send or recv is asked for

#define KVRPCSRV_OK            0
#define KVRPCSRV_E_ARGUMENT  ( -1 )             // the object is not between Create() and Destroy()
#define KVRPCSRV_E_LISTEN    ( -2 )             // the address could not be listened on
#define KVRPCSRV_E_IO        ( -3 )             // the sockets of the system failed
#define KVRPCSRV_E_MEMORY    ( -4 )
#define KVRPCSRV_E_THREADS   ( -7 )             // no connection thread could be started
// ---------------------------------------------------------------------------------
#pragma pack( push, 4 )
typedef struct
{
   char            szHost[ 128 ];
   WORD            wPort;
   WORD            wMaxThreads;
   ContainerHandle conSelf;
   HANDLE          hEvtStop;
   HANDLE          hEvtReady;
   BOOL            lLoop;
   BOOL            lListening;
   LONG            nError;
   LONG            nSysError;
   DWORD           dwMaxSize;
   DWORD           dwSendTimeout;
   DWORD           dwIdleTimeout;
   LONG            nBusy;
   LONG            nAccepted;
   LONG            nRejected;
   LONG            nCalls;
   void*           pPool;
} KVRPCSRV_ST;

typedef struct
{
   KVRPCSRV_ST*    pSrv;
   ContainerHandle conSelf;
   SOCKET          hSocket;
   char            szRemoteAddr[ 64 ];
   WORD            wRemotePort;
   WORD            wIndex;
   DWORD           nCalls;
   DWORD           nConns;
   DWORD           nTotalCalls;
} KVRPCSRVCONN_ST;
#pragma pack( pop )
// The Member_*() calls of the two GWST classes lay out exactly these bytes: change both together.
C_ASSERT( sizeof( KVRPCSRV_ST ) == 192 );
C_ASSERT( sizeof( KVRPCSRVCONN_ST ) == 92 );
// ---------------------------------------------------------------------------------
// What the threads of a running server share: the sockets accepted and not yet taken by a connection thread. It
// lives in the stack of the server thread, which outlives the connection threads.
typedef struct
{
   CRITICAL_SECTION cs;
   HANDLE           hSem;                        // one count for each socket in the queue
   HANDLE           hEvtIdle;                    // set by a connection thread that goes to wait for a socket
   SOCKET*          pQueue;
   int              nCap;
   int              nHead;
   int              nCount;
   int              nIdle;                       // connection threads waiting, with no socket promised
   int              nThreads;                    // connection threads in their loop
} srv_pool;
// ---------------------------------------------------------------------------------
// The events of a server, members of its structure (hEvtStop, hEvtReady): Create() makes them and Destroy()
// closes them.
static HANDLE __cdecl srv_event_new( void ) { return CreateEvent( NULL, TRUE, FALSE, NULL ); }
static void __cdecl srv_event_set( HANDLE h ) { if( h ) { SetEvent( h ); } }
static void __cdecl srv_event_reset( HANDLE h ) { if( h ) { ResetEvent( h ); } }
static void __cdecl srv_event_wait( HANDLE h, DWORD dwMs ) { if( h ) { WaitForSingleObject( h, dwMs ); } }
static void __cdecl srv_event_close( HANDLE h ) { if( h ) { CloseHandle( h ); } }
// ---------------------------------------------------------------------------------
static int srv_fail( KVRPCSRV_ST* p, LONG nError, LONG nSysError )
{
   p->nError = nError;
   p->nSysError = nSysError;
   return (int) nError;
}
// ---------------------------------------------------------------------------------
// Waits until s has something to read, or takes more bytes when bWrite, at most nMs ms. Positive when it does,
// 0 when the time ran out, negative when the wait failed.
static int srv_sock_wait( SOCKET s, LONG nMs, BOOL bWrite )
{
   fd_set fds = { 0 }, efds = { 0 };
   struct timeval tv = { 0 };
   FD_ZERO( &fds );
   FD_ZERO( &efds );
#pragma warning( suppress : 4127 )
   FD_SET( s, &fds );
#pragma warning( suppress : 4127 )
   FD_SET( s, &efds );
   if( nMs < 0 ) { nMs = 0; }
   tv.tv_sec = nMs / 1000;
   tv.tv_usec = ( nMs % 1000 ) * 1000;
   return select( 0, bWrite ? NULL : &fds, bWrite ? &fds : NULL, bWrite ? &efds : NULL, &tv );
}
// ---------------------------------------------------------------------------------
// Writes cb bytes, giving the client dwTimeout ms in all to take them.
static BOOL srv_send_all( SOCKET s, const char* p, size_t cb, ULONGLONG  qwTimeout )
{
   ULONGLONG qwStart = GetTickCount64();
   while( cb > 0 )
   {
      int nAsk = (int) ( ( cb > SRV_IO_CHUNK ) ? SRV_IO_CHUNK : cb );
      int nGot = send( s, p, nAsk, 0 );
      if( nGot > 0 )
      {
         p += nGot;
         cb -= (size_t) nGot;
         continue;
      }
      if( ( nGot < 0 ) && ( WSAGetLastError() == WSAEWOULDBLOCK ) )
      {
         ULONGLONG dwGone =  GetTickCount64() - qwStart;
         if( dwGone >= qwTimeout ) { return FALSE; }
         if( srv_sock_wait( s, (LONG) ( qwTimeout - dwGone ), TRUE ) <= 0 ) { return FALSE; }
         continue;
      }
      return FALSE;
   }
   return TRUE;
}
// ---------------------------------------------------------------------------------
// Listens on p->szHost and p->wPort; the port taken goes to p->wPort. INVALID_SOCKET with the error set.
static SOCKET srv_listen( KVRPCSRV_ST* p )
{
   struct addrinfo hints;
   struct addrinfo* pList = NULL;
   struct addrinfo* ai;
   struct sockaddr_storage bound;
   char szPort[ 16 ];
   SOCKET s = INVALID_SOCKET;
   int cbBound = (int) sizeof( bound );
   int rc, nErr = 0;
   BOOL bHost;
   p->szHost[ sizeof( p->szHost ) - 1 ] = 0;
   bHost = ( p->szHost[ 0 ] != 0 );
   wsprintf( szPort, "%u", (UINT) p->wPort );
   ZeroMemory( &hints, sizeof( hints ) );
   hints.ai_family = bHost ? AF_UNSPEC : AF_INET;
   hints.ai_socktype = SOCK_STREAM;
   hints.ai_protocol = IPPROTO_TCP;
   hints.ai_flags = AI_PASSIVE;
   rc = getaddrinfo( bHost ? p->szHost : NULL, szPort, &hints, &pList );
   if( ( rc != 0 ) || !pList )
   {
      srv_fail( p, KVRPCSRV_E_LISTEN, rc );
      return INVALID_SOCKET;
   }
   for( ai = pList; ai; ai = ai->ai_next )
   {
      s = socket( ai->ai_family, ai->ai_socktype, ai->ai_protocol );
      if( s == INVALID_SOCKET )
      {
         nErr = WSAGetLastError();
         continue;
      }
      if( ( bind( s, ai->ai_addr, (int) ai->ai_addrlen ) == 0 ) && ( listen( s, SOMAXCONN ) == 0 ) ) { break; }
      nErr = WSAGetLastError();
      closesocket( s );
      s = INVALID_SOCKET;
   }
   freeaddrinfo( pList );
   if( s == INVALID_SOCKET )
   {
      srv_fail( p, KVRPCSRV_E_LISTEN, nErr );
      return INVALID_SOCKET;
   }
   ZeroMemory( &bound, sizeof( bound ) );
   if( getsockname( s, (struct sockaddr*) &bound, &cbBound ) != 0 )
   {
      nErr = WSAGetLastError();
      closesocket( s );
      srv_fail( p, KVRPCSRV_E_LISTEN, nErr );
      return INVALID_SOCKET;
   }
   if( bound.ss_family == AF_INET6 ) { p->wPort = ntohs( ( (struct sockaddr_in6*) &bound )->sin6_port ); }
   else { p->wPort = ntohs( ( (struct sockaddr_in*) &bound )->sin_port ); }
   return s;
}
// ---------------------------------------------------------------------------------
// Refuses a connection that arrived when every connection thread was busy, and none was free SRV_BUSY_WAIT ms
// later: the client gets an error reply that says so, and the connection is closed. The reply answers the
// request the client sends on connecting, so it is given SRV_REJECT_WAIT ms to arrive: its header gives the
// command the reply is of, and what is read of it is not left unread, which would turn the close into a reset
// that could reach the client before the reply.
static void srv_reject( KVRPCSRV_ST* p, SOCKET s, int nThreads )
{
   BYTE hdr[ KVP_HEADER_SIZE ] = { 0 };
   BYTE junk[ 2048 ] = { 0 };
   BYTE out[ 128 ] = { 0 };
   char sz[ 80 ] = { 0 };
   kvp_message m = { 0 };
   kvp_writer w = { 0 };
   size_t len = 0;
   ULONGLONG  qwStart = GetTickCount64();
   DWORD dwCommand = 0;
   size_t nLeft = 0;
   int nHave = 0;
   WSAEventSelect( s, NULL, 0 );                             // the event of the listener is not its own
   while( nHave < KVP_HEADER_SIZE )
   {
      ULONGLONG qwGone =  GetTickCount64()  - qwStart;
      int n;
      if( qwGone >= SRV_REJECT_WAIT ) { break; }
      if( srv_sock_wait( s, (LONG) ( SRV_REJECT_WAIT - qwGone ), FALSE ) <= 0 ) { break; }
      n = recv( s, (char*) hdr + nHave, KVP_HEADER_SIZE - nHave, 0 );
      if( n > 0 ) { nHave += n; }
      else if( ( n == 0 ) || ( WSAGetLastError() != WSAEWOULDBLOCK ) ) { break; }
   }
   if( ( nHave == KVP_HEADER_SIZE ) && ( kvp_header( hdr, KVP_HEADER_SIZE, &m ) == KVP_OK ) )
   {
      dwCommand = (DWORD) m.command;
      nLeft = (size_t) m.size;
   }
   while( nLeft > 0 )                                         // the rest of the request, read and dropped
   {
      ULONGLONG qwGone =  GetTickCount64()  - qwStart;
      int nAsk = (int) ( ( nLeft > sizeof( junk ) ) ? sizeof( junk ) : nLeft );
      int n;
      if( qwGone >= SRV_REJECT_WAIT ) { break; }
      if( srv_sock_wait( s, (LONG) ( SRV_REJECT_WAIT - qwGone ), FALSE ) <= 0 ) { break; }
      n = recv( s, (char*) junk, nAsk, 0 );
      if( n > 0 ) { nLeft -= (size_t) n; }
      else if( ( n == 0 ) || ( WSAGetLastError() != WSAEWOULDBLOCK ) ) { break; }
   }
   wsprintf( sz, "server busy: all %i connections in use", nThreads );
   kvp_begin( &w, out, sizeof( out ), (uint32_t) dwCommand );
   kvp_add_text( &w, KVP_KEY_ERROR, sz );
   if( kvp_end( &w, &len ) == KVP_OK )
   {
      DWORD dwTimeout = p->dwSendTimeout ? p->dwSendTimeout : SRV_DEFAULT_SEND_TIMEOUT;
      srv_send_all( s, (const char*) out, len, ( dwTimeout > 1000 ) ? 1000 : dwTimeout );
   }
   shutdown( s, SD_SEND );
   closesocket( s );
}
// ---------------------------------------------------------------------------------
// Hands the connection s to a connection thread that waits for one. When every one of them is busy it waits for
// one to be free, SRV_BUSY_WAIT ms at most: a thread whose client has left takes a moment to see it, and a long
// one when the processor is busy with the calls that follow, which is the rule in a program that runs on one
// processor, as the runtime of Xbase++ 1.9 makes its programs do. Without the wait, connections opened and
// closed one after another were refused by a server that was serving none. FALSE when no thread was free in
// that time or the server stops; *pnThreads gets how many connection threads there are.
static BOOL srv_pool_push( KVRPCSRV_ST* p, srv_pool* pool, SOCKET s, int* pnThreads )
{
   ULONGLONG qwStart = GetTickCount64();
   for( ;; )
   {
      HANDLE h[ 2 ] = { 0 };
      ULONGLONG qwGone;
      BOOL bTaken = FALSE;
      DWORD dw;
      EnterCriticalSection( &pool->cs );
      *pnThreads = pool->nThreads;
      if( ( pool->nIdle > 0 ) && ( pool->nCount < pool->nCap ) )
      {
         pool->nIdle--;
         pool->pQueue[ ( pool->nHead + pool->nCount ) % pool->nCap ] = s;
         pool->nCount++;
         bTaken = TRUE;
      }
      LeaveCriticalSection( &pool->cs );
      if( bTaken )
      {
         ReleaseSemaphore( pool->hSem, 1, NULL );
         return TRUE;
      }
      qwGone = GetTickCount64() - qwStart;
      if( qwGone >= SRV_BUSY_WAIT ) { return FALSE; }
      h[ 0 ] = p->hEvtStop;
      h[ 1 ] = pool->hEvtIdle;
      dw = WaitForMultipleObjectsEx( 2, h, FALSE, (DWORD) ( SRV_BUSY_WAIT - qwGone ), TRUE );
      if( ( dw != WAIT_OBJECT_0 + 1 ) && ( dw != WAIT_IO_COMPLETION ) ) { return FALSE; }   // it stops, or the time ran out
   }
}
// ---------------------------------------------------------------------------------
// Takes every connection that is waiting: each one goes to a connection thread, or is refused when every one of
// them is busy.
static void srv_accept_all( KVRPCSRV_ST* p, srv_pool* pool, SOCKET listener )
{
   for( ;; )
   {
      SOCKET s = accept( listener, NULL, NULL );
      int nThreads = 0;
      if( s == INVALID_SOCKET ) { return; }
      InterlockedIncrement( &p->nAccepted );
      if( !srv_pool_push( p, pool, s, &nThreads ) )
      {
         InterlockedIncrement( &p->nRejected );
         srv_reject( p, s, nThreads );
      }
   }
}
// ---------------------------------------------------------------------------------
// The next socket of the queue; INVALID_SOCKET when it is empty.
static SOCKET srv_pool_pop( srv_pool* pool )
{
   SOCKET s = INVALID_SOCKET;
   EnterCriticalSection( &pool->cs );
   if( pool->nCount > 0 )
   {
      s = pool->pQueue[ pool->nHead ];
      pool->nHead = ( pool->nHead + 1 ) % pool->nCap;
      pool->nCount--;
   }
   LeaveCriticalSection( &pool->cs );
   return s;
}
// ---------------------------------------------------------------------------------

// Creates the connection threads of the server, as KVRPCSRVCONN objects kept in its aConns variable, and starts
// them. On the thread of the server, which is an Xbase++ thread. Returns how many were started.
static int srv_conns_start( KVRPCSRV_ST* p )
{
   ContainerHandle conClass = _conCallCon( "KVRPCSRVCONN");
   ContainerHandle cona;
   int nThreads = (int) p->wMaxThreads;
   int n, nStarted = 0;
   if( conClass == NULLCONTAINER ) { return 0; }
   cona = _conNewArray( 1, (ULONG) nThreads );
   for( n = 1; n <= nThreads; n++ )
   {
      ContainerHandle pcon[ 3 ] = { 0 };
      ContainerHandle cono = _conNew( NULLCONTAINER );
      ContainerHandle conr = _conNew( NULLCONTAINER );
      BOOL bStarted = FALSE;
      pcon[ 0 ] = conClass;
      _conCallMethodPa( cono, "new", 1, pcon );              // the init of Thread; then what is its own
      if( _conCheckType( cono, XPP_OBJECT ) )
      {
         pcon[ 0 ] = cono;
         pcon[ 1 ] = p->conSelf;
         pcon[ 2 ] = _conPutNL( NULLCONTAINER, n );
         _conCallMethodPa( conr, "create", 3, pcon );
         _conRelease( pcon[ 2 ] );
      }
      if( _conCheckType( cono, XPP_OBJECT ) )
      {
         _conArrayPut( cona, cono, (ULONG) n, 0 );
         pcon[ 0 ] = cono;
         _conCallMethodPa( conr, "start", 1, pcon );
         if( _conCheckType( conr, XPP_LOGICAL ) ) { _conGetL( conr, &bStarted ); }
         if( bStarted ) { nStarted++; }
      }
      _conReleaseM( cono, conr, 0 );
   }
   _conSetMember( p->conSelf, "aConns", cona );
   _conReleaseM( cona, conClass, 0 );
   return nStarted;
}
// ---------------------------------------------------------------------------------
// Waits for every connection thread to end, destroys their objects and lets them go.
static void srv_conns_join( KVRPCSRV_ST* p )
{
   ContainerHandle cona = _conNew( NULLCONTAINER );
   ContainerHandle conZero = _conPutNL( NULLCONTAINER, 0 );
   ContainerHandle conEmpty = _conNewArray( 1, 0 );
   _conGetMember( p->conSelf, "aConns", cona );
   if( _conCheckType( cona, XPP_ARRAY ) )
   {
      ULONG n, nLen = _conGetArrayLen( cona );
      for( n = 1; n <= nLen; n++ )
      {
         ContainerHandle pcon[ 2 ] = { 0 };
         ContainerHandle conr = _conNew( NULLCONTAINER );
         pcon[ 0 ] = _conArrayGet( cona, NULLCONTAINER, n, 0 );
         pcon[ 1 ] = conZero;
         if( _conCheckType( pcon[ 0 ], XPP_OBJECT ) )
         {
            _conCallMethodPa( conr, "synchronize", 2, pcon );
            _conCallMethodPa( conr, "destroy", 1, pcon );     // its thread has ended: the memory of its structure
         }
         _conReleaseM( pcon[ 0 ], conr, 0 );
      }
   }
   _conSetMember( p->conSelf, "aConns", conEmpty );
   _conReleaseM( cona, conZero, conEmpty, 0 );
}
// ---------------------------------------------------------------------------------
// The body of the thread of a server, called by its execute() with the address of its structure: listens, starts
// the connection threads, hands them the connections that arrive until terminate() says to stop, and waits for
// them to end.
static void __cdecl srv_thread_loop( KVRPCSRV_ST* p )
{
   srv_pool pool;
   WSADATA wsa;
   SOCKET listener;
   WSAEVENT hEvtAccept;
   int nThreads, nStarted, rc;
   ULONGLONG  qwStart;
   if( !p ) { return; }
   p->lListening = FALSE;
   p->nBusy = 0;
   p->nAccepted = 0;
   p->nRejected = 0;
   p->nCalls = 0;
   p->pPool = NULL;
   srv_fail( p, KVRPCSRV_OK, 0 );
   if( !p->conSelf || !p->hEvtStop )
   {
      srv_fail( p, KVRPCSRV_E_ARGUMENT, 0 );
      return;
   }
   if( p->wMaxThreads == 0 ) { p->wMaxThreads = SRV_DEFAULT_THREADS; }
   if( p->wMaxThreads > SRV_MAX_THREADS ) { p->wMaxThreads = SRV_MAX_THREADS; }
   nThreads = (int) p->wMaxThreads;
   rc = WSAStartup( MAKEWORD( 2, 2 ), &wsa );
   if( rc != 0 )
   {
      srv_fail( p, KVRPCSRV_E_IO, rc );
      return;
   }
   listener = srv_listen( p );
   if( listener == INVALID_SOCKET )
   {
      WSACleanup();
      return;
   }
   ZeroMemory( &pool, sizeof( pool ) );
   pool.nCap = nThreads;
   pool.pQueue = (SOCKET*) malloc( sizeof( SOCKET ) * (size_t) nThreads );
   pool.hSem = CreateSemaphore( NULL, 0, nThreads, NULL );
   pool.hEvtIdle = CreateEvent( NULL, FALSE, FALSE, NULL );
   hEvtAccept = WSACreateEvent();
   if( !pool.pQueue || !pool.hSem || !pool.hEvtIdle || ( hEvtAccept == WSA_INVALID_EVENT ) )
   {
      srv_fail( p, KVRPCSRV_E_MEMORY, 0 );
      if( pool.pQueue ) { free( pool.pQueue ); }
      if( pool.hSem ) { CloseHandle( pool.hSem ); }
      if( pool.hEvtIdle ) { CloseHandle( pool.hEvtIdle ); }
      if( hEvtAccept != WSA_INVALID_EVENT ) { WSACloseEvent( hEvtAccept ); }
      closesocket( listener );
      WSACleanup();
      return;
   }
   InitializeCriticalSection( &pool.cs );
   p->pPool = &pool;
   p->lLoop = TRUE;
   // every connection thread, now: none is created later. Each one counts itself in when its loop starts.
   nStarted = srv_conns_start( p );
   qwStart = GetTickCount64();
   for( ;; )
   {
      int nIn;
      EnterCriticalSection( &pool.cs );
      nIn = pool.nThreads;
      LeaveCriticalSection( &pool.cs );
      if( ( nIn >= nStarted ) || ( (  GetTickCount64() - qwStart ) > (ULONGLONG) (SRV_START_WAIT >> 1) ) ) { break; }
      if( WaitForSingleObject( p->hEvtStop, 5 ) == WAIT_OBJECT_0 ) { break; }
   }
   if( nStarted == 0 )
   {
      srv_fail( p, KVRPCSRV_E_THREADS, 0 );
      p->lLoop = FALSE;
   }
   else if( WSAEventSelect( listener, hEvtAccept, FD_ACCEPT ) != 0 )   // this makes the listener non-blocking
   {
      srv_fail( p, KVRPCSRV_E_IO, WSAGetLastError() );
      p->lLoop = FALSE;
   }
   else
   {
      p->lListening = TRUE;
      srv_event_set( p->hEvtReady );                          // start() was waiting for this
   }
   while( p->lLoop )
   {
      WSAEVENT h[ 2 ] = { 0 };
      DWORD dw;
      h[ 0 ] = p->hEvtStop;
      h[ 1 ] = hEvtAccept;
      dw = WSAWaitForMultipleEvents( 2, h, FALSE, WSA_INFINITE, TRUE );
      if( dw == WSA_WAIT_IO_COMPLETION ) { continue; }        // an APC ran: wait again
      if( dw == WSA_WAIT_EVENT_0 + 1 )
      {
         WSANETWORKEVENTS ne;
         WSAEnumNetworkEvents( listener, hEvtAccept, &ne );   // and the event is reset
         srv_accept_all( p, &pool, listener );
         continue;
      }
      if( dw != WSA_WAIT_EVENT_0 ) { srv_fail( p, KVRPCSRV_E_IO, WSAGetLastError() ); }
      break;                                                  // terminate(), or the wait failed
   }
   p->lLoop = FALSE;
   p->lListening = FALSE;
   closesocket( listener );
   WSACloseEvent( hEvtAccept );
   srv_event_set( p->hEvtStop );                              // the connection threads wait on it too
   srv_conns_join( p );
   for( ;; )                                                  // handed over and never taken
   {
      SOCKET s = srv_pool_pop( &pool );
      if( s == INVALID_SOCKET ) { break; }
      closesocket( s );
   }
   p->pPool = NULL;
   DeleteCriticalSection( &pool.cs );
   CloseHandle( pool.hSem );
   CloseHandle( pool.hEvtIdle );
   free( pool.pQueue );
   WSACleanup();
}
// ---------------------------------------------------------------------------------
// One call: the request in hands goes to the multiplexer of the server with the connection object as its
// context, and the reply it returns to the client. FALSE when the connection is to be closed: there was no reply
// (what arrived was not a message) or it could not be written.
static BOOL conn_call( KVRPCSRVCONN_ST* c, KVRPCSRV_ST* p, SOCKET s, ContainerHandle conMux, kvp_buffer* in )
{
   ContainerHandle pcon[ 3 ] = { 0 };
   ContainerHandle conr = _conNew( NULLCONTAINER );
   ULONG nType = 0;
   BOOL bOk = FALSE;
   pcon[ 0 ] = conMux;
   pcon[ 1 ] = _conPutCL( NULLCONTAINER, (LPSTR) in->data, (ULONG) in->size );
   pcon[ 2 ] = c->conSelf;
   c->nCalls++;
   c->nTotalCalls++;
   InterlockedIncrement( &p->nCalls );
   _conCallMethodPa( conr, "Serve", 3, pcon );
   _conType( conr, &nType );
   if( nType & XPP_CHARACTER )
   {
      LPSTR q = 0;
      ULONG cb = 0;
      if( ot4xb_conRLockC( conr, &q, &cb ) == 0 )
      {
         DWORD dwTimeout = p->dwSendTimeout ? p->dwSendTimeout : SRV_DEFAULT_SEND_TIMEOUT;
         bOk = q && srv_send_all( s, q, (size_t) cb, dwTimeout );
         ot4xb_conUnlockC( conr );
      }
   }
   _conReleaseM( pcon[ 1 ], conr, 0 );
   return bOk;
}
// ---------------------------------------------------------------------------------
// Serves the calls of one connection, one after another, until the client closes it, something that is not a
// message arrives, the idle time runs out or the server stops. The socket is closed here.
static void conn_serve( KVRPCSRVCONN_ST* c, KVRPCSRV_ST* p, SOCKET s, ContainerHandle conMux, WSAEVENT hEvt, kvp_buffer* in )
{
   struct sockaddr_storage peer;
   int cbPeer = (int) sizeof( peer );
   size_t nMax = p->dwMaxSize ? (size_t) p->dwMaxSize : (size_t) SRV_DEFAULT_MAX_SIZE;
   DWORD dwIdle = p->dwIdleTimeout ? p->dwIdleTimeout : WSA_INFINITE;
   size_t nNeed = KVP_HEADER_SIZE;
   BOOL bWhole = FALSE;
   BOOL bOpen = TRUE;
   char szPort[ 16 ] = { 0 };
   c->szRemoteAddr[ 0 ] = 0;
   c->wRemotePort = 0;
   ZeroMemory( &peer, sizeof( peer ) );
   szPort[ 0 ] = 0;
   if( ( getpeername( s, (struct sockaddr*) &peer, &cbPeer ) == 0 ) &&
       ( getnameinfo( (struct sockaddr*) &peer, cbPeer, c->szRemoteAddr, (DWORD) sizeof( c->szRemoteAddr ), szPort,
                      (DWORD) sizeof( szPort ), NI_NUMERICHOST | NI_NUMERICSERV ) == 0 ) )
   {
      c->wRemotePort = (WORD) atol( szPort );
   }
   c->hSocket = s;
   c->nCalls = 0;
   c->nConns++;
   InterlockedIncrement( &p->nBusy );
   WSAResetEvent( hEvt );
   if( WSAEventSelect( s, hEvt, FD_READ | FD_CLOSE ) != 0 ) { bOpen = FALSE; }   // non-blocking from here on
   in->size = 0;
   while( bOpen && p->lLoop )
   {
      WSAEVENT h[ 2 ] = { 0 };
      WSANETWORKEVENTS ne;
      DWORD dw;
      BOOL bMore = TRUE;
      while( bOpen && bMore )                                 // what the connection has to give
      {
         size_t nWant = nNeed - in->size;
         uint8_t* pb = kvp_buffer_lock_bytes( in, nWant );
         kvp_message m;
         int nGot;
         if( !pb ) { bOpen = FALSE; break; }
         nGot = recv( s, (char*) pb, (int) ( ( nWant > SRV_IO_CHUNK ) ? SRV_IO_CHUNK : nWant ), 0 );
         if( nGot < 0 )
         {
            if( WSAGetLastError() == WSAEWOULDBLOCK ) { bMore = FALSE; }   // nothing more for now
            else { bOpen = FALSE; }
            break;
         }
         if( nGot == 0 ) { bOpen = FALSE; break; }            // the client closed
         kvp_buffer_unlock_bytes( in, (size_t) nGot );
         if( in->size < nNeed ) { continue; }
         if( !bWhole )
         {
            if( kvp_header( in->data, KVP_HEADER_SIZE, &m ) != KVP_OK ) { bOpen = FALSE; break; }
            if( ( nMax < KVP_HEADER_SIZE ) || ( (size_t) m.size > nMax - KVP_HEADER_SIZE ) ) { bOpen = FALSE; break; }
            if( m.size > 0 )
            {
               nNeed = KVP_HEADER_SIZE + (size_t) m.size;
               bWhole = TRUE;
               continue;
            }
         }
         bOpen = conn_call( c, p, s, conMux, in );            // a whole message: one call
         in->size = 0;
         nNeed = KVP_HEADER_SIZE;
         bWhole = FALSE;
      }
      if( !bOpen ) { break; }
      h[ 0 ] = p->hEvtStop;
      h[ 1 ] = hEvt;
      dw = WSAWaitForMultipleEvents( 2, h, FALSE, dwIdle, TRUE );
      if( dw == WSA_WAIT_IO_COMPLETION ) { continue; }        // an APC ran: read and wait again
      if( dw != WSA_WAIT_EVENT_0 + 1 ) { break; }             // the server stops, the idle time ran out, or it failed
      WSAEnumNetworkEvents( s, hEvt, &ne );                   // and the event is reset
   }
   WSAEventSelect( s, NULL, 0 );
   closesocket( s );
   InterlockedDecrement( &p->nBusy );
   c->hSocket = 0;
   c->szRemoteAddr[ 0 ] = 0;
   c->wRemotePort = 0;
   c->nCalls = 0;
}
// ---------------------------------------------------------------------------------
// The body of a connection thread, called by its execute() with the address of its structure. It lives as long
// as the server: it waits for a connection, serves it until it closes, and waits for the next one.
static void __cdecl conn_thread_loop( KVRPCSRVCONN_ST* c )
{
   KVRPCSRV_ST* p;
   srv_pool* pool;
   ContainerHandle conMux;
   WSAEVENT hEvt;
   kvp_buffer in;
   if( !c || !c->conSelf ) { return; }
   p = c->pSrv;
   pool = p ? (srv_pool*) p->pPool : NULL;
   if( !pool ) { return; }
   conMux = _conNew( NULLCONTAINER );
   _conGetMember( c->conSelf, "oMux", conMux );
   hEvt = WSACreateEvent();
   kvp_buffer_init( &in, malloc, free, 0, 0 );
   EnterCriticalSection( &pool->cs );
   pool->nThreads++;
   LeaveCriticalSection( &pool->cs );
   while( ( hEvt != WSA_INVALID_EVENT ) && _conCheckType( conMux, XPP_OBJECT ) )
   {
      HANDLE h[ 2 ] = { 0 };
      DWORD dw;
      SOCKET s;
      h[ 0 ] = p->hEvtStop;
      h[ 1 ] = pool->hSem;
      EnterCriticalSection( &pool->cs );
      pool->nIdle++;
      LeaveCriticalSection( &pool->cs );
      SetEvent( pool->hEvtIdle );                             // a connection may be waiting for a thread
      do { dw = WaitForMultipleObjectsEx( 2, h, FALSE, INFINITE, TRUE ); } while( dw == WAIT_IO_COMPLETION );
      if( dw != WAIT_OBJECT_0 + 1 ) { break; }                // the server stops, or the wait failed
      s = srv_pool_pop( pool );
      if( s != INVALID_SOCKET ) { conn_serve( c, p, s, conMux, hEvt, &in ); }
   }
   EnterCriticalSection( &pool->cs );
   pool->nThreads--;
   LeaveCriticalSection( &pool->cs );
   kvp_buffer_free( &in );
   if( hEvt != WSA_INVALID_EVENT ) { WSACloseEvent( hEvt ); }
   _conRelease( conMux );
}
// ---------------------------------------------------------------------------------
// mc_srv_error_text( 1 nError ) -> cText
static void mc_srv_error_text( XppParamList pl )
{
   TXppParamList xpp( pl, 1 );
   const char* p = "unknown error";
   switch( xpp[ 1 ]->GetLong() )
   {
      case KVRPCSRV_OK:         { p = "ok"; break; }
      case KVRPCSRV_E_ARGUMENT: { p = "invalid argument"; break; }
      case KVRPCSRV_E_LISTEN:   { p = "cannot listen on the address"; break; }
      case KVRPCSRV_E_IO:       { p = "the sockets of the system failed"; break; }
      case KVRPCSRV_E_MEMORY:   { p = "no memory"; break; }
      case KVRPCSRV_E_THREADS:  { p = "no connection thread could be started"; break; }
   }
   xpp[ 0 ]->PutStr( (LPSTR) p );
}
// ---------------------------------------------------------------------------------
/*{{begin-class}}*/
/*{{class-name_: kvrpcsrvconn_st
            | _slug_: kvrpcsrvconn_st
            | class-function: KVRPCSRVCONN_ST
            | parent: {{ilink: <slug gwst> GWST}}
            | category: serialization/kvpack
            | desc: The structure of a connection thread of a {{ilink: <slug kvrpcsrv> KVRPCSRV}} server,
              which {{ilink: <slug kvrpcsrvconn> KVRPCSRVCONN}} inherits: the connection the thread is serving,
              as member variables. The C code of the server works on the same bytes as a struct.
   | _kw_: kvrpcsrvconn_st, Class
   }}*/
static void create_KVRPCSRVCONN_ST_class( void )
{
   ContainerHandle conco = _conClsObj( "KVRPCSRVCONN_ST" );
   if( conco == NULLCONTAINER )
   {
      TXbClass* pc = new TXbClass;
      pc->ClassName( "KVRPCSRVCONN_ST" );
      pc->GwstParent();
      pc->EXPORTED();
      pc->GwstReadWrite();
      /*{{|:**BEGIN STRUCTURE  KVRPCSRVCONN_ST** }}*/
      /*{{|member_: - MEMBER POINTER pSrv | desc_: The structure of the server the thread belongs to. Internal. }}*/
      pc->Member_Pointer( "pSrv" );
      /*{{|member_: - MEMBER XBASE conSelf | desc_: The object itself, while its thread runs. Internal. }}*/
      pc->Member_Xbase( "conSelf" );
      /*{{|member_: - MEMBER HANDLE hSocket | desc_: The socket of the connection in hand, 0 for none. }}*/
      pc->Member_Handle( "hSocket" );
      /*{{|member_: - MEMBER CHAR[64] szRemoteAddr | desc_: The address of the client of the connection in hand, as text. }}*/
      pc->Member_szStr( "szRemoteAddr", 64 );
      /*{{|member_: - MEMBER WORD wRemotePort | desc_: The port of that client. }}*/
      pc->Member_Word( "wRemotePort" );
      /*{{|member_: - MEMBER WORD wIndex | desc_: The number of the thread among those of its server, from 1. }}*/
      pc->Member_Word( "wIndex" );
      /*{{|member_: - MEMBER UINT32 nCalls | desc_: Calls served on the connection in hand, the one being served included. }}*/
      pc->Member_UINT32( "nCalls" );
      /*{{|member_: - MEMBER UINT32 nConns | desc_: Connections this thread has served. }}*/
      pc->Member_UINT32( "nConns" );
      /*{{|member_: - MEMBER UINT32 nTotalCalls | desc_: Calls this thread has served. }}*/
      pc->Member_UINT32( "nTotalCalls" );
      /*{{|:**END STRUCTURE** }}*/
      pc->GwstAdjustSize( sizeof( KVRPCSRVCONN_ST ) );
      conco = pc->Create();
      delete pc;
   }
   _conRelease( conco );
}
/*{{end-class}}*/
// ---------------------------------------------------------------------------------
/*{{begin-class}}*/
/*{{class-name_: kvrpcsrvconn
            | _slug_: kvrpcsrvconn
            | class-function: KVRPCSRVCONN
            | parent: Thread, {{ilink: <slug kvrpcsrvconn_st> KVRPCSRVCONN_ST}}
            | category: serialization/kvpack
            | desc: A connection thread of a {{ilink: <slug kvrpcsrv> KVRPCSRV}} server. The server creates
              its connection threads when it starts and they live as long as it does: each one waits for a
              connection, serves its calls one after another until it closes, and waits for the next one. The
              object is the context of every call it serves: the oCtx a handler receives in
              On<Command>( oMsg, oCtx ), where it says who is calling.
            | note: A connection is not a client: a program that keeps a pool of connections sends through one
              of them the calls of many users, and those of one user through several. Nothing of the
              application is kept here from one call to the next. A session, when the application needs
              one, travels in the messages.
            | note: The application neither creates nor starts these objects. Their members are those of
              KVRPCSRVCONN_ST; a handler reads them on the thread of its connection, which is this one.
            | example: ```
              METHOD MyHandler:OnLogin( oMsg, oCtx )
                 ? oCtx:szRemoteAddr, oCtx:wRemotePort    // who calls
                 ? oCtx:oServer:nBusy                     // connections being served now
              RETURN oMsg:Encode()
              ```
   | _kw_: kvrpcsrvconn, Class
   }}*/
static void  create_conn_class( XppParamList pl )
{
   ContainerHandle conco = _conClsObj( "KVRPCSRVCONN" );
   if( conco == NULLCONTAINER )
   {
      TXbClass* pc;
      create_KVRPCSRVCONN_ST_class();                         // its structure first
      pc = new TXbClass; pc->ClassName( "KVRPCSRVCONN" );
      pc->Parent( "THREAD" );
      pc->GwstParent( "KVRPCSRVCONN_ST" );
      /*{{|:**BEGIN CLASS  kvrpcsrvconn** }}*/
      pc->EXPORTED();
      /*{{|ivar_: - VAR oServer | desc_: The {{ilink: <slug kvrpcsrv> KVRPCSRV}} server the thread belongs to. }}*/
      pc->Var( "oServer" );
      /*{{|ivar_: - VAR oMux | desc_: The multiplexer of that server, which serves the calls. }}*/
      pc->Var( "oMux" );
      /*{{|method_: - `METHOD Create( oServer, nIndex )`
               | return: Self
               | desc_: Called by the server, on its thread, on each of its connection threads after new(): gives
                 the structure memory of its own, which it keeps until Destroy(), and ties the object to its
                 server. The class has no init of its own: a class created at run time cannot call the one of
                 Thread, so new() runs that one and Create() does the rest. A second call does nothing.
      }}*/
      pc->MethodCB( "create", "{|s,o,i| iif( ValType( s:_m__pt_ ) == 'N' , s , ( s:_gwst_() , s:_zeromemory_() , s:_alloc_() ,"
                              " s:oServer := o , s:oMux := o:oMux , s:pSrv := o:_addressof_() , s:wIndex := i , s ) ) }" );
      /*{{|method_: - `METHOD Destroy()`
               | return: Self
               | desc_: Called by the server when the thread has ended: frees the memory of the structure and lets
                 go of the server. It does nothing while the thread runs.
      }}*/
      pc->MethodCB( "destroy", "{|s| iif( ValType( s:_m__pt_ ) != 'N' .or. s:active , s ,"
                               " ( s:oServer := NIL , s:oMux := NIL , s:pSrv := 0 , s:_free_() , s ) ) }" );
      /*{{|method_: - `METHOD atStart()` | return: Self | desc_: Called by Thread:start(), on the new thread. }}*/
      pc->MethodCB( "atStart", "{|s| s:conSelf := s , s }" );
      /*{{|method_: - `METHOD atEnd()` | return: Self | desc_: Called when the thread ends. }}*/
      pc->MethodCB( "atEnd", "{|s| s:conSelf := NIL , s }" );
      /*{{|method_: - `METHOD execute()` | return: Self | desc_: The body of the thread: serves connections until the server stops. }}*/
      pc->Method_cbbs( "execute", "{|s| nFpCall( %i , s ) , s }", conn_thread_loop );
      /*{{|:**END CLASS** }}*/
      conco = pc->Create();
      delete pc;
      if( conco == NULLCONTAINER )
      {
         _ret( pl );
         return;
      }
   }
   _conReturn( pl, conco );
   _conRelease( conco );
}
/*{{end-class}}*/
// ---------------------------------------------------------------------------------
/*{{begin-class}}*/
/*{{class-name_: kvrpcsrv_st
            | _slug_: kvrpcsrv_st
            | class-function: KVRPCSRV_ST
            | parent: {{ilink: <slug gwst> GWST}}
            | category: serialization/kvpack
            | desc: The structure of a {{ilink: <slug kvrpcsrv> KVRPCSRV}} server, which the class inherits:
              what it is told before it starts and what it says while it runs, as member variables. The C code
              of the server works on the same bytes as a struct.
   | _kw_: kvrpcsrv_st, Class
   }}*/
static void create_KVRPCSRV_ST_class( void )
{
   ContainerHandle conco = _conClsObj( "KVRPCSRV_ST" );
   if( conco == NULLCONTAINER )
   {
      TXbClass* pc = new TXbClass;
      pc->ClassName( "KVRPCSRV_ST" );
      pc->GwstParent();
      pc->EXPORTED();
      pc->GwstReadWrite();
      /*{{|:**BEGIN STRUCTURE  KVRPCSRV_ST** }}*/
      /*{{|member_: - MEMBER CHAR[128] szHost | desc_: The name or address to listen on; empty, the default, for every IPv4 address of the machine. Set it before start(). }}*/
      pc->Member_szStr( "szHost", 128 );
      /*{{|member_: - MEMBER WORD wPort | desc_: The TCP port to listen on; 0, the default, takes any free one. Set it before start(); once the server listens it holds the port taken. }}*/
      pc->Member_Word( "wPort" );
      /*{{|member_: - MEMBER WORD wMaxThreads | desc_: The connection threads, which is the connections served at once: 16 by default, 1024 at most. Set it before start(). }}*/
      pc->Member_Word( "wMaxThreads" );
      /*{{|member_: - MEMBER XBASE conSelf | desc_: The object itself, while its thread runs. Internal. }}*/
      pc->Member_Xbase( "conSelf" );
      /*{{|member_: - MEMBER HANDLE hEvtStop | desc_: The event terminate() signals, from Create() to Destroy(). Internal. }}*/
      pc->Member_Handle( "hEvtStop" );
      /*{{|member_: - MEMBER HANDLE hEvtReady | desc_: The event signaled when the server listens, or has ended, from Create() to Destroy(). Internal. }}*/
      pc->Member_Handle( "hEvtReady" );
      /*{{|member_: - MEMBER BOOL lLoop | desc_: .T. while the loop of the server goes on. }}*/
      pc->Member_Bool( "lLoop" );
      /*{{|member_: - MEMBER BOOL lListening | desc_: .T. while the server listens. }}*/
      pc->Member_Bool( "lListening" );
      /*{{|member_: - MEMBER LONG nError | desc_: The KVRPCSRV_* error of the last start: 0, or a negative error. }}*/
      pc->Member_Long( "nError" );
      /*{{|member_: - MEMBER LONG nSysError | desc_: The code of the system for it (WSAGetLastError()), or 0. }}*/
      pc->Member_Long( "nSysError" );
      /*{{|member_: - MEMBER UINT32 dwMaxSize | desc_: The largest request accepted, in bytes; 0, the default, is 1 MB. A larger one closes its connection. }}*/
      pc->Member_UINT32( "dwMaxSize" );
      /*{{|member_: - MEMBER UINT32 dwSendTimeout | desc_: How long a reply may wait for its client to take it, in ms; 0, the default, is 10000. }}*/
      pc->Member_UINT32( "dwSendTimeout" );
      /*{{|member_: - MEMBER UINT32 dwIdleTimeout | desc_: How long a connection may stay with no call, in ms, before the server closes it; 0, the default, is for ever. }}*/
      pc->Member_UINT32( "dwIdleTimeout" );
      /*{{|member_: - MEMBER LONG nBusy | desc_: Connections being served now. }}*/
      pc->Member_Long( "nBusy" );
      /*{{|member_: - MEMBER LONG nAccepted | desc_: Connections that arrived since the server started. }}*/
      pc->Member_Long( "nAccepted" );
      /*{{|member_: - MEMBER LONG nRejected | desc_: Of those, the ones refused because every connection thread was busy. }}*/
      pc->Member_Long( "nRejected" );
      /*{{|member_: - MEMBER LONG nCalls | desc_: Calls served since the server started. }}*/
      pc->Member_Long( "nCalls" );
      /*{{|member_: - MEMBER POINTER pPool | desc_: What its threads share. Internal. }}*/
      pc->Member_Pointer( "pPool" );
      /*{{|:**END STRUCTURE** }}*/
      pc->GwstAdjustSize( sizeof( KVRPCSRV_ST ) );
      conco = pc->Create();
      delete pc;
   }
   _conRelease( conco );
}
/*{{end-class}}*/
// ---------------------------------------------------------------------------------
/*{{begin-class}}*/
/*{{class-name_: kvrpcsrv
            | _slug_: kvrpcsrv
            | class-function: KVRPCSRV
            | parent: Thread, {{ilink: <slug kvrpcsrv_st> KVRPCSRV_ST}}
            | category: serialization/kvpack
            | desc: Server of kvrpc calls (github.com/pablo-botella/kvrpc): it reads kvpack messages from TCP
              clients and answers each one. The application tells it where to listen, registers its services
              and starts it; the server does the rest. A service is two class objects: the service class
              kvpack generates from its .kvp declaration (`kvpack gen -xb`) and the handler class of the
              application, with a method On<Command>( oMsg, oCtx ) per command that returns the reply.
            | note: The life of a server is `KvRpcSrv():New():Create()`, its settings and services, start(),
              terminate() and, at the end, Destroy(). The class has no init of its own: a class created at run
              time cannot call the one of Thread, so new() runs that one and Create() does the rest. An object
              is of no use before Create(): its members are not there yet.
            | note: The server is a thread: the class inherits from Thread, and start() starts it. It serves
              each connection on a thread of its own, a {{ilink: <slug kvrpcsrvconn> KVRPCSRVCONN}} object, so
              calls on different connections run at once (those of one connection go one after another).
              There are wMaxThreads of those threads, all created when the server starts and none after: a
              connection that arrives when every one of them is busy waits a moment for one to be free (200
              ms) and is refused when none is, with the error reply "server busy: all N connections in use";
              nRejected counts it.
            | note: Each call is served by a new object of the handler class, on the thread of its
              connection: a handler keeps nothing from one call to the next, and what the calls share (class
              variables, statics, files) is the application's to protect. oCtx is the connection object.
              A handler must not block for ever, and must not let an error leave it: wrap its code in
              BEGIN SEQUENCE.
            | note: The object is also a structure, {{ilink: <slug kvrpcsrv_st> KVRPCSRV_ST}}: its settings
              (szHost, wPort, wMaxThreads, dwMaxSize...) and its counters (nBusy, nCalls...) are member
              variables, in memory of the object's own from Create() to Destroy(). Set the settings and
              register the services before start(): once it runs, RegisterService() says .F. The counters
              stay readable after terminate().
            | note: There is no authentication and no encryption in kvrpc: listen on a trusted network.
              terminate() stops the server. An object dropped while it runs goes on running, and one dropped
              with no Destroy() keeps its memory and its two events: Xbase++ runs nothing when an object is
              collected.
            | example: ```
              local oSrv := KvRpcSrv():New():Create()

              oSrv:szHost := "127.0.0.1"
              oSrv:wPort  := 7000
              oSrv:RegisterService( ApiServer() , MyApiHandler()  )
              oSrv:RegisterService( ShopServer(), MyShopHandler() )
              if !oSrv:start()
                 ? oSrv:error_text()
              endif
              ...
              oSrv:terminate()
              oSrv:Destroy()

              CLASS MyApiHandler
              EXPORTED:
                 METHOD OnLogin
              ENDCLASS

              METHOD MyApiHandler:OnLogin( oMsg, oCtx )
                 oMsg:oReply:name := Upper( oMsg:oRequest:user )
              RETURN oMsg:Encode()
              ```
   | _kw_: kvrpcsrv, Class
   }}*/
static void create_server_class( XppParamList pl )
{
   ContainerHandle conco = _conClsObj( "KVRPCSRV" );
   if( conco == NULLCONTAINER )
   {
      TXbClass* pc;
      create_KVRPCSRV_ST_class();                             // its structure first
      pc = new TXbClass; pc->ClassName( "KVRPCSRV" );
      pc->Parent( "THREAD" );
      pc->GwstParent( "KVRPCSRV_ST" );
      /*{{|:**BEGIN CLASS  kvrpcsrv** }}*/
      pc->EXPORTED();
      /*{{|ivar_: - VAR oMux
               | desc_: The {{ilink: <slug kvrpcmux> KVRPCMUX}} multiplexer of the server, where
                 RegisterService() registers. NIL before Create() and after Destroy().
      }}*/
      pc->Var( "oMux" );
      /*{{|ivar_: - VAR aConns
               | desc_: The connection threads, {{ilink: <slug kvrpcsrvconn> KVRPCSRVCONN}} objects, while the
                 server runs; empty otherwise.
      }}*/
      pc->Var( "aConns" );
      /*{{|method_: - `METHOD Create()`
               | return: Self
               | desc_: Makes the object a server, after new(): gives the structure memory of its own, with
                 every member at zero, and creates its multiplexer and its two events. All of it lasts until
                 Destroy(). A second call does nothing; after Destroy() it makes the object a new server, with
                 no service.
      }}*/
      pc->Method_cbbs( "create", "{|s| iif( ValType( s:_m__pt_ ) == 'N' , s , ( s:_gwst_() , s:_zeromemory_() , s:_alloc_() ,"
                       " s:oMux := KVRPCMUX():new() , s:aConns := {} ,"
                       " s:hEvtStop := nFpCall(%i) , s:hEvtReady := nFpCall(%i) , s ) ) }",
                       srv_event_new, srv_event_new );
      /*{{|method_: - `METHOD Destroy()`
               | return: Self
               | desc_: Ends the life of the server: stops it if it runs, as terminate() does, closes its two
                 events and, last, frees the memory of the structure. What the members held stays readable.
                 Called from a handler it only says to stop, because it runs on one of the threads to wait
                 for: call it again from the thread of the application.
      }}*/
      pc->Method_cbbs( "destroy", "{|s| iif( ValType( s:_m__pt_ ) != 'N' , s , ( s:terminate() , iif( s:active , s ,"
                       " ( nFpCall(%i,s:hEvtStop) , nFpCall(%i,s:hEvtReady) , s:hEvtStop := 0 , s:hEvtReady := 0 ,"
                       " s:oMux := NIL , s:aConns := {} , s:_free_() , s ) ) ) ) }",
                       srv_event_close, srv_event_close );
      /*{{|method_: - `METHOD RegisterService( oServiceClass, oHandlerClass, [nServiceId] )`
               | return: lOk
               | desc_: Registers a service in the multiplexer of the server, as RegisterService() of
                 {{ilink: <slug kvrpcmux> KVRPCMUX}}: the class object of the service kvpack generated
                 (`ApiServer()`), the class object of the handler (`MyHandler()`) and, to have the service
                 under another id than the one of its declaration, that id. .F. when an argument is not
                 valid, the id is taken, the server runs, or there is no Create() before it.
      }}*/
      pc->MethodCB( "RegisterService", "{|s,c,h,n| iif( s:oMux == NIL .or. s:active , .F. , s:oMux:RegisterService( c , h , n ) ) }" );
      /*{{|method_: - `METHOD start()`
               | return: lOk
               | desc_: Starts the server and waits until it listens: its thread opens the port, starts the
                 connection threads and takes connections from then on. .T. when it listens (wPort holds
                 the port); .F. when it could not, with the reason in error(), when it was already running,
                 or when the object is not between Create() and Destroy() (after Destroy() error() is -1).
                 This is the start() of Thread: it takes no arguments here.
      }}*/
      pc->Method_cbbs( "start", "{|s| iif( ValType( s:_m__pt_ ) != 'N' ,"
                       " ( iif( ValType( s:_m__pt_ ) == 'C' , s:nError := -1 , NIL ) , .F. ) ,"
                       " iif( s:active , .F. , ( nFpCall(%i,s:hEvtStop) , nFpCall(%i,s:hEvtReady) ,"
                       " s:lLoop := .T. , s:lListening := .F. , s:nError := 0 , s:nSysError := 0 ,"
                       " iif( s:Thread:start() , ( nFpCall(%i,s:hEvtReady,%i) , s:lListening ) , .F. ) ) ) ) }",
                       srv_event_reset, srv_event_reset, srv_event_wait, SRV_START_WAIT );
      /*{{|method_: - `METHOD terminate( [lWait] )`
               | return: Self
               | desc_: Stops the server: it stops listening, lets the handlers running finish and send their
                 replies, closes every connection and ends its threads. It waits until all that is done,
                 unless lWait is .F. or it is called from a handler, which runs on one of the threads to
                 wait for: then it only says to stop. start() starts the server again.
      }}*/
      pc->Method_cbbs( "terminate", "{|s,w| iif( ValType( s:_m__pt_ ) != 'N' , NIL , ( nFpCall(%i,s:hEvtStop) ,"
                       " iif( w == .F. .or. ThreadObject():isDerivedFrom('KVRPCSRVCONN') , NIL , s:synchronize(0) ) ) ) , s }",
                       srv_event_set );
      /*{{|method_: - `METHOD atStart()` | return: Self | desc_: Called by Thread:start(), on the new thread. }}*/
      pc->MethodCB( "atStart", "{|s| s:conSelf := s , s }" );
      /*{{|method_: - `METHOD atEnd()` | return: Self | desc_: Called when the thread ends: a start() still waiting is let go. }}*/
      pc->Method_cbbs( "atEnd", "{|s| s:conSelf := NIL , nFpCall(%i,s:hEvtReady) , s }", srv_event_set );
      /*{{|method_: - `METHOD execute()` | return: Self | desc_: The body of the thread: the loop of the server, until terminate(). }}*/
      pc->Method_cbbs( "execute", "{|s| nFpCall( %i , s ) , s }", srv_thread_loop );
      /*{{|method_: - `METHOD is_open()` | return: lListening | desc_: .T. while the server listens. }}*/
      pc->MethodCB( "is_open", "{|s| s:lListening }" );
      /*{{|method_: - `METHOD port()` | return: nPort | desc_: The port listened on: wPort. }}*/
      pc->MethodCB( "port", "{|s| s:wPort }" );
      /*{{|method_: - `METHOD error()`
               | return: nError
               | desc_: The KVRPCSRV_* error of the last start(): 0, or a negative error.
      }}*/
      pc->MethodCB( "error", "{|s| s:nError }" );
      /*{{|method_: - `METHOD sys_error()`
               | return: nSysError
               | desc_: The code of the system for the last error (WSAGetLastError()), or 0.
      }}*/
      pc->MethodCB( "sys_error", "{|s| s:nSysError }" );
      /*{{|method_: - `METHOD error_text( [nError] )`
               | return: cText
               | desc_: A short English text for nError, or for error() when nError is not given.
      }}*/
      pc->MethodCB( "error_text", "{|s,n| KVRPCSRV():error_str( iif( n == NIL , s:error() , n ) ) }" );
      /*{{|class-method_: - CLASS METHOD error_str( nError )
               | return: cText
               | desc_: A short English text for a KVRPCSRV_* error.
      }}*/
      pc->ClassMethod_cbbs( "error_str", "{|s,n| XbFpCall(%i,n) }", mc_srv_error_text );
      /*{{|:**END CLASS** }}*/
      conco = pc->Create();
      delete pc;
      if( conco == NULLCONTAINER )
      {
         _ret( pl );
         return;
      }
   }
   _conReturn( pl, conco );
   _conRelease( conco );
}
/*{{end-class}}*/
// ---------------------------------------------------------------------------------
END_NAMESPACE()
// -----------------------------------------------------------------------------------------------------------------
_XPP_REG_FUN_( KVRPC )
{
   kvrpc::create_client_class( pl ); // class documented with this static function
}
// -----------------------------------------------------------------------------------------------------------------
_XPP_REG_FUN_( KVRPCMUX )
{
   kvrpc::create_mux_class( pl ); // class documented with this static function
}
// -----------------------------------------------------------------------------------------------------------------
_XPP_REG_FUN_( KVRPCSRVCONN )
{
   kvrpc::create_conn_class( pl ); // class documented with this static function
}
// -----------------------------------------------------------------------------------------------------------------
_XPP_REG_FUN_( KVRPCSRV )
{
   kvrpc::create_server_class( pl ); // class documented with this static function
}
// -----------------------------------------------------------------------------------------------------------------
