//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// TKvpResponse: the parent of the response of each command, a class of a PRG that redefines __kvp_serialize and
// __kvp_unserialize to write and read its fields. As it is, it is a response with no fields: the one of a command
// that declares none, and the one of a server for an error of its own
// -----------------------------------------------------------------------------------------------------------------
#include <ot4xb_api.h>
#include "kvpack.h"
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-class}}*/
/*{{class-name_: TKvpResponse
            | _slug_: tkvpresponse
            | class-function: TKVPRESPONSE
            | category: kvpack
            | desc: The parent of the response of a command. A class that inherits from it redefines __kvp_serialize and
              __kvp_unserialize to write and read its fields; as it is, it is a response with no fields.
            | note: A class that inherits from it and has a method init must call the one of TKvpResponse. It should
              declare initClass too, even if it only returns Self.
            | _kw_: TKvpResponse, Class
   }}*/
_XPP_REG_FUN_( TKVPRESPONSE )
{
   ContainerHandle conco = _conClsObj( "TKvpResponse" );
   // ---------------------------------------------------------------------------------
   if( conco == NULLCONTAINER )
   {
      TXbClass * pc = new TXbClass;
      pc->ClassName( "TKvpResponse" );
      /*{{|:**BEGIN CLASS  TKvpResponse** }}*/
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
      /*{{|ivar_: - VAR cError | type: Character/NIL | desc_: The text of the error, in UTF-8, when the call failed; NIL when
                 it did not. }}*/
      pc->Var( "cError" );
      /*{{|property_: - PROPERTY cError_a | type: Character/NIL | desc_: The same text as ::cError, in ANSI. }}*/
      pc->PropertyCB( "cError_a" , "{|s,v| iif( PCount() > 1 ,"
                                   "( s:cError := iif( __vstr(v) == NIL , NIL , _mb2mb(v,0,65001) ) , NIL ) ,"
                                   "iif( s:cError == NIL , NIL , _mb2mb(s:cError,65001,0) ) )}" );
      // ---------------------------------------------------------------------------------
      /*{{|method_: - `METHOD new( nCommand , [nService] )` | return: Self | desc_: nService is 0 by default. }}*/
      pc->MethodCB( "init" , "{|s,c,v| s:n_command := c, s:n_service := iif( v == NIL , 0 , v ), s:nError := 0, s:cError := NIL, s}" );
      /*{{|method_: - `METHOD get_message()` | return: Character/NIL | desc_: The whole message, NIL when there was an error.
                 When ::cError is not NIL it is an error reply, with that text and no fields. }}*/
      pc->MethodCB( "get_message" , "{|s,w,c| w := TKvpWriter():new( s:n_command , s:n_service ),"
                                    "iif( s:cError == NIL , s:__kvp_serialize( w ) , w:put_text( 0 , s:cError ) ),"
                                    "s:nError := w:nError, c := w:get_message(), w:destroy(), c}" );
      /*{{|method_: - `METHOD set_message( cMessage )` | return: Numeric | desc_: Reads the message and returns ::nError.
                 With an error reply it is -11, ::cError has the text and the fields stay as they were. }}*/
      pc->Method_cbbs( "set_message" , "{|s,c,r| r := TKvpReader():new( c ), s:cError := r:c_reply_error,"
                                       "iif( s:cError == NIL , s:__kvp_unserialize( r ) , r:fail( %i ) ),"
                                       "s:nError := r:nError, r:destroy(), s:nError}" , KVP_E_REPLY );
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
