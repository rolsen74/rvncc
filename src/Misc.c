
/*
** SPDX-License-Identifier: GPL-3.0-or-later
** Copyright (c) 2023-2024 Rene W. Olsen <renewolsen@gmail.com>
*/

// --

#include "rVNCc.h"
#ifdef HAVE_AMISSL
#include "RFB_TLS.h"
#endif

// --

#ifdef __amigaos4__
int myGetFileSize( char *name, int *size )
{
BPTR h;
int64 filesize;
int retval;

	h = Open( name, MODE_OLDFILE );

	if ( h == 0 )
	{
		retval = 0; // Not found
		goto bailout;
	}

	filesize = GetFileSize( h );

	if ( filesize < 0 || filesize > INT32_MAX )
	{
		retval = -1; // IO Error
		goto bailout;
	}

	*size = (int) filesize;

	retval = 1; // Found

bailout:

	if ( h )
	{
		Close( h );
	}

	return( retval );
}

// --
// Well building my own strerror()
// as newlib or clib2 do not have those

struct ErrString
{
	int		errcode;
	char *	errstring;
};

static struct ErrString myStrings[] =
{
{ EPERM,			"Operation not permitted" },
{ ENOENT,			"No such file or directory" },
{ ESRCH,			"No such process" },
{ EINTR,			"Interrupted system call" },
{ EIO,				"Input/output error" },
{ ENXIO,			"Device not configured" },
{ E2BIG,			"Argument list too long" },
{ ENOEXEC,			"Exec format error" },
{ EBADF,			"Bad file descriptor" },
{ ECHILD,			"No child processes" },
{ EDEADLK,			"Resource deadlock avoided" },
{ ENOMEM,			"Cannot allocate memory" },
{ EACCES,			"Permission denied" },
{ EFAULT,			"Bad address" },
{ ENOTBLK,			"Block device required" },
{ EBUSY,			"Device busy" },
{ EEXIST,			"File exists" },
{ EXDEV,			"Cross-device link" },
{ ENODEV,			"Operation not supported by device" },
{ ENOTDIR,			"Not a directory" },
{ EISDIR,			"Is a directory" },
{ EINVAL,			"Invalid argument" },
{ ENFILE,			"Too many open files in system" },
{ EMFILE,			"Too many open files" },
{ ENOTTY,			"Inappropriate ioctl for device" },
{ ETXTBSY,			"Text file busy" },
{ EFBIG,			"File too large" },
{ ENOSPC,			"No space left on device" },
{ ESPIPE,			"Illegal seek" },
{ EROFS,			"Read-only file system" },
{ EMLINK,			"Too many links" },
{ EPIPE,			"Broken pipe" },
{ EDOM,				"Numerical argument out of domain" },
{ ERANGE,			"Result too large" },
{ EAGAIN,			"Resource temporarily unavailable" },
{ EINPROGRESS,		"Operation now in progress" },
{ EALREADY,			"Operation already in progress" },
{ ENOTSOCK,			"Socket operation on non-socket" },
{ EDESTADDRREQ,		"Destination address required" },
{ EMSGSIZE,			"Message too long" },
{ EPROTOTYPE,		"Protocol wrong type for socket" },
{ ENOPROTOOPT,		"Protocol not available" },
{ EPROTONOSUPPORT,	"Protocol not supported" },
{ ESOCKTNOSUPPORT,	"Socket type not supported" },
{ EOPNOTSUPP,		"Operation not supported on socket" },
{ EPFNOSUPPORT,		"Protocol family not supported" },
{ EAFNOSUPPORT,		"Address family not supported by protocol family" },
{ EADDRINUSE,		"Address already in use" },
{ EADDRNOTAVAIL,	"Can't assign requested address" },
{ ENETDOWN,			"Network is down" },
{ ENETUNREACH,		"Network is unreachable" },
{ ENETRESET,		"Network dropped connection on reset" },
{ ECONNABORTED,		"Software caused connection abort" },
{ ECONNRESET,		"Connection reset by peer" },
{ ENOBUFS,			"No buffer space available" },
{ EISCONN,			"Socket is already connected" },
{ ENOTCONN,			"Socket is not connected" },
{ ESHUTDOWN,		"Can't send after socket shutdown" },
{ ETOOMANYREFS,		"Too many references: can't splice" },
{ ETIMEDOUT,		"Connection timed out" },
{ ECONNREFUSED,		"Connection refused" },
{ ELOOP,			"Too many levels of symbolic links" },
{ ENAMETOOLONG,		"File name too long" },
{ EHOSTDOWN,		"Host is down" },
{ EHOSTUNREACH,		"No route to host" },
{ ENOTEMPTY,		"Directory not empty" },
{ EPROCLIM,			"Too many processes" },
{ EUSERS,			"Too many users" },
{ EDQUOT,			"Disc quota exceeded" },
{ ESTALE,			"Stale NFS file handle" },
{ EREMOTE, 			"Too many levels of remote in path" },
{ EBADRPC, 			"RPC struct is bad" },
{ ERPCMISMATCH,		"RPC version wrong" },
{ EPROGUNAVAIL, 	"RPC prog. not avail" },
{ EPROGMISMATCH,	"Program version wrong" },
{ EPROCUNAVAIL,		"Bad procedure for program" },
{ ENOLCK,			"No locks available" },
{ ENOSYS,			"Function not implemented" },
{ EFTYPE,			"Inappropriate file type or format" },
{ EAUTH,			"Authentication error" },
{ ENEEDAUTH,		"Need authenticator" },
{ EIDRM,			"Identifier removed" },
{ ENOMSG,			"No message of the desired type" },
{ EOVERFLOW,		"Value too large to be stored in data type" },
{ EILSEQ,			"Encoding error detected" },
{ ENOTSUP,			"Not supported" },
{ 0,				"" },
};

char *myStrError( int err )
{
int pos;

	pos = 0;

	while( myStrings[pos].errcode )
	{
		if ( myStrings[pos].errcode == err )
		{
			break;
		}
		else
		{
			pos++;
		}
	}

	return( myStrings[pos].errstring );
}

// --

#if 0
void myZLib_Cleanup( struct Config *cfg )
{
	if ( cfg->cfg_ServerZLibAvailable )
	{
		IZ->DeflateEnd( & cfg->cfg_zStream );
		cfg->cfg_ServerZLibAvailable = FALSE;
	}
}

// --

void myZLib_Setup( struct Config *cfg )
{
int32 stat;

	if ( IZ == NULL )
	{
		// ZLib library not available
		goto bailout;
	}

	if ( ! cfg->cfg_Disk_Settings.ZLib )
	{
		// ZLib not enabled
		goto bailout;
	}

	if ( cfg->cfg_ServerZLibAvailable )
	{
		// Allready setup
		goto bailout;
	}

//	zs->cfg_zStream.data_type = Z_BINARY;

	stat = IZ->DeflateInit( & cfg->cfg_zStream, Z_DEFAULT_COMPRESSION );

	if ( stat != Z_OK )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Failed to initalize zlib stream, disabling support" );
		goto bailout;
	}

	cfg->cfg_ServerZLibAvailable = TRUE;

bailout:

	if ( ! cfg->cfg_ServerZLibAvailable )
	{
		myZLib_Cleanup( cfg );
	}
};

#endif

// --

static uint8 WALLDATA[] = 
{
	0x00,0x11,0x22,0x33,
	0x44,0x55,0x66,0x77,
	0x88,0x99,0xaa,0xbb,
	0xcc,0xdd,0xee,0xff,

	0x0f,0x1e,0x2d,0x3c,
	0x4b,0x5a,0x69,0x78,
	0x87,0x96,0xa5,0xb4,
	0xc3,0xd2,0xe1,0xf0
};

void *myMalloc( int size )
{
char *data;
void *mem;
int newsize;
int pos;

// DebugPrintF( "myMalloc 11 : size: %d\n", size );

	newsize = size;

	if ( DoMugWall )
	{
		newsize += 4; // Size
		newsize += sizeof( WALLDATA ); // Front Wall
		newsize += sizeof( WALLDATA ); // Rear Wall
	}

	#ifdef DO_CLIB

	mem = malloc( newsize );

	#else
	#ifdef __amigaos4__

	mem = AllocVecTags( newsize,
		TAG_END
	);

	#else

	mem = AllocVec( newsize, MEMF_ANY );

	#endif
	#endif

	if (!mem)
		return NULL;
	if ( DoMugWall )
	{
		pos = 0;
		data = mem;

		data[pos++] = ( newsize & 0xff000000 ) >> 24;
		data[pos++] = ( newsize & 0x00ff0000 ) >> 16;
		data[pos++] = ( newsize & 0x0000ff00 ) >> 8;
		data[pos++] = ( newsize & 0x000000ff ) >> 0;

		memcpy( & data[pos], WALLDATA, sizeof( WALLDATA ));

		pos += sizeof( WALLDATA );
		pos += size;

		memcpy( & data[pos], WALLDATA, sizeof( WALLDATA ));

// DebugPrintF( "myMalloc 22 : mem: %p\n", & data[ 4 + sizeof( WALLDATA ) ] );

		return( & data[ 4 + sizeof( WALLDATA ) ] );
	}
	else
	{
// DebugPrintF( "myMalloc 33 : mem: %p\n", mem );

		return( mem );
	}
}

// --

void *myCalloc( int size )
{
void *mem;
char *data;
int newsize;
int pos;

// DebugPrintF( "myCalloc 11 : size: %d\n", size );

	newsize = size;

	if ( DoMugWall )
	{
		newsize += 4; // Size
		newsize += sizeof( WALLDATA ); // Front Wall
		newsize += sizeof( WALLDATA ); // Rear Wall

// DebugPrintF( "myCalloc 11.2 : newsize: %d\n", newsize );
	}

	#ifdef DO_CLIB

	mem = calloc( 1, newsize );

	#else
	#ifdef __amigaos4__

	mem = AllocVecTags( newsize,
		AVT_Clear, 0,
		TAG_END
	);

	#else

	mem = AllocVec( newsize, MEMF_ANY | MEMF_CLEAR );

	#endif
	#endif

	if (!mem)
		return NULL;
	if ( DoMugWall )
	{
		pos = 0;
		data = mem;

		data[pos++] = ( newsize & 0xff000000 ) >> 24;
		data[pos++] = ( newsize & 0x00ff0000 ) >> 16;
		data[pos++] = ( newsize & 0x0000ff00 ) >> 8;
		data[pos++] = ( newsize & 0x000000ff ) >> 0;

		memcpy( & data[pos], WALLDATA, sizeof( WALLDATA ));

		pos += sizeof( WALLDATA );
		pos += size;

		memcpy( & data[pos], WALLDATA, sizeof( WALLDATA ));

// DebugPrintF( "myCalloc 22 : mem: %p\n", & data[ 4 + sizeof( WALLDATA ) ] );

		return( & data[ 4 + sizeof( WALLDATA ) ] );
	}
	else
	{
// DebugPrintF( "myCalloc 33 : mem: %p\n", mem );

		return( mem );
	}
}

// --

char *myStrdup( char *str )
{
char *copy;

// DebugPrintF( "myStrdup 11 : str %s\n", str );

	if ( str )
	{
		int len = strlen( str );

		copy = myMalloc( len + 1 );

		if ( copy )
		{
			if ( len )
			{ 
				memcpy( copy, str, len );
			}

			copy[len] = 0;
		}
	}
	else
	{
		copy = NULL;
	}

// DebugPrintF( "myStrdup 22 : mem %p, str %s\n", copy, copy );

	return( copy );
}

// --

#ifdef DO_CLIB
char *myASPrintF( char *fmt, ... )
#else
char * VARARGS68K myASPrintF( char *fmt, ... )
#endif
{
va_list ap;
char *str;
char *s;

	va_start( ap, fmt );

// DebugPrintF( "myASPrintF 11 : fmt %s\n", fmt );

	if ( fmt )
	{
		#ifdef DO_CLIB

		if ( vasprintf( & str, fmt, ap ) == -1 )
		{
			str = NULL;
		}

		if (( DoMugWall ) && ( str ))
		{
			s = str;

			str = myStrdup( str );

			free( s );
		}

		#else

		str = VASPrintf( fmt, (APTR) va_getlinearva( ap, uint32 ));

		if (( DoMugWall ) && ( str ))
		{
			s = str;

			str = myStrdup( str );

			FreeVec( s );
		}

		#endif
	}
	else
	{
		str = NULL;
	}

	va_end( ap );

// DebugPrintF( "myASPrintF 22 : mem %p, str %s\n", str, str );

	return( str );
}

// --

void myFree( void *mem )
{
uint32 cnt;
char *data;
int size;

// DebugPrintF( "myFree 11 : mem %p\n", mem );

	if ( mem == NULL )
	{
		goto bailout;
	}

	if ( DoMugWall )
	{
		data = mem;
		data -= 4;
		data -= sizeof( WALLDATA );
		size = ( data[0] << 24 ) | ( data[1] << 16 ) | ( data[2] << 8 ) | ( data[3] << 0 );

		if ( memcmp( & data[4], WALLDATA, sizeof( WALLDATA )))
		{
			printf( "Front Wall Damaged, Mem %p, Size %d\n", mem, size );

			for( cnt=0 ; cnt<sizeof(WALLDATA) ; cnt++ )
			{
				printf( "%02X", data[4+cnt] );
			}

			printf( "\n" );

			for( cnt=0 ; cnt<sizeof(WALLDATA) ; cnt++ )
			{
				printf( "%02X", WALLDATA[cnt] );
			}

			printf( "\n" );
		}

		if ( memcmp( & data[ size - sizeof( WALLDATA ) ], WALLDATA, sizeof( WALLDATA )))
		{
			printf( "Rear Wall Damaged, Mem %p, Size %d\n", mem, size );

			for( cnt=0 ; cnt<sizeof(WALLDATA) ; cnt++ )
			{
				printf( "%02X", data[size-16+cnt] );
			}

			printf( "\n" );

			for( cnt=0 ; cnt<sizeof(WALLDATA) ; cnt++ )
			{
				printf( "%02X", WALLDATA[cnt] );
			}

			printf( "\n" );
		}

		mem = data;
	}

	#ifdef DO_CLIB

	free( mem );

	#else

	FreeVec( mem );

	#endif

bailout:

// DebugPrintF( "myFree 22 :\n" );

	return;
}

// --

#endif

int RFBParseEndpoint(struct ClientNode *cn, const char *text)
{
	const char *host, *separator;
	char *end;
	unsigned long port;
	size_t size;
	char address[16];
	if (!text || !*text)
		return TRUE;

	host = strstr(text, "://");
	host = host ? host + 3 : text;
	separator = strchr(host, ':');
	size = separator ? (size_t)(separator - host) : strlen(host);
	if (!size || size >= 16)
		return TRUE;

	port = cn->cn_ServerPort;
	if (separator)
	{
		if (separator[1] < '0' || separator[1] > '9')
			return TRUE;
		port = strtoul(separator + 1, &end, 10);
		if (*end || !port || port > 65535)
			return TRUE;
	}
	memcpy(address, host, size);
	address[size] = 0;
	cn->cn_ServerURL = myStrdup(address);
	if (!cn->cn_ServerURL)
		return TRUE;
	cn->cn_ServerPort = port;
	return FALSE;
}

struct ClientNode *myCreateNode( struct Config *cfg )
{
struct ClientNode *cn;

	cn = RFBAllocShared(sizeof(*cn), true);

	if ( cn == NULL )
	{
		goto bailout;
	}

	InitSemaphore( & cn->cn_Sema );
	NewList( & cn->cn_Send_CmdList );
	cn->cn_ServerPort = 5900;
	cn->cn_Config = cfg;

bailout:

	return( cn );
}

// --

struct ClientCmd *RFBNewCommand(int type)
{
	struct ClientCmd *cmd = RFBAllocShared(sizeof(*cmd), true);
	if (cmd)
		cmd->cc_Type = type;
	return cmd;
}

void RFBNotifyRefresh(struct ClientNode *cn)
{
	if (!ProgramRunning)
		return;

	ObtainSemaphore(&cn->cn_Sema);
	if (!cn->cn_RefreshPending) {
		struct CommandMessage *msg = RFBAllocShared(sizeof(*msg), true);
		if (msg) {
			cn->cn_RefreshPending = true;
			msg->cm_Command = CMD_RFBRefresh;
			PutMsg(CmdMsgPort, &msg->cm_Message);
		}
	}
	ReleaseSemaphore(&cn->cn_Sema);
}

void myDeleteNode( struct Config *cfg, struct ClientNode *cn )
{
	if ( cn == NULL )
	{
		goto bailout;
	}

	myStop_Client(cfg, cn);
	struct Node *command;
	while ((command = RemHead(&cn->cn_Send_CmdList)))
		FreeVec(command);

	if ( cn->cn_ServerURL )
	{
		myFree( cn->cn_ServerURL );
		cn->cn_ServerURL = NULL;
	}

	memset(cn->cn_Password, 0, sizeof(cn->cn_Password));
	FreeVec( cn );

bailout:

	return;
}

// --

void RFBSetSessionError(struct ClientNode *cn, const char *format, ...)
{
	ObtainSemaphore(&cn->cn_Sema);
	if (!cn->cn_NetReason[0]) {
		va_list args;
		va_start(args, format);
		vsnprintf(cn->cn_NetReason, sizeof(cn->cn_NetReason), format, args);
		va_end(args);
	}
	ReleaseSemaphore(&cn->cn_Sema);
}

static uint64 receive_time(void)
{
#ifdef __amigaos4__
	struct TimeVal now;
	GetUpTime(&now);
	return (uint64)now.Seconds * 1000000 + now.Microseconds;
#else
	struct EClockVal clock;
	ULONG frequency = ReadEClock(&clock);
	uint64 ticks = (uint64)clock.ev_hi << 32 | clock.ev_lo;
	return ticks / frequency * 1000000 + ticks % frequency * 1000000 / frequency;
#endif
}

void RFBStartReceiveDeadline(struct ClientNode *cn, uint32 seconds)
{
	cn->cn_ReceiveDeadline = receive_time() + (uint64)seconds * 1000000;
}

int RFBReceiveSocket(struct Config *cfg, struct ClientNode *cn,
	RFBSocket *socket, int fd, void *data, int length, int flags)
{
	bool handshake = socket == cn->cn_Send_ISocket;
	while (!(handshake ? cn->cn_Send_Stop : cn->cn_Read_Stop)) {
		uint64 now = receive_time();
		if (now >= cn->cn_ReceiveDeadline) {
			RFBSetSessionError(cn, handshake ? "The VNC handshake timed out." :
				"The server stopped sending data during a message.");
			return -1;
		}

		int size = RFB_SOCKET(socket, recv, fd, data, length, flags | MSG_DONTWAIT);
		if (size >= 0) {
			if (size && !handshake)
				cn->cn_ReceiveDeadline = now + RFB_MESSAGE_IDLE_SECONDS * 1000000U;
			return size;
		}
		int error = RFB_SOCKET_ERROR(socket);
		if (error != EWOULDBLOCK) {
			RFBSetSessionError(cn, "Socket receive failed (%d).", error);
			return -1;
		}

		uint32 remaining = cn->cn_ReceiveDeadline - now;
#ifdef __amigaos4__
		if (!handshake && RVNCClientMediaPump(cfg, cn))
			remaining = MIN(remaining, 10000);
#endif
		RFBSocketTimeval timeout = {remaining / 1000000, remaining % 1000000};
		fd_set readfd;
		FD_ZERO(&readfd);
		FD_SET(fd, &readfd);
		ULONG signal = SIGBREAKF_CTRL_D | SIGBREAKF_CTRL_E;
		if (RFB_SOCKET(socket, WaitSelect, fd + 1, &readfd, NULL, NULL, (APTR)&timeout, &signal) < 0) {
			RFBSetSessionError(cn, "Socket wait failed (%d).", RFB_SOCKET_ERROR(socket));
			return -1;
		}
	}
	return -1;
}

int myNetRead(struct Config *cfg, struct ClientNode *cn, void *buffer, int length, int flags)
{
	// Handshake reads use the send task's socket.
	RFBSocket *socket = cn->cn_Read_Idle ? cn->cn_Send_ISocket : cn->cn_Read_ISocket;
	int fd = cn->cn_Read_Idle ? cn->cn_Send_Socket : cn->cn_Read_Socket;
	uint8 *data = buffer;
	int received = 0;
	int rc = 0;
	bool complete = (flags & MSG_WAITALL) && !(flags & MSG_PEEK);

	while (received < length) {
#ifdef HAVE_AMISSL
		if (cn->cn_TLS) {
			rc = RVNCTLSRead(cn->cn_TLS, socket, fd, data + received, length - received, flags, cfg, cn);
			if (rc < 0)
				RFBSetSessionError(cn, "TLS receive failed.");
		} else
#endif
		{
			rc = RFBReceiveSocket(cfg, cn, socket, fd, data + received, length - received, flags & ~MSG_WAITALL);
		}

		if (rc <= 0)
			break;
		received += rc;
		if (!complete)
			break;
	}

	if (rc == 0 && received < length)
		RFBSetSessionError(cn, received ? "The server closed the connection during a message." :
			"The server closed the connection.");

	ObtainSemaphore(&cfg->cfg_ServerSema);
	cfg->cfg_Read_Bytes += received;
	cn->cn_Read_Bytes += received;
	ReleaseSemaphore(&cfg->cfg_ServerSema);

	return (rc < 0 || (complete && received > 0 && received != length)) ? -1 : received;
}

// --

int RFBSendSocket(struct ClientNode *cn, RFBSocket *socket, int fd,
	const void *data, int length)
{
	bool *stop = socket == cn->cn_Send_ISocket ? &cn->cn_Send_Stop : &cn->cn_Read_Stop;
	uint64 deadline = receive_time() + RFB_MESSAGE_IDLE_SECONDS * 1000000U;
	while (!*stop) {
		uint64 now = receive_time();
		if (now >= deadline) {
			RFBSetSessionError(cn, "The server stopped accepting data.");
			return -1;
		}
		int size = RFB_SOCKET(socket, send, fd, (APTR)data, length, MSG_DONTWAIT);
		if (size >= 0)
			return size;
		int error = RFB_SOCKET_ERROR(socket);
		if (error != EWOULDBLOCK) {
			RFBSetSessionError(cn, "Socket send failed (%d).", error);
			return -1;
		}

		uint32 remaining = deadline - now;
		RFBSocketTimeval timeout = {remaining / 1000000, remaining % 1000000};
		fd_set writefd;
		FD_ZERO(&writefd);
		FD_SET(fd, &writefd);
		ULONG signal = SIGBREAKF_CTRL_D | SIGBREAKF_CTRL_E;
		if (RFB_SOCKET(socket, WaitSelect, fd + 1, NULL, &writefd, NULL, (APTR)&timeout, &signal) < 0) {
			RFBSetSessionError(cn, "Socket wait failed (%d).", RFB_SOCKET_ERROR(socket));
			return -1;
		}
	}
	return -1;
}

int myNetSend( struct Config *cfg, struct ClientNode *cn, void *buf, int len )
{
RFBSocket *ISocket;
uint8 *data;
int sent;
int rc;

	ISocket = cn->cn_Send_ISocket;
	data = buf;
	sent = 0;
	rc = 0;

	while ( sent < len )
	{
#ifdef HAVE_AMISSL
		if (cn->cn_TLS) {
			rc = RVNCTLSWrite(cn->cn_TLS, ISocket, cn->cn_Send_Socket, &data[sent], len - sent, cn);
			if (rc < 0)
				RFBSetSessionError(cn, "TLS send failed.");
		} else
#endif
			rc = RFBSendSocket(cn, ISocket, cn->cn_Send_Socket, &data[sent], len - sent);

		if (rc <= 0) {
			if (!rc)
				RFBSetSessionError(cn, "The server closed the connection.");
			break;
		}

		sent += rc;
	}

	ObtainSemaphore( & cfg->cfg_ServerSema );
	cfg->cfg_Send_Bytes += sent;
	cn->cn_Send_Bytes += sent;
	ReleaseSemaphore( & cfg->cfg_ServerSema );

	return( ( sent == len ) ? sent : rc );
}

// --
