//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// The message that is read, and its checks
// -----------------------------------------------------------------------------------------------------------------
#include <ot4xb_api.h>
#include "kvpack.h"
// -----------------------------------------------------------------------------------------------------------------
static const int kvp_sizes[] = { -1, 4, 8, 8, -1, -1, -1, 1, 8, 8, 0, -1, -1 };   // bytes of each type, -1 for any

static LONG kvp_parse( LPBYTE p, DWORD cb, DWORD depth );
// -----------------------------------------------------------------------------------------------------------------
// the first item of p..fin with that key and type, 0 when there is none
static KVP_ITEM* kvp_find( LPBYTE p, LPBYTE fin, WORD key, WORD type )
{
   KVP_ITEM* pi = (KVP_ITEM*) p;
   for( ; (LPBYTE) pi < fin; pi = pi->next() )
   {
      if( pi->key == key && pi->type == type ){ return pi; }
   }
   return 0;
}
// -----------------------------------------------------------------------------------------------------------------
// TRUE when a value of cb bytes and its zeros lie in the room bytes at p
static BOOL kvp_fits( LPBYTE p, DWORD room, DWORD cb )
{
   DWORD pad = ( 0 - cb ) & 7;
   if( cb > room || pad > room - cb ){ return FALSE; }
   while( pad-- ){ if( p[ cb + pad ] != 0 ){ return FALSE; } }
   return TRUE;
}
// -----------------------------------------------------------------------------------------------------------------
// TRUE when the item lies before fin, its type is known and its value is right for it
static BOOL kvp_check_item( KVP_ITEM* pi, LPBYTE fin )
{
   DWORD room = (DWORD) ( fin - (LPBYTE) pi );
   if( room < sizeof( KVP_ITEM ) ){ return FALSE; }
   if( !kvp_fits( pi->data(), room - sizeof( KVP_ITEM ), pi->size ) ){ return FALSE; }
   if( pi->type < KVP_INT32 || pi->type > KVP_TUPLE ){ return FALSE; }
   if( kvp_sizes[ pi->type ] != -1 && (DWORD) kvp_sizes[ pi->type ] != pi->size ){ return FALSE; }
   return pi->type != KVP_BOOL || pi->data()[0] <= 1;
}
// -----------------------------------------------------------------------------------------------------------------
// the field that follows the one at pf, 0 when pf does not lie whole before fin
static KVP_FIELD* kvp_next_field( KVP_FIELD* pf, LPBYTE fin )
{
   LPBYTE p = (LPBYTE) ( pf + 1 );
   if( (DWORD) ( fin - (LPBYTE) pf ) < sizeof( KVP_FIELD ) ){ return 0; }
   if( !kvp_fits( p, (DWORD) ( fin - p ), pf->cbName ) ){ return 0; }
   p += KVP_PADDED( pf->cbName );
   if( !kvp_fits( p, (DWORD) ( fin - p ), pf->cbMeta ) ){ return 0; }
   return (KVP_FIELD*) ( p + KVP_PADDED( pf->cbMeta ) );
}
// -----------------------------------------------------------------------------------------------------------------
// TRUE when the item holds a definition of tuples: the number of fields, four zeros and the fields, of a type a
// tuple can hold, with names neither empty nor repeated
static BOOL kvp_check_def( KVP_ITEM* pi )
{
   DWORD*     pn    = (DWORD*) pi->data();
   LPBYTE     fin   = pi->data() + pi->size;
   KVP_FIELD* first = (KVP_FIELD*) ( pn + 2 );
   KVP_FIELD* pf    = first;
   DWORD      n     = 0;
   if( pi->size < 8 || pn[0] > 0xFFFF || pn[1] != 0 ){ return FALSE; }
   for( ; n < pn[0]; n++ )
   {
      KVP_FIELD* next = kvp_next_field( pf, fin );
      KVP_FIELD* pf2  = first;
      if( next == 0 || pf->type < KVP_INT32 || pf->type > KVP_DS || pf->cbName == 0 ){ return FALSE; }
      for( ; pf2 < pf; pf2 = kvp_next_field( pf2, fin ) )
      {
         if( pf2->cbName == pf->cbName && memcmp( pf2 + 1, pf + 1, pf->cbName ) == 0 ){ return FALSE; }
      }
      pf = next;
   }
   return (LPBYTE) pf == fin;
}
// -----------------------------------------------------------------------------------------------------------------
// TRUE when pi holds a tuple of the definition in pd: an item per field, with its position as the key, and of its
// type or null
static BOOL kvp_check_tuple( KVP_ITEM* pd, KVP_ITEM* pi, DWORD depth )
{
   LPBYTE     dfin = pd->data() + pd->size;
   LPBYTE     fin  = pi->data() + pi->size;
   KVP_FIELD* pf   = (KVP_FIELD*) ( pd->data() + 8 );
   KVP_ITEM*  pv   = (KVP_ITEM*) pi->data();
   WORD       n    = 1;
   for( ; (LPBYTE) pf < dfin; pf = kvp_next_field( pf, dfin ), pv = pv->next(), n++ )
   {
      if( !kvp_check_item( pv, fin ) || pv->key != n ){ return FALSE; }
      if( pv->type == KVP_NULL ){ continue; }
      if( pv->type != pf->type ){ return FALSE; }
      if( pv->type == KVP_MSG && kvp_parse( pv->data(), pv->size, depth + 1 ) != KVP_OK ){ return FALSE; }
   }
   return (LPBYTE) pv == fin;
}
// -----------------------------------------------------------------------------------------------------------------
// Checks a whole message: header, crc32 and every item, those of the messages inside it too. depth is 1 for a message
// that comes by itself. Nothing else in this file checks the bytes of a message again
static LONG kvp_parse( LPBYTE p, DWORD cb, DWORD depth )
{
   KVP_HEADER* ph  = (KVP_HEADER*) p;
   KVP_ITEM*   pi  = (KVP_ITEM*) ( ph + 1 );
   KVP_ITEM*   pd  = 0;                 // the definition of the tuples that can come now
   LPBYTE      fin = p + cb;
   DWORD       n   = 0;

   if( p == 0 ){ return KVP_E_ARGUMENT; }
   if( cb < sizeof( KVP_HEADER ) ){ return KVP_E_TRUNCATED; }
   if( memcmp( ph->magic, "KVP", 3 ) != 0 ){ return KVP_E_MAGIC; }
   if( ph->version != 2 ){ return KVP_E_VERSION; }
   if( ( ph->size & 7 ) != 0 || ph->reserved_1 != 0 ){ return KVP_E_FORMAT; }
   if( cb - sizeof( KVP_HEADER ) < ph->size ){ return KVP_E_TRUNCATED; }
   if( cb - sizeof( KVP_HEADER ) > ph->size ){ return KVP_E_FORMAT; }
   if( ph->nitems > ph->size / sizeof( KVP_ITEM ) || depth > KVP_MAX_DEPTH ){ return KVP_E_FORMAT; }
   if( dwCrc32( 0, (LPBYTE) pi, ph->size ) != ph->crc32 ){ return KVP_E_CRC; }

   for( ; n < ph->nitems; n++, pi = pi->next() )
   {
      if( !kvp_check_item( pi, fin ) ){ return KVP_E_FORMAT; }
      if( pi->type == KVP_TUPLE )
      {
         if( pd == 0 || pd->key != pi->key || !kvp_check_tuple( pd, pi, depth ) ){ return KVP_E_FORMAT; }
         continue;
      }
      pd = 0;                           // tuples come right after their definition
      if( pi->type == KVP_TUPLEDEF )
      {
         if( !kvp_check_def( pi ) ){ return KVP_E_FORMAT; }
         if( kvp_find( (LPBYTE) ( ph + 1 ), (LPBYTE) pi, pi->key, KVP_TUPLEDEF ) ){ return KVP_E_FORMAT; }   // one per key
         pd = pi;
      }
      else if( pi->type == KVP_MSG && kvp_parse( pi->data(), pi->size, depth + 1 ) != KVP_OK ){ return KVP_E_FORMAT; }
   }
   return (LPBYTE) pi == fin ? KVP_OK : KVP_E_FORMAT;
}
// -----------------------------------------------------------------------------------------------------------------
TKvpReader::TKvpReader( LPBYTE p , DWORD cb )
{
   m_pBuffer = p;
   m_nLen    = cb;
   m_error   = kvp_parse( p , cb , 1 );
}
// -----------------------------------------------------------------------------------------------------------------
TKvpReader::TKvpReader( KVP_ITEM* pi )
{
   m_pBuffer = 0;
   m_nLen    = 0;
   m_error   = KVP_E_ARGUMENT;
   if( !pi ){ return; }
   if( pi->type != KVP_MSG ){ m_error = KVP_E_TYPE; return; }
   m_pBuffer = pi->data();
   m_nLen    = pi->size;
   m_error   = KVP_OK;
}
// -----------------------------------------------------------------------------------------------------------------
KVP_HEADER* TKvpReader::header( void )
{
   return m_error == KVP_OK ? (KVP_HEADER*) m_pBuffer : 0;
}
// -----------------------------------------------------------------------------------------------------------------
KVP_ITEM* TKvpReader::first( void )
{
   if( m_error != KVP_OK || m_nLen == sizeof( KVP_HEADER ) ){ return 0; }
   return (KVP_ITEM*) ( m_pBuffer + sizeof( KVP_HEADER ) );
}
// -----------------------------------------------------------------------------------------------------------------
KVP_ITEM* TKvpReader::next( KVP_ITEM* pi )
{
   if( m_error != KVP_OK || !pi ){ return 0; }
   pi = pi->next();
   return (LPBYTE) pi < m_pBuffer + m_nLen ? pi : 0;
}
// -----------------------------------------------------------------------------------------------------------------
KVP_ITEM* TKvpReader::find( WORD key , WORD type , KVP_ITEM* after )
{
   KVP_ITEM* pi = after ? next( after ) : first();
   return pi ? kvp_find( (LPBYTE) pi , m_pBuffer + m_nLen , key , type ) : 0;
}
// -----------------------------------------------------------------------------------------------------------------
KVP_ITEM* TKvpReader::field( WORD key , WORD type )
{
   KVP_ITEM* pi = first();
   for( ; pi; pi = next( pi ) )
   {
      if( pi->key == key ){ return pi->type == type ? pi : 0; }
   }
   return 0;
}
// -----------------------------------------------------------------------------------------------------------------
BOOL TKvpReader::get( WORD key , WORD type , void* p , DWORD cb )
{
   KVP_ITEM* pi = field( key , type );
   if( !pi || pi->size != cb ){ return FALSE; }
   _bcopy( (LPBYTE) p , pi->data() , cb );
   return TRUE;
}
// -----------------------------------------------------------------------------------------------------------------
ContainerHandle TKvpReader::get_text( WORD key )
{
   KVP_ITEM* pi = field( key , KVP_TEXT );
   return pi ? _conPutCL( NULLCONTAINER , (LPSTR) pi->data() , pi->size ) : NULLCONTAINER;
}
// -----------------------------------------------------------------------------------------------------------------
ContainerHandle TKvpReader::get_text_list( WORD key )
{
   KVP_ITEM*       pi   = 0;
   ULONG           n    = 0;
   ContainerHandle cona = NULLCONTAINER;
   while( ( pi = find( key , KVP_TEXT , pi ) ) != 0 ){ n++; }
   cona = _conNewArray( 1 , n );
   n = 0;
   while( ( pi = find( key , KVP_TEXT , pi ) ) != 0 )
   {
      ContainerHandle con = _conPutCL( NULLCONTAINER , (LPSTR) pi->data() , pi->size );
      _conArrayPut( cona , con , ++n , 0 );
      _conRelease( con );
   }
   return cona;
}
// -----------------------------------------------------------------------------------------------------------------
// The class from C
// -----------------------------------------------------------------------------------------------------------------
BEGIN_EXTERN_C
// -----------------------------------------------------------------------------------------------------------------
OT4XB_API TKvpReader* __cdecl TKvpReader_new( LPBYTE p , DWORD cb ){ return new TKvpReader( p , cb ); }
OT4XB_API TKvpReader* __cdecl TKvpReader_new_from_item( KVP_ITEM* pi ){ return new TKvpReader( pi ); }
OT4XB_API void        __cdecl TKvpReader_destroy( TKvpReader* pr ){ delete pr; }
OT4XB_API LONG        __cdecl TKvpReader_error( TKvpReader* pr ){ return pr->m_error; }
OT4XB_API KVP_HEADER* __cdecl TKvpReader_header( TKvpReader* pr ){ return pr->header(); }
OT4XB_API KVP_ITEM*   __cdecl TKvpReader_first( TKvpReader* pr ){ return pr->first(); }
OT4XB_API KVP_ITEM*   __cdecl TKvpReader_next( TKvpReader* pr , KVP_ITEM* pi ){ return pr->next( pi ); }
OT4XB_API KVP_ITEM*   __cdecl TKvpReader_find( TKvpReader* pr , WORD key , WORD type , KVP_ITEM* after )
{
   return pr->find( key , type , after );
}
OT4XB_API KVP_ITEM*   __cdecl TKvpReader_field( TKvpReader* pr , WORD key , WORD type ){ return pr->field( key , type ); }
OT4XB_API BOOL        __cdecl TKvpReader_get( TKvpReader* pr , WORD key , WORD type , void* p , DWORD cb )
{
   return pr->get( key , type , p , cb );
}
OT4XB_API ContainerHandle __cdecl TKvpReader_get_text( TKvpReader* pr , WORD key ){ return pr->get_text( key ); }
OT4XB_API ContainerHandle __cdecl TKvpReader_get_text_list( TKvpReader* pr , WORD key ){ return pr->get_text_list( key ); }
// -----------------------------------------------------------------------------------------------------------------
END_EXTERN_C
// -----------------------------------------------------------------------------------------------------------------
