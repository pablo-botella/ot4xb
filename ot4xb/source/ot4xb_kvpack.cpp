//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
#include <ot4xb_api.h>
#include "kvpack/kvpack.h"
// -----------------------------------------------------------------------------------------------------------------
BEGIN_NAMESPACE( kvpack )
// ---------------------------------------------------------------------------------
// Writing mirrors the C writer: MsgStart() / add_*() / MsgEnd(). No C memory is kept between calls:
//    s:__m__buf__     the buffer, an Xbase++ Character that grows (doubling) when an add needs room; the
//                     message is written in place inside it.
//    s:__m__stack__   the open writers, an Xbase++ array (root first). Each one is the state of a kvp_writer
//                     with its pointers kept as offsets into the buffer (see W_* below), so the buffer may move
//                     between calls. Every call locks the buffer, rebuilds the kvp_writer, calls kvpack and
//                     stores the state back.
// Errors are sticky as in C: once an add fails the writer stays failed and MsgEnd() reports it, so a sequence
// of adds can be checked once at the end. A value of the wrong Xbase++ type fails the writer with KVP_E_TYPE,
// a key out of 0..65535 with KVP_E_ARGUMENT.
//
// Reading works over the bytes received: parse() validates them once with kvp_parse() and the object keeps
// them in s:__m__msg__; get_*(), the walk (item_*()) and the tuples read them with kvpack on every call, the
// cursor of the walk being an offset kept in s:__m__pos__.
//
// Xbase++ form of each primitive type:
//    KVP_INT32    Numeric
//    KVP_INT64    { nLow, nHigh } (exact for any value) when read; written from any 64-bit form of ot4xb: a
//                 Numeric (exact up to 2^53), an 8-byte Character (the QWORD convention of ot4xb),
//                 { nLow, nHigh } or an 8-byte GWST object (LARGE_INTEGER...). get_int64() reads it in the
//                 other forms.
//    KVP_TS       FILETIME64 object (or any FILETIME64 extended pointer: 8-byte Character, { low, high })
//                 or Numeric Unix seconds when written; FILETIME64 object when read. The wire holds Unix
//                 seconds: fractions of a second are dropped.
// get(), item_value() and tuples() take a last lNum: with .T. an int64 reads as a Numeric (exact up to
// 2^53) and a ts as its Unix seconds, a Numeric too: the forms of the classes kvpack generates.
//    KVP_TEXT     Character, UTF-8 bytes as they are (code page conversion is the caller's)
//    KVP_BIN      Character
//    KVP_BOOL     Logical
//    KVP_FLOAT64  Numeric
//    KVP_DS       Date when read; a Date or a Character with its 8 digits yyyymmdd (any separators,
//                 "2026-11-24" as in a JSON) when written. An empty date, or one that is no calendar day,
//                 is the null date.
//    KVP_NULL     NIL
// A nested message is read as a new object (get_msg(), item_msg()) or as its bytes (get()); a tuple
// definition and its tuples with tupledef() and tuples().
// ---------------------------------------------------------------------------------
// One open writer in s:__m__stack__: { nKind, nBase, nLen, nItems, nError, nDef, nDefSize, nDefPos, nDefKey }
#define W_KIND      1        // W_KIND_*
#define W_BASE      2        // offset of the writer's own buffer inside s:__m__buf__
#define W_LEN       3        // kvp_writer.len
#define W_ITEMS     4        // kvp_writer.nitems
#define W_ERROR     5        // kvp_writer.error
#define W_DEF       6        // kvp_writer.def as an offset inside s:__m__buf__, -1 for none
#define W_DEFSIZE   7        // kvp_writer.def_size
#define W_DEFPOS    8        // kvp_writer.def_pos
#define W_DEFKEY    9        // kvp_writer.def_key
#define W_FIELDS    9
#define W_KIND_MSG       1   // the root message: MsgStart() .. MsgEnd(); takes add_*()
#define W_KIND_SUBMSG    2   // a nested message: SubMsgStart() .. SubMsgEnd(); takes add_*()
#define W_KIND_TUPLEDEF  4   // a tuple definition: TupleDefStart() .. TupleDefEnd(); takes TupleDefField()
#define W_KIND_TUPLE     8   // a tuple: TupleStart() .. TupleEnd(); takes TupleValue()
#define W_KIND_ITEMS     ( W_KIND_MSG | W_KIND_SUBMSG )
#define W_KIND_ANY       0xFF
#define W_ROOM_MIN       256 // first size of the buffer
// ---------------------------------------------------------------------------------
static void wr_begin( XppParamList pl );
static void wr_add( XppParamList pl );
static void wr_end( XppParamList pl );
static void wr_child_start( XppParamList pl );
static void wr_child_end( XppParamList pl );
static void wr_add_field( XppParamList pl );
static void wr_add_value( XppParamList pl );
static void mc_parse( XppParamList pl );
static void rd_head( XppParamList pl );
static void rd_get( XppParamList pl );
static void rd_get_int64( XppParamList pl );
static void rd_walk( XppParamList pl );
static void rd_item( XppParamList pl );
static void rd_tupledef( XppParamList pl );
static void rd_tuples( XppParamList pl );
static void mc_error_reply( XppParamList pl );
static void mc_error_str( XppParamList pl );
static void mc_type_str( XppParamList pl );
// ---------------------------------------------------------------------------------
static BOOL con_get_int32( ContainerHandle con, int32_t* pv )
{
   LONGLONG q = 0;
   if( !_conCheckType( con, XPP_NUMERIC ) ) { return FALSE; }
   _conGetLong64( con, &q );
   if( ( q < -2147483647LL - 1 ) || ( q > 2147483647LL ) ) { return FALSE; }
   pv[ 0 ] = (int32_t) q;
   return TRUE;
}
// ---------------------------------------------------------------------------------
// A Numeric, or 8 bytes through _conLockStrEx_(): an 8-byte Character, { nLow, nHigh } or an 8-byte GWST
// object (LARGE_INTEGER, FILETIME64...). The Numeric goes first: _conLockStrEx_() takes it as an address.
static BOOL con_get_int64( ContainerHandle con, int64_t* pv )
{
   ULONG nType = 0;
   CON_PLKSTREX plk;
   LPSTR p;
   BOOL bOk = FALSE;
   _conType( con, &nType );
   if( nType & XPP_NUMERIC )
   {
      LONGLONG q = 0;
      _conGetLong64( con, &q );
      pv[ 0 ] = (int64_t) q;
      return TRUE;
   }
   if( !( nType & ( XPP_CHARACTER | XPP_ARRAY | XPP_OBJECT ) ) ) { return FALSE; }
   p = _conLockStrEx_( con, nType, TRUE, &plk, FALSE );      // TRUE: con stays the caller's
   if( p && ( plk.nLen == 8 ) ) { _bcopy( (LPBYTE) pv, (LPBYTE) p, 8 ); bOk = TRUE; }
   _conUnLockStrEx_( &plk );                                 // always: it also frees the buffer of an array
   return bOk;
}
// ---------------------------------------------------------------------------------
// Unix seconds from a Numeric, or a FILETIME64 extended pointer resolved as every ft64_* function does (an
// 8-byte Character, { nLow, nHigh }, a FILETIME64 object...). The Numeric goes first: _conLockStrEx_() would
// take it as an address.
static BOOL con_get_ts( ContainerHandle con, int64_t* pv )
{
   ULONG nType = 0;
   CON_PLKSTREX plk;
   LPSTR p;
   BOOL bOk = FALSE;
   _conType( con, &nType );
   if( nType & XPP_NUMERIC )
   {
      LONGLONG q = 0;
      _conGetLong64( con, &q );
      pv[ 0 ] = (int64_t) q;
      return TRUE;
   }
   if( !( nType & ( XPP_CHARACTER | XPP_ARRAY | XPP_OBJECT ) ) ) { return FALSE; }
   p = _conLockStrEx_( con, nType, TRUE, &plk, FALSE );      // TRUE: con stays the caller's
   if( p && ( !( nType & XPP_CHARACTER ) || ( plk.nLen == 8 ) ) )  // a Character must hold the 8 bytes
   {
      pv[ 0 ] = (int64_t) ft64_GetUnixTime64( (FILETIME*) p );
      bOk = TRUE;
   }
   _conUnLockStrEx_( &plk );
   return bOk;
}
// ---------------------------------------------------------------------------------
// yyyymmdd from the 8 digits of the bytes p[ 0 .. cb ), whatever is not a digit dropped; 0 when there are not
// exactly 8 digits (an empty date is blank).
static int32_t ds_digits( LPSTR p, ULONG cb )
{
   int32_t nDs = 0;
   int nDigits = 0;
   ULONG n;
   for( n = 0; n < cb; n++ )
   {
      if( ( p[ n ] >= '0' ) && ( p[ n ] <= '9' ) )
      {
         if( nDigits < 8 ) { nDs = ( nDs * 10 ) + ( p[ n ] - '0' ); }
         nDigits++;
      }
   }
   return ( nDigits == 8 ) ? nDs : 0;
}
// ---------------------------------------------------------------------------------
// A Date, or a Character with the date as yyyymmdd digits ("20261124", "2026-11-24" as it comes in a JSON,
// any separators) -> yyyymmdd; 0 is the null date. kvp_add_ds() and kvp_tuple_ds() write any yyyymmdd that
// is no calendar day as the null date too.
static BOOL con_get_ds( ContainerHandle con, int32_t* pv )
{
   if( _conCheckType( con, XPP_DATE ) )
   {
      char ds[ 16 ];                                         // room for a terminator, if _conGetDS() adds one
      ZeroMemory( ds, sizeof( ds ) );
      _conGetDS( con, ds );
      pv[ 0 ] = ds_digits( ds, 8 );
      return TRUE;
   }
   if( _conCheckType( con, XPP_CHARACTER ) )
   {
      LPSTR p = 0;
      ULONG cb = 0;
      if( ot4xb_conRLockC( con, &p, &cb ) != 0 ) { return FALSE; }
      pv[ 0 ] = ds_digits( p, cb );
      ot4xb_conUnlockC( con );
      return TRUE;
   }
   return FALSE;
}
// ---------------------------------------------------------------------------------
// A value of an add_*() converted from Xbase++, ready for kvpack.
typedef struct
{
   int32_t  n32;          // int32, ds
   int64_t  n64;          // int64, ts
   double   nd;           // float64
   int      b;            // bool
   uint32_t size;         // bytes of the value on the wire
} wr_value;
// ---------------------------------------------------------------------------------
// Converts xValue for an item of nType; KVP_E_TYPE when it is not of the right Xbase++ type.
// Text, bin and msg only measure the Character here: wr_put() and wr_put_field() lock it.
static int wr_value_get( uint16_t nType, ContainerHandle con, wr_value* v )
{
   int rc = KVP_E_TYPE;
   ZeroMemory( v, sizeof( wr_value ) );
   switch( nType )
   {
      case KVP_INT32:
      {
         v->size = 4;
         if( con_get_int32( con, &v->n32 ) ) { rc = KVP_OK; }
         break;
      }
      case KVP_INT64:
      {
         v->size = 8;
         if( con_get_int64( con, &v->n64 ) ) { rc = KVP_OK; }
         break;
      }
      case KVP_TS:
      {
         v->size = 8;
         if( con_get_ts( con, &v->n64 ) ) { rc = KVP_OK; }
         break;
      }
      case KVP_DS:
      {
         v->size = 8;
         if( con_get_ds( con, &v->n32 ) ) { rc = KVP_OK; }
         break;
      }
      case KVP_NULL:
      {
         v->size = 0;
         rc = KVP_OK;
         break;
      }
      case KVP_BOOL:
      {
         v->size = 1;
         if( _conCheckType( con, XPP_LOGICAL ) )
         {
            BOOL b = FALSE;
            _conGetL( con, &b );
            v->b = b ? 1 : 0;
            rc = KVP_OK;
         }
         break;
      }
      case KVP_FLOAT64:
      {
         v->size = 8;
         if( _conCheckType( con, XPP_NUMERIC ) )
         {
            _conGetND( con, &v->nd );
            rc = KVP_OK;
         }
         break;
      }
      case KVP_TEXT:
      case KVP_BIN:
      case KVP_MSG:
      {
         if( _conCheckType( con, XPP_CHARACTER ) )
         {
            ULONG cb = 0;
            _conSizeC( con, &cb );                           // only measured: wr_put() locks it
            v->size = (uint32_t) cb;
            rc = KVP_OK;
         }
         break;
      }
      default:
      {
         rc = KVP_E_ARGUMENT;
         break;
      }
   }
   return rc;
}
// ---------------------------------------------------------------------------------
// Bytes any value may take on the wire, before its type is known: a Character its length, anything else 8
// at most.
static size_t wr_value_room( ContainerHandle con )
{
   ULONG cb = 0;
   if( !_conCheckType( con, XPP_CHARACTER ) ) { return 8; }
   _conSizeC( con, &cb );
   return (size_t) cb;
}
// ---------------------------------------------------------------------------------
// Number of open writers; 0 when there is none (s:__m__stack__ is NIL).
static ULONG wr_depth( ContainerHandle cons )
{
   return _conCheckType( cons, XPP_ARRAY ) ? _conGetArrayLen( cons ) : 0;
}
// ---------------------------------------------------------------------------------
static LONG wr_get( ContainerHandle cons, ULONG idx, ULONG nField )
{
   return _conArrayGetNL( cons, idx, nField, 0 );
}
// ---------------------------------------------------------------------------------
static void wr_set( ContainerHandle cons, ULONG idx, ULONG nField, LONG n )
{
   _conArrayPutNL( cons, n, idx, nField, 0 );
}
// ---------------------------------------------------------------------------------
// Rebuilds the writer of stack entry idx over the locked buffer (base, cb bytes).
static void wr_load( ContainerHandle cons, ULONG idx, LPBYTE base, ULONG cb, kvp_writer* w )
{
   size_t nBase = (size_t) wr_get( cons, idx, W_BASE );
   LONG nDef = wr_get( cons, idx, W_DEF );
   ZeroMemory( w, sizeof( kvp_writer ) );
   if( nBase > (size_t) cb ) { nBase = (size_t) cb; }        // only a failed writer, which writes nothing
   w->buf      = base + nBase;
   w->cap      = (size_t) cb - nBase;
   w->len      = (size_t) wr_get( cons, idx, W_LEN );
   w->nitems   = (uint32_t) wr_get( cons, idx, W_ITEMS );
   w->error    = (int) wr_get( cons, idx, W_ERROR );
   w->def      = ( nDef < 0 ) ? 0 : ( base + nDef );
   w->def_size = (uint32_t) wr_get( cons, idx, W_DEFSIZE );
   w->def_pos  = (uint32_t) wr_get( cons, idx, W_DEFPOS );
   w->def_key  = (uint16_t) wr_get( cons, idx, W_DEFKEY );
}
// ---------------------------------------------------------------------------------
// Stores the writer back into stack entry idx, its pointers as offsets from base.
static void wr_store( ContainerHandle cons, ULONG idx, LPBYTE base, kvp_writer* w )
{
   wr_set( cons, idx, W_LEN, (LONG) w->len );
   wr_set( cons, idx, W_ITEMS, (LONG) w->nitems );
   wr_set( cons, idx, W_ERROR, (LONG) w->error );
   wr_set( cons, idx, W_DEF, w->def ? (LONG) ( w->def - base ) : -1 );
   wr_set( cons, idx, W_DEFSIZE, (LONG) w->def_size );
   wr_set( cons, idx, W_DEFPOS, (LONG) w->def_pos );
   wr_set( cons, idx, W_DEFKEY, (LONG) w->def_key );
}
// ---------------------------------------------------------------------------------
// Appends a writer of nKind to the stack; base is where the buffer was locked, w->buf may be 0 when kvpack
// refused to open it (the writer then holds the error, and is placed where it would have been).
static void wr_push( ContainerHandle cons, LONG nKind, LPBYTE base, LONG nAltBase, kvp_writer* w )
{
   ContainerHandle conw = _conNewArray( 1, W_FIELDS );
   ULONG n = wr_depth( cons );
   _conArrayPutNL( conw, nKind, W_KIND, 0 );
   _conArrayPutNL( conw, w->buf ? (LONG) ( w->buf - base ) : nAltBase, W_BASE, 0 );
   _conResizeA( cons, n + 1 );
   _conArrayPut( cons, conw, n + 1, 0 );
   _conRelease( conw );
   wr_store( cons, n + 1, base, w );
}
// ---------------------------------------------------------------------------------
// Grows the buffer, keeping its bytes, so that it holds at least cbNeed bytes.
static BOOL wr_room( ContainerHandle conb, size_t cbNeed )
{
   ULONG cb = 0;
   size_t cbNew;
   if( !_conCheckType( conb, XPP_CHARACTER ) )
   {
      cbNew = ( cbNeed < W_ROOM_MIN ) ? W_ROOM_MIN : cbNeed;
      if( cbNew > 0x7FFFFFFF ) { return FALSE; }
      _conPutEmptyData( conb, XPP_CHARACTER, (LONG) cbNew, 0 );
      return _conCheckType( conb, XPP_CHARACTER );
   }
   _conSizeC( conb, &cb );
   if( (size_t) cb >= cbNeed ) { return TRUE; }
   cbNew = ( (size_t) cb ) * 2;
   if( cbNew < cbNeed ) { cbNew = cbNeed; }
   if( cbNew > 0x7FFFFFFF ) { return FALSE; }
   return ( _conResizeC( conb, (ULONG) cbNew ) == 0 );
}
// ---------------------------------------------------------------------------------
// The open writer on top of the stack, rebuilt over the locked buffer for one call.
typedef struct
{
   ContainerHandle conb;  // s:__m__buf__, by reference
   ContainerHandle cons;  // s:__m__stack__
   ULONG           idx;   // position of the writer in the stack
   LONG            nKind; // its W_KIND_*
   LPBYTE          base;  // the locked buffer
   ULONG           cb;    // its size
   kvp_writer      w;
} wr_ctx;
// ---------------------------------------------------------------------------------
// Locks the buffer with room for cbMore more bytes after the top writer and rebuilds that writer.
// FALSE when there is no open writer, the top one is not of a kind in nKindMask, or the buffer cannot grow.
static BOOL wr_open( wr_ctx* x, ContainerHandle conb, ContainerHandle cons, LONG nKindMask, size_t cbMore )
{
   LPSTR p = 0;
   ZeroMemory( x, sizeof( wr_ctx ) );
   x->conb = conb;
   x->cons = cons;
   x->idx = wr_depth( cons );
   if( x->idx == 0 ) { return FALSE; }
   x->nKind = wr_get( cons, x->idx, W_KIND );
   if( !( x->nKind & nKindMask ) ) { return FALSE; }
   if( wr_get( cons, x->idx, W_ERROR ) == KVP_OK )  // a failed writer writes nothing more: no need to grow
   {
      size_t cbNeed = (size_t) wr_get( cons, x->idx, W_BASE ) + (size_t) wr_get( cons, x->idx, W_LEN ) + cbMore;
      if( !wr_room( conb, cbNeed ) ) { return FALSE; }
   }
   if( ot4xb_conWLockC( conb, &p, &x->cb ) != 0 ) { return FALSE; }
   x->base = (LPBYTE) p;
   wr_load( cons, x->idx, x->base, x->cb, &x->w );
   return TRUE;
}
// ---------------------------------------------------------------------------------
// Stores the writer back into its stack entry and unlocks the buffer.
static void wr_close( wr_ctx* x )
{
   wr_store( x->cons, x->idx, x->base, &x->w );
   ot4xb_conUnlockC( x->conb );
}
// ---------------------------------------------------------------------------------
// Fails the top writer with rc unless it has already failed (errors are sticky, the first one stays).
static void wr_fail( ContainerHandle cons, int rc )
{
   ULONG idx = wr_depth( cons );
   if( idx && ( wr_get( cons, idx, W_ERROR ) == KVP_OK ) ) { wr_set( cons, idx, W_ERROR, (LONG) rc ); }
}
// ---------------------------------------------------------------------------------
// TRUE when the bytes of a msg value are one whole message. The C writer trusts them, but every reader
// refuses a message with a nested message that is none: checked here, so that a writer never makes one.
static BOOL wr_msg_ok( LPSTR p, ULONG cb )
{
   kvp_message m;
   return ( kvp_parse( p, (size_t) cb, &m ) == KVP_OK );
}
// ---------------------------------------------------------------------------------
// Writes one item of nType with the converted value v (text, bin and msg are read from conv).
static int wr_put( kvp_writer* w, uint16_t nKey, uint16_t nType, wr_value* v, ContainerHandle conv )
{
   int rc = KVP_E_ARGUMENT;
   switch( nType )
   {
      case KVP_INT32:
      {
         rc = kvp_add_int32( w, nKey, v->n32 );
         break;
      }
      case KVP_INT64:
      {
         rc = kvp_add_int64( w, nKey, v->n64 );
         break;
      }
      case KVP_TS:
      {
         rc = kvp_add_ts( w, nKey, v->n64 );
         break;
      }
      case KVP_BOOL:
      {
         rc = kvp_add_bool( w, nKey, v->b );
         break;
      }
      case KVP_FLOAT64:
      {
         rc = kvp_add_float64( w, nKey, v->nd );
         break;
      }
      case KVP_DS:
      {
         rc = kvp_add_ds( w, nKey, v->n32 );
         break;
      }
      case KVP_NULL:
      {
         rc = kvp_add_null( w, nKey );
         break;
      }
      case KVP_TEXT:
      case KVP_BIN:
      case KVP_MSG:
      {
         LPSTR p = 0;
         ULONG cb = 0;
         rc = KVP_E_TYPE;
         if( ot4xb_conRLockC( conv, &p, &cb ) == 0 )
         {
            if( ( nType == KVP_MSG ) && !wr_msg_ok( p, cb ) ) { rc = KVP_E_FORMAT; }
            else { rc = kvp_add( w, nKey, nType, p, (uint32_t) cb ); }
            ot4xb_conUnlockC( conv );
         }
         break;
      }
   }
   return rc;
}
// ---------------------------------------------------------------------------------
// Writes the next value of a tuple, of the type its field declares (text, bin and msg are read from conv).
static int wr_put_field( kvp_writer* row, uint16_t nType, wr_value* v, ContainerHandle conv )
{
   int rc = KVP_E_TYPE;
   switch( nType )
   {
      case KVP_INT32:
      {
         rc = kvp_tuple_int32( row, v->n32 );
         break;
      }
      case KVP_INT64:
      {
         rc = kvp_tuple_int64( row, v->n64 );
         break;
      }
      case KVP_TS:
      {
         rc = kvp_tuple_ts( row, v->n64 );
         break;
      }
      case KVP_BOOL:
      {
         rc = kvp_tuple_bool( row, v->b );
         break;
      }
      case KVP_FLOAT64:
      {
         rc = kvp_tuple_float64( row, v->nd );
         break;
      }
      case KVP_DS:
      {
         rc = kvp_tuple_ds( row, v->n32 );
         break;
      }
      case KVP_TEXT:
      case KVP_BIN:
      case KVP_MSG:
      {
         LPSTR p = 0;
         ULONG cb = 0;
         if( ot4xb_conRLockC( conv, &p, &cb ) == 0 )
         {
            if( nType == KVP_TEXT )
            {
               kvp_utf8 t;
               t.p = p;
               t.len = (uint32_t) cb;
               rc = kvp_tuple_utf8( row, &t );
            }
            else if( nType == KVP_BIN )
            {
               rc = kvp_tuple_bin( row, p, (uint32_t) cb );
            }
            else if( wr_msg_ok( p, cb ) )
            {
               rc = kvp_tuple_msg( row, p, (size_t) cb );
            }
            else
            {
               rc = KVP_E_FORMAT;
            }
            ot4xb_conUnlockC( conv );
         }
         break;
      }
   }
   return rc;
}
// ---------------------------------------------------------------------------------
// wr_begin( 1 @cBuf, 2 @aStack, 3 nCommand, 4 nSizeHint ) -> lOk
// Starts a new message: drops any writer left open and keeps the buffer, which is reused. s:__m__stack__ is
// NIL while no writer is open.
static void wr_begin( XppParamList pl )
{
   TXppParamList xpp( pl, 4 );
   LONGLONG qcmd = xpp[ 3 ]->GetQWord();
   LONG nHint = xpp[ 4 ]->GetLong();
   ContainerHandle cons;
   kvp_writer w;
   wr_ctx x;
   int rc;
   if( ( qcmd < 0 ) || ( qcmd > 0xFFFFFFFFLL ) ) { xpp[ 2 ]->Put( NULLCONTAINER ); xpp[ 0 ]->PutBool( FALSE ); return; }
   if( nHint < KVP_HEADER_SIZE ) { nHint = KVP_HEADER_SIZE; }
   xpp[ 2 ]->PutNewArray( 1, 0 );                            // a new, empty stack
   cons = xpp[ 2 ]->con();
   ZeroMemory( &w, sizeof( w ) );
   wr_push( cons, W_KIND_MSG, 0, 0, &w );                      // the root, at offset 0
   if( !wr_open( &x, xpp[ 1 ]->con(), cons, W_KIND_MSG, (size_t) nHint ) )
   {
      wr_fail( cons, KVP_E_FULL );
      xpp[ 0 ]->PutBool( FALSE );
      return;
   }
   rc = kvp_begin( &x.w, x.w.buf, x.w.cap, (uint32_t) qcmd );
   wr_close( &x );
   xpp[ 0 ]->PutBool( rc == KVP_OK );
}
// ---------------------------------------------------------------------------------
// wr_add( 1 @cBuf, 2 aStack, 3 nType, 4 nKey, 5 xValue ) -> lOk
static void wr_add( XppParamList pl )
{
   TXppParamList xpp( pl, 5 );
   uint16_t nType = (uint16_t) xpp[ 3 ]->GetLong();
   uint16_t nKey = 0;
   ContainerHandle cons = xpp[ 2 ]->con();
   ContainerHandle conv = xpp[ 5 ]->con();
   wr_value v;
   wr_ctx x;
   int rc;
   if( !xpp[ 4 ]->GetUint16NumIfMask( &nKey ) ) { wr_fail( cons, KVP_E_ARGUMENT ); xpp[ 0 ]->PutBool( FALSE ); return; }
   rc = wr_value_get( nType, conv, &v );
   if( rc != KVP_OK ) { wr_fail( cons, rc ); xpp[ 0 ]->PutBool( FALSE ); return; }
   if( !wr_open( &x, xpp[ 1 ]->con(), cons, W_KIND_ITEMS, KVP_ITEM_SIZE + (size_t) v.size ) )
   {
      // no MsgStart(), a definition or a tuple is open, or the buffer cannot grow
      wr_fail( cons, wr_depth( cons ) ? ( ( wr_get( cons, wr_depth( cons ), W_KIND ) & W_KIND_ITEMS ) ? KVP_E_FULL : KVP_E_FORMAT ) : KVP_E_ARGUMENT );
      xpp[ 0 ]->PutBool( FALSE );
      return;
   }
   rc = wr_put( &x.w, nKey, nType, &v, conv );
   if( ( rc != KVP_OK ) && ( x.w.error == KVP_OK ) ) { x.w.error = rc; } // a refused value fails the writer too
   wr_close( &x );
   xpp[ 0 ]->PutBool( rc == KVP_OK );
}
// ---------------------------------------------------------------------------------
// wr_end( 1 @cBuf, 2 @aStack, 3 @nError ) -> cBytes | NIL
// Seals the message and returns it; the writer is closed whatever the result.
static void wr_end( XppParamList pl )
{
   TXppParamList xpp( pl, 3 );
   ContainerHandle cons = xpp[ 2 ]->con();
   ULONG nDepth = wr_depth( cons );
   int rc = KVP_E_ARGUMENT;
   if( ( nDepth == 1 ) && ( wr_get( cons, 1, W_ERROR ) != KVP_OK ) )
   {
      rc = (int) wr_get( cons, 1, W_ERROR );                // the first error of the sequence of adds
   }
   else if( nDepth == 1 )
   {
      wr_ctx x;
      if( wr_open( &x, xpp[ 1 ]->con(), cons, W_KIND_MSG, 0 ) )
      {
         size_t len = 0;
         rc = kvp_end( &x.w, &len );
         if( rc == KVP_OK ) { xpp[ 0 ]->PutStrLen( (LPSTR) x.w.buf, (ULONG) len ); }
         wr_close( &x );
      }
   }
   else if( nDepth > 1 )
   {
      rc = KVP_E_FORMAT;                                     // a SubMsg, TupleDef or Tuple is still open
   }
   xpp[ 2 ]->Put( NULLCONTAINER );                          // no open writer until the next MsgStart()
   xpp[ 3 ]->PutLong( rc );
}
// ---------------------------------------------------------------------------------
// wr_child_start( 1 @cBuf, 2 aStack, 3 nKind, 4 nKey, 5 nCommand ) -> lOk
// SubMsgStart( nKey, nCommand ), TupleDefStart( nKey ), TupleStart( nKey ). The new writer is pushed even
// when it fails (holding the error), so that every XxxStart() still pairs with its XxxEnd().
static void wr_child_start( XppParamList pl )
{
   TXppParamList xpp( pl, 5 );
   LONG nKind = xpp[ 3 ]->GetLong();
   ContainerHandle cons = xpp[ 2 ]->con();
   uint16_t nKey = 0;
   LONGLONG qcmd = xpp[ 5 ]->GetQWord();
   size_t cbMore = KVP_ITEM_SIZE;
   kvp_writer sub;
   wr_ctx x;
   int rc = KVP_OK;
   ZeroMemory( &sub, sizeof( sub ) );
   if( wr_depth( cons ) == 0 ) { xpp[ 0 ]->PutBool( FALSE ); return; }   // no MsgStart(): nothing to pair
   if( !xpp[ 4 ]->GetUint16NumIfMask( &nKey ) ) { rc = KVP_E_ARGUMENT; }
   if( nKind == W_KIND_SUBMSG )
   {
      cbMore += KVP_HEADER_SIZE;
      if(( qcmd < 0 ) || ( qcmd > 0xFFFFFFFFLL ) ) { rc = KVP_E_ARGUMENT; }
   }
   else if( nKind == W_KIND_TUPLEDEF )
   {
      cbMore += 4;
   }
   if( rc == KVP_OK )
   {
      if( wr_open( &x, xpp[ 1 ]->con(), cons, W_KIND_ITEMS, cbMore ) )
      {
         if( nKind == W_KIND_SUBMSG )        { rc = kvp_begin_msg( &x.w, nKey, &sub, (uint32_t) qcmd ); }
         else if( nKind == W_KIND_TUPLEDEF ) { rc = kvp_begin_tupledef( &x.w, nKey, &sub ); }
         else                                { rc = kvp_begin_tuple( &x.w, nKey, &sub ); }
         if( ( rc != KVP_OK ) && ( sub.error == KVP_OK ) ) { sub.error = rc; }
         wr_store( cons, x.idx, x.base, &x.w );
         wr_push( cons, nKind, x.base, (LONG) ( ( x.w.buf - x.base ) + x.w.len ), &sub );
         ot4xb_conUnlockC( x.conb );
         xpp[ 0 ]->PutBool( rc == KVP_OK );
         return;
      }
      // a definition or a tuple is open, or the buffer cannot grow
      rc = ( wr_get( cons, wr_depth( cons ), W_KIND ) & W_KIND_ITEMS ) ? KVP_E_FULL : KVP_E_FORMAT;
   }
   wr_fail( cons, rc );
   sub.error = rc;
   wr_push( cons, nKind, 0, wr_get( cons, wr_depth( cons ), W_BASE ), &sub );
   xpp[ 0 ]->PutBool( FALSE );
}
// ---------------------------------------------------------------------------------
// wr_child_end( 1 @cBuf, 2 aStack, 3 nKind ) -> lOk
// SubMsgEnd(), TupleDefEnd(), TupleEnd(): closes the top writer into the one below it. An XxxEnd() that does
// not match the top writer still closes it, failing the message with KVP_E_FORMAT.
static void wr_child_end( XppParamList pl )
{
   TXppParamList xpp( pl, 3 );
   LONG nKind = xpp[ 3 ]->GetLong();
   ContainerHandle cons = xpp[ 2 ]->con();
   ULONG n = wr_depth( cons );
   ContainerHandle conb = xpp[ 1 ]->con();
   kvp_writer w;
   kvp_writer sub;
   LONG nTopKind;
   LPSTR p = 0;
   LPBYTE base;
   ULONG cb = 0;
   int rc;
   if( n < 2 )                                               // only the root, or nothing, is open
   {
      wr_fail( cons, KVP_E_FORMAT );
      xpp[ 0 ]->PutBool( FALSE );
      return;
   }
   nTopKind = wr_get( cons, n, W_KIND );
   if( nTopKind != nKind ) { wr_fail( cons, KVP_E_FORMAT ); }
   if( ot4xb_conWLockC( conb, &p, &cb ) != 0 )
   {
      wr_fail( cons, KVP_E_ARGUMENT );                       // the buffer is gone: fail the top writer
      rc = (int) wr_get( cons, n, W_ERROR );                 // and pass its first error to the one below
      if( wr_get( cons, n - 1, W_ERROR ) == KVP_OK ) { wr_set( cons, n - 1, W_ERROR, (LONG) rc ); }
   }
   else
   {
      base = (LPBYTE) p;
      wr_load( cons, n, base, cb, &sub );
      wr_load( cons, n - 1, base, cb, &w );
      if( nTopKind == W_KIND_SUBMSG )        { rc = kvp_end_msg( &w, &sub ); }
      else if( nTopKind == W_KIND_TUPLEDEF ) { rc = kvp_end_tupledef( &w, &sub ); }
      else                                   { rc = kvp_end_tuple( &w, &sub ); }
      wr_store( cons, n - 1, base, &w );
      ot4xb_conUnlockC( conb );
   }
   xpp[ 2 ]->resize( n - 1 );                                // drops the top writer
   xpp[ 0 ]->PutBool( rc == KVP_OK );
}
// ---------------------------------------------------------------------------------
// wr_add_field( 1 @cBuf, 2 aStack, 3 nType, 4 cName, 5 cMeta ) -> lOk
// The next field of the open tuple definition.
static void wr_add_field( XppParamList pl )
{
   TXppParamList xpp( pl, 5 );
   ContainerHandle cons = xpp[ 2 ]->con();
   uint16_t nType = 0;
   LPSTR pName = 0;
   ULONG cbName = 0;
   ULONG cbMeta = 0;
   wr_ctx x;
   int rc = KVP_OK;
   if( !xpp[ 3 ]->CheckType( XPP_NUMERIC ) || ( xpp[ 3 ]->GetLong() < 0 ) || ( xpp[ 3 ]->GetLong() > 0xFFFF ) ) { rc = KVP_E_TYPE; }
   else { nType = (uint16_t) xpp[ 3 ]->GetLong(); }
   if( rc == KVP_OK ) { pName = xpp[ 4 ]->StrDupA( &cbName ); }   // zero-terminated copy, as kvpack wants it
   if( ( rc == KVP_OK ) && ( !pName || ( cbName == 0 ) || ( strlen( pName ) != (size_t) cbName ) ) ) { rc = KVP_E_ARGUMENT; }
   if( ( rc == KVP_OK ) && !xpp[ 5 ]->CheckType( XPP_CHARACTER ) && !xpp[ 5 ]->CheckType( XPP_UNDEF ) && ( xpp[ 5 ]->GetType() != 0 ) ) { rc = KVP_E_ARGUMENT; }
   if( ( rc == KVP_OK ) && xpp[ 5 ]->CheckType( XPP_CHARACTER ) ) { cbMeta = xpp[ 5 ]->con_size(); }
   if( rc == KVP_OK )
   {
      if( wr_open( &x, xpp[ 1 ]->con(), cons, W_KIND_TUPLEDEF, 10 + (size_t) cbName + (size_t) cbMeta ) )
      {
         rc = kvp_tupledef_add( &x.w, nType, pName, cbMeta ? xpp[ 5 ]->LockStr() : 0, (uint32_t) cbMeta );
         wr_close( &x );
      }
      else
      {
         rc = ( wr_depth( cons ) && ( wr_get( cons, wr_depth( cons ), W_KIND ) == W_KIND_TUPLEDEF ) ) ? KVP_E_FULL : KVP_E_FORMAT;
      }
   }
   if( pName ) { _xfree( (void*) pName ); }
   if( rc != KVP_OK ) { wr_fail( cons, rc ); }
   xpp[ 0 ]->PutBool( rc == KVP_OK );
}
// ---------------------------------------------------------------------------------
// wr_add_value( 1 @cBuf, 2 aStack, 3 xValue ) -> lOk
// The next value of the open tuple, converted to the type its field declares; NIL is a null.
static void wr_add_value( XppParamList pl )
{
   TXppParamList xpp( pl, 3 );
   ContainerHandle cons = xpp[ 2 ]->con();
   ContainerHandle conv = xpp[ 3 ]->con();
   BOOL bNull = xpp[ 3 ]->CheckType( XPP_UNDEF ) || ( xpp[ 3 ]->GetType() == 0 );
   wr_ctx x;
   int rc;
   if( !wr_open( &x, xpp[ 1 ]->con(), cons, W_KIND_TUPLE, KVP_TUPLE_FIELD_SIZE + ( bNull ? 0 : wr_value_room( conv ) ) ) )
   {
      rc = ( wr_depth( cons ) && ( wr_get( cons, wr_depth( cons ), W_KIND ) == W_KIND_TUPLE ) ) ? KVP_E_FULL : KVP_E_FORMAT;
      wr_fail( cons, rc );
      xpp[ 0 ]->PutBool( FALSE );
      return;
   }
   if( x.w.error != KVP_OK )
   {
      rc = x.w.error;
   }
   else if( bNull )
   {
      rc = kvp_tuple_null( &x.w );
   }
   else if( !x.w.def || ( x.w.def_pos + 2 > x.w.def_size ) )
   {
      rc = KVP_E_FORMAT;                                     // more values than fields
   }
   else
   {
      // the field at def_pos starts with its type, uint16 little-endian
      uint16_t nType = (uint16_t) ( x.w.def[ x.w.def_pos ] | ( x.w.def[ x.w.def_pos + 1 ] << 8 ) );
      wr_value v;
      rc = wr_value_get( nType, conv, &v );
      if( rc == KVP_OK ) { rc = wr_put_field( &x.w, nType, &v, conv ); }
   }
   if( ( rc != KVP_OK ) && ( x.w.error == KVP_OK ) ) { x.w.error = rc; }
   wr_close( &x );
   xpp[ 0 ]->PutBool( rc == KVP_OK );
}
// ---------------------------------------------------------------------------------
// Reading works over the bytes of the message: parse() validates them once (kvp_parse) and keeps them in
// s:__m__msg__; every later call locks them, reads the header again (kvp_header) and walks the items with
// kvpack. No C memory is kept between calls: the cursor of the walk is s:__m__pos__, the offset of the
// current item inside the data block (-1 when there is none).
#define RD_FIRST      1
#define RD_NEXT       2
#define RD_FIND       3
#define RD_FIND_NEXT  4
#define RD_KEY        1
#define RD_TYPE       2
#define RD_VALUE      3
#define RD_IS_NULL    4
#define RD_MSG        5
// ---------------------------------------------------------------------------------
// The message held by a reader: p, cb are its locked bytes, already validated by parse(), so only the
// header is read again. FALSE when there are none (no parse()) or they are not that message any more.
static BOOL rd_header( LPSTR p, ULONG cb, kvp_message* m )
{
   if( !p ) { return FALSE; }
   if( kvp_header( p, (size_t) cb, m ) != KVP_OK ) { return FALSE; }
   return ( m->len == (size_t) cb );
}
// ---------------------------------------------------------------------------------
// The item at data offset pos (the cursor of the walk); the message was validated by parse().
static int rd_item_at( const kvp_message* m, LONG pos, kvp_item* it )
{
   const uint8_t* d;
   if( ( pos < 0 ) || ( ( (size_t) pos + KVP_ITEM_SIZE ) > (size_t) m->size ) ) { return KVP_E_NOT_FOUND; }
   d = m->buf + KVP_HEADER_SIZE + pos;
   it->key   = (uint16_t) ( d[ 0 ] | ( d[ 1 ] << 8 ) );
   it->type  = (uint16_t) ( d[ 2 ] | ( d[ 3 ] << 8 ) );
   it->size  = (uint32_t) d[ 4 ] | ( (uint32_t) d[ 5 ] << 8 ) | ( (uint32_t) d[ 6 ] << 16 ) | ( (uint32_t) d[ 7 ] << 24 );
   it->value = d + KVP_ITEM_SIZE;
   it->pos   = (size_t) pos;
   if( it->size > ( m->size - (size_t) pos - KVP_ITEM_SIZE ) ) { return KVP_E_FORMAT; }
   return KVP_OK;
}
// ---------------------------------------------------------------------------------
// The nNth item (1 when less) with nKey.
static int rd_find_nth( const kvp_message* m, uint16_t nKey, LONG nNth, kvp_item* it )
{
   int rc = kvp_find( m, nKey, it );
   if( nNth < 1 ) { nNth = 1; }
   while( ( rc == KVP_OK ) && ( --nNth > 0 ) ) { rc = kvp_find_next( m, it ); }
   return rc;
}
// ---------------------------------------------------------------------------------
// A Numeric from an int64: a LONG when it fits, a double otherwise (exact up to 2^53).
static void put_int64( ContainerHandle con, int64_t v )
{
   if( ( v >= -2147483647LL - 1 ) && ( v <= 2147483647LL ) ) { _conPutNL( con, (LONG) v ); }
   else { _conPutND( con, (double) v ); }
}
// ---------------------------------------------------------------------------------
// { nLow, nHigh } from an int64: exact for any value.
static void put_int64_parts( ContainerHandle con, int64_t v )
{
   LARGE_INTEGER li;
   ContainerHandle cona = _conNewArray( 1, 2 );
   li.QuadPart = (LONGLONG) v;
   _conArrayPutNL( cona, (LONG) li.LowPart, 1, 0 );
   _conArrayPutNL( cona, (LONG) li.HighPart, 2, 0 );
   _conPut( con, cona );
   _conRelease( cona );
}
// ---------------------------------------------------------------------------------
// The Xbase++ value of an item (or of a field of a tuple) into con; a null leaves NIL. With bNum an int64 is a
// Numeric (exact up to 2^53) instead of { nLow, nHigh }, and a ts its Unix seconds instead of a FILETIME64.
static void put_value( ContainerHandle con, const kvp_item* it, BOOL bNum )
{
   _conPut( con, NULLCONTAINER );
   switch( it->type )
   {
      case KVP_INT32:
      {
         int32_t n = 0;
         kvp_int32( it, &n );
         _conPutNL( con, (LONG) n );
         return;
      }
      case KVP_INT64:
      {
         int64_t n = 0;
         kvp_int64( it, &n );
         if( bNum ) { put_int64( con, n ); }
         else { put_int64_parts( con, n ); }                 // exact; get_int64() gives the other forms
         return;
      }
      case KVP_TS:
      {
         int64_t n = 0;
         CON_PLKSTREX plk;
         ContainerHandle conft;
         LPSTR p;
         kvp_ts( it, &n );
         if( bNum ) { put_int64( con, n ); return; }
         conft = _conNewObj( "FILETIME64", NULLCONTAINER );
         if( conft == NULLCONTAINER ) { return; }
         p = _conLockStrEx_( conft, XPP_OBJECT, TRUE, &plk, TRUE );
         if( p ) { ft64_SetUnixTime64( (FILETIME*) p, (LONGLONG) n ); }
         _conUnLockStrEx_( &plk );
         _conPut( con, conft );
         _conRelease( conft );
         return;
      }
      case KVP_BOOL:
      {
         int b = 0;
         kvp_bool( it, &b );
         _conPutL( con, b ? TRUE : FALSE );
         return;
      }
      case KVP_FLOAT64:
      {
         double nd = 0.0;
         kvp_float64( it, &nd );
         _conPutND( con, nd );
         return;
      }
      case KVP_DS:
      {
         int32_t n = 0;
         char ds[ 9 ];
         int i;
         kvp_ds( it, &n );                                   // 0: the null date
         for( i = 7; i >= 0; i-- ) { ds[ i ] = ( n ? (char) ( '0' + ( n % 10 ) ) : ' ' ); n /= 10; }
         ds[ 8 ] = 0;
         _conPutDS( con, ds );
         return;
      }
      case KVP_NULL:
      {
         return;                                             // stays NIL
      }
   }
   // KVP_TEXT, KVP_BIN, and the raw bytes of a nested message, a tuple definition or a tuple
   _conPutCL( con, (LPSTR) it->value, (ULONG) it->size );
}
// ---------------------------------------------------------------------------------
// mc_parse( 1 class object, 2 cBytes, 3 @nError ) -> oKvpack | NIL
// Validates the whole message once; the new object keeps its bytes.
static void mc_parse( XppParamList pl )
{
   TXppParamList xpp( pl, 3 );
   int rc = KVP_E_ARGUMENT;
   ULONG cb = 0;
   LPSTR p = xpp[ 2 ]->LockStr( &cb );
   kvp_message m;
   if( p )
   {
      rc = kvp_parse( p, (size_t) cb, &m );
      xpp[ 2 ]->UnlockStr();                                 // validated: the object keeps a copy
      if( rc == KVP_OK )
      {
         ContainerHandle conObj = _conNew( NULLCONTAINER );
         ContainerHandle pcon[ 1 ];
         ULONG nType = 0;
         pcon[ 0 ] = xpp[ 1 ]->con();
         _conCallMethodPa( conObj, "new", 1, pcon );
         _conType( conObj, &nType );
         if( nType & XPP_OBJECT )
         {
            _conSetMember( conObj, "__m__msg__", xpp[ 2 ]->con() );
            xpp[ 0 ]->Put( conObj );
         }
         else
         {
            rc = KVP_E_ARGUMENT;
         }
         _conRelease( conObj );
      }
   }
   xpp[ 3 ]->PutLong( rc );
}
// ---------------------------------------------------------------------------------
// rd_head( 1 cMsg, 2 nWhat ) -> nCommand (1) | nItems (2) | lError (3) | cErrorText (4)
static void rd_head( XppParamList pl )
{
   TXppParamList xpp( pl, 2 );
   ULONG cb = 0;
   LPSTR p = xpp[ 1 ]->LockStr( &cb );
   if( p )
   {
      kvp_message m;
      if( rd_header( p, cb, &m ) )
      {
         switch( xpp[ 2 ]->GetLong() )
         {
            case 1:
            {
               put_int64( xpp[ 0 ]->con(), (int64_t) m.command );
               break;
            }
            case 2:
            {
               put_int64( xpp[ 0 ]->con(), (int64_t) m.nitems );
               break;
            }
            case 3:
            {
               xpp[ 0 ]->PutBool( kvp_is_error( &m ) ? TRUE : FALSE );
               break;
            }
            case 4:
            {
               kvp_utf8 t;
               if( kvp_get_utf8( &m, KVP_KEY_ERROR, &t ) == KVP_OK )
               {
                  xpp[ 0 ]->PutStrLen( (LPSTR) t.p, (ULONG) t.len );
               }
               break;
            }
         }
      }
      xpp[ 1 ]->UnlockStr();
   }
}
// ---------------------------------------------------------------------------------
// rd_get( 1 cMsg, 2 nWhat, 3 nKey, 4 nNth, 5 lNum ) -> by nWhat, of the nNth item with nKey: RD_VALUE xValue,
// RD_TYPE nType (0 when absent), RD_IS_NULL lNull, RD_MSG the bytes of a nested message (NIL for any
// other type)
static void rd_get( XppParamList pl )
{
   TXppParamList xpp( pl, 5 );
   LONG nWhat = xpp[ 2 ]->GetLong();
   uint16_t nKey = 0;
   if( nWhat == RD_TYPE ) { xpp[ 0 ]->PutLong( 0 ); }         // the answers when there is no such item
   if( nWhat == RD_IS_NULL ) { xpp[ 0 ]->PutBool( FALSE ); }
   if( xpp[ 3 ]->GetUint16NumIfMask( &nKey ) )
   {
      ULONG cb = 0;
      LPSTR p = xpp[ 1 ]->LockStr( &cb );
      if( p )
      {
         kvp_message m;
         if( rd_header( p, cb, &m ) )
         {
            kvp_item it;
            if( rd_find_nth( &m, nKey, xpp[ 4 ]->GetLong(), &it ) == KVP_OK )
            {
               switch( nWhat )
               {
                  case RD_VALUE:
                  {
                     put_value( xpp[ 0 ]->con(), &it, xpp[ 5 ]->GetBool() );
                     break;
                  }
                  case RD_TYPE:
                  {
                     xpp[ 0 ]->PutLong( (LONG) it.type );
                     break;
                  }
                  case RD_IS_NULL:
                  {
                     xpp[ 0 ]->PutBool( it.type == KVP_NULL );
                     break;
                  }
                  case RD_MSG:
                  {
                     if( it.type == KVP_MSG )
                     {
                        xpp[ 0 ]->PutStrLen( (LPSTR) it.value, (ULONG) it.size );
                     }
                     break;
                  }
               }
            }
         }
         xpp[ 1 ]->UnlockStr();
      }
   }
}
// ---------------------------------------------------------------------------------
// rd_get_int64( 1 cMsg, 2 nKey, 3 @uValue, 4 nNth ) -> nValue | uValue | NIL
// As TBinFile:GetPos(): @cValue receives the 8 bytes, @aValue receives { nLow, nHigh }, otherwise a Numeric.
static void rd_get_int64( XppParamList pl )
{
   TXppParamList xpp( pl, 4 );
   uint16_t nKey = 0;
   if( xpp[ 2 ]->GetUint16NumIfMask( &nKey ) )
   {
      ULONG cb = 0;
      LPSTR p = xpp[ 1 ]->LockStr( &cb );
      if( p )
      {
         kvp_message m;
         BOOL bOk = FALSE;
         int64_t n = 0;
         if( rd_header( p, cb, &m ) )
         {
            kvp_item it;
            if( rd_find_nth( &m, nKey, xpp[ 4 ]->GetLong(), &it ) == KVP_OK )
            {
               bOk = ( kvp_int64( &it, &n ) == KVP_OK );
            }
         }
         xpp[ 1 ]->UnlockStr();
         if( bOk )
         {
            if( xpp[ 3 ]->CheckType( XPP_CHARACTER ) )
            {
               xpp[ 3 ]->PutQWord( (LONGLONG) n );
               xpp[ 0 ]->Put( xpp[ 3 ]->con() );
            }
            else if( xpp[ 3 ]->CheckType( XPP_ARRAY ) )
            {
               put_int64_parts( xpp[ 3 ]->con(), n );
               xpp[ 0 ]->Put( xpp[ 3 ]->con() );
            }
            else
            {
               xpp[ 0 ]->PutDouble( (double) n );
            }
         }
      }
   }
}
// ---------------------------------------------------------------------------------
// rd_walk( 1 cMsg, 2 @nPos, 3 nOp, 4 nKey ) -> lOk
// Moves the cursor: RD_FIRST, RD_NEXT, RD_FIND (first item with nKey), RD_FIND_NEXT (next one with the key of
// the current item). The cursor is left at -1 when there is no such item.
static void rd_walk( XppParamList pl )
{
   TXppParamList xpp( pl, 4 );
   LONG nPos = -1;
   ULONG cb = 0;
   LPSTR p = xpp[ 1 ]->LockStr( &cb );
   if( p )
   {
      kvp_message m;
      if( rd_header( p, cb, &m ) )
      {
         kvp_item it;
         int rc = KVP_E_ARGUMENT;
         ZeroMemory( &it, sizeof( it ) );
         switch( xpp[ 3 ]->GetLong() )
         {
            case RD_FIRST:
            {
               rc = kvp_first( &m, &it );
               break;
            }
            case RD_NEXT:
            {
               rc = rd_item_at( &m, xpp[ 2 ]->GetLong(), &it );
               if( rc == KVP_OK ) { rc = kvp_next( &m, &it ); }
               break;
            }
            case RD_FIND:
            {
               uint16_t nKey = 0;
               if( xpp[ 4 ]->GetUint16NumIfMask( &nKey ) ) { rc = kvp_find( &m, nKey, &it ); }
               break;
            }
            case RD_FIND_NEXT:
            {
               rc = rd_item_at( &m, xpp[ 2 ]->GetLong(), &it );
               if( rc == KVP_OK ) { rc = kvp_find_next( &m, &it ); }
               break;
            }
         }
         if( rc == KVP_OK ) { nPos = (LONG) it.pos; }
      }
      xpp[ 1 ]->UnlockStr();
   }
   xpp[ 2 ]->PutLong( nPos );
   xpp[ 0 ]->PutBool( nPos >= 0 );
}
// ---------------------------------------------------------------------------------
// rd_item( 1 cMsg, 2 nPos, 3 nWhat, 4 lNum ) -> of the current item: RD_KEY nKey, RD_TYPE nType, RD_VALUE
// xValue, RD_IS_NULL lNull, RD_MSG the bytes of a nested message; NIL (0, .F.) when the cursor is on no item
static void rd_item( XppParamList pl )
{
   TXppParamList xpp( pl, 4 );
   LONG nWhat = xpp[ 3 ]->GetLong();
   ULONG cb = 0;
   LPSTR p = 0;
   if( ( nWhat == RD_KEY ) || ( nWhat == RD_TYPE ) ) { xpp[ 0 ]->PutLong( 0 ); }   // the answers when the
   if( nWhat == RD_IS_NULL ) { xpp[ 0 ]->PutBool( FALSE ); }                      // cursor is on no item
   p = xpp[ 1 ]->LockStr( &cb );
   if( p )
   {
      kvp_message m;
      if( rd_header( p, cb, &m ) )
      {
         kvp_item it;
         if( rd_item_at( &m, xpp[ 2 ]->GetLong(), &it ) == KVP_OK )
         {
            switch( nWhat )
            {
               case RD_KEY:
               {
                  xpp[ 0 ]->PutLong( (LONG) it.key );
                  break;
               }
               case RD_TYPE:
               {
                  xpp[ 0 ]->PutLong( (LONG) it.type );
                  break;
               }
               case RD_VALUE:
               {
                  put_value( xpp[ 0 ]->con(), &it, xpp[ 4 ]->GetBool() );
                  break;
               }
               case RD_IS_NULL:
               {
                  xpp[ 0 ]->PutBool( it.type == KVP_NULL );
                  break;
               }
               case RD_MSG:
               {
                  if( it.type == KVP_MSG )
                  {
                     xpp[ 0 ]->PutStrLen( (LPSTR) it.value, (ULONG) it.size );
                  }
                  break;
               }
            }
         }
      }
      xpp[ 1 ]->UnlockStr();
   }
}
// ---------------------------------------------------------------------------------
// rd_tupledef( 1 cMsg, 2 nKey ) -> { { cName, nType, cMeta }, ... } | NIL
// The fields of the tuple definition under nKey; NIL when the key holds none.
static void rd_tupledef( XppParamList pl )
{
   TXppParamList xpp( pl, 2 );
   uint16_t nKey = 0;
   if( xpp[ 2 ]->GetUint16NumIfMask( &nKey ) )
   {
      ULONG cb = 0;
      LPSTR p = xpp[ 1 ]->LockStr( &cb );
      if( p )
      {
         kvp_message m;
         if( rd_header( p, cb, &m ) )
         {
            kvp_tupledef def;
            if( kvp_get_tupledef( &m, nKey, &def ) == KVP_OK )
            {
               xpp[ 0 ]->PutNewArray( 1, (ULONG) def.nfields );
               ContainerHandle cona = xpp[ 0 ]->con();
               uint32_t i;
               for( i = 0; i < def.nfields; i++ )
               {
                  kvp_field f;
                  if( kvp_tupledef_field( &def, i, &f ) != KVP_OK )
                  {
                     break;
                  }
                  ContainerHandle conf = _conNewArray( 1, 3 );
                  _conArrayPutCL( conf, (LPSTR) f.name.p, (ULONG) f.name.len, 1, 0 );
                  _conArrayPutNL( conf, (LONG) f.type, 2, 0 );
                  _conArrayPutCL( conf, (LPSTR) ( f.meta.p ? f.meta.p : "" ), (ULONG) f.meta.len, 3, 0 );
                  _conArrayPut( cona, conf, i + 1, 0 );
                  _conRelease( conf );
               }
            }
         }
         xpp[ 1 ]->UnlockStr();
      }
   }
}
// ---------------------------------------------------------------------------------
// rd_tuples( 1 cMsg, 2 nKey, 3 lNum ) -> { { x1, ..., xn }, ... } | NIL
// The tuples under nKey, one array of values per tuple in the order of the fields (a null field is NIL);
// NIL when the key holds no tuple definition, an empty array when it holds one with no tuples.
static void rd_tuples( XppParamList pl )
{
   TXppParamList xpp( pl, 3 );
   BOOL bNum = xpp[ 3 ]->GetBool();
   uint16_t nKey = 0;
   if( xpp[ 2 ]->GetUint16NumIfMask( &nKey ) )
   {
      ULONG cb = 0;
      LPSTR p = xpp[ 1 ]->LockStr( &cb );
      if( p )
      {
         kvp_message m;
         if( rd_header( p, cb, &m ) )
         {
            kvp_tupledef def;
            if( kvp_get_tupledef( &m, nKey, &def ) == KVP_OK )
            {
               kvp_item row;
               ULONG nRows = 0;
               for( row = def.item; kvp_tuple_next( &m, &row ) == KVP_OK; ) { nRows++; }
               xpp[ 0 ]->PutNewArray( 1, nRows );
               ContainerHandle cona = xpp[ 0 ]->con();
               ContainerHandle conv = _conNew( NULLCONTAINER );
               nRows = 0;
               for( row = def.item; kvp_tuple_next( &m, &row ) == KVP_OK; )
               {
                  ContainerHandle conr = _conNewArray( 1, (ULONG) def.nfields );
                  uint32_t i;
                  for( i = 0; i < def.nfields; i++ )
                  {
                     kvp_item f;
                     if( kvp_tuple_field( &def, &row, i, &f ) != KVP_OK )
                     {
                        break;
                     }
                     put_value( conv, &f, bNum );
                     _conArrayPut( conr, conv, i + 1, 0 );
                  }
                  nRows++;
                  _conArrayPut( cona, conr, nRows, 0 );
                  _conRelease( conr );
               }
               _conRelease( conv );
            }
         }
         xpp[ 1 ]->UnlockStr();
      }
   }
}
// ---------------------------------------------------------------------------------
// mc_error_reply( 1 nCommand, 2 cText ) -> cBytes | NIL
// A whole error reply: the command number and the text under key 0.
static void mc_error_reply( XppParamList pl )
{
   TXppParamList xpp( pl, 2 );
   LONGLONG qcmd = xpp[ 1 ]->GetQWord();
   ULONG cb = 0;
   LPSTR p = xpp[ 2 ]->LockStr( &cb );
   size_t cap;
   LPBYTE buf;
   kvp_writer w;
   kvp_utf8 t;
   size_t len = 0;
   if( !p || ( qcmd < 0 ) || ( qcmd > 0xFFFFFFFFLL ) ) { return; }
   cap = kvp_room( 1, (size_t) cb );
   buf = (LPBYTE) _xgrab( (UINT) cap );
   t.p = p;
   t.len = (uint32_t) cb;
   if( ( kvp_begin( &w, buf, cap, (uint32_t) qcmd ) == KVP_OK ) && ( kvp_add_utf8( &w, KVP_KEY_ERROR, &t ) == KVP_OK ) &&
       ( kvp_end( &w, &len ) == KVP_OK ) )
   {
      xpp[ 0 ]->PutStrLen( (LPSTR) buf, (ULONG) len );
   }
   _xfree( (void*) buf );
}
// ---------------------------------------------------------------------------------
// mc_error_str( 1 nError ) -> cText
static void mc_error_str( XppParamList pl )
{
   TXppParamList xpp( pl, 1 );
   xpp[ 0 ]->PutStr( (LPSTR) kvp_error_str( (int) xpp[ 1 ]->GetLong() ) );
}
// ---------------------------------------------------------------------------------
// mc_type_str( 1 nType ) -> cText
static void mc_type_str( XppParamList pl )
{
   TXppParamList xpp( pl, 1 );
   xpp[ 0 ]->PutStr( (LPSTR) kvp_type_str( (uint16_t) xpp[ 1 ]->GetLong() ) );
}
// ---------------------------------------------------------------------------------
/*{{begin-class}}*/
/*{{class-name_: kvpack
            | _slug_: kvpack
            | class-function: KVPACK
            | category: serialization/kvpack
            | desc: Xbase++ class over the kvpack C writer and reader (github.com/pablo-botella/kvpack): a
              message is a command number plus a flat list of typed key/value items. The class writes and
              reads the primitive types; keys are numbers 0 to 65535 and may repeat (a list).
            | note: Writing mirrors the C writer: MsgStart(), one add_*() per item, MsgEnd(). The message is
              written in place into an internal buffer that grows as needed, and no C memory is kept between
              calls. Errors are sticky: once an add fails (a value of the wrong type, a key out of range, no
              MsgStart()) the message is failed, every later add returns .F. and MsgEnd() returns NIL with the
              first error, so a sequence of adds can be checked once at the end.
            | note: Nested messages and tuples open and close in pairs: SubMsgStart() / SubMsgEnd(),
              TupleDefStart() / TupleDefEnd(), TupleStart() / TupleEnd(). While one is open the add methods
              go into it, and an XxxEnd() that does not match the last XxxStart() fails the message with
              KVP_E_FORMAT.
            | note: Xbase++ form of each type. int32: Numeric. int64: { nLow, nHigh } (exact for any
              value) when read, any 64-bit form of ot4xb when written ({ nLow, nHigh }, a Numeric exact up
              to 2^53, an 8-byte Character, an 8-byte GWST object such as LARGE_INTEGER); get_int64() reads
              it in the other forms. ts: a FILETIME64 object (or any FILETIME64 extended pointer), or the
              Unix seconds as a Numeric, when written; a FILETIME64 object when read; the wire holds Unix
              seconds, so fractions of a second are dropped. get(), item_value() and tuples() take a last
              lNum: with .T. an int64 reads as a Numeric (exact up to 2^53) and a ts as its Unix seconds,
              the forms of the classes kvpack generates. text: Character with the UTF-8 bytes (code page
              conversion is the caller's). bin:
              Character. bool: Logical. float64: Numeric. ds: Date when read; a Date or a Character with its
              8 digits yyyymmdd when written (an empty date, or one that is no calendar day, is the null
              date). null: NIL.
            | note: Reading works over the bytes: parse() validates them once and the object keeps them.
              They are read by key (get(), get_type(), is_null(), get_msg()), by walking the items with a
              cursor (item_first(), item_next(), item_find(), item_find_next() and the item_*() readers of
              the current item), and as tuples (tupledef(), tuples()). A nested message is read as a new
              object of its own.
            | note: The __m__* instance variables are internal state, not meant to be manipulated outside the
              class; they are registered EXPORTED only because Xbase++ does not allow HIDDEN or PROTECTED
              instance or class variables to be manipulated from outside the class scope, where the code-block
              methods run.
            | example: ```
              local o := kvpack():new()
              local cBytes, nError, o2

              o:MsgStart( 1 )
              o:add_int32( 1, 42 )
              o:add_text( 2, "bob" )
              o:add_ds( 3, Date() )
              cBytes := o:MsgEnd( @nError )

              o2 := kvpack():parse( cBytes, @nError )
              ? o2:command(), o2:get( 1 ), o2:get( 2 ), o2:get( 3 )

              o2:item_first()
              while o2:item_type() != 0
                 ? o2:item_key(), kvpack():type_str( o2:item_type() ), o2:item_value()
                 o2:item_next()
              end
              ```
   | _kw_: kvpack, Class
   }}*/
static void create_class( XppParamList pl )
{
   ContainerHandle conco = _conClsObj( "KVPACK" );
   if( conco == NULLCONTAINER )
   {
      TXbClass* pc = new TXbClass; pc->ClassName( "KVPACK" );
      /*{{|:**BEGIN CLASS  kvpack** }}*/
      pc->EXPORTED();
      /*{{|ivar_: - VAR __m__buf__
               | desc_: Buffer the message is written into; it grows as needed and is reused by the next
                 MsgStart().
               | note: Internal state, not meant to be manipulated outside the class.
      }}*/
      pc->Var( "__m__buf__" );
      /*{{|ivar_: - VAR __m__stack__
               | desc_: The open writers, root first, each one as an array of offsets into the buffer; NIL
                 when no message is being written.
               | note: Internal state, not meant to be manipulated outside the class.
      }}*/
      pc->Var( "__m__stack__" );
      /*{{|ivar_: - VAR __m__msg__
               | desc_: The bytes of a parsed message, validated by parse(); NIL when there is none.
               | note: Internal state, not meant to be manipulated outside the class.
      }}*/
      pc->Var( "__m__msg__" );
      /*{{|ivar_: - VAR __m__pos__
               | desc_: The cursor of the walk: offset of the current item inside the data of the parsed
                 message, -1 when it is on no item.
               | note: Internal state, not meant to be manipulated outside the class.
      }}*/
      pc->Var( "__m__pos__" );

      /*{{|method_: - `METHOD new()`
               | return: oKvpack
               | desc_: Calls kvpack_init to initialize the object.
      }}*/
      pc->MethodCB( "init", "{|s| s:kvpack_init() , s }" );
      /*{{|method_: - `METHOD kvpack_init()`
               | return: Self
               | desc_: Leaves the object with no message being written and no parsed message.
      }}*/
      pc->MethodCB( "kvpack_init", "{|s| s:__m__buf__ := NIL ,"
                                   " s:__m__stack__ := NIL ,"
                                   " s:__m__msg__ := NIL ,"
                                   " s:__m__pos__ := -1 ,"
                                   " s }" );
      // ----- writing
      /*{{|method_: - `METHOD MsgStart( nCommand, [nSizeHint] )`
               | return: lOk
               | desc_: Starts a new message with the command number nCommand (0 to 4294967295). Any message
                 left unfinished is dropped. nSizeHint, when given, is the size in bytes the buffer is made
                 ready for; it grows anyway when an add needs more room.
      }}*/
      pc->Method_cbbs( "MsgStart", "{|s,c,n| XbFpCall(%i,@s:__m__buf__,@s:__m__stack__,c,n) }", wr_begin );
      /*{{|method_: - `METHOD add_int32( nKey, nValue )`
               | return: lOk
               | desc_: Adds a 32-bit signed integer. .F. when nKey or nValue are not valid, or the message
                 has already failed.
      }}*/
      pc->Method_cbbs( "add_int32", "{|s,k,v| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i,k,v) }", wr_add, KVP_INT32 );
      /*{{|method_: - `METHOD add_int64( nKey, aParts | nValue | cInt64 | oLargeInteger )`
               | return: lOk
               | desc_: Adds a 64-bit signed integer: { nLow, nHigh } (exact for any value, the form read
                 back), a Numeric (exact up to 2^53), an 8-byte Character or an 8-byte GWST object such as
                 LARGE_INTEGER.
      }}*/
      pc->Method_cbbs( "add_int64", "{|s,k,v| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i,k,v) }", wr_add, KVP_INT64 );
      /*{{|method_: - `METHOD add_ts( nKey, oFileTime64 | nUnixSeconds )`
               | return: lOk
               | desc_: Adds a timestamp from a FILETIME64 object or any FILETIME64 extended pointer (8-byte
                 Character, { low, high } array), or from a Numeric: the Unix seconds themselves. It travels
                 as Unix seconds (UTC); fractions of a second are dropped.
      }}*/
      pc->Method_cbbs( "add_ts", "{|s,k,v| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i,k,v) }", wr_add, KVP_TS );
      /*{{|method_: - `METHOD add_text( nKey, cUtf8 )`
               | return: lOk
               | desc_: Adds a text; the bytes go as they are and must be UTF-8.
      }}*/
      pc->Method_cbbs( "add_text", "{|s,k,v| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i,k,v) }", wr_add, KVP_TEXT );
      /*{{|method_: - `METHOD add_bin( nKey, cBytes )` | return: lOk | desc_: Adds raw bytes. }}*/
      pc->Method_cbbs( "add_bin", "{|s,k,v| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i,k,v) }", wr_add, KVP_BIN );
      /*{{|method_: - `METHOD add_bool( nKey, lValue )` | return: lOk | desc_: Adds a logical. }}*/
      pc->Method_cbbs( "add_bool", "{|s,k,v| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i,k,v) }", wr_add, KVP_BOOL );
      /*{{|method_: - `METHOD add_float64( nKey, nValue )` | return: lOk | desc_: Adds a double. }}*/
      pc->Method_cbbs( "add_float64", "{|s,k,v| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i,k,v) }", wr_add, KVP_FLOAT64 );
      /*{{|method_: - `METHOD add_ds( nKey, dDate | cDate )`
               | return: lOk
               | desc_: Adds a calendar day: a Date, or a Character with its 8 digits yyyymmdd and any
                 separators ("20261124", "2026-11-24" as it comes in a JSON). An empty date, a text without
                 exactly 8 digits or one that is no calendar day is the null date.
      }}*/
      pc->Method_cbbs( "add_ds", "{|s,k,v| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i,k,v) }", wr_add, KVP_DS );
      /*{{|method_: - `METHOD add_null( nKey )`
               | return: lOk
               | desc_: Adds a null: the key is present and has no value.
      }}*/
      pc->Method_cbbs( "add_null", "{|s,k| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i,k) }", wr_add, KVP_NULL );
      /*{{|method_: - `METHOD add_msg( nKey, cMsg )`
               | return: lOk
               | desc_: Nests a whole message already built (the bytes another MsgEnd() returned). Bytes that
                 are not one whole message fail the message with KVP_E_FORMAT: every reader would refuse it.
      }}*/
      pc->Method_cbbs( "add_msg", "{|s,k,v| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i,k,v) }", wr_add, KVP_MSG );
      // ----- nested message
      /*{{|method_: - `METHOD SubMsgStart( nKey, nCommand )`
               | return: lOk
               | desc_: Opens a nested message under nKey, written in place: the add_*() that follow go into
                 it, until SubMsgEnd(). Nested messages may nest further.
      }}*/
      pc->Method_cbbs( "SubMsgStart", "{|s,k,c| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i,k,c) }", wr_child_start, W_KIND_SUBMSG );
      /*{{|method_: - `METHOD SubMsgEnd()`
               | return: lOk
               | desc_: Closes the nested message opened by the last SubMsgStart() into the message around it.
      }}*/
      pc->Method_cbbs( "SubMsgEnd", "{|s| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i) }", wr_child_end, W_KIND_SUBMSG );
      // ----- tuples
      /*{{|method_: - `METHOD TupleDefStart( nKey )`
               | return: lOk
               | desc_: Opens the definition of the tuples that will follow under nKey (at most one per key).
                 Its fields are given in order with TupleDefField(), and it is closed with TupleDefEnd().
      }}*/
      pc->Method_cbbs( "TupleDefStart", "{|s,k| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i,k) }", wr_child_start, W_KIND_TUPLEDEF );
      /*{{|method_: - `METHOD TupleDefField( nType, cName, [cMeta] )`
               | return: lOk
               | desc_: Adds the next field of the open tuple definition: its KVP_* type (int32 to ds), a
                 name unique in the definition, and optional meta bytes of the application's.
      }}*/
      pc->Method_cbbs( "TupleDefField", "{|s,t,n,m| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,t,n,m) }", wr_add_field );
      /*{{|method_: - `METHOD TupleDefEnd()`
               | return: lOk
               | desc_: Closes the tuple definition. The tuples of its key must follow it, with no other item in
                 between.
      }}*/
      pc->Method_cbbs( "TupleDefEnd", "{|s| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i) }", wr_child_end, W_KIND_TUPLEDEF );
      /*{{|method_: - `METHOD TupleStart( nKey )`
               | return: lOk
               | desc_: Opens a tuple under nKey, right after its definition or another tuple of the same key.
                 Its values are given with TupleValue(), one per field in the order of the definition, and it
                 is closed with TupleEnd().
      }}*/
      pc->Method_cbbs( "TupleStart", "{|s,k| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i,k) }", wr_child_start, W_KIND_TUPLE );
      /*{{|method_: - `METHOD TupleValue( xValue )`
               | return: lOk
               | desc_: Adds the next value of the open tuple, in the Xbase++ form of the type its field
                 declares (the same forms as the add_*() methods; a msg field takes one whole message, as
                 add_msg()); NIL is a null.
      }}*/
      pc->Method_cbbs( "TupleValue", "{|s,v| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,v) }", wr_add_value );
      /*{{|method_: - `METHOD TupleEnd()`
               | return: lOk
               | desc_: Closes the tuple; it must hold exactly one value per field of the definition.
      }}*/
      pc->Method_cbbs( "TupleEnd", "{|s| XbFpCall(%i,@s:__m__buf__,s:__m__stack__,%i) }", wr_child_end, W_KIND_TUPLE );
      // ----- end of the message
      /*{{|method_: - `METHOD MsgEnd( [@nError] )`
               | return: `cBytes | NIL`
               | desc_: Seals the message (item count, size and crc32 in the header) and returns its bytes.
                 NIL on failure, with the kvpack error code (negative) in nError: the first error of the
                 sequence, KVP_E_ARGUMENT without MsgStart(), KVP_E_FORMAT while a SubMsg, TupleDef or Tuple
                 is still open; 0 on success. The message is closed either way: the next one starts with
                 MsgStart().
      }}*/
      pc->Method_cbbs( "MsgEnd", "{|s,e| XbFpCall(%i,@s:__m__buf__,@s:__m__stack__,@e) }", wr_end );
      /*{{|method_: - `METHOD error()`
               | return: nError
               | desc_: The first error of the writer open on top (the message, or the SubMsg, TupleDef or Tuple
                 open inside it); 0 while it is fine, or when nothing is being written. An error inside reaches
                 the message when its XxxEnd() closes it.
      }}*/
      pc->MethodCB( "error", "{|s| iif( s:__m__stack__ == NIL , 0 , ATail( s:__m__stack__ )[ 5 ] ) }" );
      // ----- reading: the message
      /*{{|method_: - `METHOD command()`
               | return: `nCommand | NIL`
               | desc_: Returns the command number of the parsed message; NIL when there is none.
      }}*/
      pc->Method_cbbs( "command", "{|s| XbFpCall(%i,s:__m__msg__,1) }", rd_head );
      /*{{|method_: - `METHOD count()`
               | return: `nItems | NIL`
               | desc_: Returns the number of items of the parsed message (a nested message counts as one).
      }}*/
      pc->Method_cbbs( "count", "{|s| XbFpCall(%i,s:__m__msg__,2) }", rd_head );
      /*{{|method_: - `METHOD bytes()`
               | return: `cBytes | NIL`
               | desc_: Returns the bytes of the parsed message, as parse() got them.
      }}*/
      pc->MethodCB( "bytes", "{|s| s:__m__msg__ }" );
      /*{{|method_: - `METHOD is_error()`
               | return: lError
               | desc_: .T. when the parsed message is an error reply: it carries a text under key 0.
      }}*/
      pc->Method_cbbs( "is_error", "{|s| ( XbFpCall(%i,s:__m__msg__,3) == .T. ) }", rd_head );
      /*{{|method_: - `METHOD error_text()`
               | return: `cText | NIL`
               | desc_: Returns the text of an error reply (key 0, UTF-8); NIL when the message is no error.
      }}*/
      pc->Method_cbbs( "error_text", "{|s| XbFpCall(%i,s:__m__msg__,4) }", rd_head );
      // ----- reading: by key
      /*{{|method_: - `METHOD get( nKey, [nNth], [lNum] )`
               | return: `xValue | NIL`
               | desc_: Returns the value of the nNth item (1 when omitted) with nKey, or NIL when there is
                 none. A null also reads as NIL: is_null() tells them apart. A nested message, a tuple
                 definition or a tuple are returned as their bytes: get_msg(), tupledef() and tuples() read
                 them. With lNum .T. an int64 reads as a Numeric (exact up to 2^53) and a ts as its Unix
                 seconds.
      }}*/
      pc->Method_cbbs( "get", "{|s,k,n,l| XbFpCall(%i,s:__m__msg__,%i,k,n,l) }", rd_get, RD_VALUE );
      /*{{|method_: - `METHOD get_int64( nKey, [@uValue], [nNth] )`
               | return: `nValue | uValue | NIL`
               | desc_: Reads the nNth (1 when omitted) int64 item with nKey in another form than the
                 { nLow, nHigh } of get(), like TBinFile:GetPos(). Called without uValue it returns the value as
                 a Numeric (exact up to 2^53). When uValue is passed by reference holding a Character value it
                 receives the 8-byte binary value; holding an Array it receives { nLow, nHigh }. In both
                 by-reference forms the updated uValue is also the return value. NIL when the item is absent
                 or no int64.
      }}*/
      pc->Method_cbbs( "get_int64", "{|s,k,u,n| XbFpCall(%i,s:__m__msg__,k,@u,n) }", rd_get_int64 );
      /*{{|method_: - `METHOD get_type( nKey, [nNth] )`
               | return: nType
               | desc_: Returns the KVP_* type of the nNth item (1 when omitted) with nKey, 0 when absent.
      }}*/
      pc->Method_cbbs( "get_type", "{|s,k,n| XbFpCall(%i,s:__m__msg__,%i,k,n) }", rd_get, RD_TYPE );
      /*{{|method_: - `METHOD is_null( nKey, [nNth] )`
               | return: lNull
               | desc_: .T. when the nNth item (1 when omitted) with nKey is a null; .F. when it has a value
                 or is absent.
      }}*/
      pc->Method_cbbs( "is_null", "{|s,k,n| XbFpCall(%i,s:__m__msg__,%i,k,n) }", rd_get, RD_IS_NULL );
      /*{{|method_: - `METHOD get_msg( nKey, [nNth], [@nError] )`
               | return: `oKvpack | NIL`
               | desc_: Returns the nested message of the nNth item (1 when omitted) with nKey as a new object
                 to read, as parse() gives it. NIL when the item is absent or no nested message.
      }}*/
      pc->Method_cbbs( "get_msg", "{|s,k,n,e| KVPACK():parse( XbFpCall(%i,s:__m__msg__,%i,k,n) , @e ) }", rd_get, RD_MSG );
      // ----- reading: the walk
      /*{{|method_: - `METHOD item_first()`
               | return: lOk
               | desc_: Puts the cursor on the first item of the message; .F. when it has none. The item_*()
                 methods below read the item under the cursor.
      }}*/
      pc->Method_cbbs( "item_first", "{|s| XbFpCall(%i,s:__m__msg__,@s:__m__pos__,%i) }", rd_walk, RD_FIRST );
      /*{{|method_: - `METHOD item_next()`
               | return: lOk
               | desc_: Moves the cursor to the next item; .F. at the end, the cursor then being on no item.
      }}*/
      pc->Method_cbbs( "item_next", "{|s| XbFpCall(%i,s:__m__msg__,@s:__m__pos__,%i) }", rd_walk, RD_NEXT );
      /*{{|method_: - `METHOD item_find( nKey )`
               | return: lOk
               | desc_: Puts the cursor on the first item with nKey; .F. when there is none.
      }}*/
      pc->Method_cbbs( "item_find", "{|s,k| XbFpCall(%i,s:__m__msg__,@s:__m__pos__,%i,k) }", rd_walk, RD_FIND );
      /*{{|method_: - `METHOD item_find_next()`
               | return: lOk
               | desc_: Moves the cursor to the next item with the key of the current one (a list); .F. when
                 there is no more.
      }}*/
      pc->Method_cbbs( "item_find_next", "{|s| XbFpCall(%i,s:__m__msg__,@s:__m__pos__,%i) }", rd_walk, RD_FIND_NEXT );
      /*{{|method_: - `METHOD item_key()` | return: nKey | desc_: The key of the current item; 0 when the cursor is on no item. }}*/
      pc->Method_cbbs( "item_key", "{|s| XbFpCall(%i,s:__m__msg__,s:__m__pos__,%i) }", rd_item, RD_KEY );
      /*{{|method_: - `METHOD item_type()` | return: nType | desc_: The KVP_* type of the current item; 0 when the cursor is on no item. }}*/
      pc->Method_cbbs( "item_type", "{|s| XbFpCall(%i,s:__m__msg__,s:__m__pos__,%i) }", rd_item, RD_TYPE );
      /*{{|method_: - `METHOD item_value( [lNum] )`
               | return: `xValue | NIL`
               | desc_: The value of the current item, as get() gives it.
      }}*/
      pc->Method_cbbs( "item_value", "{|s,l| XbFpCall(%i,s:__m__msg__,s:__m__pos__,%i,l) }", rd_item, RD_VALUE );
      /*{{|method_: - `METHOD item_is_null()` | return: lNull | desc_: .T. when the current item is a null. }}*/
      pc->Method_cbbs( "item_is_null", "{|s| XbFpCall(%i,s:__m__msg__,s:__m__pos__,%i) }", rd_item, RD_IS_NULL );
      /*{{|method_: - `METHOD item_msg( [@nError] )`
               | return: `oKvpack | NIL`
               | desc_: The nested message of the current item as a new object to read; NIL when the current
                 item is no nested message.
      }}*/
      pc->Method_cbbs( "item_msg", "{|s,e| KVPACK():parse( XbFpCall(%i,s:__m__msg__,s:__m__pos__,%i) , @e ) }", rd_item, RD_MSG );
      // ----- reading: tuples
      /*{{|method_: - `METHOD tupledef( nKey )`
               | return: `aFields | NIL`
               | desc_: The fields of the tuple definition under nKey, in order, as { { cName, nType, cMeta },
                 ... }; NIL when the key holds none.
      }}*/
      pc->Method_cbbs( "tupledef", "{|s,k| XbFpCall(%i,s:__m__msg__,k) }", rd_tupledef );
      /*{{|method_: - `METHOD tuples( nKey, [lNum] )`
               | return: `aRows | NIL`
               | desc_: The tuples under nKey, one array of values per tuple in the order of the fields of the
                 definition: { { x1, ..., xn }, ... }; a null field is NIL. An empty array when the
                 definition has no tuples, NIL when the key holds no definition. lNum as in get().
      }}*/
      pc->Method_cbbs( "tuples", "{|s,k,l| XbFpCall(%i,s:__m__msg__,k,l) }", rd_tuples );
      /*{{|class-method_: - CLASS METHOD parse( cBytes, [@nError] )
               | return: `oKvpack | NIL`
               | desc_: Validates the message (header, every item and the crc32) and returns a new object that
                 keeps its bytes, to read them. NIL on failure, with the kvpack error code (negative) in
                 nError; 0 on success.
      }}*/
      pc->ClassMethod_cbbs( "parse", "{|s,c,e| XbFpCall(%i,s,c,@e) }", mc_parse );
      /*{{|class-method_: - CLASS METHOD error_reply( nCommand, cText )
               | return: `cBytes | NIL`
               | desc_: Returns a whole error reply: a message with the command number nCommand and the text
                 cText (UTF-8) under key 0, which is_error() and error_text() read. NIL when nCommand or cText
                 are not valid.
      }}*/
      pc->ClassMethod_cbbs( "error_reply", "{|s,c,t| XbFpCall(%i,c,t) }", mc_error_reply );
      /*{{|class-method_: - CLASS METHOD error_str( nError )
               | return: cText
               | desc_: Returns the name of a kvpack error code.
      }}*/
      pc->ClassMethod_cbbs( "error_str", "{|s,n| XbFpCall(%i,n) }", mc_error_str );
      /*{{|class-method_: - CLASS METHOD type_str( nType )
               | return: cText
               | desc_: Returns the name of a KVP_* type.
      }}*/
      pc->ClassMethod_cbbs( "type_str", "{|s,n| XbFpCall(%i,n) }", mc_type_str );
      // -----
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
_XPP_REG_FUN_( KVPACK )
{
   kvpack::create_class( pl ); // class documented with this static function
}
// -----------------------------------------------------------------------------------------------------------------
