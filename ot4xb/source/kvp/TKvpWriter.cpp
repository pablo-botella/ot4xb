//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// The message that is written
// -----------------------------------------------------------------------------------------------------------------
#include <ot4xb_api.h>
#include "kvpack.h"
// -----------------------------------------------------------------------------------------------------------------
TKvpWriter::TKvpWriter( WORD wcommand , WORD wservice ) : xstream_t( 0 , 4096 )
{
   m_error = KVP_OK;
   _skip_bytes_( sizeof( KVP_HEADER ) );
   _bcopy( header()->magic , (LPBYTE) "KVP" , 3 );
   header()->version  = 2;
   header()->wcommand = wcommand;
   header()->wservice = wservice;
}
// -----------------------------------------------------------------------------------------------------------------
KVP_HEADER* TKvpWriter::header( void )
{
   return (KVP_HEADER*) m_pBuffer;
}
// -----------------------------------------------------------------------------------------------------------------
void TKvpWriter::fail( LONG nError )
{
   if( m_error == KVP_OK ){ m_error = nError; }
}
// -----------------------------------------------------------------------------------------------------------------
LPBYTE TKvpWriter::add( WORD key , WORD type , DWORD cb )
{
   DWORD     need = sizeof( KVP_ITEM ) + KVP_PADDED( cb );
   KVP_ITEM* pi   = 0;
   if( m_error != KVP_OK ){ return 0; }
   pi = (KVP_ITEM*) _reserve_bytes_( need );
   if( !pi ){ fail( KVP_E_FULL ); return 0; }
   pi->key  = key;
   pi->type = type;
   pi->size = cb;
   _skip_bytes_( need );
   header()->nitems++;
   return pi->data();
}
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvpWriter::put( WORD key , WORD type , void* p , DWORD cb )
{
   LPBYTE dst = add( key , type , cb );
   if( !dst ){ return FALSE; }
   if( cb ){ _bcopy( dst , (LPBYTE) p , cb ); }
   return TRUE;
}
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvpWriter::put_text( WORD key , ContainerHandle con )
{
   ULONG type = XPP_UNDEF;
   LPSTR p    = 0;
   ULONG cb   = 0;
   BOOL  ok   = FALSE;
   if( con ){ _conType( con , &type ); }
   if( type & XPP_UNDEF ){ return put( key , KVP_TEXT , 0 , 0 ); }
   if( !( type & XPP_CHARACTER ) || ot4xb_conRLockC( con , &p , &cb ) != 0 ){ fail( KVP_E_TYPE ); return FALSE; }
   ok = put( key , KVP_TEXT , p , cb );
   ot4xb_conUnlockC( con );
   return ok;
}
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvpWriter::put_text_list( WORD key , ContainerHandle cona )
{
   ULONG type  = XPP_UNDEF;
   ULONG items = 0;
   ULONG n     = 1;
   if( cona ){ _conType( cona , &type ); }
   if( type & XPP_ARRAY ){ items = _conGetArrayLen( cona ); }
   for( ; n <= items && m_error == KVP_OK; n++ )
   {
      ContainerHandle con = _conNew( NULLCONTAINER );
      _conArrayGet( cona , con , n , 0 );
      put_text( key , con );
      _conRelease( con );
   }
   return m_error == KVP_OK;
}
// -----------------------------------------------------------------------------------------------------------------
void TKvpWriter::seal( void )
{
   header()->size  = m_nLen - sizeof( KVP_HEADER );
   header()->crc32 = dwCrc32( 0 , (LPBYTE) ( header() + 1 ) , header()->size );
}
// -----------------------------------------------------------------------------------------------------------------
// The class from C
// -----------------------------------------------------------------------------------------------------------------
BEGIN_EXTERN_C
// -----------------------------------------------------------------------------------------------------------------
OT4XB_API TKvpWriter* __cdecl TKvpWriter_new( WORD wcommand , WORD wservice ){ return new TKvpWriter( wcommand , wservice ); }
OT4XB_API void        __cdecl TKvpWriter_destroy( TKvpWriter* pw ){ delete pw; }
OT4XB_API BOOL        __cdecl TKvpWriter_put( TKvpWriter* pw , WORD key , WORD type , void* p , DWORD cb )
{
   return pw->put( key , type , p , cb );
}
OT4XB_API BOOL        __cdecl TKvpWriter_put_text( TKvpWriter* pw , WORD key , ContainerHandle con )
{
   return pw->put_text( key , con );
}
OT4XB_API BOOL        __cdecl TKvpWriter_put_text_list( TKvpWriter* pw , WORD key , ContainerHandle cona )
{
   return pw->put_text_list( key , cona );
}
OT4XB_API void        __cdecl TKvpWriter_seal( TKvpWriter* pw ){ pw->seal(); }
OT4XB_API LPBYTE      __cdecl TKvpWriter_GetBuffer( TKvpWriter* pw ){ return (LPBYTE) pw->m_pBuffer; }
OT4XB_API DWORD       __cdecl TKvpWriter_len( TKvpWriter* pw ){ return pw->m_nLen; }
OT4XB_API LONG        __cdecl TKvpWriter_error( TKvpWriter* pw ){ return pw->m_error; }
// -----------------------------------------------------------------------------------------------------------------
END_EXTERN_C
// -----------------------------------------------------------------------------------------------------------------
