//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// What every .kvp has in common: the format, and the classes that write and read a message. It knows
// nothing of any message. Include ot4xb_api.h before
// -----------------------------------------------------------------------------------------------------------------
#pragma once
// -----------------------------------------------------------------------------------------------------------------
// The format. Everything starts at a multiple of 8: a value is followed by zeros up to the next one
// -----------------------------------------------------------------------------------------------------------------
#define KVP_MAX_DEPTH     64            // messages inside messages, the outer one counted
#define KVP_PADDED( cb )  ( ( ( cb ) + 7 ) & ~7 )

struct KVP_HEADER                       // 24 bytes, and the items
{
   BYTE  magic[3];                      // "KVP"
   BYTE  version;                       // 2
   WORD  wcommand;
   WORD  wservice;
   DWORD nitems;
   DWORD size;                          // bytes after the header
   DWORD crc32;                         // of those bytes
   DWORD reserved_1;                    // 0
};

struct KVP_ITEM                         // 8 bytes, and the value
{
   WORD  key;
   WORD  type;
   DWORD size;                          // of the value, without the zeros that follow it

   LPBYTE    data( void ){ return (LPBYTE) ( this + 1 ); }
   KVP_ITEM* next( void ){ return (KVP_ITEM*) ( data() + KVP_PADDED( size ) ); }
};

struct KVP_FIELD                        // a column in a definition of tuples: 8 bytes, the name and the meta
{
   WORD  type;
   WORD  cbName;
   DWORD cbMeta;
};

enum { KVP_INT32 = 1, KVP_INT64, KVP_TS, KVP_TEXT, KVP_BIN, KVP_MSG, KVP_BOOL, KVP_FLOAT64, KVP_DS, KVP_NULL,
       KVP_TUPLEDEF, KVP_TUPLE };

enum { KVP_OK = 0, KVP_E_ARGUMENT = -1, KVP_E_MAGIC = -2, KVP_E_VERSION = -3, KVP_E_TRUNCATED = -4,
       KVP_E_FORMAT = -5, KVP_E_CRC = -6, KVP_E_FULL = -7, KVP_E_NOT_FOUND = -8, KVP_E_TYPE = -9,
       KVP_E_MISSING = -10, KVP_E_REPLY = -11 };
// -----------------------------------------------------------------------------------------------------------------
// _xgrab gives the memory zeroed: the zeros after a value are never written. The first error stays in m_error, and
// from then on nothing is added
class OT4XB_API TKvpWriter : public xstream_t
{
   public:
       LONG m_error;                    // KVP_OK when there is none
       // ---------------------------------------------------------------------------------
       TKvpWriter( WORD wcommand , WORD wservice = 0 );
       // ---------------------------------------------------------------------------------
       KVP_HEADER* header( void );
       void        fail( LONG nError );
       // an item more: its value, to be filled with cb bytes, or 0 when there is an error
       LPBYTE      add( WORD key , WORD type , DWORD cb );
       // the same with the value in p. A message inside this one is another TKvpWriter, sealed: its m_pBuffer and m_nLen
       BOOL        put( WORD key , WORD type , void* p , DWORD cb );
       // a text from an Xbase++ value; NIL is an empty one. The bytes are written as they are: they must be UTF-8
       BOOL        put_text( WORD key , ContainerHandle con );
       // an item per element of an array; what is not an array has none
       BOOL        put_text_list( WORD key , ContainerHandle cona );
       // what is only known at the end; the message is then the m_nLen bytes of m_pBuffer
       void        seal( void );
       // ---------------------------------------------------------------------------------
};
// -----------------------------------------------------------------------------------------------------------------
// The message is checked once, when the object is created. With an error there are no items: first() and find() give 0.
// The bytes are not copied: they must stay where they are while the object, or an item of it, is in use
class OT4XB_API TKvpReader : public T_ot4xb_base
{
   public:
       LPBYTE m_pBuffer;                // the message, not owned
       DWORD  m_nLen;
       LONG   m_error;                  // KVP_OK when the message is right
       // ---------------------------------------------------------------------------------
       TKvpReader( LPBYTE p , DWORD cb );
       // the message inside an item of another one: it was checked with it, and is not checked again
       TKvpReader( KVP_ITEM* pi );
       // ---------------------------------------------------------------------------------
       KVP_HEADER* header( void );                                      // 0 with an error
       KVP_ITEM*   first( void );                                       // 0 when there are no items
       KVP_ITEM*   next( KVP_ITEM* pi );                                // 0 after the last one
       // the first item with that key and type, or the first one that follows after. 0 when there is none
       KVP_ITEM*   find( WORD key , WORD type , KVP_ITEM* after = 0 );
       // the item of a field that is not a list: the first one with that key, 0 when there is none or it is of another type
       KVP_ITEM*   field( WORD key , WORD type );
       // the value of a field to the cb bytes of p. FALSE, and p as it was, when it did not come
       BOOL        get( WORD key , WORD type , void* p , DWORD cb );
       // the same as Xbase++ values, to be released: a text, 0 when it did not come, and an array, empty when none came
       ContainerHandle get_text( WORD key );
       ContainerHandle get_text_list( WORD key );
       // ---------------------------------------------------------------------------------
};
// -----------------------------------------------------------------------------------------------------------------
// The classes from C
// -----------------------------------------------------------------------------------------------------------------
BEGIN_EXTERN_C
// -----------------------------------------------------------------------------------------------------------------
OT4XB_API TKvpWriter* __cdecl TKvpWriter_new( WORD wcommand , WORD wservice );
OT4XB_API void        __cdecl TKvpWriter_destroy( TKvpWriter* pw );
OT4XB_API BOOL        __cdecl TKvpWriter_put( TKvpWriter* pw , WORD key , WORD type , void* p , DWORD cb );
OT4XB_API BOOL        __cdecl TKvpWriter_put_text( TKvpWriter* pw , WORD key , ContainerHandle con );
OT4XB_API BOOL        __cdecl TKvpWriter_put_text_list( TKvpWriter* pw , WORD key , ContainerHandle cona );
OT4XB_API void        __cdecl TKvpWriter_seal( TKvpWriter* pw );
OT4XB_API LPBYTE      __cdecl TKvpWriter_GetBuffer( TKvpWriter* pw );
OT4XB_API DWORD       __cdecl TKvpWriter_len( TKvpWriter* pw );
OT4XB_API LONG        __cdecl TKvpWriter_error( TKvpWriter* pw );
// -----------------------------------------------------------------------------------------------------------------
OT4XB_API TKvpReader* __cdecl TKvpReader_new( LPBYTE p , DWORD cb );
OT4XB_API TKvpReader* __cdecl TKvpReader_new_from_item( KVP_ITEM* pi );
OT4XB_API void        __cdecl TKvpReader_destroy( TKvpReader* pr );
OT4XB_API LONG        __cdecl TKvpReader_error( TKvpReader* pr );
OT4XB_API KVP_HEADER* __cdecl TKvpReader_header( TKvpReader* pr );
OT4XB_API KVP_ITEM*   __cdecl TKvpReader_first( TKvpReader* pr );
OT4XB_API KVP_ITEM*   __cdecl TKvpReader_next( TKvpReader* pr , KVP_ITEM* pi );
OT4XB_API KVP_ITEM*   __cdecl TKvpReader_find( TKvpReader* pr , WORD key , WORD type , KVP_ITEM* after );
OT4XB_API KVP_ITEM*   __cdecl TKvpReader_field( TKvpReader* pr , WORD key , WORD type );
OT4XB_API BOOL        __cdecl TKvpReader_get( TKvpReader* pr , WORD key , WORD type , void* p , DWORD cb );
OT4XB_API ContainerHandle __cdecl TKvpReader_get_text( TKvpReader* pr , WORD key );
OT4XB_API ContainerHandle __cdecl TKvpReader_get_text_list( TKvpReader* pr , WORD key );
// -----------------------------------------------------------------------------------------------------------------
END_EXTERN_C
// -----------------------------------------------------------------------------------------------------------------
