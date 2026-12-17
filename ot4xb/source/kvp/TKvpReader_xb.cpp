//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// TKvpReader as an Xbase++ class. The object holds the pointer to the C++ one, its copy of the message and the error
// -----------------------------------------------------------------------------------------------------------------
#include <ot4xb_api.h>
#include "kvpack.h"
// -----------------------------------------------------------------------------------------------------------------
// The methods, called with XbFpCall
// -----------------------------------------------------------------------------------------------------------------
namespace tkvpreader_ns
{
   static TKvpReader* self( TXppParamList & xpp ){ return (TKvpReader*) xpp[1]->GetLong(); }
   // ---------------------------------------------------------------------------------
   // the first error stays
   static void fail( TXbCPItem* p , LONG nError ){ if( p->GetLong() == KVP_OK ){ p->PutLong( nError ); } }
   // ---------------------------------------------------------------------------------
   static void create( XppParamList pl )        // 1cMessage , 2@buffer , 3@nError -> pr
   {
      TXppParamList xpp( pl , 3 );
      ULONG       cb = 0;
      LPSTR       ps = xpp[1]->LockStr( &cb );
      LPBYTE      p  = 0;
      TKvpReader* pr = 0;
      if( ps )
      {
         p = (LPBYTE) _xgrab( cb + 8 );
         if( cb ){ _bcopy( p , (LPBYTE) ps , cb ); }
      }
      pr = new TKvpReader( p , cb );
      xpp[2]->PutLong( (LONG) p );
      xpp[3]->PutLong( pr->m_error );
      xpp[0]->PutLong( (LONG) pr );
   }
   // ---------------------------------------------------------------------------------
   static void destroy( XppParamList pl )       // 1pr , 2buffer
   {
      TXppParamList xpp( pl , 2 );
      TKvpReader* pr = self( xpp );
      void*       p  = (void*) xpp[2]->GetLong();
      if( pr ){ delete pr; }
      if( p ){ _xfree( p ); }
   }
   // ---------------------------------------------------------------------------------
   static void command( XppParamList pl )       // 1pr -> nCommand , NIL with an error
   {
      TXppParamList xpp( pl , 1 );
      TKvpReader* pr = self( xpp );
      if( pr && pr->header() ){ xpp[0]->PutLong( pr->header()->wcommand ); }
   }
   // ---------------------------------------------------------------------------------
   static void service( XppParamList pl )       // 1pr -> nService , NIL with an error
   {
      TXppParamList xpp( pl , 1 );
      TKvpReader* pr = self( xpp );
      if( pr && pr->header() ){ xpp[0]->PutLong( pr->header()->wservice ); }
   }
   // ---------------------------------------------------------------------------------
   static void is_null( XppParamList pl )       // 1pr , 2key -> lNull
   {
      TXppParamList xpp( pl , 2 );
      TKvpReader* pr = self( xpp );
      xpp[0]->PutBool( pr && pr->field( xpp[2]->GetWord() , KVP_NULL ) != 0 );
   }
   // ---------------------------------------------------------------------------------
   static void reply_error( XppParamList pl )   // 1pr -> cError, the text with the key 0; NIL when there is none
   {
      TXppParamList xpp( pl , 1 );
      TKvpReader* pr = self( xpp );
      KVP_ITEM*   pi = pr ? pr->field( 0 , KVP_TEXT ) : 0;
      if( pi ){ xpp[0]->PutStrLen( (LPSTR) pi->data() , pi->size ); }
   }
   // ---------------------------------------------------------------------------------
   // from here 1pr , 2key , 3lOptional , 4@nError -> the value
   // When the field did not come: NIL if it is optional, and if not, an error and the empty value of its type
   // ---------------------------------------------------------------------------------
   static KVP_ITEM* field( TXppParamList & xpp , WORD type )
   {
      TKvpReader* pr = self( xpp );
      KVP_ITEM*   pi = 0;
      if( !pr ){ fail( xpp[4] , KVP_E_ARGUMENT ); return 0; }
      pi = pr->field( xpp[2]->GetWord() , type );
      if( !pi && !xpp[3]->GetBool() ){ fail( xpp[4] , KVP_E_MISSING ); }
      return pi;
   }
   // ---------------------------------------------------------------------------------
   static void get_int32( XppParamList pl )
   {
      TXppParamList xpp( pl , 4 );
      KVP_ITEM* pi = field( xpp , KVP_INT32 );
      if( pi ){ xpp[0]->PutLong( *( (LONG*) pi->data() ) ); }
      else if( !xpp[3]->GetBool() ){ xpp[0]->PutLong( 0 ); }
   }
   // ---------------------------------------------------------------------------------
   static void get_int64( XppParamList pl )     // 8 bytes
   {
      TXppParamList xpp( pl , 4 );
      KVP_ITEM* pi = field( xpp , KVP_INT64 );
      if( pi ){ xpp[0]->PutQWord( *( (LONGLONG*) pi->data() ) ); }
      else if( !xpp[3]->GetBool() ){ xpp[0]->PutQWord( 0 ); }
   }
   // ---------------------------------------------------------------------------------
   static void get_ts( XppParamList pl )        // the 8 bytes of a FILETIME. The format has Unix seconds, 0 is a null date
   {
      TXppParamList xpp( pl , 4 );
      KVP_ITEM* pi = field( xpp , KVP_TS );
      LONGLONG  q  = 0;
      if( !pi && xpp[3]->GetBool() ){ return; }
      if( pi ){ q = *( (LONGLONG*) pi->data() ); }
      if( q < -11644473600LL || q > 910692730085LL ){ fail( xpp[4] , KVP_E_FORMAT ); q = 0; }   // not in a FILETIME
      if( q ){ ft64_SetUnixTime64( (FILETIME*) &q , q ); }
      xpp[0]->PutQWord( q );
   }
   // ---------------------------------------------------------------------------------
   static void get_bytes( XppParamList pl , WORD type )
   {
      TXppParamList xpp( pl , 4 );
      KVP_ITEM* pi = field( xpp , type );
      if( pi ){ xpp[0]->PutStrLen( (LPSTR) pi->data() , pi->size ); }
      else if( !xpp[3]->GetBool() ){ xpp[0]->PutStr( "" ); }
   }
   static void get_text( XppParamList pl ){ get_bytes( pl , KVP_TEXT ); }
   static void get_bin( XppParamList pl ){ get_bytes( pl , KVP_BIN ); }
   static void get_msg( XppParamList pl ){ get_bytes( pl , KVP_MSG ); }
   // ---------------------------------------------------------------------------------
   static void get_bool( XppParamList pl )
   {
      TXppParamList xpp( pl , 4 );
      KVP_ITEM* pi = field( xpp , KVP_BOOL );
      if( pi ){ xpp[0]->PutBool( pi->data()[0] != 0 ); }
      else if( !xpp[3]->GetBool() ){ xpp[0]->PutBool( FALSE ); }
   }
   // ---------------------------------------------------------------------------------
   static void get_float64( XppParamList pl )
   {
      TXppParamList xpp( pl , 4 );
      KVP_ITEM* pi = field( xpp , KVP_FLOAT64 );
      if( pi ){ xpp[0]->PutDouble( *( (double*) pi->data() ) ); }
      else if( !xpp[3]->GetBool() ){ xpp[0]->PutDouble( 0 ); }
   }
   // ---------------------------------------------------------------------------------
   static void get_ds( XppParamList pl )        // a date. What is not a real day is the empty one
   {
      TXppParamList xpp( pl , 4 );
      KVP_ITEM* pi = field( xpp , KVP_DS );
      char      ds[16];
      if( !pi && xpp[3]->GetBool() ){ return; }
      ZeroMemory( ds , sizeof( ds ) );
      _bcopy( (LPBYTE) ds , (LPBYTE) "        " , 8 );
      if( pi )
      {
         LPBYTE     p = pi->data();
         SYSTEMTIME st;
         FILETIME   ft;
         int        n = 0;
         ZeroMemory( &st , sizeof( st ) );
         while( n < 8 && p[n] >= '0' && p[n] <= '9' ){ n++; }
         if( n == 8 )
         {
            st.wYear  = (WORD) ( ( p[0] - '0' ) * 1000 + ( p[1] - '0' ) * 100 + ( p[2] - '0' ) * 10 + ( p[3] - '0' ) );
            st.wMonth = (WORD) ( ( p[4] - '0' ) * 10 + ( p[5] - '0' ) );
            st.wDay   = (WORD) ( ( p[6] - '0' ) * 10 + ( p[7] - '0' ) );
            // the calendar repeats every 400 years: the years before 1601 are checked too
            if( st.wYear > 0 )
            {
               st.wYear = (WORD) ( 2000 + ( st.wYear % 400 ) );
               if( SystemTimeToFileTime( &st , &ft ) ){ _bcopy( (LPBYTE) ds , p , 8 ); }
            }
         }
      }
      xpp[0]->PutDateString( ds );
   }
   // ---------------------------------------------------------------------------------
   // from here 1pr , 2key -> an array, empty when none came
   // ---------------------------------------------------------------------------------
   static void get_text_list( XppParamList pl )
   {
      TXppParamList xpp( pl , 2 );
      TKvpReader*     pr   = self( xpp );
      ContainerHandle cona = pr ? pr->get_text_list( xpp[2]->GetWord() ) : _conNewArray( 1 , 0 );
      xpp[0]->Put( cona );
      _conRelease( cona );
   }
   // ---------------------------------------------------------------------------------
   static void get_int32_list( XppParamList pl )
   {
      TXppParamList xpp( pl , 2 );
      TKvpReader* pr  = self( xpp );
      KVP_ITEM*   pi  = 0;
      WORD        key = xpp[2]->GetWord();
      DWORD       n   = 0;
      DWORD*      pdw = 0;
      while( pr && ( pi = pr->find( key , KVP_INT32 , pi ) ) != 0 ){ n++; }
      pdw = (DWORD*) _xgrab( ( n + 1 ) * sizeof( DWORD ) );
      n   = 0;
      while( pr && ( pi = pr->find( key , KVP_INT32 , pi ) ) != 0 ){ pdw[ n++ ] = *( (DWORD*) pi->data() ); }
      xpp[0]->PutDwArray( pdw , n );
      _xfree( pdw );
   }
   // ---------------------------------------------------------------------------------
   // The reader of a message inside this one, as a pointer to be given to TKvpReader():new(). It must be destroyed
   // before this one
   // ---------------------------------------------------------------------------------
   static void open_record( XppParamList pl )   // 1pr , 2key , 3lOptional , 4@nError -> pointer, 0 when it did not come
   {
      TXppParamList xpp( pl , 4 );
      KVP_ITEM* pi = field( xpp , KVP_MSG );
      xpp[0]->PutLong( pi ? (LONG) ( new TKvpReader( pi ) ) : 0 );
   }
   // ---------------------------------------------------------------------------------
   static void get_record_list( XppParamList pl ) // 1Self , 2pr , 3key , 4bNew -> array of objects
   {
      TXppParamList   xpp( pl , 4 );
      TKvpReader*     pr   = (TKvpReader*) xpp[2]->GetLong();
      WORD            key  = xpp[3]->GetWord();
      KVP_ITEM*       pi   = 0;
      ULONG           n    = 0;
      ContainerHandle cona = NULLCONTAINER;
      while( pr && ( pi = pr->find( key , KVP_MSG , pi ) ) != 0 ){ n++; }
      cona = _conNewArray( 1 , n );
      n    = 0;
      while( pr && ( pi = pr->find( key , KVP_MSG , pi ) ) != 0 )
      {
         ContainerHandle cono = _conEvalCon( xpp[4]->con() );
         ContainerHandle conp = _conPutNL( NULLCONTAINER , (LONG) ( new TKvpReader( pi ) ) );
         ContainerHandle conr = _conMCallConNR( "_read_record_" , xpp[1]->con() , 2 , conp , cono );
         _conArrayPut( cona , conr , ++n , 0 );
         _conRelease( conr );
      }
      xpp[0]->Put( cona );
      _conRelease( cona );
   }
}
// -----------------------------------------------------------------------------------------------------------------
/*{{begin-class}}*/
/*{{class-name_: TKvpReader
            | _slug_: tkvpreader
            | class-function: TKVPREADER
            | category: kvpack
            | desc: Reads the fields of a kvpack message. The whole message is checked when the object is created. The
              object holds memory that must be released with ::destroy().
            | note: The first error stays in ::nError, so it is enough to check it at the end. A field that did not
              come gives NIL when it is optional; when it is not, ::nError is -10 and the value is the empty one of
              its type.
            | _kw_: TKvpReader, Class
   }}*/
_XPP_REG_FUN_( TKVPREADER )
{
   ContainerHandle conco = _conClsObj( "TKvpReader" );
   // ---------------------------------------------------------------------------------
   if( conco == NULLCONTAINER )
   {
      TXbClass * pc = new TXbClass;
      pc->ClassName( "TKvpReader" );
      /*{{|:**BEGIN CLASS  TKvpReader** }}*/
      pc->EXPORTED();
      /*{{|method_: - `CLASS METHOD initClass()` | return: Self | desc_: Does nothing. Xbase++ calls it for a class that inherits. }}*/
      pc->ClassMethodCB( "initClass" , "{|s| s}" );
      pc->Var( "_m__pt_" );             // the C++ object, opaque
      pc->Var( "_m__buf_" );            // the copy of the message, 0 in the reader of a record
      /*{{|ivar_: - VAR nError | type: Numeric | desc_: The first error, 0 when there is none. }}*/
      pc->Var( "nError" );
      // ---------------------------------------------------------------------------------
      /*{{|method_: - `METHOD new( cMessage )` | return: Self | desc_: Copies the message and checks it. }}*/
      pc->Method_cbbs( "init" , "{|s,c| s:_m__buf_ := 0, s:nError := 0,"
                                "s:_m__pt_ := iif( ValType(c) == 'N' , c , XbFpCall(%i,c,@s:_m__buf_,@s:nError) ),s}" ,
                       ::tkvpreader_ns::create );
      /*{{|method_: - `METHOD destroy()` | return: NIL | desc_: Releases the memory. It can be called twice. }}*/
      pc->Method_cbbs( "destroy" , "{|s| XbFpCall(%i,s:_m__pt_,s:_m__buf_),s:_m__pt_ := 0,s:_m__buf_ := 0,NIL}" ,
                       ::tkvpreader_ns::destroy );
      /*{{|method_: - `METHOD fail( nError )` | return: NIL | desc_: Sets ::nError when there was no error yet. }}*/
      pc->MethodCB( "fail" , "{|s,n| iif( s:nError == 0 , s:nError := n , ),NIL}" );
      /*{{|property_: - PROPERTY n_command | type: Numeric/NIL | desc_: Read-only. The command of the message. }}*/
      pc->ROProperty_cbbs( "n_command" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvpreader_ns::command );
      /*{{|property_: - PROPERTY n_service | type: Numeric/NIL | desc_: Read-only. The service of the message. }}*/
      pc->ROProperty_cbbs( "n_service" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvpreader_ns::service );
      /*{{|property_: - PROPERTY c_reply_error | type: Character/NIL | desc_: Read-only. The text of the error when the
                 message is the reply of a call that failed, NIL when it is not. }}*/
      pc->ROProperty_cbbs( "c_reply_error" , "{|s| XbFpCall(%i,s:_m__pt_)}" , ::tkvpreader_ns::reply_error );
      /*{{|method_: - `METHOD is_null( nKey )` | return: Logical | desc_: .T. when the field came as a null. }}*/
      pc->Method_cbbs( "is_null" , "{|s,k| XbFpCall(%i,s:_m__pt_,k)}" , ::tkvpreader_ns::is_null );
      // ---------------------------------------------------------------------------------
      /*{{|method_: - `METHOD get_int32( nKey , [lOptional] )` | return: Numeric/NIL | desc_: An int32. }}*/
      pc->Method_cbbs( "get_int32" , "{|s,k,o| XbFpCall(%i,s:_m__pt_,k,o,@s:nError)}" , ::tkvpreader_ns::get_int32 );
      /*{{|method_: - `METHOD get_int64( nKey , [lOptional] )` | return: Object/NIL | desc_: An int64, as a
                 LARGE_INTEGER. }}*/
      pc->Method_cbbs( "get_int64" , "{|s,k,o,v,r| v := XbFpCall(%i,s:_m__pt_,k,o,@s:nError),"
                                     "iif( v == NIL , NIL , ( r := LARGE_INTEGER():new() , r:q := v , r ) )}" ,
                       ::tkvpreader_ns::get_int64 );
      /*{{|method_: - `METHOD get_ts( nKey , [lOptional] )` | return: Object/NIL | desc_: A ts, as a FILETIME64 in UTC. }}*/
      pc->Method_cbbs( "get_ts" , "{|s,k,o,v,r| v := XbFpCall(%i,s:_m__pt_,k,o,@s:nError),"
                                  "iif( v == NIL , NIL , ( r := FILETIME64():new() , r:q := v , r ) )}" ,
                       ::tkvpreader_ns::get_ts );
      /*{{|method_: - `METHOD get_text( nKey , [lOptional] )` | return: Character/NIL | desc_: A text, in UTF-8. }}*/
      pc->Method_cbbs( "get_text" , "{|s,k,o| XbFpCall(%i,s:_m__pt_,k,o,@s:nError)}" , ::tkvpreader_ns::get_text );
      /*{{|method_: - `METHOD get_bin( nKey , [lOptional] )` | return: Character/NIL | desc_: The bytes of a bin. }}*/
      pc->Method_cbbs( "get_bin" , "{|s,k,o| XbFpCall(%i,s:_m__pt_,k,o,@s:nError)}" , ::tkvpreader_ns::get_bin );
      /*{{|method_: - `METHOD get_msg( nKey , [lOptional] )` | return: Character/NIL | desc_: The bytes of a msg. }}*/
      pc->Method_cbbs( "get_msg" , "{|s,k,o| XbFpCall(%i,s:_m__pt_,k,o,@s:nError)}" , ::tkvpreader_ns::get_msg );
      /*{{|method_: - `METHOD get_bool( nKey , [lOptional] )` | return: Logical/NIL | desc_: A bool. }}*/
      pc->Method_cbbs( "get_bool" , "{|s,k,o| XbFpCall(%i,s:_m__pt_,k,o,@s:nError)}" , ::tkvpreader_ns::get_bool );
      /*{{|method_: - `METHOD get_float64( nKey , [lOptional] )` | return: Numeric/NIL | desc_: A float64. }}*/
      pc->Method_cbbs( "get_float64" , "{|s,k,o| XbFpCall(%i,s:_m__pt_,k,o,@s:nError)}" , ::tkvpreader_ns::get_float64 );
      /*{{|method_: - `METHOD get_ds( nKey , [lOptional] )` | return: Date/NIL | desc_: A ds, as a date. }}*/
      pc->Method_cbbs( "get_ds" , "{|s,k,o| XbFpCall(%i,s:_m__pt_,k,o,@s:nError)}" , ::tkvpreader_ns::get_ds );
      // ---------------------------------------------------------------------------------
      /*{{|method_: - `METHOD get_text_list( nKey )` | return: Array | desc_: A list of text, empty when none came. }}*/
      pc->Method_cbbs( "get_text_list" , "{|s,k| XbFpCall(%i,s:_m__pt_,k)}" , ::tkvpreader_ns::get_text_list );
      /*{{|method_: - `METHOD get_int32_list( nKey )` | return: Array | desc_: A list of int32, empty when none came. }}*/
      pc->Method_cbbs( "get_int32_list" , "{|s,k| XbFpCall(%i,s:_m__pt_,k)}" , ::tkvpreader_ns::get_int32_list );
      // ---------------------------------------------------------------------------------
      /*{{|method_: - `METHOD get_record( nKey , oRecord , [lOptional] )` | return: Object/NIL | desc_: Fills oRecord with
                 its method __kvp_unserialize( oReader ) and returns it. }}*/
      pc->Method_cbbs( "get_record" , "{|s,k,r,o,p| p := XbFpCall(%i,s:_m__pt_,k,o,@s:nError),"
                                      "iif( p == 0 , iif( lAnd(o) , NIL , r ) , s:_read_record_( p , r ) )}" ,
                       ::tkvpreader_ns::open_record );
      /*{{|method_: - `METHOD get_record_list( nKey , bNew )` | return: Array | desc_: A list of records, empty when none
                 came. bNew is evaluated for each one and returns the object to be filled. }}*/
      pc->Method_cbbs( "get_record_list" , "{|s,k,b| XbFpCall(%i,s,s:_m__pt_,k,b)}" , ::tkvpreader_ns::get_record_list );
      pc->MethodCB( "_read_record_" , "{|s,p,r| p := TKvpReader():new(p), s:fail( r:__kvp_unserialize(p) ), p:destroy(), r}" );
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
