
/*
** SPDX-License-Identifier: GPL-3.0-or-later
** Copyright (c) 2023-2024 Rene W. Olsen <renewolsen@gmail.com>
*/

// --

#include "rVNCc.h"
#include "RFB_Media.h"

#include <limits.h>
#ifdef HAVE_AMISSL
#include "RFB_TLS.h"
#endif

// --

static int
myOpen_Net ( struct Config * cfg, struct ClientNode * cn )
{
	RFBSocket * ISocket;
	int					 error;

	error = TRUE;

	cn->cn_Send_SocketBase = OpenLibrary ( "bsdsocket.library", 4 );

	if ( cn->cn_Send_SocketBase == NULL )
	{
		Log_PrintF ( cfg, LOGTYPE_Error, "Error opening bsdsocket library v4" );
		goto bailout;
	}

	#ifdef __amigaos4__
	ISocket = (APTR)GetInterface ( cn->cn_Send_SocketBase, "main", 1, NULL );
#else
	ISocket = cn->cn_Send_SocketBase;
#endif

	if ( ISocket == NULL )
	{
		Log_PrintF ( cfg, LOGTYPE_Error, "Error obtaining bsdsocket interface" );
		goto bailout;
	}

	cn->cn_Send_ISocket = ISocket;

	RFB_SOCKET(ISocket, SocketBaseTags, SBTM_SETVAL ( SBTC_BREAKMASK ), SIGBREAKF_CTRL_D | SIGBREAKF_CTRL_E, TAG_END );

	cn->cn_Send_Socket = RFB_SOCKET(ISocket, socket, AF_INET, SOCK_STREAM, 0 );

	if ( cn->cn_Send_Socket == -1 )
	{
		Log_PrintF ( cfg, LOGTYPE_Error, "Failed to create socket '%s' (%ld)", myStrError ( RFB_SOCKET_ERROR(ISocket) ),
					 RFB_SOCKET_ERROR(ISocket) );
		goto bailout;
	}

	cn->cn_Send_DuplicateSendSocket = RFB_SOCKET(ISocket, ReleaseCopyOfSocket, cn->cn_Send_Socket, UNIQUE_ID );

	if ( cn->cn_Send_DuplicateSendSocket == -1 )
	{
		Log_PrintF ( cfg, LOGTYPE_Error, "Failed to clone Socket. (%d)", myStrError ( RFB_SOCKET_ERROR(ISocket) ), RFB_SOCKET_ERROR(ISocket) );
		goto bailout;
	}

	error = FALSE;

bailout:

	return ( error );
}

// --

static void
myClose_Net ( struct Config * cfg UNUSED, struct ClientNode * cn )
{
	RFBSocket * ISocket;
	int					 s;

	ISocket = cn->cn_Send_ISocket;

	if ( cn->cn_Send_DuplicateSendSocket != -1 )
	{
		s = RFB_SOCKET(ISocket, ObtainSocket, cn->cn_Send_DuplicateSendSocket, AF_INET, SOCK_STREAM, 0 );
		if ( s != -1 )
			RFB_SOCKET(ISocket, CloseSocket, s );
		cn->cn_Send_DuplicateSendSocket = -1;
	}

	if ( cn->cn_Send_Socket != -1 )
	{
		RFB_SOCKET(ISocket, CloseSocket, cn->cn_Send_Socket );
		cn->cn_Send_Socket = -1;
	}

	if ( cn->cn_Send_ISocket )
	{
		#ifdef __amigaos4__
		DropInterface ( (APTR)cn->cn_Send_ISocket );
#endif
		cn->cn_Send_ISocket = NULL;
	}

	if ( cn->cn_Send_SocketBase )
	{
		CloseLibrary ( cn->cn_Send_SocketBase );
		cn->cn_Send_SocketBase = NULL;
	}
}

// --

static int
myVNC_1_Connect ( struct Config * cfg, struct ClientNode * cn )
{
	RFBSocket * ISocket;
	struct sockaddr_in	 saddr;
	int					 err;
	int					 rc;

	Log_PrintF ( cfg, LOGTYPE_Info, "myVNC_1_Connect" );

	ISocket = cn->cn_Send_ISocket;

	err = TRUE;

	memset ( &saddr, 0, sizeof ( saddr ) );
	saddr.sin_family = AF_INET;
	saddr.sin_port	 = htons ( cn->cn_ServerPort );

#ifdef __amigaos4__
	rc = RFB_SOCKET(ISocket, inet_pton, AF_INET, cn->cn_ServerURL, &saddr.sin_addr );

	if ( rc == 0 )
	{
		RFBSetSessionError(cn, "The server address is not valid IPv4.");
		goto bailout;
	}

	if ( rc == -1 )
	{
		RFBSetSessionError(cn, "Could not read the server address (%d).", RFB_SOCKET_ERROR(ISocket));
		goto bailout;
	}
#else
	// The connection form validates all four IPv4 octets before startup.
	saddr.sin_len = sizeof(saddr);
	saddr.sin_addr.s_addr = RFB_SOCKET(ISocket, inet_addr, cn->cn_ServerURL);
#endif

	rc = RFB_SOCKET(ISocket, connect, cn->cn_Send_Socket, (struct sockaddr *)&saddr, sizeof ( saddr ) );

	if ( rc == -1 )
	{
		RFBSetSessionError(cn, "Could not connect to %s:%d (%d).",
			cn->cn_ServerURL, cn->cn_ServerPort, RFB_SOCKET_ERROR(ISocket));
		goto bailout;
	}

	RFBStartReceiveDeadline(cn, 30);
	err = FALSE;

bailout:

	return ( err );
}

enum
{
	RFB_33			   = 3,
	RFB_37			   = 7,
	RFB_38			   = 8,
	RFB_SECURITY_NONE  = 1,
	RFB_SECURITY_VNC   = 2,
	RFB_SECURITY_ULTRA = 17,
};

static int
myVNC_2_Version ( struct Config * cfg, struct ClientNode * cn )
{
	char banner[13];
	int	 version;
	int	 rc;

	rc = myNetRead ( cfg, cn, banner, 12, MSG_WAITALL );

	if ( rc != 12 )
	{
		return ( 0 );
	}

	banner[12] = 0;

	if ( ( memcmp ( banner, "RFB 003.", 8 ) != 0 ) || ( banner[11] != '\n' ) || ( strspn ( &banner[8], "0123456789" ) != 3 )
		 || ( atoi ( &banner[8] ) < RFB_33 ) )
	{
		Log_PrintF ( cfg, LOGTYPE_Error, "Unsupported RFB version banner" );
		return ( 0 );
	}

	// UltraVNC 3.6 announces file transfer and uses the legacy security exchange.
	version				 = atoi ( &banner[8] );
	cn->cn_UltraSecurity = version == 6;
	if ( ( version != RFB_37 ) && ( version != RFB_38 ) )
	{
		version = RFB_33;
	}
	snprintf ( banner, sizeof ( banner ), "RFB 003.%03d\n", version );

	if ( myNetSend ( cfg, cn, banner, 12 ) != 12 )
	{
		return ( 0 );
	}

	Log_PrintF ( cfg, LOGTYPE_Info, "Using RFB 3.%d", version );
	return ( version );
}

static void
myVNC_SecurityFailure ( struct Config * cfg, struct ClientNode * cn )
{
	char   reason[513];
	uint32 length;

	if ( myNetRead ( cfg, cn, &length, sizeof ( length ), MSG_WAITALL ) == sizeof ( length ) )
	{
		length = MIN ( ntohl ( length ), sizeof ( reason ) - 1 );
		if ( ( length ) && ( myNetRead ( cfg, cn, reason, length, MSG_WAITALL ) == (int)length ) )
		{
			reason[length] = 0;
			Log_PrintF ( cfg, LOGTYPE_Error, "RFB security failed: %s", reason );
			return;
		}
	}
	Log_PrintF ( cfg, LOGTYPE_Error, "RFB security failed" );
}

#ifdef HAVE_AMISSL
static bool
vencrypt_client ( struct Config * cfg, struct ClientNode * cn, const char * ca )
{
	uint8  version[2], count, ack, subtype[4];
	uint32 wanted  = cn->cn_HasPassword ? 261 : 260;
	bool   offered = false;

	if ( myNetRead ( cfg, cn, version, 2, MSG_WAITALL ) != 2 || version[0] != 0 || version[1] < 2 )
		return false;
	version[1] = 2;
	if ( myNetSend ( cfg, cn, version, 2 ) != 2 || myNetRead ( cfg, cn, &ack, 1, MSG_WAITALL ) != 1 || ack
		 || myNetRead ( cfg, cn, &count, 1, MSG_WAITALL ) != 1 || ! count )
		return false;
	for ( unsigned int i = 0; i < count; ++i )
	{
		if ( myNetRead ( cfg, cn, subtype, 4, MSG_WAITALL ) != 4 )
			return false;
		if ( RFBGet32 ( subtype ) == wanted )
			offered = true;
	}
	subtype[0] = subtype[1] = 0;
	subtype[2]				= wanted >> 8;
	subtype[3]				= wanted;
	if ( ! offered || myNetSend ( cfg, cn, subtype, 4 ) != 4 || myNetRead ( cfg, cn, &ack, 1, MSG_WAITALL ) != 1 || ack != 1 )
		return false;
	cn->cn_TLS = RVNCTLSOpen(cn->cn_Send_ISocket, cn->cn_Send_Socket, cn->cn_ServerURL, ca,
		NULL, NULL, cfg, cn);
	return cn->cn_TLS != NULL;
}
#endif

static int
myVNC_3_Auth ( struct Config * cfg, struct ClientNode * cn, int version )
{
	uint8  types[255];
	uint8  count;
	uint8  selected;
	uint8  challenge[16];
	uint32 security;
	char   ca[512]	   = { 0 };
	char   required[8] = { 0 };
	bool   useTLS = GetVar ( "RVNCC_TLS_CA", ca, sizeof ( ca ), 0 ) > 0
					|| ( GetVar ( "RVNCC_REQUIRE_TLS", required, sizeof ( required ), 0 ) > 0 && ! strcmp ( required, "1" ) );
#ifndef HAVE_AMISSL
	if ( useTLS )
	{
		RFBSetSessionError(cn, "TLS is configured but this rVNCc build lacks TLS.");
		Log_PrintF ( cfg, LOGTYPE_Error, "TLS is configured but this rVNCc build lacks TLS" );
		return TRUE;
	}
#endif
	if ( useTLS && version != RFB_38 )
	{
		Log_PrintF ( cfg, LOGTYPE_Error, "TLS requires RFB 3.8" );
		return TRUE;
	}

	if ( version == RFB_33 )
	{
		if ( myNetRead ( cfg, cn, &security, sizeof ( security ), MSG_WAITALL ) != sizeof ( security ) )
		{
			return ( TRUE );
		}
		security = ntohl ( security );
	}
	else
	{
		if ( myNetRead ( cfg, cn, &count, 1, MSG_WAITALL ) != 1 )
		{
			return ( TRUE );
		}
		security = 0;
		if ( count )
		{
			if ( myNetRead ( cfg, cn, types, count, MSG_WAITALL ) != count )
			{
				return ( TRUE );
			}
			// The UltraVNC capability layer repeats negotiation before authentication.
			#ifdef __amigaos4__
			if ( version == RFB_38 && memchr ( types, RFB_SECURITY_ULTRA, count ) )
			{
				uint32 continuation;
				selected = RFB_SECURITY_ULTRA;
				if ( myNetSend ( cfg, cn, &selected, 1 ) != 1 || myNetRead ( cfg, cn, &continuation, 4, MSG_WAITALL ) != 4
					 || ntohl ( continuation ) != UINT32_MAX || myNetRead ( cfg, cn, &count, 1, MSG_WAITALL ) != 1 || ! count
					 || myNetRead ( cfg, cn, types, count, MSG_WAITALL ) != count )
					return TRUE;
				cn->cn_UltraSecurity = true;
			}
#endif
#ifdef HAVE_AMISSL
			if ( useTLS )
			{
				if ( ! memchr ( types, 19, count ) )
				{
					Log_PrintF ( cfg, LOGTYPE_Error, "The server did not offer VeNCrypt TLS" );
					return TRUE;
				}
				selected = 19;
				if ( myNetSend ( cfg, cn, &selected, 1 ) != 1 || ! vencrypt_client ( cfg, cn, ca ) )
				{
					Log_PrintF ( cfg, LOGTYPE_Error, "VeNCrypt TLS negotiation or certificate verification failed" );
					return TRUE;
				}
				security = cn->cn_HasPassword ? RFB_SECURITY_VNC : RFB_SECURITY_NONE;
			}
			else
#endif
			{
				if ( cn->cn_HasPassword && memchr ( types, RFB_SECURITY_VNC, count ) )
				{
					security = RFB_SECURITY_VNC;
				}
				else if ( memchr ( types, RFB_SECURITY_NONE, count ) )
				{
					security = RFB_SECURITY_NONE;
				}
				else
				{
					Log_PrintF ( cfg, LOGTYPE_Error, "No usable RFB security type offered. Check the password." );
					return ( TRUE );
				}
				selected = security;
				if ( myNetSend ( cfg, cn, &selected, 1 ) != 1 )
				{
					return ( TRUE );
				}
			}
		}
	}

	switch ( security )
	{
		case 0:
			myVNC_SecurityFailure ( cfg, cn );
			return ( TRUE );
		case RFB_SECURITY_NONE:
			if ( version < RFB_38 )
			{
				return ( FALSE );
			}
			break;
		case RFB_SECURITY_VNC:
			if ( ! cn->cn_HasPassword )
			{
				Log_PrintF ( cfg, LOGTYPE_Error, "Server requires a VNC password" );
				return ( TRUE );
			}
			if ( myNetRead ( cfg, cn, challenge, sizeof ( challenge ), MSG_WAITALL ) != sizeof ( challenge ) )
			{
				return ( TRUE );
			}
			RFBEncryptChallenge ( challenge, cn->cn_Password );
			if ( myNetSend ( cfg, cn, challenge, sizeof ( challenge ) ) != sizeof ( challenge ) )
			{
				return ( TRUE );
			}
			break;
		default:
			Log_PrintF ( cfg, LOGTYPE_Error, "Unsupported RFB security type %lu", security );
			return ( TRUE );
	}

	if ( myNetRead ( cfg, cn, &security, sizeof ( security ), MSG_WAITALL ) != sizeof ( security ) )
	{
		return ( TRUE );
	}
	if ( security )
	{
		if ( version == RFB_38 )
		{
			myVNC_SecurityFailure ( cfg, cn );
		}
		else
		{
			Log_PrintF ( cfg, LOGTYPE_Error, "VNC authentication failed" );
		}
		return ( TRUE );
	}
	return ( FALSE );
}

static int
myVNC_4_ClientMsg ( struct Config * cfg, struct ClientNode * cn )
{
	char buf[1];
	int	 err;
	int	 rc;

	Log_PrintF ( cfg, LOGTYPE_Info, "myVNC_4_ClientMsg" );

	err = TRUE;

	// -- Get Server Version

	buf[0] = cn->cn_Shared;

	rc = myNetSend ( cfg, cn, &buf, 1 );

	if ( rc <= 0 )
	{
		Log_PrintF ( cfg, LOGTYPE_Info, "myVNC_4_ClientMsg fail 1" );
		goto bailout;
	}

	err = FALSE;

bailout:

	return ( err );
}

#pragma pack( 1 )

struct ServerInitMessage
{
	uint16 sim_Width;
	uint16 sim_Height;
	uint8  sim_BitsPerPixel;
	uint8  sim_Depth;
	uint8  sim_BigEndian;
	uint8  sim_TrueColor;
	uint16 sim_RedMax;
	uint16 sim_GreenMax;
	uint16 sim_BlueMax;
	uint8  sim_RedShift;
	uint8  sim_GreenShift;
	uint8  sim_BlueShift;
	uint8  sim_Pad;
	uint8  sim_Pad2;
	uint8  sim_Pad3;
	uint32 sim_NameLength;
	// Name String
};

#pragma pack( 0 )

static int
myVNC_5_ServerMsg ( struct Config * cfg, struct ClientNode * cn )
{
	struct ServerInitMessage sim;
	char *					 buf;
	int						 err;
	int						 rc;

	Log_PrintF ( cfg, LOGTYPE_Info, "myVNC_5_ServerMsg" );

	err = TRUE;

	// -- Get Server Version

	rc = myNetRead ( cfg, cn, &sim, sizeof ( sim ), MSG_WAITALL );

	if ( rc <= 0 )
	{
		Log_PrintF ( cfg, LOGTYPE_Info, "myVNC_5_ServerMsg fail 1" );
		goto bailout;
	}

	// The framebuffer size is stored as an int throughout the client.
	if ( ( ! sim.sim_Width ) || ( ! sim.sim_Height ) || ( sim.sim_Width > INT_MAX / 4 / sim.sim_Height )
		 || ( sim.sim_NameLength > 64U * 1024 ) )
	{
		Log_PrintF ( cfg, LOGTYPE_Error, "Invalid framebuffer dimensions or desktop name length" );
		goto bailout;
	}

	// printf ( "Server Default PixelFormat\n" );
	// printf ( "\n" );
	// printf ( " Width........: %d\n", sim.sim_Width );
	// printf ( " Height.......: %d\n", sim.sim_Height );
	// printf ( " BitsPerPixel.: %d\n", sim.sim_BitsPerPixel );
	// printf ( " Depth........: %d\n", sim.sim_Depth );
	// printf ( " BigEndian....: %d\n", sim.sim_BigEndian );
	// printf ( " TrueColor....: %d\n", sim.sim_TrueColor );
	// printf ( " RedMax.......: %d\n", sim.sim_RedMax );
	// printf ( " GreenMax.....: %d\n", sim.sim_GreenMax );
	// printf ( " BlueMax......: %d\n", sim.sim_BlueMax );
	// printf ( " RedShift.....: %d\n", sim.sim_RedShift );
	// printf ( " GreenShift...: %d\n", sim.sim_GreenShift );
	// printf ( " BlueShift....: %d\n", sim.sim_BlueShift );
	// printf ( " Pad..........: %d\n", sim.sim_Pad );
	// printf ( " Pad2.........: %d\n", sim.sim_Pad2 );
	// printf ( " Pad3.........: %d\n", sim.sim_Pad3 );
	// printf ( " NameLen......: %ld\n", sim.sim_NameLength );

	if ( sim.sim_NameLength )
	{
		buf = malloc ( sim.sim_NameLength + 1 );

		if ( ! buf )
		{
			Log_PrintF ( cfg, LOGTYPE_Error, "Could not allocate the desktop name" );
			goto bailout;
		}

		rc = myNetRead ( cfg, cn, buf, sim.sim_NameLength, MSG_WAITALL );

		if ( rc <= 0 )
		{
			free ( buf );
			Log_PrintF ( cfg, LOGTYPE_Info, "myVNC_5_ServerMsg fail 3" );
			goto bailout;
		}

		buf[rc] = 0;
		printf ( " Name.........: %s\n", buf );

		free ( buf );
	}

	printf ( "\n" );

	cn->cn_Indexed = ! sim.sim_TrueColor;
	if ( ! RFBResizeFramebuffer ( cn, sim.sim_Width, sim.sim_Height ) )
	{
		Log_PrintF ( cfg, LOGTYPE_Error, "Could not allocate the framebuffer" );
		goto bailout;
	}
	RFBNotifyRefresh ( cn );

	err = FALSE;

bailout:

	return ( err );
}

// --

#if 0

struct PixelMessage
{
	uint8	pm_Type;
	uint8	pm_Pad;
	uint8	pm_Pad2;
	uint8	pm_Pad3;
	uint8	pm_BitsPerPixel;
	uint8	pm_Depth;
	uint8	pm_BigEndian;
	uint8	pm_TrueColor;
	uint16	pm_RedMax;
	uint16	pm_GreenMax;
	uint16	pm_BlueMax;
	uint8	pm_RedShift;
	uint8	pm_GreenShift;
	uint8	pm_BlueShift;
	uint8	pm_Pad4;
	uint8	pm_Pad5;
	uint8	pm_Pad6;
};

#endif

static int
myVNC_6_SetPixelFormat ( struct Config * cfg, struct ClientNode * cn )
{
	struct PixelMessage pm;
	int					err;
	int					rc;

	err = TRUE;

	pm.pm_Type		   = 0; // Set Pixel Format;
	pm.pm_Pad		   = 0;
	pm.pm_Pad2		   = 0;
	pm.pm_Pad3		   = 0;
	pm.pm_BitsPerPixel = cn->cn_Indexed ? 8 : 32;
	pm.pm_Depth		   = cn->cn_Indexed ? 8 : 24;
	pm.pm_BigEndian	   = 1;
	pm.pm_TrueColor	   = ! cn->cn_Indexed;
	pm.pm_RedMax	   = 255;
	pm.pm_GreenMax	   = 255;
	pm.pm_BlueMax	   = 255;
	pm.pm_RedShift	   = 16;
	pm.pm_GreenShift   = 8;
	pm.pm_BlueShift	   = 0;
	pm.pm_Pad4		   = 0;
	pm.pm_Pad5		   = 0;
	pm.pm_Pad6		   = 0;

	rc = myNetSend ( cfg, cn, &pm, sizeof ( pm ) );

	if ( rc <= 0 )
	{
		Log_PrintF ( cfg, LOGTYPE_Info, "myVNC_SetPixelFormat fail 1" );
		goto bailout;
	}

	err = FALSE;

bailout:

	return ( err );
}

// --

static int
myVNC_7_SetEncoding ( struct Config * cfg, struct ClientNode * cn )
{
	static const int32 encodings[] = {
		RFB_COPYRECT,
		RFB_TIGHT,
#ifdef HAVE_PNG
		RFB_TIGHT_PNG,
#endif
		RFB_ZRLE,
		RFB_ZLIB,
		RFB_TRLE,
		RFB_HEXTILE,
		RFB_RRE,
		RFB_CORRE,
		RFB_RAW,
		RFB_TIGHT_NO_ZLIB,
		RFB_EXT_DESKTOP_SIZE,
		RFB_EXT_CLIPBOARD,
#ifdef __amigaos4__
		RFB_CURSOR,
#endif
		RFB_DESKTOP_SIZE,
		RFB_LAST_RECT,
#ifdef __amigaos4__
		RVNC_MEDIA_ENCODING,
		RVNC_MEDIA_AUDIO_STATE_ENCODING,
		RVNC_MEDIA_RELIABLE_ENCODING,
#endif
#ifdef HAVE_JPEG
		RFB_JPEG_QUALITY_8,
#endif
	};
	struct
	{
		uint8  type, pad;
		uint16 count;
		uint32 values[sizeof ( encodings ) / sizeof ( encodings[0] )];
	} message = { .type = 2 };

	if ( RFBZLibAvailable() )
	{
		cn->cn_ZRLE = InflateInit ( &cn->cn_ZRLEInflate ) == Z_OK;
		cn->cn_Zlib = InflateInit ( &cn->cn_ZlibInflate ) == Z_OK;
	}

	for ( unsigned int i = 0; i < sizeof ( encodings ) / sizeof ( encodings[0] ); ++i )
	{
		if ( ( encodings[i] == RFB_TIGHT_PNG && cn->cn_Indexed ) || ( encodings[i] == RFB_ZRLE && ! cn->cn_ZRLE )
			 || ( encodings[i] == RFB_ZLIB && ! cn->cn_Zlib )
			 || ( ( encodings[i] == RFB_TIGHT_NO_ZLIB || encodings[i] == RFB_EXT_CLIPBOARD ) && ! RFBZLibAvailable() )
			 || ( encodings[i] == RFB_TIGHT && ! RFBZLibAvailable() )
#ifdef __amigaos4__
			 || ( ( encodings[i] == RVNC_MEDIA_ENCODING || encodings[i] == RVNC_MEDIA_AUDIO_STATE_ENCODING
					|| encodings[i] == RVNC_MEDIA_RELIABLE_ENCODING )
				  && ! cn->cn_Media )
#endif
		   )
			continue;
		message.values[message.count++] = htonl ( (uint32)encodings[i] );
	}
	unsigned int length = 4 + 4 * message.count;
	message.count		= htons ( message.count );
	return myNetSend ( cfg, cn, &message, length ) != (int)length;
}

// --

static int
myVNC_RequestUpdate ( struct Config * cfg, struct ClientNode * cn, int x, int y, int w, int h, int inc )
{
	struct UpdateRequestMessage urm;
	int							err;
	int							rc;

	err = TRUE;

	urm.urm_Type		= 3; // Update Request
	urm.urm_XPos		= x;
	urm.urm_YPos		= y;
	urm.urm_Width		= w;
	urm.urm_Height		= h;
	urm.urm_Incremental = inc;

	rc = myNetSend ( cfg, cn, &urm, sizeof ( urm ) );

	if ( rc <= 0 )
	{
		Log_PrintF ( cfg, LOGTYPE_Info, "myVNC_RequestUpdate fail 1" );
		goto bailout;
	}

	err = FALSE;

bailout:

	return ( err );
}

// --

#pragma pack( 1 )

struct MouseMessage
{
	uint8  mm_Type;
	uint8  mm_Buttons;
	uint16 mm_X;
	uint16 mm_Y;
};

#pragma pack( 0 )

static int
myHandle_Mouse ( struct Config * cfg, struct ClientNode * cn, struct ClientCmd * cc )
{
	struct MouseMessage mm;
	int					err;
	int					rc;

	err = TRUE;

	mm.mm_Type	  = 5; // Mouse
	mm.mm_Buttons = cc->cc_Data.cc_MouseMove.buttons;
	mm.mm_X		  = cc->cc_Data.cc_MouseMove.x;
	mm.mm_Y		  = cc->cc_Data.cc_MouseMove.y;

	rc = myNetSend ( cfg, cn, &mm, sizeof ( mm ) );

	// printf( "Mouse: rc %d, %dx%d\n", rc, mm.mm_X, mm.mm_Y );

	if ( rc <= 0 )
	{
		Log_PrintF ( cfg, LOGTYPE_Info, "myHandle_Mouse fail 1" );
		goto bailout;
	}

	err = FALSE;

bailout:

	return ( err );
}

// --

// --

#pragma pack( 1 )

struct KeyMessage
{
	uint8  km_Type;
	uint8  km_Down;
	uint8  km_Pad;
	uint8  km_Pad2;
	uint32 km_Key;
};

#pragma pack( 0 )

static int
myHandle_Keyboard ( struct Config * cfg, struct ClientNode * cn, struct ClientCmd * cc )
{
	struct KeyMessage km;
	int				  err;
	int				  rc;

	err = TRUE;

	km.km_Type = 4; // Key
	km.km_Down = cc->cc_Data.cc_Key.Down;
	km.km_Pad  = 0;
	km.km_Pad2 = 0;
	km.km_Key  = cc->cc_Data.cc_Key.Key;

	rc = myNetSend ( cfg, cn, &km, sizeof ( km ) );

	// printf ( "Key: rc %d, Down %d, Key: %04lx\n", rc, km.km_Down, km.km_Key );

	if ( rc <= 0 )
	{
		Log_PrintF ( cfg, LOGTYPE_Info, "myHandle_Keyboard fail 1" );
		goto bailout;
	}

	err = FALSE;

bailout:

	return ( err );
}

// --

static int
myHandle_SendCmds ( struct Config * cfg, struct ClientNode * cn, struct ClientCmd * cc )
{
	int err;

	switch ( cc->cc_Type )
	{
		case CCCmd_SendMouse:
		{
			err = myHandle_Mouse ( cfg, cn, cc );
			break;
		}

		case CCCmd_SendKey:
		{
			err = myHandle_Keyboard ( cfg, cn, cc );
			break;
		}

#ifdef __amigaos4__
		case CCCmd_Media:
			err = RVNCClientMediaCommand ( cfg, cn, cc->cc_Data.cc_MediaOp, cc->cc_Path );
			break;
#endif

		case CCCmd_SendClipboard:
		{
			err = RFBSendClipboard ( cfg, cn, cc->cc_Path, cc->cc_Data.cc_ClipboardLength );
			break;
		}

		default:
		{
			printf ( "myHandle_SendCmds unknown\n" );
			err = FALSE;
			break;
		}
	}

	return ( err );
}

// --

static void
myProcess_Main ( struct Config * cfg, struct ClientNode * cn )
{
	// struct myRect oldrect;
	struct ClientCmd * cc;
	int				   error;
	int				   version;

	Log_PrintF ( cfg, LOGTYPE_Info, "Client 1/8" );

	if ( myVNC_1_Connect ( cfg, cn ) )
	{
		Log_PrintF ( cfg, LOGTYPE_Info, "myProcess_Main fail 1" );
		goto bailout;
	}

	Log_PrintF ( cfg, LOGTYPE_Info, "Client 2/8" );

	version = myVNC_2_Version ( cfg, cn );

	if ( ! version )
	{
		RFBSetSessionError(cn, "The server did not offer a supported RFB version.");
		goto bailout;
	}

	Log_PrintF ( cfg, LOGTYPE_Info, "Client 3/8" );

	error = myVNC_3_Auth ( cfg, cn, version );
	memset ( cn->cn_Password, 0, sizeof ( cn->cn_Password ) );
	cn->cn_HasPassword = FALSE;

	if ( error )
	{
		RFBSetSessionError(cn, "VNC authentication or TLS negotiation failed.");
		goto bailout;
	}

	Log_PrintF ( cfg, LOGTYPE_Info, "Client 4/8" );

	if ( myVNC_4_ClientMsg ( cfg, cn ) )
	{
		Log_PrintF ( cfg, LOGTYPE_Info, "myProcess_Main fail 4" );
		goto bailout;
	}

	Log_PrintF ( cfg, LOGTYPE_Info, "Client 5/8" );

	if ( myVNC_5_ServerMsg ( cfg, cn ) )
	{
		RFBSetSessionError(cn, "Invalid server initialization message.");
		goto bailout;
	}

	Log_PrintF ( cfg, LOGTYPE_Info, "Client 6/8" );

	if ( myVNC_6_SetPixelFormat ( cfg, cn ) )
	{
		Log_PrintF ( cfg, LOGTYPE_Info, "myProcess_Main fail 6" );
		goto bailout;
	}

	Log_PrintF ( cfg, LOGTYPE_Info, "Client 7/8" );

#ifdef __amigaos4__
	if ( version == RFB_38 )
		RVNCClientMediaInit ( cn );
	if ( cn->cn_UltraSecurity )
		RVNCUltraFileInit ( cn );
#endif

	if ( myVNC_7_SetEncoding ( cfg, cn ) )
	{
		Log_PrintF ( cfg, LOGTYPE_Info, "myProcess_Main fail 7" );
		goto bailout;
	}

	Log_PrintF ( cfg, LOGTYPE_Info, "Client 8/8 yay" );

	// -- Request Full Screen

	cn->cn_GotUpdate  = FALSE;
	cn->cn_FullUpdate = FALSE;
	if ( myVNC_RequestUpdate ( cfg, cn, 0, 0, cn->cn_GfxWidth, cn->cn_GfxHeight, FALSE ) )
	{
		goto bailout;
	}

	// --

	ObtainSemaphore(&cn->cn_Sema);
	cn->cn_Established = true;
	cn->cn_Send_Running = TRUE;
	cn->cn_Read_Idle = FALSE;
	ReleaseSemaphore(&cn->cn_Sema);
	RFBNotifyRefresh ( cn );

	while ( cn->cn_Send_Running && !cn->cn_Send_Stop )
	{
		if ( cn->cn_Send_GotCmd )
		{
			cn->cn_Send_GotCmd = FALSE;

			while ( TRUE )
			{
				ObtainSemaphore ( &cn->cn_Sema );
				cc = (APTR)RemHead ( &cn->cn_Send_CmdList );
				ReleaseSemaphore ( &cn->cn_Sema );

				if ( ! cc )
				{
					break;
				}

				error = myHandle_SendCmds ( cfg, cn, cc );
				FreeVec ( cc );

				if ( error )
				{
					goto bailout;
				}
			}
		}

		ObtainSemaphore ( &cn->cn_Sema );
		bool update = cn->cn_GotUpdate;
		bool full	= cn->cn_FullUpdate;
		int	 width	= cn->cn_GfxWidth;
		int	 height = cn->cn_GfxHeight;
		if ( update )
		{
			cn->cn_GotUpdate  = FALSE;
			cn->cn_FullUpdate = FALSE;
		}
		ReleaseSemaphore ( &cn->cn_Sema );
		if ( update && myVNC_RequestUpdate ( cfg, cn, 0, 0, width, height, ! full ) )
			goto bailout;

		if ( RFBPollClipboard ( cfg, cn )
#ifdef __amigaos4__
		     || RVNCClientMediaPoll ( cfg, cn ) || RVNCUltraFilePoll ( cfg, cn )
#endif
		   )
			goto bailout;
		Delay ( cn->cn_Media ? 1 : 2 );
	}

bailout:

	cn->cn_Read_Running = FALSE;

	Log_PrintF ( cfg, LOGTYPE_Info, "CONNECT 99" );

}

// --

static int
myProcess_Init ( struct Config * cfg, struct ClientNode * cn )
{
	int retval;

	retval = FALSE;

	cn->cn_Read_Idle				= 1;
	cn->cn_Send_Socket				= -1;
	cn->cn_Send_DuplicateSendSocket = -1;

	// --

	if ( myOpen_Net ( cfg, cn ) )
	{
		goto bailout;
	}

	// --

	if ( myStart_Client_Read ( cfg, cn ) )
	{
		goto bailout;
	}

	// --

	retval = TRUE;

bailout:

	return ( retval );
}

// --

static void
myProcess_Free ( struct Config * cfg, struct ClientNode * cn )
{
	myStop_Client_Read ( cfg, cn );
#ifdef __amigaos4__
	RVNCClientMediaClose ( cn );
	RVNCUltraFileClose ( cn );
#endif
#ifdef HAVE_AMISSL
	RVNCTLSClose ( cn->cn_TLS );
	cn->cn_TLS = NULL;
#endif

	myClose_Net ( cfg, cn );

	ObtainSemaphore ( &cn->cn_Sema );
	free(cn->cn_ClipboardPayload);
	cn->cn_ClipboardPayload = NULL;
	cn->cn_ClipboardLength = 0;
	cn->cn_ClipboardPending = 0;
	cn->cn_ClipboardPeer = 0;

	if ( cn->cn_GfxMemory )
	{
		FreeVec ( cn->cn_GfxMemory );
		//		myFree( cn->cn_GfxMemory );
		cn->cn_GfxMemory = NULL;
	}

	FreeVec ( cn->cn_GfxIndices );
	cn->cn_GfxIndices = NULL;
	FreeVec ( cn->cn_CursorIndices );
	cn->cn_CursorIndices = NULL;
	if ( cn->cn_ZRLE )
	{
		InflateEnd ( &cn->cn_ZRLEInflate );
		cn->cn_ZRLE = false;
	}
	if ( cn->cn_Zlib )
	{
		InflateEnd ( &cn->cn_ZlibInflate );
		cn->cn_Zlib = false;
	}
	for ( unsigned int i = 0; i < 4; ++i )
	{
		if ( cn->cn_TightStream[i] )
		{
			InflateEnd ( &cn->cn_TightInflate[i] );
			cn->cn_TightStream[i] = false;
		}
	}
	FreeVec ( cn->cn_CursorPixels );
	cn->cn_CursorPixels	 = NULL;
	cn->cn_CursorVersion = 0;
	memset ( cn->cn_Password, 0, sizeof ( cn->cn_Password ) );
	cn->cn_Send_Running = FALSE;
	while ( true )
	{
		struct Node * command = RemHead ( &cn->cn_Send_CmdList );
		if ( ! command )
			break;
		FreeVec ( command );
	}

	ReleaseSemaphore ( &cn->cn_Sema );
}

// --

static void
myClientProcess ( void )
{
	struct Task *self = FindTask ( NULL );
	struct StartMessage *start = RFBGetWorkerStart(self);
	struct Config *cfg = start->Config;
	struct ClientNode *cn = start->Client;
	bool stopping;
	struct CommandStartClient *failed = NULL;

	bool started = myProcess_Init(cfg, cn);
	if (started) {
		cn->cn_Send_TaskAdr = self;
		cn->cn_Send_Status = PROCESS_Running;
		RFBReplyWorkerStart(start, true);
		myProcess_Main(cfg, cn);
	} else {
		RFBSetSessionError(cn, "Could not start the client network tasks.");
	}

	Forbid();
	cn->cn_Send_Status = PROCESS_Stopping;
	cn->cn_Send_TaskAdr = NULL;
	stopping = cn->cn_Send_Stop;
	Permit();

	myProcess_Free(cfg, cn);
	if (started && !stopping) {
		if (cn->cn_Established) {
			RFBSetSessionError(cn, "The connection ended.");
			ObtainSemaphore(&cn->cn_Sema);
			cn->cn_Disconnected = true;
			ReleaseSemaphore(&cn->cn_Sema);
			RFBNotifyRefresh(cn);
		} else {
			failed = myCalloc(sizeof(*failed));
			if (failed) {
				failed->csc_Command = CMD_ClientFailed;
				failed->csc_Client = cn;
			}
		}
	}
	if (cn->cn_NetReason[0])
		Log_PrintF(cfg, LOGTYPE_Info, "Connection ended: %s", cn->cn_NetReason);

	Forbid();
	cn->cn_Send_Status = PROCESS_Stopped;
	if (failed)
		PutMsg(CmdMsgPort, &failed->csc_Message);
	if (!started)
		RFBReplyWorkerStart(start, false);
	Permit();
}

// --

struct StartMessage *RFBGetWorkerStart(struct Task *self)
{
#ifdef __amigaos4__
	return self->tc_UserData;
#else
	struct MsgPort *port = &((struct Process *)self)->pr_MsgPort;
	WaitPort(port);
	return (struct StartMessage *)GetMsg(port);
#endif
}

void RFBReplyWorkerStart(struct StartMessage *start, bool started)
{
	start->Started = started;
	Signal(start->Parent, start->Signal);
}

int RFBStartWorker(struct Config *cfg, struct ClientNode *cn, uint8 *status,
	bool *stop, const char *name, void (*entry)(void))
{
	while (*status == PROCESS_Starting || *status == PROCESS_Stopping)
		Delay(2);
	if (*status == PROCESS_Running)
		return FALSE;

	int signal = AllocSignal(-1);
	if (signal < 0)
		return TRUE;
	struct StartMessage msg = {
		.Parent = FindTask(NULL), .Config = cfg, .Client = cn, .Signal = 1UL << signal
	};
	*stop = false;
	*status = PROCESS_Starting;
	struct TagItem tags[] = {
		{NP_Name, (ULONG)name}, {NP_Priority, 1}, {NP_Entry, (ULONG)entry},
#ifdef __amigaos4__
		{NP_Child, TRUE}, {NP_UserData, (ULONG)&msg},
#else
		{NP_StackSize, 32768},
#endif
		{TAG_END, 0}
	};
	struct Process *worker = CreateNewProc(tags);
	if (worker) {
#ifndef __amigaos4__
		msg.Message.mn_Length = sizeof(msg);
		PutMsg(&worker->pr_MsgPort, &msg.Message);
#endif
		Wait(msg.Signal);
	} else
		*status = PROCESS_Stopped;

	FreeSignal(signal);
	return !msg.Started;
}

// The caller holds Forbid while checking the task and posting its signal.
static void request_worker_stop(uint8 status, struct Task *task, bool *stop)
{
	if (status == PROCESS_Running && !*stop) {
		*stop = true;
		Signal(task, SIGBREAKF_CTRL_D | SIGBREAKF_CTRL_E);
	}
}

void RFBStopWorker(uint8 *status, struct Task **task, bool *stop)
{
	Forbid();
	while (*status != PROCESS_Stopped) {
		request_worker_stop(*status, *task, stop);
		Permit();
		Delay(2);
		Forbid();
	}
	Permit();
}

int myStart_Client(struct Config *cfg, struct ClientNode *cn)
{
	return RFBStartWorker(cfg, cn, &cn->cn_Send_Status, &cn->cn_Send_Stop,
		"Client Process", myClientProcess);
}

void myStop_Client(struct Config *cfg UNUSED, struct ClientNode *cn)
{
	// Either task can be waiting for the other to release the TLS semaphore.
	Forbid();
	request_worker_stop(cn->cn_Send_Status, cn->cn_Send_TaskAdr, &cn->cn_Send_Stop);
	request_worker_stop(cn->cn_Read_Status, cn->cn_Read_TaskAdr, &cn->cn_Read_Stop);
	Permit();
	RFBStopWorker(&cn->cn_Send_Status, &cn->cn_Send_TaskAdr, &cn->cn_Send_Stop);
}

// --
