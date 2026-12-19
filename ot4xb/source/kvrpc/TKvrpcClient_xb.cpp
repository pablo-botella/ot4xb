//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// TKvrpcClient: the calls of the classes that kvpack generates, over a TKvrpcConnection
// -----------------------------------------------------------------------------------------------------------------
#include <ot4xb_api.h>
#include "kvrpc.h"
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-class}}*/
/*{{class-name_: TKvrpcClient
            | _slug_: tkvrpcclient
            | class-function: TKVRPCCLIENT
            | category: kvrpc
            | desc: A kvrpc client: it makes the calls declared in a .kvp file, with the classes that `kvpack gen -xpp`
              generates from it. It is a {{ilink: <class TKvrpcConnection> TKvrpcConnection}} that knows the address of
              the server, connects when it has to and takes the object of the call.
            | note: An object is for one thread at a time: each thread has its own. It holds memory that must be released
              with ::close().
            | note: When ::call() returns .F., look first at ::res:cError of the call, the error that the service
              replied; when it is NIL the reply did not come, and ::cError and ::lExecuted of the client say why.
            | _kw_: TKvrpcClient, Class
   }}*/
_XPP_REG_FUN_( TKVRPCCLIENT )
{
   ContainerHandle conco = _conClsObj( "TKvrpcClient" );
   // ---------------------------------------------------------------------------------
   if( conco == NULLCONTAINER )
   {
      TXbClass * pc = new TXbClass;
      pc->ClassName( "TKvrpcClient" );
      pc->Parent( "TKvrpcConnection" );
      /*{{|:**BEGIN CLASS  TKvrpcClient FROM TKvrpcConnection** }}*/
      pc->EXPORTED();
      /*{{|method_: - `CLASS METHOD initClass()` | return: Self | desc_: Does nothing. Xbase++ calls it for a class that inherits. }}*/
      pc->ClassMethodCB( "initClass" , "{|s| s}" );
      /*{{|ivar_: - VAR cAddress | type: Character | desc_: The address of the server, "host:port" or "pipe:name". }}*/
      pc->Var( "cAddress" );
      // ---------------------------------------------------------------------------------
      /*{{|method_: - `METHOD new( cAddress , [nTimeout] )` | return: Self | desc_: It does not connect yet. nTimeout, in
                 ::nTimeout, are the milliseconds of a call when ::call() says nothing: 30000 by default, 0 for no
                 limit. }}*/
      pc->MethodCB( "init" , "{|s,a,n| s:TKvrpcConnection:init(), s:cAddress := a, s:nTimeout := iif( n == NIL , 30000 , n ), s}" );
      /*{{|method_: - `METHOD call( oCall , [nMs] )` | return: Logical | desc_: Sends oCall:req and fills oCall:res with the
                 reply, all in nMs milliseconds at most. oCall is an object of the class of a command, like api_login.
                 .T. when the reply came and is not an error. A call is never sent twice. }}*/
      pc->Method_cbbs( "call" , "{|s,o,n,c| o:res:cError := NIL, n := iif( n == NIL , s:nTimeout , n ),"
                                "c := XbFpCall(%i,@s:_m__pt_,s:cAddress,o:req:get_message(),iif( n == 0 , NIL , n ),s:nMaxSize),"
                                "iif( c == NIL , .F. , o:res:set_message(c) == 0 )}" , kvrpc_connection_call );
      /*{{|method_: - `METHOD connect( [cAddress] , [nMs] )` | return: Logical | desc_: Connects now, to ::cAddress or to another
                 one that takes its place. There is no need: ::call() does it. }}*/
      pc->MethodCB( "connect" , "{|s,a,n| iif( a == NIL , NIL , s:cAddress := a ),"
                                "s:TKvrpcConnection:connect( s:cAddress , iif( n == NIL , s:nTimeout , n ) )}" );
      /*{{|method_: - `METHOD ping( [nMs] )` | return: Logical | desc_: Whether the server answers. }}*/
      pc->Method_cbbs( "ping" , "{|s,n| n := iif( n == NIL , s:nTimeout , n ), XbFpCall(%i,@s:_m__pt_,s:cAddress,iif( n == 0 , NIL , n ))}" ,
                       kvrpc_connection_ping );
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
