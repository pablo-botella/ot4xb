//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// Plain C entry points to write Xbase++ classes in assembler over the one of ot4xb. TXbClass is a C++ class: its
// methods have decorated names and take this in ecx. These functions have plain names and are cdecl.
//
// What ot4xb already exports in plain C (ot4xb_c_exported.h) is not repeated here: _xgrab, _xfree, _conClsObj,
// _conNewObj, _conGetQWord, _conPutQWord, _conSetNLMember, dwCrc32, ft64_SetUnixTime64, ft64_GetUnixTime64,
// ot4xb_conRLockC, ot4xb_conUnlockC ... The sockets are in socket_tool.cpp and the named pipes in pipe_tool.cpp.
//
// A method is a code block that calls a native function: see __ot4xb_class_method_cbbs().
// -----------------------------------------------------------------------------------------------------------------
#include <ot4xb_api.h>
// -----------------------------------------------------------------------------------------------------------------
BEGIN_EXTERN_C
// -----------------------------------------------------------------------------------------------------------------
// Building a class: __ot4xb_class_new(), the parents, the members and __ot4xb_class_create(), which returns the
// class object and destroys the builder. The function of a class looks for it first with _conClsObj().
// -----------------------------------------------------------------------------------------------------------------
OT4XB_API TXbClass* __cdecl __ot4xb_class_new( LPSTR name )       // the scope starts as EXPORTED
{
   TXbClass* pc = new TXbClass;
   pc->ClassName( name );
   pc->EXPORTED();
   return pc;
}
OT4XB_API ContainerHandle __cdecl __ot4xb_class_create( TXbClass* pc )   // NULLCONTAINER when it fails
{
   ContainerHandle conco = pc->Create();
   delete pc;
   return conco;
}
OT4XB_API void __cdecl __ot4xb_class_parent( TXbClass* pc, LPSTR name ){ pc->Parent( name ); }
OT4XB_API void __cdecl __ot4xb_class_exported( TXbClass* pc ){ pc->EXPORTED(); }
OT4XB_API void __cdecl __ot4xb_class_protected( TXbClass* pc ){ pc->PROTECTED(); }
OT4XB_API void __cdecl __ot4xb_class_hidden( TXbClass* pc ){ pc->HIDDEN(); }
OT4XB_API void __cdecl __ot4xb_class_var( TXbClass* pc, LPSTR name ){ pc->Var( name ); }
OT4XB_API void __cdecl __ot4xb_class_class_var( TXbClass* pc, LPSTR name ){ pc->ClassVar( name ); }
// A member is a code block as text, which gets Self first. In the _cbbs ones the text is a wsprintf() format of up
// to 1023 characters once filled in. With %i and the address of a function the block calls it:
//    "{|s,n| nFpCall(%i,n,s:val) }"      a C function, stdcall or cdecl
//    "{|s,v| XbFpCall(%i,v,@s:val) }"    a function that takes a XppParamList, for the ones that need containers
// nFpCall() takes a NIL before a number or a string as the mark of a 64 bit value: an optional parameter needs a
// default value in the block.
OT4XB_API void __cdecl __ot4xb_class_method_cb( TXbClass* pc, LPSTR name, LPSTR block ){ pc->MethodCB( name, block ); }
OT4XB_API void __cdecl __ot4xb_class_class_method_cb( TXbClass* pc, LPSTR name, LPSTR block ){ pc->ClassMethodCB( name, block ); }
OT4XB_API void __cdecl __ot4xb_class_property_cb( TXbClass* pc, LPSTR name, LPSTR block ){ pc->PropertyCB( name, block ); }
OT4XB_API void __cdecl __ot4xb_class_ro_property_cb( TXbClass* pc, LPSTR name, LPSTR block ){ pc->ROPropertyCB( name, block ); }
OT4XB_API void __cdecl __ot4xb_class_method_cbbs( TXbClass* pc, LPSTR name, LPSTR block, ... )
{
   va_list v;
   va_start( v, block );
   wvsprintfA( pc->m_szPrintfBuffer, block, v );
   va_end( v );
   pc->MethodCB( name, pc->m_szPrintfBuffer );
}
OT4XB_API void __cdecl __ot4xb_class_class_method_cbbs( TXbClass* pc, LPSTR name, LPSTR block, ... )
{
   va_list v;
   va_start( v, block );
   wvsprintfA( pc->m_szPrintfBuffer, block, v );
   va_end( v );
   pc->ClassMethodCB( name, pc->m_szPrintfBuffer );
}
OT4XB_API void __cdecl __ot4xb_class_property_cbbs( TXbClass* pc, LPSTR name, LPSTR block, ... )
{
   va_list v;
   va_start( v, block );
   wvsprintfA( pc->m_szPrintfBuffer, block, v );
   va_end( v );
   pc->PropertyCB( name, pc->m_szPrintfBuffer );
}
OT4XB_API void __cdecl __ot4xb_class_ro_property_cbbs( TXbClass* pc, LPSTR name, LPSTR block, ... )
{
   va_list v;
   va_start( v, block );
   wvsprintfA( pc->m_szPrintfBuffer, block, v );
   va_end( v );
   pc->ROPropertyCB( name, pc->m_szPrintfBuffer );
}
// -----------------------------------------------------------------------------------------------------------------
// The bytes of a structure object (LARGE_INTEGER, FILETIME64 and any other GWST one) while it is locked; pcb, when
// it is not NULL, receives the size
// -----------------------------------------------------------------------------------------------------------------
OT4XB_API void* __cdecl __ot4xb_obj_lock( ContainerHandle con, ULONG* pcb )
{
   ULONG cb = 0;
   void* p = (void*) _conMCallLong( con, "_lock_", &cb );
   if( pcb ){ pcb[0] = cb; }
   return p;
}
OT4XB_API void __cdecl __ot4xb_obj_unlock( ContainerHandle con ){ _conMCallLong( con, "_unlock_" ); }
// -----------------------------------------------------------------------------------------------------------------
// Containers. The ones that put a value create the container when con is NULLCONTAINER, and return it
// -----------------------------------------------------------------------------------------------------------------
OT4XB_API ContainerHandle __cdecl __ot4xb_con_new( ContainerHandle con ){ return _conNew( con ); }                      // a copy, or NIL
OT4XB_API void            __cdecl __ot4xb_con_release( ContainerHandle con ){ _conRelease( con ); }
OT4XB_API ULONG           __cdecl __ot4xb_con_type( ContainerHandle con ){ ULONG n = 0; _conType( con, &n ); return n; }
OT4XB_API ContainerHandle __cdecl __ot4xb_con_put( ContainerHandle con, ContainerHandle value ){ return _conPut( con, value ); }
OT4XB_API ContainerHandle __cdecl __ot4xb_con_put_bool( ContainerHandle con, BOOL value ){ return _conPutL( con, value ); }
OT4XB_API ContainerHandle __cdecl __ot4xb_con_put_long( ContainerHandle con, LONG value ){ return _conPutNL( con, value ); }
OT4XB_API ContainerHandle __cdecl __ot4xb_con_put_double( ContainerHandle con, double value ){ return _conPutND( con, value ); }
OT4XB_API ContainerHandle __cdecl __ot4xb_con_put_strl( ContainerHandle con, LPSTR p, ULONG cb ){ return _conPutCL( con, p, cb ); }
OT4XB_API ContainerHandle __cdecl __ot4xb_con_put_ds( ContainerHandle con, LPSTR yyyymmdd ){ return _conPutDS( con, yyyymmdd ); }
OT4XB_API BOOL            __cdecl __ot4xb_con_get_bool( ContainerHandle con ){ BOOL b = FALSE; _conGetL( con, &b ); return b; }
OT4XB_API LONG            __cdecl __ot4xb_con_get_long( ContainerHandle con ){ LONG n = 0; _conGetNL( con, &n ); return n; }
OT4XB_API double          __cdecl __ot4xb_con_get_double( ContainerHandle con ){ double n = 0; _conGetND( con, &n ); return n; }
OT4XB_API void            __cdecl __ot4xb_con_get_ds( ContainerHandle con, LPSTR sz9 ){ sz9[0] = 0; _conGetDS( con, sz9 ); }  // 9 bytes
// arrays of one dimension, n from 1; the length is _conGetArrayLen()
OT4XB_API ContainerHandle __cdecl __ot4xb_array_new( ULONG nItems ){ return _conNewArray( 1, nItems ); }
OT4XB_API ContainerHandle __cdecl __ot4xb_array_get( ContainerHandle cona, ULONG n )                                    // to release
{
   ContainerHandle con = _conNew( NULLCONTAINER );
   _conArrayGet( cona, con, n, 0 );
   return con;
}
OT4XB_API void __cdecl __ot4xb_array_put( ContainerHandle cona, ULONG n, ContainerHandle con ){ _conArrayPut( cona, con, n, 0 ); }
// -----------------------------------------------------------------------------------------------------------------
// Objects and calls. What they return is to be released. pa is an array of np containers, which stay the caller's
// -----------------------------------------------------------------------------------------------------------------
OT4XB_API ContainerHandle __cdecl __ot4xb_obj_get( ContainerHandle cono, LPSTR name )
{
   ContainerHandle con = _conNew( NULLCONTAINER );
   _conGetMember( cono, name, con );
   return con;
}
OT4XB_API void __cdecl __ot4xb_obj_set( ContainerHandle cono, LPSTR name, ContainerHandle con ){ _conSetMember( cono, name, con ); }
OT4XB_API ContainerHandle __cdecl __ot4xb_call_method( LPSTR name, ULONG np, ContainerHandle* pa )                      // pa[0] is the object
{
   ContainerHandle con = _conNew( NULLCONTAINER );
   _conCallMethodPa( con, name, np, pa );
   return con;
}
OT4XB_API ContainerHandle __cdecl __ot4xb_call_function( LPSTR name, ULONG np, ContainerHandle* pa )
{
   ContainerHandle con = _conNew( NULLCONTAINER );
   _conCallPa( con, name, np, pa );
   return con;
}
OT4XB_API ContainerHandle __cdecl __ot4xb_call_block( ContainerHandle conb, ULONG np, ContainerHandle* pa )
{
   ContainerHandle con = _conNew( NULLCONTAINER );
   _conEvalBa( con, conb, np, pa );
   return con;
}
// the return value of an Xbase++ function, the one that gives a class for instance
OT4XB_API void __cdecl __ot4xb_return( XppParamList pl, ContainerHandle con ){ _conReturn( pl, con ); }
// -----------------------------------------------------------------------------------------------------------------
END_EXTERN_C
// -----------------------------------------------------------------------------------------------------------------
