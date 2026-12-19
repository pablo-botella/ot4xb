//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// TKvrpcListener as an Xbase++ class. The object only holds the pointer to the C++ one
// -----------------------------------------------------------------------------------------------------------------
#include <ot4xb_api.h>
#include "kvrpc.h"
// -----------------------------------------------------------------------------------------------------------------
// The methods, called with XbFpCall. The first parameter is the pointer, 0 when it is not open
// -----------------------------------------------------------------------------------------------------------------
namespace tkvrpclistener_ns
{
   static TKvrpcListener* self( TXppParamList & xpp ){ return (TKvrpcListener*) xpp[1]->GetLong(); }
   // ---------------------------------------------------------------------------------
   static void open( XppParamList pl )          // 1@pointer , 2cAddress , 3@nSysError -> lOk
   {
      TXppParamList   xpp( pl , 3 );
      TKvrpcListener* p = self( xpp );
      BOOL ok = FALSE;
      if( p ){ xpp[3]->PutLong( ERROR_ALREADY_EXISTS ); }
      else
      {
         p  = new TKvrpcListener;
         ok = p->open( xpp[2]->LockStr() );
         xpp[3]->PutLong( (LONG) p->m_sys_error );
         if( ok ){ xpp[1]->PutLong( (LONG) p ); }
         else { delete p; }
      }
      xpp[0]->PutBool( ok );
   }
   // ---------------------------------------------------------------------------------
   static void accept( XppParamList pl )        // 1pointer , 2nMs -> pointer to the connection, 0 when nobody came
   {
      TXppParamList   xpp( pl , 2 );
      TKvrpcListener* p  = self( xpp );
      int             ms = xpp[2]->CheckType( XPP_NUMERIC ) ? xpp[2]->GetLong() : KVRPC_NO_LIMIT;
      xpp[0]->PutLong( p ? (LONG) p->accept( ms < 0 ? 0 : ms ) : 0 );
   }
   // ---------------------------------------------------------------------------------
   static void close( XppParamList pl )         // 1pointer
   {
      TXppParamList   xpp( pl , 1 );
      TKvrpcListener* p = self( xpp );
      if( p ){ delete p; }
   }
   // ---------------------------------------------------------------------------------
   static void address( XppParamList pl )       // 1pointer -> cAddress , NIL when it is not open
   {
      TXppParamList   xpp( pl , 1 );
      TKvrpcListener* p = self( xpp );
      if( p ){ xpp[0]->PutStr( p->m_szAddress ); }
   }
}
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-class}}*/
/*{{class-name_: TKvrpcListener
            | _slug_: tkvrpclistener
            | class-function: TKVRPCLISTENER
            | category: kvrpc
            | desc: Waits for the clients of a kvrpc server, at a TCP socket or at a named pipe. It has no loop and
              makes no thread: the program calls ::accept() from as many threads as it wants, over the same object.
            | note: The address chooses the transport. "127.0.0.1:7000" is a socket; port 0 takes a free one, and
              ":7000" listens on every IPv4 address of the computer. "pipe:name" is a named pipe, for clients of the
              same computer, of any user: as with a socket on 127.0.0.1, who may call is for the program to decide.
            | note: When every thread is at work a client waits for its turn to connect.
            | _kw_: TKvrpcListener, Class
   }}*/
_XPP_REG_FUN_( TKVRPCLISTENER )
{
   ContainerHandle conco = _conClsObj( "TKvrpcListener" );
   // ---------------------------------------------------------------------------------
   if( conco == NULLCONTAINER )
   {
      TXbClass * pc = new TXbClass;
      pc->ClassName( "TKvrpcListener" );
      /*{{|:**BEGIN CLASS  TKvrpcListener** }}*/
      pc->EXPORTED();
      /*{{|method_: - `CLASS METHOD initClass()` | return: Self | desc_: Does nothing. Xbase++ calls it for a class that inherits. }}*/
      pc->ClassMethodCB( "initClass" , "{|s| s}" );
      pc->Var( "_m__pt_" );             // the C++ object, opaque
      /*{{|ivar_: - VAR nSysError | type: Numeric | desc_: The error of Windows when ::open() failed, 0 when it did not. }}*/
      pc->Var( "nSysError" );
      // ---------------------------------------------------------------------------------
      /*{{|method_: - `METHOD new()` | return: Self | desc_: It does not listen yet. }}*/
      pc->MethodCB( "init" , "{|s| s:_m__pt_ := 0, s:nSysError := 0, s}" );
      /*{{|method_: - `METHOD open( cAddress )` | return: Logical | desc_: Starts listening. .F. when the address is wrong
                 or somebody has it. }}*/
      pc->Method_cbbs( "open" , "{|s,a| XbFpCall(%i,@s:_m__pt_,a,@s:nSysError)}" , ::tkvrpclistener_ns::open );
      /*{{|method_: - `METHOD accept( [nMs] )` | return: Object/NIL | desc_: Waits for a client up to nMs milliseconds, or
                 with no limit without nMs. Returns its TKvrpcConnection, to be released with its ::close(), or NIL when
                 nobody came. }}*/
      pc->Method_cbbs( "accept" , "{|s,n,p| p := XbFpCall(%i,s:_m__pt_,n), iif( p == 0 , NIL , TKvrpcConnection():new(p) )}" ,
                       ::tkvrpclistener_ns::accept );
      /*{{|method_: - `METHOD close()` | return: NIL | desc_: Stops listening and releases the memory. A client that was
                 still waiting is told that the server is closing. No thread can be in ::accept(): wait for them first. The connections already open go on. It can be called twice. }}*/
      pc->Method_cbbs( "close" , "{|s,p| p := s:_m__pt_, s:_m__pt_ := 0, XbFpCall(%i,p), NIL}" , ::tkvrpclistener_ns::close );
      /*{{|property_: - PROPERTY cAddress | type: Character/NIL | desc_: Read-only. The address, with the real port when it
                 was 0. NIL when it is not open. }}*/
      pc->ROProperty_cbbs( "cAddress" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvrpclistener_ns::address );
      /*{{|property_: - PROPERTY lOpen | type: Logical | desc_: Read-only. Whether it is listening. }}*/
      pc->ROPropertyCB( "lOpen" , "{|s| s:_m__pt_ != 0}" );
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
