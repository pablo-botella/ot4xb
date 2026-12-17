//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// TKvpRequest: the parent of the request of each command, a class of a PRG that redefines __kvp_serialize and
// __kvp_unserialize to write and read its fields. As it is, it is a request with no fields
// -----------------------------------------------------------------------------------------------------------------
#include <ot4xb_api.h>
#include "kvpack.h"
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-class}}*/
/*{{class-name_: TKvpRequest
            | _slug_: tkvprequest
            | class-function: TKVPREQUEST
            | category: kvpack
            | desc: The parent of the request of a command. A class that inherits from it redefines __kvp_serialize and
              __kvp_unserialize to write and read its fields; as it is, it is a request with no fields.
            | note: A class that inherits from it and has a method init must call the one of TKvpRequest. It should
              declare initClass too, even if it only returns Self.
            | _kw_: TKvpRequest, Class
   }}*/
_XPP_REG_FUN_( TKVPREQUEST )
{
   ContainerHandle conco = _conClsObj( "TKvpRequest" );
   // ---------------------------------------------------------------------------------
   if( conco == NULLCONTAINER )
   {
      TXbClass * pc = new TXbClass;
      pc->ClassName( "TKvpRequest" );
      /*{{|:**BEGIN CLASS  TKvpRequest** }}*/
      pc->EXPORTED();
      /*{{|method_: - `CLASS METHOD initClass()` | return: Self | desc_: Does nothing. Xbase++ calls it for a class that inherits. }}*/
      pc->ClassMethodCB( "initClass" , "{|s| s}" );
      /*{{|ivar_: - VAR n_command | type: Numeric | desc_: The number of the command. }}*/
      pc->Var( "n_command" );
      /*{{|ivar_: - VAR n_service | type: Numeric | desc_: The id of the service, 0 when there is none. }}*/
      pc->Var( "n_service" );
      /*{{|ivar_: - VAR nError | type: Numeric | desc_: The error of the last ::get_message() or ::set_message(), 0 when there
                 was none. }}*/
      pc->Var( "nError" );
      // ---------------------------------------------------------------------------------
      /*{{|method_: - `METHOD new( nCommand , [nService] )` | return: Self | desc_: nService is 0 by default. }}*/
      pc->MethodCB( "init" , "{|s,c,v| s:n_command := c, s:n_service := iif( v == NIL , 0 , v ), s:nError := 0, s}" );
      /*{{|method_: - `METHOD get_message()` | return: Character/NIL | desc_: The whole message, NIL when there was an error. }}*/
      pc->MethodCB( "get_message" , "{|s,w,c| w := TKvpWriter():new( s:n_command , s:n_service ),"
                                    "s:__kvp_serialize( w ), s:nError := w:nError, c := w:get_message(), w:destroy(), c}" );
      /*{{|method_: - `METHOD set_message( cMessage )` | return: Numeric | desc_: Reads the message and returns ::nError. }}*/
      pc->MethodCB( "set_message" , "{|s,c,r| r := TKvpReader():new( c ),"
                                    "s:__kvp_unserialize( r ), s:nError := r:nError, r:destroy(), s:nError}" );
      // ---------------------------------------------------------------------------------
      /*{{|method_: - `METHOD __kvp_serialize( oWriter )` | return: Numeric | desc_: Adds the fields to a TKvpWriter and
                 returns its error. To be redefined: here it adds none. }}*/
      pc->MethodCB( "__kvp_serialize" , "{|s,w| w:nError}" );
      /*{{|method_: - `METHOD __kvp_unserialize( oReader )` | return: Numeric | desc_: Reads the fields from a TKvpReader and
                 returns its error. To be redefined: here it reads none. }}*/
      pc->MethodCB( "__kvp_unserialize" , "{|s,r| r:nError}" );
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
