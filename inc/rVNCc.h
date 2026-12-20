
/*
** SPDX-License-Identifier: GPL-3.0-or-later
** Copyright (c) 2023-2024 Rene W. Olsen <renewolsen@gmail.com>
*/

#ifndef RVNCC_H
#define RVNCC_H

// --

#define __USE_BASETYPE__
#define __USE_INLINE__

#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/input.h>
#include <proto/keymap.h>
#include <proto/iffparse.h>
#include <proto/timer.h>
#include <devices/input.h>
#include <dos/dostags.h>
#include <exec/memory.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef __amigaos4__
#include <proto/application.h>
#include <proto/arexx.h>
#include <proto/button.h>
#include <proto/clicktab.h>
#include <proto/commodities.h>
#include <proto/label.h>
#include <proto/z.h>
#include <proto/layers.h>
#include <proto/layout.h>
#include <proto/scroller.h>
#include <proto/string.h>
#include <proto/utility.h>
#include <proto/window.h>

#include <classes/arexx.h>
#include <classes/window.h>
#include <gadgets/button.h>
#include <gadgets/clicktab.h>
#include <gadgets/layout.h>
#include <gadgets/scroller.h>
#include <gadgets/string.h>
#include <images/label.h>
#include <intuition/icclass.h>
#include <intuition/gadgetclass.h>
#include <reaction/reaction_class.h>

// The socket interface belongs to each client task.
#define __NOLIBBASE__
#define __NOGLOBALIFACE__
#undef  __USE_INLINE__
#include <proto/bsdsocket.h>
#define __USE_INLINE__
#undef  __NOGLOBALIFACE__
#undef  __NOLIBBASE__
 
typedef struct SocketIFace RFBSocket;
typedef struct timeval RFBSocketTimeval;
typedef uint32 RFBZLibSize;
#define RFB_SOCKET(base, method, ...) (base)->method(__VA_ARGS__)
#define RFB_SOCKET_ERROR(base) (base)->Errno()
#define RFBAllocShared(size, clear) AllocVecTags((size), AVT_Type, MEMF_SHARED, \
	(clear) ? AVT_Clear : TAG_IGNORE, 0, TAG_END)
#define RFBZLibAvailable() (IZ != NULL)
#else
#include <amiga_compiler.h>
#include <clib/alib_protos.h>
#define __NOLIBBASE__
#include <proto/bsdsocket.h>
#undef __NOLIBBASE__
#include <arpa/inet.h>
#include <sys/select.h>
#include <zlib.h>

typedef uLongf RFBZLibSize;
typedef int16_t int16;
typedef int32_t int32;
typedef uint8_t uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef uint64_t uint64;
typedef struct Library RFBSocket;
typedef struct timeval RFBSocketTimeval;
#define RFB_SOCKET(base, method, ...) __##method((base), __VA_ARGS__)
#define RFB_SOCKET_ERROR(base) __Errno((base))
#define RFBAllocShared(size, clear) AllocVec((size), MEMF_PUBLIC | ((clear) ? MEMF_CLEAR : 0))
#define RFBZLibAvailable() (1)
#define InflateInit inflateInit
#define InflateReset inflateReset
#define Inflate inflate
#define InflateEnd inflateEnd
#define CompressBound compressBound
#define Compress2 compress2
#endif

// --

#include <stdarg.h>
#include <string.h>
#ifdef __amigaos4__
#include <strings.h>
#endif
#include <signal.h>
#include <time.h>

// --

#include "../rVNCc_rev.h"
#include "RFB_Decode.h"

// --

#define ID_CFG					0x12345678

#ifndef MIN
#define MIN(a,b)				((( a ) < ( b )) ? ( a ) : ( b ))
#endif

#ifndef MAX
#define MAX(a,b)				((( a ) > ( b )) ? ( a ) : ( b ))
#endif

#define SWAP16(x)				(((x) & 0x00ffU ) << 8 | \
								 ((x) & 0xff00U ) >> 8 )

#define SWAP32(x)				(((x) & 0x000000ffUL ) << 24 | \
								 ((x) & 0x0000ff00UL ) <<  8 | \
								 ((x) & 0x00ff0000UL ) >>  8 | \
								 ((x) & 0xff000000UL ) >> 24 )

#define DGTAG_Dummy				0x81230000
#define DGTAGA_ClientNode		( DGTAG_Dummy + 0 )
#define DGTAGM_Refresh			( DGTAG_Dummy + 1 )
#define DGTAGA_VisualXPos		( DGTAG_Dummy + 2 )
#define DGTAGA_VisualYPos		( DGTAG_Dummy + 3 )
#define DGTAGA_VisualWidth		( DGTAG_Dummy + 4 )
#define DGTAGA_VisualHeight		( DGTAG_Dummy + 5 )
#define DGTAGA_ScreenWidth		( DGTAG_Dummy + 6 )
#define DGTAGA_ScreenHeight		( DGTAG_Dummy + 7 )
#define DGTAGA_VScrollTop		( DGTAG_Dummy + 8 )
#define DGTAGA_HScrollTop		( DGTAG_Dummy + 9 )
#define DGTAGA_AreaXPos			( DGTAG_Dummy + 10 )
#define DGTAGA_AreaYPos			( DGTAG_Dummy + 11 )
#define DGTAGA_AreaWidth		( DGTAG_Dummy + 12 )
#define DGTAGA_AreaHeight		( DGTAG_Dummy + 13 )
#define DGTAGM_Cursor           ( DGTAG_Dummy + 14 )

// --

struct myRect
{
	int32	X;
	int32	Y;
	int32	W;
	int32	H;
};

struct DGTAGP_Refresh
{
	uint32	MethodID;
	struct GadgetInfo *GInfo;
	int		X;
	int		Y;
	int		W;
	int		H;
};

struct DGTAGP_Cursor
{
	uint32 MethodID;
	struct GadgetInfo *GInfo;
	uint32 Enabled;
};

// -- Windows

enum
{
	WIN_Main,		// Should be first
	WIN_Viewer,
	WIN_LAST
};

// -- Window Status

enum WinStat
{
	WINSTAT_Close,
	WINSTAT_Open,
	WINSTAT_Iconifyed,
};

// -- Process Status

enum
{
	PROCESS_Stopped,
	PROCESS_Starting,
	PROCESS_Running,
	PROCESS_Stopping,
};

struct Config;

struct WinNode
{
	int16			XPos;
	int16			YPos;
	int16			Width;
	int16			Height;
	int32			Status;			// Save
	struct Window *	WindowAdr;
	int				(*OpenWin)	( struct Config *cfg );
	void			(*CloseWin)	( struct Config *cfg );
	void			(*HandleWin)( struct Config *cfg );
};

// --

#pragma pack(1)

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

//struct ClipboardMessage
//{
//	uint8	cm_Type;
//	uint8	cm_Pad;
//	uint8	cm_Pad2;
//	uint8	cm_Pad3;
//	uint32	cm_Length;
//	// Text String
//};

struct UpdateRequestMessage
{
	uint8	urm_Type;
	uint8	urm_Incremental;
	uint16	urm_XPos;
	uint16	urm_YPos;
	uint16	urm_Width;
	uint16	urm_Height;
};

#pragma pack(0)

// --

enum
{
	CMD_Dummy,
	CMD_StartClient,
	CMD_ClientFailed,
	CMD_RFBRefresh,
//	CMD_Key,
//	CMD_PxlFmt,
//	CMD_Session,		// Sesstion Start Stop 
//	CMD_Encoding,
//	CMD_LogString,
//	CMD_RefreshGUI,
//	CMD_ConnectStats,
};

struct CommandMessage
{
	struct Message		cm_Message;
	int					cm_Command;
};

struct CommandStartClient
{
	struct Message		csc_Message;
	int					csc_Command;
	struct ClientNode *	csc_Client;
};

enum
{
	LOGTYPE_Info = 0,
	LOGTYPE_Warning,
	LOGTYPE_Error,
	LOGTYPE_Event = 0x80,
};

// --

#define RFB_CLIPBOARD_LIMIT (16U * 1024U * 1024U)

struct ClientNode;
bool RVNCUltraFileInit(struct ClientNode *cn);
void RVNCUltraFileClose(struct ClientNode *cn);
int RVNCUltraFileCommand(struct ClientNode *cn, unsigned int op, const char *path);
int RVNCUltraFilePoll(struct Config *cfg, struct ClientNode *cn);
bool RVNCUltraFileRead(struct ClientNode *cn, RFBInput input);
int RVNCClientMediaInit(struct ClientNode *cn);
void RVNCClientMediaClose(struct ClientNode *cn);
void RVNCClientMediaCloseRead(struct ClientNode *cn);
bool RVNCClientMediaOffer(struct ClientNode *cn, RFBInput input);
bool RVNCClientMediaRead(struct Config *cfg, struct ClientNode *cn, RFBInput input);
int RVNCClientMediaPump(struct Config *cfg, struct ClientNode *cn);
int RVNCClientMediaPoll(struct Config *cfg, struct ClientNode *cn);
enum { CLIENT_AUDIO_SEND = 256, CLIENT_AUDIO_RECEIVE };
int RVNCClientMediaCommand(struct Config *cfg, struct ClientNode *cn, unsigned int op, const char *path);
bool RFBResizeFramebuffer(struct ClientNode *cn, unsigned int width, unsigned int height);
void RFBNotifyRefresh(struct ClientNode *cn);
void RFBSetSessionError(struct ClientNode *cn, const char *format, ...);
void GUI_RefreshRFB(struct Config *cfg);
void RFBWriteClipboard(const char *text, uint32 length);
char *RFBReadClipboard(uint32 *length);
bool RFBReceiveClipboard(struct ClientNode *cn, RFBInput input);
int RFBSendClipboard(struct Config *cfg, struct ClientNode *cn, char *text, uint32 length);
int RFBPollClipboard(struct Config *cfg, struct ClientNode *cn);

void RFBEncryptChallenge( unsigned char challenge[16], const unsigned char password[8] );

struct ClientNode
{
	/* Exec list traversal casts Node pointers to ClientNode pointers. */
	struct Node				cn_Node;
	struct SignalSemaphore	cn_Sema;
	struct Config *			cn_Config;
	struct RVNCClientMedia *cn_Media;
	bool cn_Established;
	bool cn_Disconnected;
	char cn_MediaStatus[128];
	char cn_SharedFiles[2048];
	bool cn_ShowSharedFiles;
	char cn_NetReason[128];

	int						cn_GfxWidth;
	int						cn_GfxHeight;
	uint8 *					cn_GfxMemory;

	char *					cn_ServerURL;
	int						cn_ServerPort;
	uint8					cn_Password[8];
	uint8					cn_HasPassword;
	uint8					cn_Shared;

	// -- Bytes Send/Read in client
	uint64					cn_Read_Bytes;
	uint64					cn_Send_Bytes;

	struct Library *		cn_Read_SocketBase;
	RFBSocket *	cn_Read_ISocket;
	int						cn_Read_Socket;
	struct Task *			cn_Read_TaskAdr;
	bool					cn_Read_Stop;

	struct Library *		cn_Send_SocketBase;
	RFBSocket *	cn_Send_ISocket;
	int						cn_Send_Socket;
	int						cn_Send_DuplicateSendSocket;
	struct Task *			cn_Send_TaskAdr;
	bool					cn_Send_Stop;
	struct List				cn_Send_CmdList;
#ifdef HAVE_AMISSL
	struct RVNCTLS *cn_TLS;
#endif

	uint32					cn_KeySymbols[128];
	uint32_t *cn_CursorPixels;
	uint32 cn_CursorVersion;
	unsigned int cn_CursorWidth, cn_CursorHeight, cn_CursorX, cn_CursorY;
	z_stream cn_ZRLEInflate;
	z_stream cn_ZlibInflate;
	bool cn_UltraSecurity;
	struct RVNCUltraDownload *cn_UltraFile;
	uint32 cn_ClipboardPeer, cn_ClipboardPending;
	uint8 *cn_ClipboardPayload;
	uint32 cn_ClipboardLength;
	z_stream cn_TightInflate[4];
	bool cn_TightStream[4];
	bool cn_ZRLE;
	bool cn_Zlib;
	bool cn_FullUpdate;
	bool cn_Indexed;
	uint8 *cn_GfxIndices;
	uint8 *cn_CursorIndices;
	uint32_t cn_ColorMap[256];
	bool cn_RefreshPending;
	uint64 cn_ReceiveDeadline;
	uint8 cn_PointerButtons;

	Object *				cn_ClickTab_DspGad;
	Object *				cn_ClickTab_Object;
	struct Node *			cn_ClickTab_Node;

	// --

	uint8					cn_GotUpdate;

	uint8					cn_Read_Status;
	uint8					cn_Read_Running;
	uint8					cn_Read_Idle;

	uint8					cn_Send_Status;
	uint8					cn_Send_Running;
	uint8					cn_Send_GotCmd;
};

// --

enum
{
	CCCmd_Unknown,
	CCCmd_SendMouse,
	CCCmd_SendKey,
	CCCmd_SendClipboard,
	CCCmd_Media,
};

struct ClintCmd_MouseMove
{
	int		x;
	int		y;
	uint8 buttons;
};

struct ClintCmd_Key
{
	int		Down;
	int		Key;
};

struct ClientCmd
{
	struct Node				cc_Node;
	int						cc_Type;
	// --
	union
	{
		struct ClintCmd_MouseMove	cc_MouseMove;
		struct ClintCmd_Key			cc_Key;
		unsigned int cc_MediaOp;
		uint32 cc_ClipboardLength;

	} cc_Data;
	char cc_Path[];
};

struct ClientCmd *RFBNewCommand(int type);
void RFBQueueKey(struct ClientNode *cn, int keycode, unsigned int qualifier);

// --

struct Config
{
	// -- Program

	uint32					cfg_ID;

	char *					cfg_Startup_Config_FileName;
	char *					cfg_Config_FileName;

	int						cfg_LogFileNumber;
	int						cfg_LogFileLimit;
	char *					cfg_LogFileName;					// Save
	struct SignalSemaphore	cfg_LogPrintFSema;

	struct SignalSemaphore	cfg_ServerSema;

	// -- User Config on/off settings
	uint8					cfg_LogEnable;						// Save
	uint8					cfg_ProgramDisableARexx;			// Save
	uint8					cfg_ProgramDisableCxBroker;			// Save
	uint8					cfg_ProgramLogInfos;				// Save
	uint8					cfg_ProgramLogErrors;				// Save
	uint8					cfg_ProgramLogWarnings;				// Save

	// -- Bytes Send/Read in total
	uint64					cfg_Read_Bytes;
	uint64					cfg_Send_Bytes;

	// Internal Settings
	uint8					cfg_LogInit;

	// --

	struct List				cfg_ClientHeader;
	struct WinNode			cfg_WinData[ WIN_LAST ];
};

// --

struct StartMessage
{
#ifndef __amigaos4__
	struct Message Message;
#endif
	struct Task *		Parent;
	struct Config *		Config;
	struct ClientNode *	Client;
	uint32				Signal;
	bool				Started;
};

struct StartMessage *RFBGetWorkerStart(struct Task *self);
void RFBReplyWorkerStart(struct StartMessage *start, bool started);
int RFBStartWorker(struct Config *cfg, struct ClientNode *cn, uint8 *status,
	bool *stop, const char *name, void (*entry)(void));
void RFBStopWorker(uint8 *status, struct Task **task, bool *stop);

struct ParseCommand
{
	int		Len;
	char *	Name;
	int	  (*Func)( struct Config *cfg, char *buf, int pos, int argpos, int arglen, uint32 nr );
};

// --

struct Config *	Config_Create(				void );
void			Config_Delete(				struct Config *cfg );
enum ConfigParseResult { CONFIG_PARSE_OK, CONFIG_PARSE_ERROR, CONFIG_PARSE_HELP };
int				Config_Parse(				struct Config *cfg, int argc, char **argv );
//char *			Config_CopyString(		char *buffer );
int				Config_ParseArgs(			struct Config *cfg, int argc, char **argv, int early );
int				Config_ParseFile(			struct Config *cfg, char *filename );
void			Config_Reset(				struct Config *cfg );
//void			Config_Save(				struct Config *cfg, char *filename );
//
//void			Log_Setup(				struct Config *cfg );
void			PrintProgramHeader(			void );

// --

int				ARexx_Setup(				struct Config *cfg );
void			ARexx_Cleanup(				struct Config *cfg );
void			ARexx_Handle(				struct Config *cfg );

// --

int				myGUI_OpenMainWindow(		struct Config *cfg );
void			myGUI_CloseMainWindow(		struct Config *cfg );
void			myGUI_HandleMainWindow(		struct Config *cfg );

int				myGUI_OpenViewerWindow(		struct Config *cfg );
void			myGUI_CloseViewerWindow(	struct Config *cfg );
void			myGUI_RemoveViewerClient(	struct Config *cfg, struct ClientNode *cn );
void			myGUI_HandleViewerWindow(	struct Config *cfg );

struct ClientNode *GUI_ActiveClient(APTR tabs);
bool GUI_PointerPosition(struct ClientNode *cn, int mx, int my, bool clamp, int *x, int *y);
void GUI_QueuePointer(struct ClientNode *cn, int mx, int my, int code);
void GUI_QueueWheel(struct ClientNode *cn, int mx, int my, int dx, int dy);
void				GUI_Handle_Key(			struct Config *cfg, APTR CTObject, int keycode );

// --

int					myStart_Client(			struct Config *cfg, struct ClientNode *cn );
void				myStop_Client(			struct Config *cfg, struct ClientNode *cn );

int					myStart_Client_Read(	struct Config *cfg, struct ClientNode *cn );
void				myStop_Client_Read(		struct Config *cfg, struct ClientNode *cn );

int RFBParseEndpoint(struct ClientNode *cn, const char *text);
struct ClientNode *	myCreateNode(			struct Config *cfg );
void				myDeleteNode(			struct Config *cfg, struct ClientNode *cn );

int					DisplayGadget_Create(	struct Config *cfg );
int					DisplayGadget_Delete(	struct Config *cfg );

// -- Misc

int		myGetFileSize(	char *name, int *size );
int		myNetRead(	struct Config *cfg, struct ClientNode *cn, void *buf, int len, int flag );
#define RFB_MESSAGE_IDLE_SECONDS 15
void RFBStartReceiveDeadline(struct ClientNode *cn, uint32 seconds);
int RFBReceiveSocket(struct Config *cfg, struct ClientNode *cn,
	RFBSocket *socket, int fd, void *data, int length, int flags);
int RFBSendSocket(struct ClientNode *cn, RFBSocket *socket, int fd,
	const void *data, int length);
int		myNetSend(	struct Config *cfg, struct ClientNode *cn, void *buf, int len );
void *	myMalloc(	int size );
void *	myCalloc(	int size );
char *	myStrdup(	char *str );
void	myFree(		void *mem );
char *	myStrError(	int err );

#ifdef DO_CLIB

char *	myASPrintF( char *fmt, ... );
//void	Log_PrintF( struct Config *cfg, int type, const char *fmt, ... );
void	VARARGS68K Log_PrintF( struct Config *cfg, int type, const char *fmt, ... );

#else

char *	VARARGS68K myASPrintF( char *fmt, ... );
void	VARARGS68K Log_PrintF( struct Config *cfg, int type, const char *fmt, ... );

#endif

// --

extern struct MsgPort *CmdMsgPort;
extern struct MsgPort *WinMsgPort;
extern struct MsgPort *WinAppPort;
extern Class *ScrollerClass;
extern Class *ClickTabClass;
extern Class *DisplayClass;
extern Class *ChooserClass;
extern Class *WindowClass;
extern Class *StringClass;
extern Class *LayoutClass;
extern Class *LabelClass;
extern Class *PageClass;
extern uint32 ARexxBit;
extern uint32 AppID;
extern int ProgramRunning;
extern int DoVerbose;
extern int DoMugWall;

// --

#endif
