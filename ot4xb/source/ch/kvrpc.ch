//------------------------------------------------------------
//  Project: Open Tools for Xbase++                          -
//  Repository : http://www.xbwin.com                        -
//  Author: Pablo Botella Navarro ( http://www.xbwin.com )   -
//------------------------------------------------------------
// A kvrpc server in Xbase++, over the classes TKvrpcListener and TKvrpcConnection of ot4xb.dll. The loops and the threads
// are here, in the program; the methods of those classes do one thing and return
//----------------------------------------------------------------------------------------------------------------------
#include "ot4xb.ch"
#ifndef __kvrpc_ch_defined
#define __kvrpc_ch_defined
#include "error.ch"
//----------------------------------------------------------------------------------------------------------------------
// Why a call has no reply: TKvrpcConnection:nStatus and :reject(). Below 256 it was not executed
#define KVRPC_S_BUSY              1
#define KVRPC_S_UNKNOWN_SERVICE   2
#define KVRPC_S_UNKNOWN_COMMAND   3
#define KVRPC_S_BAD_REQUEST       4
#define KVRPC_S_TOO_LARGE         5
#define KVRPC_S_CLOSING           6
#define KVRPC_S_NO_REPLY        256
#define KVRPC_S_FAILED          257
//----------------------------------------------------------------------------------------------------------------------
// TKvrpcConnection:nError
#define KVRPC_OK                  0
#define KVRPC_E_ARGUMENT         -1
#define KVRPC_E_CONNECT          -2
#define KVRPC_E_TIMEOUT          -3
#define KVRPC_E_IO               -4
#define KVRPC_E_REPLY            -5
#define KVRPC_E_TOO_LARGE        -6
#define KVRPC_E_REJECTED         -8
//----------------------------------------------------------------------------------------------------------------------
/*{{ begin-topic }}*/
/*{{   topic: kvrpc_ch_server_commands
     | category: commands , kvrpc.ch , kvrpc
     | command_: ### BEGIN KVPSERVER CLASS
     | syntax_: `BEGIN KVPSERVER CLASS <Tag>`
     | syntax_: `END KVPSERVER CLASS`
     | desc_: Declares the class of a kvrpc server, with everything it needs, and leaves it open for the methods and the
       variables of the program. The server answers the calls of the services registered in it, each one an object of a
       class that inherits from the `<prefix>_service` that `kvpack gen -xpp` writes from a .kvp file.
     | note: The server has a number of threads, all of them Xbase++ threads. Each one creates its own objects of the
       services when it starts, so what their init method opens (a table, a connection) belongs to that thread, and attends
       a client at a time. An object of a service sees the calls of one client after another: it must not keep anything
       about who calls.
     | note: A client that stays connected keeps a thread. When all of them are taken, the clients that have not called
       for ::nIdle milliseconds are closed, to leave the place to others: the client connects again in its next call, by
       itself.
     | note: The method of the program can be `on_error( oError )`. It is called from the thread where a method of a service
       failed, after the client has been told that the call failed, and several threads can call it at the same time.
       oError:cargo has the call stack, an array of {name,line}, unless the error already had something there. Without this
       method the error is lost.
     | note: As in the default error block of Xbase++, a division by zero gives 0, and neterr() tells that a table is open by
       others or that an append could not lock: they are not errors here.
     | note: A class has the members below, and others for itself whose names begin with two underscores. The method init
       is one of them: the class cannot declare another one, but a class that inherits from it can.
     | see-also: {{ilink: <class TKvrpcClient> TKvrpcClient}}, {{ilink: <class TKvrpcListener> TKvrpcListener}}, {{ilink: <class TKvrpcConnection> TKvrpcConnection}}
     | _kw_: BEGIN KVPSERVER CLASS, END KVPSERVER CLASS, kvrpc.ch, server }}*/
/*{{|method_: - `METHOD register( bService , [nService] )` | return: Self | desc_: Before ::start(). bService is a code block that
       returns a new object of a service; each thread evaluates it. nService is the id the service is called by, the one of
       its .kvp by default. }}*/
/*{{|method_: - `METHOD start( cAddress )` | return: Logical | desc_: Listens at "host:port" or "pipe:name", starts the threads
       and returns when all of them have their services, while they work. When it returns .F. nothing is left running, and
       ::cError says why. }}*/
/*{{|method_: - `METHOD stop()` | return: Self | desc_: Asks the server to end, and returns at once. It can be called from any
       thread, the methods of the services included. Each thread finishes the call it has and says goodbye to its client. }}*/
/*{{|method_: - `METHOD wait()` | return: Logical | desc_: Waits until the server has ended, which somebody must ask with
       ::stop(). Then it can be started again. .F. when a thread of the server calls it: it would wait for itself. }}*/
/*{{|method_: - `METHOD close()` | return: Logical | desc_: ::stop() and ::wait(). }}*/
/*{{|ivar_: - VAR nThreads | type: Numeric | desc_: The threads, 8 by default. }}*/
/*{{|ivar_: - VAR nIdle | type: Numeric | desc_: The milliseconds without a call after which a client can lose its place, 5000 by
       default. 0: never. }}*/
/*{{|ivar_: - VAR nMaxSize | type: Numeric | desc_: The largest request, in bytes. 1 MB by default. }}*/
/*{{|ivar_: - VAR nTimeout | type: Numeric | desc_: The milliseconds given to the rest of a request that began to arrive, and to a
       client to take its reply. 10000 by default. }}*/
/*{{|ivar_: - VAR cAddress | type: Character/NIL | desc_: The address it listens at, with the real port when it was 0. }}*/
/*{{|ivar_: - VAR cError | type: Character/NIL | desc_: Why ::start() returned .F. }}*/
/*{{|ivar_: - VAR nSysError | type: Numeric | desc_: The error of Windows, when it could not listen. }}*/
/*{{ end-topic }}*/

#xcommand BEGIN KVPSERVER CLASS <Tag> =>                                                                                                    ;
CLASS <Tag>                                                                                                                                 ;
;EXPORTED:                                                                                                                                  ;
;   VAR cAddress , nThreads , nIdle , nMaxSize , nTimeout , nSysError , cError                                                              ;
;   VAR __oListener , __aServices , __aThreads , __aState , __lStop                                                                         ;
;INLINE METHOD init()                                                                                                                       ;
;   ::cAddress    := NIL                                                                                                                    ;
;   ::nThreads    := 8                                                                                                                      ;
;   ::nIdle       := 5000                                                                                                                   ;
;   ::nMaxSize    := 1048576                                                                                                                ;
;   ::nTimeout    := 10000                                                                                                                  ;
;   ::nSysError   := 0                                                                                                                      ;
;   ::cError      := NIL                                                                                                                    ;
;   ::__oListener := NIL                                                                                                                    ;
;   ::__aServices := {}                                                                                                                     ;
;   ::__aThreads  := {}                                                                                                                     ;
;   ::__aState    := {}                                                                                                                     ;
;   ::__lStop     := .f.                                                                                                                    ;
;   return Self                                                                                                                             ;
;INLINE METHOD register( bService , nService )                                                                                              ;
;   aadd( ::__aServices , { bService , nService } )                                                                                         ;
;   return Self                                                                                                                             ;
;INLINE METHOD start( cAddress )                                                                                                            ;
;   local n , ot , lOk                                                                                                                      ;
;   ::nSysError := 0                                                                                                                        ;
;   ::cError    := NIL                                                                                                                      ;
;   if len( ::__aThreads ) > 0                                                                                                              ;
;      ::cError := "it is already started"                                                                                                  ;
;      return .f.                                                                                                                           ;
;   end                                                                                                                                     ;
;   if len( ::__aServices ) == 0                                                                                                            ;
;      ::cError := "no service is registered"                                                                                               ;
;      return .f.                                                                                                                           ;
;   end                                                                                                                                     ;
;   ::__oListener := TKvrpcListener():new()                                                                                                 ;
;   if !::__oListener:open( cAddress )                                                                                                      ;
;      ::nSysError := ::__oListener:nSysError                                                                                               ;
;      ::cError    := "cannot listen at " + var2char( cAddress ) + ": error " + var2char( ::nSysError )                                     ;
;      return .f.                                                                                                                           ;
;   end                                                                                                                                     ;
;   ::cAddress := ::__oListener:cAddress                                                                                                    ;
;   ::__lStop  := .f.                                                                                                                       ;
;   ::__aState := array( ::nThreads )                                                                                                       ;
;   afill( ::__aState , 0 )                                                                                                                 ;
;   for n := 1 to ::nThreads                                                                                                                ;
;      ot := Thread():new()                                                                                                                 ;
;      aadd( ::__aThreads , ot )                                                                                                            ;
;      if !ot:start( {|x| ::__kvp_thread( x ) } , n )                                                                                       ;
;         ::cError := "cannot start a thread"                                                                                               ;
;         ::__aState\[n\] := -1                                                                                                             ;
;      end                                                                                                                                  ;
;   next                                                                                                                                    ;
;   while ascan( ::__aState , 0 ) > 0                                                                                                       ;
;      sleep( 1 )                                                                                                                           ;
;   end                                                                                                                                     ;
;   lOk := ( ascan( ::__aState , -1 ) == 0 )                                                                                                ;
;   if !lOk                                                                                                                                 ;
;      ::close()                                                                                                                            ;
;   end                                                                                                                                     ;
;   return lOk                                                                                                                              ;
;INLINE METHOD stop()                                                                                                                       ;
;   ::__lStop := .t.                                                                                                                        ;
;   return Self                                                                                                                             ;
;INLINE METHOD wait()                                                                                                                       ;
;   local ot := ThreadObject()                                                                                                              ;
;   if ascan( ::__aThreads , {|o| o == ot } ) > 0                                                                                           ;
;      return .f.                                                                                                                           ;
;   end                                                                                                                                     ;
;   aeval( ::__aThreads , {|o| o:synchronize( 0 ) } )                                                                                       ;
;   ::__aThreads := {}                                                                                                                      ;
;   if ::__oListener != NIL                                                                                                                 ;
;      ::__oListener:close()                                                                                                                ;
;      ::__oListener := NIL                                                                                                                 ;
;   end                                                                                                                                     ;
;   return .t.                                                                                                                              ;
;INLINE METHOD close()                                                                                                                      ;
;   ::stop()                                                                                                                                ;
;   return ::wait()                                                                                                                         ;
;INLINE METHOD __kvp_thread( n )                                                                                                            ;
;   local aServices := {} , conn , e                                                                                                        ;
;   errorblock( {|x| ::__kvp_break( x ) } )                                                                                                 ;
;   BEGIN SEQUENCE                                                                                                                          ;
;      aeval( ::__aServices , {|a| ::__kvp_new_service( aServices , a ) } )                                                                 ;
;      ::__aState\[n\] := 1                                                                                                                 ;
;   RECOVER USING e                                                                                                                         ;
;      e := ::__kvp_error( e )                                                                                                              ;
;      ::cError := "cannot create a service: " + var2char( e:description )                                                                  ;
;      ::__aState\[n\] := -1                                                                                                                ;
;   END SEQUENCE                                                                                                                            ;
;   while !::__lStop .and. ::__aState\[n\] > 0                                                                                              ;
;      conn := NIL                                                                                                                          ;
;      BEGIN SEQUENCE                                                                                                                       ;
;         conn := ::__oListener:accept( 250 )                                                                                               ;
;         if conn != NIL                                                                                                                    ;
;            ::__aState\[n\] := 2                                                                                                           ;
;            ::__kvp_serve( conn , aServices )                                                                                              ;
;         end                                                                                                                               ;
;      RECOVER USING e                                                                                                                      ;
;         ::__kvp_error( e )                                                                                                                ;
;      END SEQUENCE                                                                                                                         ;
;      if conn != NIL                                                                                                                       ;
;         conn:close()                                                                                                                      ;
;         ::__aState\[n\] := 1                                                                                                              ;
;      end                                                                                                                                  ;
;   end                                                                                                                                     ;
;   return NIL                                                                                                                              ;
;INLINE METHOD __kvp_new_service( aServices , a )                                                                                           ;
;   local o   := eval( a\[1\] )                                                                                                             ;
;   local nId := iif( a\[2\] == NIL , o:n_service , a\[2\] )                                                                                ;
;   if ascan( aServices , {|x| x\[1\] == nId } ) > 0                                                                                        ;
;      break( "the service " + var2char( nId ) + " is registered twice" )                                                                   ;
;   end                                                                                                                                     ;
;   aadd( aServices , { nId , o } )                                                                                                         ;
;   return NIL                                                                                                                              ;
;INLINE METHOD __kvp_serve( conn , aServices )                                                                                              ;
;   local n := 0                                                                                                                            ;
;   conn:nMaxSize := ::nMaxSize                                                                                                             ;
;   conn:nTimeout := ::nTimeout                                                                                                             ;
;   while n >= 0 .and. !::__lStop                                                                                                           ;
;      n := conn:read( 250 )                                                                                                                ;
;      if n == 1                                                                                                                            ;
;         ::__kvp_call( conn , aServices )                                                                                                  ;
;      elseif n == 0 .and. ::nIdle > 0 .and. conn:nIdle >= ::nIdle .and. ascan( ::__aState , 1 ) == 0                                       ;
;         exit                                                                                                                              ;
;      end                                                                                                                                  ;
;   end                                                                                                                                     ;
;   if n >= 0                                                                                                                               ;
;      conn:bye()                                                                                                                           ;
;   end                                                                                                                                     ;
;   return NIL                                                                                                                              ;
;INLINE METHOD __kvp_call( conn , aServices )                                                                                               ;
;   local lExecuted := .f. , cReply := NIL , nService , nError , e                                                                          ;
;   errorblock( {|x| ::__kvp_break( x ) } )                                                                                                 ;
;   nService := ascan( aServices , {|a| a\[1\] == conn:n_service } )                                                                        ;
;   if nService == 0                                                                                                                        ;
;      conn:reject( KVRPC_S_UNKNOWN_SERVICE )                                                                                               ;
;      return NIL                                                                                                                           ;
;   end                                                                                                                                     ;
;   BEGIN SEQUENCE                                                                                                                          ;
;      nError := aServices\[nService\]\[2\]:__kvp_dispatch( conn:n_command , conn:c_message , @cReply , @lExecuted )                        ;
;      if nError == 0                                                                                                                       ;
;         conn:reply( cReply )                                                                                                              ;
;      elseif lExecuted                                                                                                                     ;
;         break( "the reply of the command " + var2char( conn:n_command ) + " of the service " + var2char( conn:n_service ) + " cannot be written: error " + var2char( nError ) );
;      else                                                                                                                                 ;
;         conn:reject( iif( nError == -8 , KVRPC_S_UNKNOWN_COMMAND , KVRPC_S_BAD_REQUEST ) )                                                ;
;      end                                                                                                                                  ;
;   RECOVER USING e                                                                                                                         ;
;      conn:reject( KVRPC_S_FAILED )                                                                                                        ;
;      ::__kvp_error( e )                                                                                                                   ;
;   END SEQUENCE                                                                                                                            ;
;   return NIL                                                                                                                              ;
;INLINE METHOD __kvp_break( e )                                                                                                             ;
;   local aStack := {} , n := 1                                                                                                             ;
;   if valtype( e ) == "O"                                                                                                                  ;
;      if e:genCode == XPP_ERR_ZERODIV                                                                                                      ;
;         return 0                                                                                                                          ;
;      elseif e:canDefault .and. ( e:genCode == XPP_ERR_APPENDLOCK .or. ( e:genCode == XPP_ERR_OPEN .and. e:osCode == 32 ) )                ;
;         return .f.                                                                                                                        ;
;      end                                                                                                                                  ;
;      while !empty( procname( n ) )                                                                                                        ;
;         aadd( aStack , { procname( n ) , procline( n ) } )                                                                                ;
;         n++                                                                                                                               ;
;      end                                                                                                                                  ;
;      if e:cargo == NIL                                                                                                                    ;
;         e:cargo := aStack                                                                                                                 ;
;      end                                                                                                                                  ;
;   end                                                                                                                                     ;
;   break( e )                                                                                                                              ;
;   return NIL                                                                                                                              ;
;INLINE METHOD __kvp_error( e )                                                                                                             ;
;   local oError := e , eb                                                                                                                  ;
;   if valtype( e ) != "O"                                                                                                                  ;
;      oError := Error():new()                                                                                                              ;
;      oError:description := iif( valtype( e ) == "C" , e , "break( " + var2char( e ) + " )" )                                              ;
;   end                                                                                                                                     ;
;   if ismethod( self , "on_error" )                                                                                                        ;
;      eb := errorblock( {|x| break( x ) } )                                                                                                ;
;      BEGIN SEQUENCE                                                                                                                       ;
;         ::on_error( oError )                                                                                                              ;
;      END SEQUENCE                                                                                                                         ;
;      errorblock( eb )                                                                                                                     ;
;   end                                                                                                                                     ;
;   return oError
//----------------------------------------------------------------------------------------------------------------------
#xcommand END KVPSERVER CLASS => ENDCLASS
//----------------------------------------------------------------------------------------------------------------------
#endif
