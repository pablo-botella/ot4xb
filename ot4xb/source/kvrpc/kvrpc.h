//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// kvrpc: the transport of the kvpack calls, over a TCP socket or a named pipe. It carries whole messages and knows
// nothing of what is in them. Nothing here has the loop of a server nor makes a thread: each method does one thing
// and returns. Include ot4xb_api.h before
// -----------------------------------------------------------------------------------------------------------------
#pragma once
// -----------------------------------------------------------------------------------------------------------------
// Every message goes after one of these
// -----------------------------------------------------------------------------------------------------------------
struct KVRPC_FRAME                      // 16 bytes
{
   BYTE  magic[3];                      // "KVR"
   BYTE  version;                       // 1
   BYTE  type;                          // KVRPC_CALL ...
   BYTE  reserved;                      // 0
   WORD  status;                        // why, in KVRPC_REJECT and KVRPC_BYE. 0 in the others
   DWORD call;                          // the number of the call, given by the client
   DWORD size;                          // bytes that follow
};

enum { KVRPC_CALL = 1 , KVRPC_REPLY , KVRPC_REJECT , KVRPC_BYE , KVRPC_PING , KVRPC_PONG };

// why a call has no reply. Below 256 it is certain that it was not executed
enum { KVRPC_S_BUSY = 1 , KVRPC_S_UNKNOWN_SERVICE , KVRPC_S_UNKNOWN_COMMAND , KVRPC_S_BAD_REQUEST , KVRPC_S_TOO_LARGE ,
       KVRPC_S_CLOSING , KVRPC_S_NO_REPLY = 256 , KVRPC_S_FAILED = 257 };

enum { KVRPC_OK = 0 , KVRPC_E_ARGUMENT = -1 , KVRPC_E_CONNECT = -2 , KVRPC_E_TIMEOUT = -3 , KVRPC_E_IO = -4 ,
       KVRPC_E_REPLY = -5 , KVRPC_E_TOO_LARGE = -6 , KVRPC_E_REJECTED = -8 };

#define KVRPC_MAX_TEXT      255         // the most a KVRPC_REJECT carries
#define KVRPC_MAX_ADDRESS   300
#define KVRPC_NO_LIMIT      0x7FFFFFFF  // as milliseconds
// -----------------------------------------------------------------------------------------------------------------
BOOL kvrpc_is_pipe( LPSTR pAddress );                                       // whether it begins with "pipe:"
BOOL kvrpc_pipe_path( LPSTR pAddress , LPSTR pPath );                       // "pipe:name" to the whole name of the pipe
BOOL kvrpc_split_address( LPSTR pAddress , LPSTR pHost , int* pnPort );     // "host:port"
// -----------------------------------------------------------------------------------------------------------------
// One connection, of either side. It is for one thread at a time
class OT4XB_API TKvrpcConnection : public T_ot4xb_base
{
   public:
       HANDLE m_h;                      // the SOCKET or the pipe, INVALID_HANDLE_VALUE when there is none
       BOOL   m_bPipe;
       BOOL   m_bServer;                // it came from a TKvrpcListener
       char   m_szAddress[ KVRPC_MAX_ADDRESS ];   // of the server, in a client
       // ---------------------------------------------------------------------------------
       LONG   m_error;                  // KVRPC_OK when there is none
       DWORD  m_sys_error;              // of the system, 0 when it was not its fault
       WORD   m_status;                 // with KVRPC_E_REJECTED
       char   m_szText[ KVRPC_MAX_TEXT + 1 ];
       BOOL   m_bExecuted;              // FALSE when it is certain that the last call was not
       // ---------------------------------------------------------------------------------
       LPBYTE m_pMessage;               // the request in a server, the reply in a client
       DWORD  m_cbMessage;
       DWORD  m_nCall;                  // the number of the last call
       BOOL   m_bPending;               // server: that call has no answer yet
       int    m_msTimeout;              // server: for the rest of a request that began to arrive, and for a reply to leave
       DWORD  m_cbMax;                  // the largest message that is taken
       ULONGLONG m_qwSince;             // server: the tick of the last answer, or of the beginning
       // ---------------------------------------------------------------------------------
       TKvrpcConnection( void );
       ~TKvrpcConnection( void );
       // ---------------------------------------------------------------------------------
       BOOL is_open( void );
       void close( void );              // a call with no answer is rejected first
       void free_message( void );
       // ---------------------------------------------------------------------------------
       // the side of the server
       int  read( int ms );             // 1 a call came, 0 nothing yet, -1 the connection is over
       BOOL reply( LPBYTE p , DWORD cb );
       BOOL reject( WORD status , LPSTR pText , DWORD cbText );
       void bye( WORD status );         // says that no more calls are taken, and closes
       // ---------------------------------------------------------------------------------
       // the side of the client
       BOOL set_address( LPSTR pAddress );        // run() connects when it is needed. Another one closes the connection
       BOOL connect( LPSTR pAddress , int ms );
       BOOL call( LPBYTE p , DWORD cb , int ms );
       BOOL ping( int ms );
       // ---------------------------------------------------------------------------------
   private:
       LONG fail( LONG nError , DWORD dwSys );
       int  link_wait( int ms );
       BOOL link_recv( LPBYTE p , DWORD cb , int ms );
       BOOL link_send( LPBYTE p , DWORD cb , int ms );
       BOOL link_open( int ms );
       void link_close( void );
       BOOL say( BYTE type , WORD status , DWORD nCall , LPBYTE p , DWORD cb , int ms );
       BOOL recv_frame( KVRPC_FRAME* pf , int ms );
       BOOL recv_answer( KVRPC_FRAME* pf , ULONGLONG qwStart , int ms );
       BOOL recv_message( DWORD cb , int ms );
       BOOL rejected( KVRPC_FRAME* pf , int ms );
       BOOL run( BYTE type , LPBYTE p , DWORD cb , int ms );
       BOOL exchange( BYTE type , LPBYTE p , DWORD cb , ULONGLONG qwStart , int ms , BOOL* pbKeep );
       // ---------------------------------------------------------------------------------
};
// -----------------------------------------------------------------------------------------------------------------
int kvrpc_milliseconds( TXbCPItem* p );                                     // a parameter: without it there is no limit
void __cdecl kvrpc_connection_call( XppParamList pl );                      // 1@pointer , 2cAddress , 3cMessage , 4nMs , 5nMaxSize
void __cdecl kvrpc_connection_ping( XppParamList pl );                      // 1@pointer , 2cAddress , 3nMs
// -----------------------------------------------------------------------------------------------------------------
// What waits for the clients. Several threads can be in accept() at once
class OT4XB_API TKvrpcListener : public T_ot4xb_base
{
   public:
       HANDLE m_h;                      // the listening SOCKET, or an instance of the pipe that only keeps the name
       BOOL   m_bPipe;
       char   m_szPath[ KVRPC_MAX_ADDRESS ];      // of the pipe
       char   m_szAddress[ KVRPC_MAX_ADDRESS ];   // with the real port, when it was 0
       DWORD  m_sys_error;
       // ---------------------------------------------------------------------------------
       TKvrpcListener( void );
       ~TKvrpcListener( void );         // when no thread is in accept()
       // ---------------------------------------------------------------------------------
       BOOL              open( LPSTR pAddress );
       TKvrpcConnection* accept( int ms );        // 0 when nobody came. To be deleted
       // ---------------------------------------------------------------------------------
   private:
       CRITICAL_SECTION m_cs;
       HANDLE           m_idle[ 64 ];   // instances of the pipe a thread was waiting at: a client may be there already
       DWORD            m_nIdle;
       // ---------------------------------------------------------------------------------
       HANDLE take_instance( void );
       void   leave_instance( HANDLE h );
       void   dismiss( HANDLE h );      // tells a client nobody attended that the server is closing, and closes
       // ---------------------------------------------------------------------------------
};
// -----------------------------------------------------------------------------------------------------------------
