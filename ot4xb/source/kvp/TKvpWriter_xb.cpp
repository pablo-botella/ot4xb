//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// TKvpWriter as an Xbase++ class. The object only holds the pointer to the C++ one
// -----------------------------------------------------------------------------------------------------------------
#include <ot4xb_api.h>
#include "kvpack.h"
// -----------------------------------------------------------------------------------------------------------------
// The methods, called with XbFpCall. The first parameter is the pointer, 0 when the object was destroyed
// -----------------------------------------------------------------------------------------------------------------
namespace tkvpwriter_ns
{
   static TKvpWriter* self( TXppParamList & xpp ){ return (TKvpWriter*) xpp[1]->GetLong(); }
   // ---------------------------------------------------------------------------------
   // FALSE, with the error in the writer
   static BOOL fail( TKvpWriter* pw , LONG nError ){ pw->fail( nError ); return FALSE; }
   // ---------------------------------------------------------------------------------
   // the 8 bytes of an object (its extended pointer) or of a string. FALSE when there are not 8
   static BOOL get_8_bytes( TXbCPItem* p , LPBYTE dst )
   {
      BOOL ok = FALSE;
      if( p->CheckType( XPP_OBJECT ) )
      {
         LPSTR ps = p->RLockStrEx();
         UINT  cb = p->ExLen();         // 0: the object does not know its size
         ok = ( ps && ( cb == 0 || cb >= 8 ) );
         if( ok ){ _bcopy( dst , (LPBYTE) ps , 8 ); }
         p->UnLockStrEx();
      }
      else if( p->CheckType( XPP_CHARACTER ) )
      {
         ULONG cb = 0;
         LPSTR ps = p->LockStr( &cb );
         ok = ( ps && cb == 8 );
         if( ok ){ _bcopy( dst , (LPBYTE) ps , 8 ); }
         p->UnlockStr();
      }
      return ok;
   }
   // ---------------------------------------------------------------------------------
   static void create( XppParamList pl )        // 1nCommand , 2nService -> pw
   {
      TXppParamList xpp( pl , 2 );
      xpp[0]->PutLong( (LONG) ( new TKvpWriter( xpp[1]->GetWord() , xpp[2]->GetWord() ) ) );
   }
   // ---------------------------------------------------------------------------------
   static void destroy( XppParamList pl )       // 1pw
   {
      TXppParamList xpp( pl , 1 );
      TKvpWriter* pw = self( xpp );
      if( pw ){ delete pw; }
   }
   // ---------------------------------------------------------------------------------
   static void error( XppParamList pl )         // 1pw -> nError
   {
      TXppParamList xpp( pl , 1 );
      TKvpWriter* pw = self( xpp );
      xpp[0]->PutLong( pw ? pw->m_error : KVP_E_ARGUMENT );
   }
   // ---------------------------------------------------------------------------------
   static void get_message( XppParamList pl )   // 1pw -> cMessage, NIL with an error
   {
      TXppParamList xpp( pl , 1 );
      TKvpWriter* pw = self( xpp );
      if( !pw || pw->m_error != KVP_OK ){ return; }
      pw->seal();
      xpp[0]->PutStrLen( (LPSTR) pw->m_pBuffer , pw->m_nLen );
   }
   // ---------------------------------------------------------------------------------
   // from here 1pw , 2key , 3value -> lOk
   // ---------------------------------------------------------------------------------
   static void put_int32( XppParamList pl )
   {
      TXppParamList xpp( pl , 3 );
      TKvpWriter* pw = self( xpp );
      BOOL ok = FALSE;
      if( pw )
      {
         LONG n = xpp[3]->GetLong();
         ok = xpp[3]->CheckType( XPP_NUMERIC ) ? pw->put( xpp[2]->GetWord() , KVP_INT32 , &n , sizeof( n ) )
                                               : fail( pw , KVP_E_TYPE );
      }
      xpp[0]->PutBool( ok );
   }
   // ---------------------------------------------------------------------------------
   static void put_int64( XppParamList pl )     // a number, { low , high }, 8 bytes, or an object with 8 bytes
   {
      TXppParamList xpp( pl , 3 );
      TKvpWriter* pw = self( xpp );
      BOOL ok = FALSE;
      if( pw )
      {
         LONGLONG q = 0;
         if( xpp[3]->CheckType( XPP_NUMERIC | XPP_ARRAY ) ){ q = xpp[3]->GetQWord(); ok = TRUE; }
         else { ok = get_8_bytes( xpp[3] , (LPBYTE) &q ); }
         ok = ok ? pw->put( xpp[2]->GetWord() , KVP_INT64 , &q , sizeof( q ) ) : fail( pw , KVP_E_TYPE );
      }
      xpp[0]->PutBool( ok );
   }
   // ---------------------------------------------------------------------------------
   // a FILETIME64, or its 8 bytes. The format has Unix seconds: the fraction is lost, and a null date is 0
   static void put_ts( XppParamList pl )
   {
      TXppParamList xpp( pl , 3 );
      TKvpWriter* pw = self( xpp );
      BOOL ok = FALSE;
      if( pw )
      {
         LARGE_INTEGER li;
         li.QuadPart = 0;
         if( get_8_bytes( xpp[3] , (LPBYTE) &li ) )
         {
            LONGLONG ut = li.QuadPart ? ft64_GetUnixTime64( (FILETIME*) &li ) : 0;
            ok = pw->put( xpp[2]->GetWord() , KVP_TS , &ut , sizeof( ut ) );
         }
         else { ok = fail( pw , KVP_E_TYPE ); }
      }
      xpp[0]->PutBool( ok );
   }
   // ---------------------------------------------------------------------------------
   static void put_text( XppParamList pl )      // NIL is an empty one
   {
      TXppParamList xpp( pl , 3 );
      TKvpWriter* pw = self( xpp );
      xpp[0]->PutBool( pw ? pw->put_text( xpp[2]->GetWord() , xpp[3]->con() ) : FALSE );
   }
   // ---------------------------------------------------------------------------------
   static void put_text_list( XppParamList pl ) // what is not an array has no elements
   {
      TXppParamList xpp( pl , 3 );
      TKvpWriter* pw = self( xpp );
      xpp[0]->PutBool( pw ? pw->put_text_list( xpp[2]->GetWord() , xpp[3]->con() ) : FALSE );
   }
   // ---------------------------------------------------------------------------------
   static void put_bin( XppParamList pl )       // NIL is an empty one
   {
      TXppParamList xpp( pl , 3 );
      TKvpWriter* pw = self( xpp );
      BOOL ok = FALSE;
      if( pw )
      {
         ULONG cb = 0;
         LPSTR ps = xpp[3]->LockStr( &cb );
         if( xpp[3]->CheckType( XPP_CHARACTER ) ? ( ps != 0 || cb == 0 ) : ( ( xpp[3]->GetType() & ~XPP_UNDEF ) == 0 ) )
         {
            ok = pw->put( xpp[2]->GetWord() , KVP_BIN , ps , cb );
         }
         else { ok = fail( pw , KVP_E_TYPE ); }
      }
      xpp[0]->PutBool( ok );
   }
   // ---------------------------------------------------------------------------------
   static void put_msg( XppParamList pl )       // a message already made. It is checked: its error is ours
   {
      TXppParamList xpp( pl , 3 );
      TKvpWriter* pw = self( xpp );
      BOOL ok = FALSE;
      if( pw )
      {
         ULONG cb = 0;
         LPSTR ps = xpp[3]->LockStr( &cb );
         if( ps )
         {
            TKvpReader r( (LPBYTE) ps , cb );
            ok = ( r.m_error == KVP_OK ) ? pw->put( xpp[2]->GetWord() , KVP_MSG , ps , cb ) : fail( pw , r.m_error );
         }
         else { ok = fail( pw , KVP_E_TYPE ); }
      }
      xpp[0]->PutBool( ok );
   }
   // ---------------------------------------------------------------------------------
   static void put_bool( XppParamList pl )
   {
      TXppParamList xpp( pl , 3 );
      TKvpWriter* pw = self( xpp );
      BOOL ok = FALSE;
      if( pw )
      {
         BYTE b = (BYTE) ( xpp[3]->GetBool() ? 1 : 0 );
         ok = xpp[3]->CheckType( XPP_LOGICAL ) ? pw->put( xpp[2]->GetWord() , KVP_BOOL , &b , sizeof( b ) )
                                               : fail( pw , KVP_E_TYPE );
      }
      xpp[0]->PutBool( ok );
   }
   // ---------------------------------------------------------------------------------
   static void put_float64( XppParamList pl )
   {
      TXppParamList xpp( pl , 3 );
      TKvpWriter* pw = self( xpp );
      BOOL ok = FALSE;
      if( pw )
      {
         double nd = xpp[3]->GetDouble();
         ok = xpp[3]->CheckType( XPP_NUMERIC ) ? pw->put( xpp[2]->GetWord() , KVP_FLOAT64 , &nd , sizeof( nd ) )
                                               : fail( pw , KVP_E_TYPE );
      }
      xpp[0]->PutBool( ok );
   }
   // ---------------------------------------------------------------------------------
   static void put_ds( XppParamList pl )        // a date, "YYYYMMDD", or an empty one of them: 8 spaces
   {
      TXppParamList xpp( pl , 3 );
      TKvpWriter* pw = self( xpp );
      BOOL ok = FALSE;
      if( pw )
      {
         char ds[8];
         _bcopy( (LPBYTE) ds , (LPBYTE) "        " , 8 );
         if( xpp[3]->CheckType( XPP_DATE ) )
         {
            char sz[16];
            ZeroMemory( sz , sizeof( sz ) );
            xpp[3]->GetDateString( sz );
            if( sz[0] > '0' || ( sz[0] == '0' && memcmp( sz , "00000000" , 8 ) ) ){ _bcopy( (LPBYTE) ds , (LPBYTE) sz , 8 ); }
            ok = TRUE;
         }
         else if( xpp[3]->CheckType( XPP_CHARACTER ) )
         {
            ok = ( xpp[3]->con_size() == 0 ) || get_8_bytes( xpp[3] , (LPBYTE) ds );
         }
         ok = ok ? pw->put( xpp[2]->GetWord() , KVP_DS , ds , 8 ) : fail( pw , KVP_E_TYPE );
      }
      xpp[0]->PutBool( ok );
   }
   // ---------------------------------------------------------------------------------
   static void put_null( XppParamList pl )      // 1pw , 2key
   {
      TXppParamList xpp( pl , 2 );
      TKvpWriter* pw = self( xpp );
      xpp[0]->PutBool( pw ? pw->put( xpp[2]->GetWord() , KVP_NULL , 0 , 0 ) : FALSE );
   }
   // ---------------------------------------------------------------------------------
   // 1pw , 2key , 3the pointer of another writer, with the fields of the record; 0 when the value was not an object
   static void put_writer( XppParamList pl )
   {
      TXppParamList xpp( pl , 3 );
      TKvpWriter* pw = self( xpp );
      BOOL ok = FALSE;
      if( pw )
      {
         TKvpWriter* sub = (TKvpWriter*) xpp[3]->GetLong();
         if( !sub ){ ok = fail( pw , KVP_E_TYPE ); }
         else if( sub->m_error != KVP_OK ){ ok = fail( pw , sub->m_error ); }
         else { sub->seal(); ok = pw->put( xpp[2]->GetWord() , KVP_MSG , sub->m_pBuffer , sub->m_nLen ); }
      }
      xpp[0]->PutBool( ok );
   }
}
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-class}}*/
/*{{class-name_: TKvpWriter
            | _slug_: tkvpwriter
            | class-function: TKVPWRITER
            | category: kvpack
            | desc: Writes a kvpack message field by field. The object holds a pointer to a C++ writer, which must be
              released with ::destroy().
            | note: The first error stays in ::nError and from then on nothing is added, so it is enough to check it
              at the end. The put methods return .T. when the field was added.
            | _kw_: TKvpWriter, Class
   }}*/
_XPP_REG_FUN_( TKVPWRITER )
{
   ContainerHandle conco = _conClsObj( "TKvpWriter" );
   // ---------------------------------------------------------------------------------
   if( conco == NULLCONTAINER )
   {
      TXbClass * pc = new TXbClass;
      pc->ClassName( "TKvpWriter" );
      /*{{|:**BEGIN CLASS  TKvpWriter** }}*/
      pc->EXPORTED();
      /*{{|method_: - `CLASS METHOD initClass()` | return: Self | desc_: Does nothing. Xbase++ calls it for a class that inherits. }}*/
      pc->ClassMethodCB( "initClass" , "{|s| s}" );
      pc->Var( "_m__pt_" );             // the C++ object, opaque
      // ---------------------------------------------------------------------------------
      /*{{|method_: - `METHOD new( nCommand , [nService] )` | return: Self | desc_: Starts a message. }}*/
      pc->Method_cbbs( "init" , "{|s,c,v| s:_m__pt_ := XbFpCall(%i,c,v),s}" , ::tkvpwriter_ns::create );
      /*{{|method_: - `METHOD destroy()` | return: NIL | desc_: Releases the C++ writer. It can be called twice. }}*/
      pc->Method_cbbs( "destroy" , "{|s| XbFpCall(%i,s:_m__pt_),s:_m__pt_ := 0,NIL}" , ::tkvpwriter_ns::destroy );
      /*{{|property_: - PROPERTY nError | type: Numeric | desc_: Read-only. The first error, 0 when there is none, -1
                 after ::destroy(). }}*/
      pc->ROProperty_cbbs( "nError" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvpwriter_ns::error );
      /*{{|method_: - `METHOD get_message()` | return: Character/NIL | desc_: The whole message, NIL when there was an
                 error. }}*/
      pc->Method_cbbs( "get_message" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvpwriter_ns::get_message );
      // ---------------------------------------------------------------------------------
      /*{{|method_: - `METHOD put_int32( nKey , nValue )` | return: Logical | desc_: Adds an int32. }}*/
      pc->Method_cbbs( "put_int32" , "{|s,k,v| XbFpCall(%i,s:_m__pt_,k,v)}" , ::tkvpwriter_ns::put_int32 );
      /*{{|method_: - `METHOD put_int64( nKey , xValue )` | return: Logical | desc_: Adds an int64 from a number, an
                 array {nLow, nHigh}, an 8-byte string or an object with 8 bytes such as LARGE_INTEGER. }}*/
      pc->Method_cbbs( "put_int64" , "{|s,k,v| XbFpCall(%i,s:_m__pt_,k,v)}" , ::tkvpwriter_ns::put_int64 );
      /*{{|method_: - `METHOD put_ts( nKey , oFileTime )` | return: Logical | desc_: Adds a ts from a FILETIME64 in UTC,
                 or from its 8 bytes. It travels as Unix seconds; a null date is 0. }}*/
      pc->Method_cbbs( "put_ts" , "{|s,k,v| XbFpCall(%i,s:_m__pt_,k,v)}" , ::tkvpwriter_ns::put_ts );
      /*{{|method_: - `METHOD put_text( nKey , cUtf8 )` | return: Logical | desc_: Adds a text. The bytes are written as
                 they are and must be UTF-8; NIL is an empty one. }}*/
      pc->Method_cbbs( "put_text" , "{|s,k,v| XbFpCall(%i,s:_m__pt_,k,v)}" , ::tkvpwriter_ns::put_text );
      /*{{|method_: - `METHOD put_text_list( nKey , aUtf8 )` | return: Logical | desc_: Adds a text per element. }}*/
      pc->Method_cbbs( "put_text_list" , "{|s,k,v| XbFpCall(%i,s:_m__pt_,k,v)}" , ::tkvpwriter_ns::put_text_list );
      /*{{|method_: - `METHOD put_bin( nKey , cBytes )` | return: Logical | desc_: Adds a bin; NIL is an empty one. }}*/
      pc->Method_cbbs( "put_bin" , "{|s,k,v| XbFpCall(%i,s:_m__pt_,k,v)}" , ::tkvpwriter_ns::put_bin );
      /*{{|method_: - `METHOD put_bool( nKey , lValue )` | return: Logical | desc_: Adds a bool. }}*/
      pc->Method_cbbs( "put_bool" , "{|s,k,v| XbFpCall(%i,s:_m__pt_,k,v)}" , ::tkvpwriter_ns::put_bool );
      /*{{|method_: - `METHOD put_float64( nKey , nValue )` | return: Logical | desc_: Adds a float64. }}*/
      pc->Method_cbbs( "put_float64" , "{|s,k,v| XbFpCall(%i,s:_m__pt_,k,v)}" , ::tkvpwriter_ns::put_float64 );
      /*{{|method_: - `METHOD put_ds( nKey , xDate )` | return: Logical | desc_: Adds a ds from a Date or a YYYYMMDD
                 string. }}*/
      pc->Method_cbbs( "put_ds" , "{|s,k,v| XbFpCall(%i,s:_m__pt_,k,v)}" , ::tkvpwriter_ns::put_ds );
      /*{{|method_: - `METHOD put_null( nKey )` | return: Logical | desc_: Adds a null. }}*/
      pc->Method_cbbs( "put_null" , "{|s,k| XbFpCall(%i,s:_m__pt_,k)}" , ::tkvpwriter_ns::put_null );
      /*{{|method_: - `METHOD put_msg( nKey , cMessage )` | return: Logical | desc_: Adds a message already made, after
                 checking it. }}*/
      pc->Method_cbbs( "put_msg" , "{|s,k,v| XbFpCall(%i,s:_m__pt_,k,v)}" , ::tkvpwriter_ns::put_msg );
      /*{{|method_: - `METHOD put_record( nKey , nRecord , oRecord )` | return: Logical | desc_: Adds a record: a message
                 inside this one, with the fields that oRecord:__kvp_serialize( oWriter ) adds. }}*/
      pc->Method_cbbs( "put_record" ,
                       "{|s,k,r,o,ow,ok|"
                       "iif( ValType(o) == 'O' , ( ow := TKvpWriter():new(r) , o:__kvp_serialize(ow) ) , ),"
                       "ok := XbFpCall(%i,s:_m__pt_,k,iif( ow == NIL , 0 , ow:_m__pt_ )),"
                       "iif( ow == NIL , , ow:destroy() ),"
                       "ok}" , ::tkvpwriter_ns::put_writer );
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
