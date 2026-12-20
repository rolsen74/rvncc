
/*
** SPDX-License-Identifier: GPL-3.0-or-later
** Copyright (c) 2023-2024 Rene W. Olsen <renewolsen@gmail.com>
*/

// --

#include "rVNCc.h"

// --

static int myOpenSystem( struct Config *cfg );
static void myCloseSystem( struct Config *cfg );
static void Handle_Application( struct Config *cfg );
static int  myOpen_CxBroker( struct Config *cfg );
static void myClose_CxBroker( struct Config *cfg );
static void myHandle_CxBroker( struct Config *cfg );
static void myHandle_Windows( struct Config *cfg );
static void myHandle_Commands( struct Config *cfg );

//static int	myOpenSystem(	struct Config *cfg );
//static int  myOpenSystem2(	struct Config *cfg );
//static void myCloseSystem(	struct Config *cfg );
//static void myHandle_Timer( struct Config *cfg );


// --

static const USED char *	MyVersion			= VERSTAG;

struct Library *			AppBase				= NULL;
struct ApplicationIFace * 	IApplication		= NULL;

#if 0
struct Library *			AslBase				= NULL;
struct AslIFace * 			IAsl				= NULL;
#endif

struct Library *			CxBase				= NULL;
struct CommoditiesIFace *	ICommodities		= NULL;

#if 0
struct Library *			DataTypesBase		= NULL;
struct DataTypesIFace *		IDataTypes			= NULL;

struct Library *			DiskfontBase		= NULL;
struct DiskfontIFace *		IDiskfont			= NULL;
#endif

struct GfxBase *			GfxBase				= NULL;
struct GraphicsIFace *  	IGraphics			= NULL;

struct IntuitionBase *		IntuitionBase		= NULL;
struct IntuitionIFace * 	IIntuition			= NULL;

struct Library *			KeymapBase			= NULL;
struct KeymapIFace *		IKeymap				= NULL;

struct Library *			LayersBase			= NULL;
struct LayersIFace * 	 	ILayers				= NULL;

struct ZLibBase *			ZBase				= NULL;
struct ZIFace *				IZ					= NULL;
struct Library *IFFParseBase;
struct IFFParseIFace *IIFFParse;

#ifdef NEWLIB
// Newlib do not open Utility for us
struct UtilityBase *		UtilityBase			= NULL;
struct UtilityIFace *		IUtility			= NULL;
#endif

static struct MsgPort *		TimerMsgPort		= NULL;
static struct TimeRequest *	TimerIOReq			= NULL;
static struct Device *		NetworkTimerBase	= NULL;
struct TimerIFace *			ITimer				= NULL;

struct IOStdReq *			InputIOReq			= NULL;
struct MsgPort *			InputMsgPort		= NULL;
struct Device *				InputBase			= NULL;
struct InputIFace *			IInput				= NULL;

// --

struct ClickTabIFace * 		IClickTab			= NULL;
struct LayoutIFace * 		ILayout				= NULL;

#if 0
struct ListBrowserIFace * 	IListBrowser		= NULL;
#endif

struct Library *			ButtonBase			= NULL;
struct Library *			BitmapBase			= NULL;
//struct Library *			CheckBoxBase		= NULL;
struct Library *			ChooserBase			= NULL;
struct Library *			ClickTabBase		= NULL;
//struct ClassLibrary *		GetFileBase			= NULL;
//struct Library *			IntegerBase			= NULL;
struct Library *			LabelBase			= NULL;
struct Library *			LayoutBase			= NULL;
//struct Library *			ListBrowserBase		= NULL;
struct Library *			ScrollerBase		= NULL;
struct Library *			StringBase			= NULL;
struct Library *			WindowBase			= NULL;

// --

uint32						AppID				= 0;
static uint32				AppBit				= 0;
static struct MsgPort *AppPort				= NULL;

struct Task *				ProgramTask			= NULL;
int							ProgramRunning		= FALSE;
int							ProgramInfo			= FALSE;

static struct MsgPort *CxBrokerMsgPort		= NULL;
static uint32				CxBrokerMsgPortBit	= 0;
static CxObj *				CxBrokerAdr			= 0;
static int32				CxBrokerError		= 0;
//static CxObj *				CxBrokerHotKey		= NULL;

struct MsgPort *		CmdMsgPort			= NULL;
uint32						CmdMsgPortBit		= 0;

//struct Hook					WinAppHook;
struct MsgPort *		WinAppPort			= NULL;
uint32						WinAppPortBit		= 0;

struct MsgPort *		WinMsgPort			= NULL;
uint32						WinMsgPortBit		= 0;

#if 0
struct List 				LogStringList;
static int					LogStringCount		= 0;
struct List 				KeyLoggerList;
static int					KeyLoggerCount		= 0;
struct CommandEncoding *	ActiveEncoding		= NULL;
#endif

Class *						ButtonClass			= NULL;
Class *						BitMapClass			= NULL;
//Class *						CheckBoxClass		= NULL;
Class *						ChooserClass		= NULL;
Class *						ClickTabClass		= NULL;
//Class *						IntegerClass		= NULL;
Class *						LabelClass			= NULL;
Class *						LayoutClass			= NULL;
//Class *						ListBrowserClass	= NULL;
Class *						PageClass			= NULL;
Class *						ScrollerClass		= NULL;
Class *						StringClass			= NULL;
Class *						WindowClass			= NULL;

static struct NewBroker BrokerData =
{
/* nb_Version	*/ NB_VERSION,
/* nb_Name		*/ (STRPTR) "RVNC",
/* nb_Title		*/ (STRPTR) "RVNC (c) 2023-2024 Rene W. Olsen",
/* nb_Descr		*/ (STRPTR) "VNC Client",
/* nb_Unique	*/ NBU_NOTIFY | NBU_UNIQUE,
/* nb_Flags		*/ COF_SHOW_HIDE,
/* nb_Pri		*/ 0,
/* nb_Port		*/ 0,
/* nb_ResChannel*/ 0,
};

// --

int main( int argc, char **argv )
{
struct ClientNode *cn;
struct Config *cfg;
struct Task *task;
uint32 mask;
char *prgname;
BPTR olddir;
BPTR newdir;
int cnt;
int result = RETURN_FAIL;

	ProgramTask = FindTask( NULL );
	prgname = ProgramTask->tc_Node.ln_Name;

	// --

	// Disable CTRL+C in c lib
	signal( SIGINT, SIG_IGN );

	// Set Default Dir to progdir:
	newdir = Lock( "progdir:", ACCESS_READ );
	olddir = SetCurrentDir( newdir );

	// --

	for( cnt=1 ; cnt<argc ; cnt++ )
	{
		if ( ! strcmp( argv[cnt], "--mugwall" ))
		{
			DebugPrintF( "Doing MugWall\n" );
			DoMugWall = TRUE;
			continue;
		}
	}

	// --

	cfg = Config_Create();

	if ( cfg == NULL )
	{
		printf( "Error creating Config struct\n" );
		goto bailout;
	}

	int parseResult = Config_Parse(cfg, argc, argv);
	if (parseResult != CONFIG_PARSE_OK) {
		if (parseResult == CONFIG_PARSE_HELP)
			result = RETURN_OK;
		goto bailout;
	}

	Forbid();
	ProgramTask->tc_Node.ln_Name = "<NULL>";
	task = FindTask("RVNC");
	if (task) {
		ProgramTask->tc_Node.ln_Name = prgname;
		Signal(task, SIGBREAKF_CTRL_D | SIGBREAKF_CTRL_E);
		Permit();
		result = RETURN_OK;
		goto bailout;
	}
	ProgramTask->tc_Node.ln_Name = "RVNC";
	Permit();

	if ( myOpenSystem( cfg ))
	{
		printf( "Error opening System 1\n" );
		goto bailout;
	}

	if ( ! cfg->cfg_ProgramDisableARexx )
	{
		if ( ARexx_Setup( cfg ))
		{
			printf( "Error starting ARexx\n" );
			goto bailout;
		}
	}

	if ( ! cfg->cfg_ProgramDisableCxBroker )
	{
		if ( myOpen_CxBroker( cfg ))
		{
			printf( "Error starting CxBroker\n" );
			goto bailout;
		}
	}

	// --

	#if 0
	cn = myCreateNode( cfg );

	if ( cn == NULL )
	{
		printf( "Error creating Node\n" );
		goto bailout;
	}

	AddTail( & cfg->cfg_ClientHeader, & cn->cn_Node );
	#endif

	// --

	for( cnt=0 ; cnt<WIN_LAST ; cnt++ )
	{
		if ( cfg->cfg_WinData[cnt].Status != WINSTAT_Close )
		{
			if (cfg->cfg_WinData[cnt].OpenWin(cfg) && cnt == WIN_Main) {
				struct EasyStruct request = {.es_StructSize = sizeof(request), .es_Title = "rVNCc",
					.es_TextFormat = "Could not open the main window.", .es_GadgetFormat = "OK"};
				EasyRequestArgs(NULL, &request, NULL, NULL);
				goto bailout;
			}
		}
	}

	// --

	ProgramRunning = TRUE;
	result = RETURN_OK;

	while( ProgramRunning )
	{
		mask = Wait( 
			SIGBREAKF_CTRL_C |
			SIGBREAKF_CTRL_D | 
			SIGBREAKF_CTRL_E |
			AppBit |
			ARexxBit | 
			CmdMsgPortBit |
			WinMsgPortBit |
			WinAppPortBit |
//			TimerMsgPortBit |
			CxBrokerMsgPortBit
		);

		if ( mask & SIGBREAKF_CTRL_C )
		{
//			if ( cfg->UserCount )
//			{
//				if ( TimedDosRequesterTags(
//					TDR_Window, cfg->cfg_WinData[WIN_Main].WindowAdr,
//					TDR_ImageType, TDRIMAGE_QUESTION,
//					TDR_TitleString, "RVNC",
//					TDR_FormatString, "There are %ld user(s) connected\nAre you sure you want to Quit?",
//					TDR_GadgetString, "No|Yes",
//					TDR_Arg1, cfg->UserCount,
//					TAG_END ) == 0 )
//				{
//					break;
//				}
//			}
//			else
			{
				break;
			}
		}

		if (( mask & ( SIGBREAKF_CTRL_D | SIGBREAKF_CTRL_E )) == ( SIGBREAKF_CTRL_D | SIGBREAKF_CTRL_E ))
		{
			// Someone tryed to start us again.
			cfg->cfg_WinData[WIN_Main].Status = WINSTAT_Open;
			cfg->cfg_WinData[WIN_Main].OpenWin( cfg );
		}

		if ( mask & AppBit )
		{
			Handle_Application( cfg );
		}

		if ( mask & ARexxBit )
		{
			ARexx_Handle( cfg );
		}

		if ( mask & CmdMsgPortBit )
		{
			myHandle_Commands( cfg );
		}

		if (( mask & WinAppPortBit )
		||	( mask & WinMsgPortBit ))
		{
			myHandle_Windows( cfg );
		}

		if ( mask & CxBrokerMsgPortBit )
		{
			myHandle_CxBroker( cfg );
		}

//		if ( mask & TimerMsgPortBit )
//		{
//			myHandle_Timer( cfg );
//		}
	}

	// --

bailout:

	ProgramRunning = FALSE;
	if ( cfg )
	{
		for( cnt=0 ; cnt<WIN_LAST ; cnt++ )
		{
			if ( cfg->cfg_WinData[cnt].Status != WINSTAT_Close )
			{
				cfg->cfg_WinData[cnt].CloseWin( cfg );
			}
		}

		while( TRUE )
		{
			cn = (APTR) RemHead( & cfg->cfg_ClientHeader );

			if ( ! cn )
			{
				break;
			}

			myDeleteNode( cfg, cn );
		}

		myClose_CxBroker( cfg );

		ARexx_Cleanup( cfg );

		myCloseSystem( cfg );

		Config_Delete( cfg );
	}

	// --

	SetCurrentDir( olddir );
	UnLock( newdir );

	ProgramTask->tc_Node.ln_Name = prgname;

	return result;
}

// --

static int myOpenSystem( struct Config *cfg )
{
int error;

	error = TRUE;

	// --

	CmdMsgPort = AllocSysObjectTags( ASOT_PORT,
		TAG_END
	);

	if ( CmdMsgPort == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error creating Command MsgPort" );
		goto bailout;
	}

	CmdMsgPortBit = 1UL << CmdMsgPort->mp_SigBit;

	// --

	AppBase = OpenLibrary( "application.library", 53 );
	IApplication = (APTR) GetInterface( AppBase, "application", 2, NULL );

	if ( IApplication == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error opening application library (v53)" );
		goto bailout;
	}

//	AslBase = OpenLibrary( "asl.library", 53 );
//	IAsl = (APTR) GetInterface( AslBase, "main", 1, NULL );
//
//	if ( IAsl == NULL )
//	{
//		Log_PrintF( cfg, LOGTYPE_Error, "Error opening asl library (v53)" );
//		goto bailout;
//	}

	CxBase = OpenLibrary( "commodities.library", 53 );
	ICommodities = (APTR) GetInterface( CxBase, "main", 1, NULL );

	// ICommodities is not needed to run

	if ( ICommodities == NULL )
	{
		cfg->cfg_ProgramDisableCxBroker = TRUE;
		Log_PrintF( cfg, LOGTYPE_Warning, "Error opening commodities library (v53), Disabling CxBroker" );
	}

//	DataTypesBase = OpenLibrary( "datatypes.library", 53 );
//	IDataTypes = (APTR) GetInterface( DataTypesBase, "main", 1, NULL );
//
//	if ( IDataTypes == NULL )
//	{
//		Log_PrintF( cfg, LOGTYPE_Error, "Error opening datatypes library (v53)" );
//		goto bailout;
//	}
//
//	DiskfontBase = OpenLibrary( "diskfont.library", 53 );
//	IDiskfont = (APTR) GetInterface( DiskfontBase, "main", 1, NULL );
//
//	if ( IDiskfont == NULL )
//	{
//		Log_PrintF( cfg, LOGTYPE_Error, "Error opening diskfont library (v53)" );
//		goto bailout;
//	}

	GfxBase = (APTR) OpenLibrary( "graphics.library", 53 );
	IGraphics = (APTR) GetInterface( (APTR) GfxBase, "main", 1, NULL );

	if ( IGraphics == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error opening graphics library (v53)" );
		goto bailout;
	}

	IntuitionBase = (APTR) OpenLibrary( "intuition.library", 53 );
	IIntuition = (APTR) GetInterface( (APTR) IntuitionBase, "main", 1, NULL );

	if ( IIntuition == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error opening intuition library (v53)" );
		goto bailout;
	}

	KeymapBase = OpenLibrary( "keymap.library", 53 );
	IKeymap = (APTR) GetInterface( KeymapBase, "main", 1, NULL );

	if ( IKeymap == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error obtaining keymap library (v53)" );
		goto bailout;
	}

	LayersBase = (APTR) OpenLibrary( "layers.library", 53 );
	ILayers = (APTR) GetInterface( (APTR) LayersBase, "main", 1, NULL );

	if ( ILayers == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error opening layers library (v53)" );
		goto bailout;
	}

	UtilityBase = (APTR) OpenLibrary( "utility.library", 53 );
	IUtility = (APTR) GetInterface( (APTR) UtilityBase, "main", 1, NULL );

	if ( IUtility == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error obtaining utility library (v53)" );
		goto bailout;
	}

	ZBase = (APTR) OpenLibrary("z.library", 53);
	if (ZBase)
		IZ = (APTR) GetInterface((APTR)ZBase, "main", 1, NULL);
	if (!IZ)
		Log_PrintF(cfg, LOGTYPE_Warning, "z.library unavailable. ZRLE will not be advertised.");

	IFFParseBase = OpenLibrary("iffparse.library", 39);
	if (IFFParseBase)
		IIFFParse = (APTR) GetInterface(IFFParseBase, "main", 1, NULL);
	if (!IIFFParse)
		Log_PrintF(cfg, LOGTYPE_Warning, "iffparse.library unavailable. Clipboard is disabled.");

	// --- Open Input

	InputMsgPort = AllocSysObjectTags( ASOT_PORT,
		TAG_END
	);

	if ( InputMsgPort == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error creating Input MsgPort" );
		goto bailout;
	}

	InputIOReq = AllocSysObjectTags( ASOT_IOREQUEST,
		ASOIOR_ReplyPort, InputMsgPort,
		ASOIOR_Size, sizeof( struct IOStdReq ),
		TAG_END
	);

	if ( InputIOReq == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error creating Input IORequest" );
		goto bailout;
	}

	if ( OpenDevice( "input.device", 0, (APTR) InputIOReq, 0 ))
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error opening Input device" );
		goto bailout;
	}

	InputBase = (APTR) InputIOReq->io_Device;

	IInput = (APTR) GetInterface( (APTR) InputBase, "main", 1, NULL );

	if ( IInput == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error failed to obtain Input Interface" );
		goto bailout;
	}

	// --- Open Timer

	TimerMsgPort = AllocSysObjectTags(ASOT_PORT, TAG_END);
	if (!TimerMsgPort)
		goto bailout;
	TimerIOReq = AllocSysObjectTags(ASOT_IOREQUEST, ASOIOR_Size, sizeof(*TimerIOReq),
		ASOIOR_ReplyPort, TimerMsgPort, TAG_END);
	if (!TimerIOReq)
		goto bailout;
	if (OpenDevice(TIMERNAME, UNIT_MICROHZ, (APTR)TimerIOReq, 0))
		goto bailout;
	NetworkTimerBase = TimerIOReq->Request.io_Device;
	ITimer = (APTR)GetInterface((APTR)NetworkTimerBase, "main", 1, NULL);
	if (!ITimer)
		goto bailout;

	// --

	BitmapBase = (APTR) OpenClass( "images/bitmap.image", 53, & BitMapClass );

	if ( BitmapBase == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error opening label bitmap class" );
		goto bailout;
	}

	ButtonBase = (APTR) OpenClass( "gadgets/button.gadget", 53, & ButtonClass );

	if ( ButtonBase == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error opening button gadget class" );
		goto bailout;
	}

//		CheckBoxBase = (APTR) OpenClass( "gadgets/checkbox.gadget", 53, & CheckBoxClass );
//
//		if ( CheckBoxBase == NULL )
//		{
//			Log_PrintF( cfg, LOGTYPE_Error, "Error opening checkbox gadget class" );
//			goto bailout;
//		}

	ChooserBase = (APTR) OpenClass( "gadgets/chooser.gadget", 53, & ChooserClass );

	if ( ChooserBase == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error opening chooser gadget class" );
		goto bailout;
	}

	ClickTabBase = (APTR) OpenClass( "gadgets/clicktab.gadget", 53, & ClickTabClass );

	if ( ClickTabBase == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error opening clicktab gadget class" );
		goto bailout;
	}

	IClickTab = (APTR) GetInterface( (APTR) ClickTabBase, "main", 1, NULL );

	if ( IClickTab == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error failed to obtain ClickTab Interface" );
		goto bailout;
	}

//		GetFileBase = (APTR) OpenClass( "gadgets/getfile.gadget", 53, & GetFileClass );
//
//		if ( GetFileBase == NULL )
//		{
//			goto bailout;
//		}

	LabelBase = (APTR) OpenClass( "images/label.image", 53, & LabelClass );

	if ( LabelBase == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error opening label image class" );
		goto bailout;
	}

	// --

	LayoutBase = (APTR) OpenClass( "gadgets/layout.gadget", 53, & LayoutClass );

	if ( LayoutBase == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error opening layout gadget class" );
		goto bailout;
	}

	ILayout = (APTR) GetInterface( (APTR) LayoutBase, "main", 1, NULL );

	if ( ILayout == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error failed to obtain Layout Interface" );
		goto bailout;
	}

	PageClass = PAGE_GetClass();

	// --

//		ListBrowserBase = (APTR) OpenClass( "gadgets/listbrowser.gadget", 53, & ListBrowserClass );
//
//		if ( ListBrowserBase == NULL )
//		{
//			Log_PrintF( cfg, LOGTYPE_Error, "Error opening listbrowser gadget class" );
//			goto bailout;
//		}
//
//		IListBrowser = (APTR) GetInterface( (APTR) ListBrowserBase, "main", 1, NULL );
//
//		if ( IListBrowser == NULL )
//		{
//			Log_PrintF( cfg, LOGTYPE_Error, "Error failed to obtain ListBrowser Interface" );
//			goto bailout;
//		}
//
//		// --
//
//		IntegerBase = (APTR) OpenClass( "gadgets/integer.gadget", 53, & IntegerClass );
//
//		if ( IntegerBase == NULL )
//		{
//			Log_PrintF( cfg, LOGTYPE_Error, "Error opening integer gadget class" );
//			goto bailout;
//		}

	// --

	ScrollerBase = (APTR) OpenClass( "gadgets/scroller.gadget", 53, & ScrollerClass );

	if ( ScrollerBase == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error opening scroller gadget class" );
		goto bailout;
	}

	// --

	StringBase = (APTR) OpenClass( "gadgets/string.gadget", 53, & StringClass );

	if ( StringBase == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error opening string gadget class" );
		goto bailout;
	}

	// --

	WindowBase = (APTR) OpenClass( "window.class", 53, & WindowClass );

	if ( WindowBase == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error opening window class" );
		goto bailout;
	}

	if ( DisplayGadget_Create( cfg ))
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error creating Display gadget class" );
		goto bailout;
	}

	// --

	AppID = RegisterApplication( "RVNC",
		REGAPP_LoadPrefs, FALSE,
		REGAPP_SavePrefs, FALSE,
		TAG_END
	);

	if ( AppID == 0 )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Failed to register application" );
		goto bailout;
	}

	GetApplicationAttrs( AppID,
		APPATTR_Port, & AppPort,
		TAG_END
	);

	if ( AppPort == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error failed to obtain App MsgPort" );
		goto bailout;
	}

	AppBit = 1UL << AppPort->mp_SigBit;

	// --

	WinMsgPort = AllocSysObjectTags( ASOT_PORT,
		TAG_END
	);

	if ( WinMsgPort == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error creating Window MsgPort" );
		goto bailout;
	}

	WinMsgPortBit = 1UL << WinMsgPort->mp_SigBit;

	// --

	WinAppPort = AllocSysObjectTags( ASOT_PORT,
		TAG_END
	);

	if ( WinAppPort == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error creating Window AppPort" );
		goto bailout;
	}

	WinAppPortBit = 1UL << WinAppPort->mp_SigBit;

	// --

	error = FALSE;

bailout:

	return( error );
}

// --

static void myCloseSystem( struct Config *cfg UNUSED )
{
//APTR node;

	// --

//	if ( ActiveEncoding )
//	{
//		myFree( ActiveEncoding );
//		ActiveEncoding = NULL;
//	}
//
//	while(( node = RemHead( & KeyLoggerList )))
//	{
//		myFree( node );
//	}
//
//	while(( node = RemHead( & LogStringList )))
//	{
//		myFree( node );
//	}

	if ( WinAppPort )
	{
		FreeSysObject( ASOT_PORT, WinAppPort );
		WinAppPortBit = 0;
		WinAppPort = NULL;
	}

	if ( WinMsgPort )
	{
		FreeSysObject( ASOT_PORT, WinMsgPort );
		WinMsgPortBit = 0;
		WinMsgPort = NULL;
	}

	if ( CmdMsgPort )
	{
		struct CommandMessage *message;
		while ((message = (APTR)GetMsg(CmdMsgPort))) {
			if (message->cm_Command == CMD_RFBRefresh)
				FreeVec(message);
			else
				myFree(message);
		}
		FreeSysObject( ASOT_PORT, CmdMsgPort );
		CmdMsgPortBit = 0;
		CmdMsgPort = NULL;
	}

	// --

	if ( AppID )
	{
		UnregisterApplication( AppID, TAG_END );
		AppPort = NULL;
		AppBit = 0;
		AppID = 0;
	}

	// -- Close GUI

	DisplayGadget_Delete( cfg );

	if ( WindowBase )
	{
		CloseClass( (APTR) WindowBase );
		WindowClass = NULL;
		WindowBase = NULL;
	}

	if ( StringBase )
	{
		CloseClass( (APTR) StringBase );
		StringClass = NULL;
		StringBase = NULL;
	}

	if ( ScrollerBase )
	{
		CloseClass( (APTR) ScrollerBase );
		ScrollerClass = NULL;
		ScrollerBase = NULL;
	}

//	if ( IntegerBase )
//	{
//		CloseClass( (APTR) IntegerBase );
//		IntegerClass = NULL;
//		IntegerBase = NULL;
//	}
//
//	if ( IListBrowser )
//	{
//		DropInterface( (APTR) IListBrowser );
//		IListBrowser = NULL;
//	}
//
//	if ( ListBrowserBase )
//	{
//		CloseClass( (APTR) ListBrowserBase );
//		ListBrowserClass = NULL;
//		ListBrowserBase = NULL;
//	}

	if ( ILayout )
	{
		DropInterface( (APTR) ILayout );
		ILayout = NULL;
	}

	if ( LayoutBase )
	{
		CloseClass( (APTR) LayoutBase );
		LayoutClass = NULL;
		LayoutBase = NULL;
	}

	if ( LabelBase )
	{
		CloseClass( (APTR) LabelBase );
		LabelClass = NULL;
		LabelBase = NULL;
	}

//	if ( GetFileBase )
//	{
//		CloseClass( (APTR) GetFileBase );
//		GetFileClass = NULL;
//		GetFileBase = NULL;
//	}

	if ( IClickTab )
	{
		DropInterface( (APTR) IClickTab );
		IClickTab = NULL;
	}

	if ( ClickTabBase )
	{
		CloseClass( (APTR) ClickTabBase );
		ClickTabClass = NULL;
		ClickTabBase = NULL;
	}

	if ( ChooserBase )
	{
		CloseClass( (APTR) ChooserBase );
		ChooserClass = NULL;
		ChooserBase = NULL;
	}

//	if ( CheckBoxBase )
//	{
//		CloseClass( (APTR) CheckBoxBase );
//		CheckBoxClass = NULL;
//		CheckBoxBase = NULL;
//	}

	if ( ButtonBase )
	{
		CloseClass( (APTR) ButtonBase );
		ButtonClass = NULL;
		ButtonBase = NULL;
	}

	if ( BitmapBase )
	{
		CloseClass( (APTR) BitmapBase );
		BitMapClass = NULL;
		BitmapBase = NULL;
	}

	if (ITimer)
		DropInterface((APTR)ITimer);
	if (NetworkTimerBase)
		CloseDevice((APTR)TimerIOReq);
	if (TimerIOReq)
		FreeSysObject(ASOT_IOREQUEST, TimerIOReq);
	if (TimerMsgPort)
		FreeSysObject(ASOT_PORT, TimerMsgPort);

	// --

	if ( IInput )
	{
		DropInterface( (APTR) IInput );
		IInput = NULL;
	}

	if ( InputBase )
	{
		CloseDevice( (APTR) InputIOReq );
		InputBase = NULL;
	}
	if (InputIOReq) {
		FreeSysObject(ASOT_IOREQUEST, InputIOReq);
		InputIOReq = NULL;
	}

	if ( InputMsgPort )
	{
		FreeSysObject( ASOT_PORT, InputMsgPort );
		InputMsgPort = NULL;
	}

	// --

	if (IIFFParse) {
		DropInterface((APTR)IIFFParse);
		IIFFParse = NULL;
	}
	if (IFFParseBase) {
		CloseLibrary(IFFParseBase);
		IFFParseBase = NULL;
	}
	if (IZ) {
		DropInterface((APTR)IZ);
		IZ = NULL;
	}
	if (ZBase) {
		CloseLibrary((APTR)ZBase);
		ZBase = NULL;
	}

	#ifdef NEWLIB

	if ( IUtility )
	{
		DropInterface( (APTR) IUtility );
		IUtility = NULL;
	}

	if ( UtilityBase )
	{
		CloseLibrary( (APTR) UtilityBase );
		UtilityBase = NULL;
	}

	#endif

	if ( ILayers )
	{
		DropInterface( (APTR) ILayers );
		ILayers = NULL;
	}

	if ( LayersBase )
	{
		CloseLibrary( (APTR) LayersBase );
		LayersBase = NULL;
	}

	if ( IKeymap )
	{
		DropInterface( (APTR) IKeymap );
		IKeymap = NULL;
	}

	if ( KeymapBase )
	{
		CloseLibrary( KeymapBase );
		KeymapBase = NULL;
	}

	if ( IIntuition )
	{
		DropInterface( (APTR) IIntuition );
		IIntuition = NULL;
	}

	if ( IntuitionBase )
	{
		CloseLibrary( (APTR) IntuitionBase );
		IntuitionBase = NULL;
	}

	if ( IGraphics )
	{
		DropInterface( (APTR) IGraphics );
		IGraphics = NULL;
	}

	if ( GfxBase )
	{
		CloseLibrary( (APTR) GfxBase );
		GfxBase = NULL;
	}

//	if ( IDiskfont )
//	{
//		DropInterface( (APTR) IDiskfont );
//		IDiskfont = NULL;
//	}
//
//	if ( DiskfontBase )
//	{
//		CloseLibrary( DiskfontBase );
//		DiskfontBase = NULL;
//	}
//
//	if ( IDataTypes )
//	{
//		DropInterface( (APTR) IDataTypes );
//		IDataTypes = NULL;
//	}
//
//	if ( DataTypesBase )
//	{
//		CloseLibrary( DataTypesBase );
//		DataTypesBase = NULL;
//	}

	if ( ICommodities )
	{
		DropInterface( (APTR) ICommodities );
		ICommodities = NULL;
	}

	if ( CxBase )
	{
		CloseLibrary( CxBase );
		CxBase = NULL;
	}

//	if ( IAsl )
//	{
//		DropInterface( (APTR) IAsl );
//		IAsl = NULL;
//	}
//
//	if ( AslBase )
//	{
//		CloseLibrary( AslBase );
//		AslBase = NULL;
//	}

	if ( IApplication )
	{
		DropInterface( (APTR) IApplication );
		IApplication = NULL;
	}

	if ( AppBase )
	{
		CloseLibrary( AppBase );
		AppBase = NULL;
	}
}

// --

void PrintProgramHeader( void )
{
	if ( ! ProgramInfo )
	{
		ProgramInfo = TRUE;
		printf( "\n" );
		printf( "  %s (%s)\n", VERS, DATE );
		printf( "    by Rene W. Olsen\n" );
		printf( "\n" );
	}
}

// --

#if 0
int StopServer( struct Config *cfg )
{
int error;

	error = FALSE;

	myStop_Server( cfg );

	return( error );
}

// --

int StartServer( struct Config *cfg )
{
int error;

	error = myStart_Server( cfg );

	return( error );
}

// --

int RestartServer( struct Config *cfg )
{
int error;

	myStop_Server( cfg );

	error = myStart_Server( cfg );

	return( error );
}

// --
#endif

static void Handle_Application( struct Config *cfg UNUSED )
{
struct ApplicationMsg *msg;

	while(( msg = (APTR) GetMsg( AppPort )))
	{
		switch( msg->type )
		{
			case APPLIBMT_Quit:
			{
				ProgramRunning = FALSE;
				break;
			}

			default:
			{
				break;
			}
		}

		ReplyMsg( (APTR) msg );
	}
}

// --

#if 0
static void myHandle_Timer( struct Config *cfg )
{
	// -- Remove Request

	WaitPort( TimerMsgPort );
	GetMsg( TimerMsgPort );

	// -- Restart Timer

	TimerIOReq->Request.io_Command = TR_ADDREQUEST;
	TimerIOReq->Time.Seconds = 1;
	TimerIOReq->Time.Microseconds = 0;
	SendIO( (APTR) TimerIOReq );

	// -- 

	myGUI_TimerTick( cfg );
}
#endif

// --

static int myOpen_CxBroker( struct Config *cfg UNUSED )
{
int error;

	// --

	if ( ICommodities == NULL )
	{
		error = FALSE;
		goto bailout;
	}

	// --

	error = TRUE;

	CxBrokerMsgPort = AllocSysObjectTags( ASOT_PORT,
		TAG_END
	);

	if ( CxBrokerMsgPort == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Program: Failed to create CxBroker MsgPort" );
		goto bailout;
	}

	CxBrokerMsgPortBit = 1UL << CxBrokerMsgPort->mp_SigBit;

	BrokerData.nb_Port = CxBrokerMsgPort;

	CxBrokerAdr = CxBroker( &BrokerData, &CxBrokerError );

	if ( CxBrokerAdr == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Program: Failed to create CxBroker" );
		goto bailout;
	}

//	  BrokerHotKey = AddHotKey( "control alt o", 1203 );

	ActivateCxObj( CxBrokerAdr, TRUE );

	error = FALSE;

bailout:

	return(	error );
}

// --

static void myClose_CxBroker( struct Config *cfg UNUSED )
{
	if ( CxBrokerAdr )
    {
		DeleteCxObjAll( CxBrokerAdr );
		CxBrokerAdr = NULL;
	}

	if ( CxBrokerMsgPort )
    {
		FreeSysObject( ASOT_PORT, CxBrokerMsgPort );
		CxBrokerMsgPortBit = 0;
		CxBrokerMsgPort = NULL;
	}
}

// --

static void myHandle_CxBroker( struct Config *cfg UNUSED )
{
CxMsg *msg;
int cnt;
	
	while(( msg = (APTR) GetMsg( CxBrokerMsgPort )))
	{
		switch( CxMsgType( msg ))
		{
//			  case CXM_IEVENT:
//			  {
//				  switch( CxMsgID( msg ))
//				  {
//					  case 1203:
//					  {
//                        if ( MainWindow )
//                        {
//                            ScreenToFront( MainScreen );
//                            ActivateWindow( MainWindow );
//						  }
//                    	  else
//                        {
//							  MainUniconifyWindow();
//						  }
//                    	  break;
//					  }
//
//					  default:
//					  {
//						  break;
//					  }
//				  }
//				  break;
//			  }

			case CXM_COMMAND:
			{
				switch( CxMsgID( msg ))
				{
					case CXCMD_ENABLE:
					case CXCMD_DISABLE:
					{
						// Enable/Disable do not make sence for this driver
						break;
					}

					case CXCMD_APPEAR:
					case CXCMD_UNIQUE:
					{
						// If we get called here, some one if trying to setup a Broker in oure name
						// or the user hit ShowInterface in Exchange

						// Check for Open windows

						for( cnt=0 ; cnt<WIN_LAST ; cnt++ )
						{
							if ( cfg->cfg_WinData[cnt].Status != WINSTAT_Close )
							{
								break;
							}
						}

						// Always open one window, if all are closed

						if ( cnt == WIN_LAST )
						{
							cfg->cfg_WinData[WIN_Main].Status = WINSTAT_Open;
						}

						// Now open windows

						for( cnt=0 ; cnt<WIN_LAST ; cnt++ )
						{
							if ( cfg->cfg_WinData[cnt].Status != WINSTAT_Close )
							{
								cfg->cfg_WinData[cnt].Status = WINSTAT_Open;
								cfg->cfg_WinData[cnt].OpenWin( cfg );
							}
						}
						break;
					}

					case CXCMD_DISAPPEAR:
					{
						// User hit HideInterface in Exchange
						for( cnt=0 ; cnt<WIN_LAST ; cnt++ )
						{
							if ( cfg->cfg_WinData[cnt].Status != WINSTAT_Close )
							{
								cfg->cfg_WinData[cnt].CloseWin( cfg );
							}
						}
						break;
					}

					case CXCMD_KILL:
					{
						#if 0
						if ( cfg->UserCount )
						{
							if ( TimedDosRequesterTags(
								TDR_Window, cfg->cfg_WinData[WIN_Main].WindowAdr,
								TDR_ImageType, TDRIMAGE_QUESTION,
								TDR_TitleString, "rVNC",
								TDR_FormatString, "There are %ld user(s) connected\nAre you sure you want to Quit?",
								TDR_GadgetString, "No|Yes",
								TDR_Arg1, cfg->UserCount,
								TAG_END ) == 0 )
							{
								ProgramRunning = FALSE;
							}
						}
						else
						#endif
						{
							ProgramRunning = FALSE;
						}
						break;
					}

					default:
					{
						break;
					}
				}
				break;
			}

			default:
			{
				break;
			}
		}

		ReplyMsg( (APTR) msg );
	}
}

// --

#if 0
static int myCmd_HandleKey( struct Config *cfg UNUSED, APTR msgptr )
{
struct CommandKey *msg;
int doFree;

	AddTail( & KeyLoggerList, msgptr );
	KeyLoggerCount++;

	while( MAX_KeyListNodes < KeyLoggerCount )
	{
		msg = (APTR) RemHead( & KeyLoggerList );
		myFree( msg );
		KeyLoggerCount--;
	}

	myGUI_AddKeyMessage( cfg, msgptr );

	doFree = FALSE;

	return( doFree );
}
#endif

// --

#if 0
static int myCmd_HandleLogString( struct Config *cfg UNUSED, APTR msgptr )
{
struct CommandLogString *msg;
int doFree;

	AddTail( & LogStringList, msgptr );
	LogStringCount++;

	while( MAX_LogListNodes < LogStringCount )
	{
		msg = (APTR) RemHead( & LogStringList );
		myFree( msg );
		LogStringCount--;
	}

	myGUI_AddLogStringMessage( cfg, msgptr );

	doFree = FALSE;

	return( doFree );
}
#endif

// --

static void ShowConnectionFailure(struct Config *cfg, struct ClientNode *failed)
{
	struct ClientNode *cn;
	for (cn = (APTR)GetHead(&cfg->cfg_ClientHeader); cn; cn = (APTR)GetSucc(&cn->cn_Node))
	{
		if (cn == failed && cn->cn_Send_Status == PROCESS_Stopped && !cn->cn_Established)
		{
			struct EasyStruct request = {.es_StructSize = sizeof(request), .es_Title = "rVNCc",
				.es_TextFormat = "Could not establish a VNC session.\n%s", .es_GadgetFormat = "OK"};
			char reason[sizeof(cn->cn_NetReason)];
			snprintf(reason, sizeof(reason), "%s", cn->cn_NetReason[0] ? cn->cn_NetReason :
				"Check the address, password, and TLS settings.");
			ULONG args[] = {(ULONG)reason};
			if (GetHead(&cfg->cfg_ClientHeader) == &cn->cn_Node && !GetSucc(&cn->cn_Node)) {
				myGUI_CloseViewerWindow(cfg);
				cfg->cfg_WinData[WIN_Viewer].Status = WINSTAT_Close;
			}
			myGUI_RemoveViewerClient(cfg, cn);
			myDeleteNode(cfg, cn);
			GUI_RefreshRFB(cfg);
			cfg->cfg_WinData[WIN_Main].Status = WINSTAT_Open;
			myGUI_OpenMainWindow(cfg);
			EasyRequestArgs(cfg->cfg_WinData[WIN_Main].WindowAdr, &request, NULL, args);
			return;
		}
	}
}

static void myCmd_HandleStartClient( struct Config *cfg, APTR msgptr )
{
struct CommandStartClient *msg = msgptr;
struct ClientNode *cn;

	cn = msg->csc_Client;

	if ( cn == NULL )
	{
		goto bailout;
	}

	// Open Window or Push to front
	cfg->cfg_WinData[WIN_Viewer].Status = WINSTAT_Open;
	if (cfg->cfg_WinData[WIN_Viewer].OpenWin(cfg) || !cn->cn_ClickTab_Node) {
		RFBSetSessionError(cn, "Could not open the viewer window.");
		ShowConnectionFailure(cfg, cn);
		return;
	}

	if (myStart_Client(cfg, cn))
		ShowConnectionFailure(cfg, cn);

bailout:

	return;
}

// --

static void myHandle_Commands( struct Config *cfg )
{
struct CommandMessage *msg;
int doFree;

	while( TRUE )
	{
		msg = (APTR) GetMsg( CmdMsgPort );

		if ( msg == NULL )
		{
			break;
		}

		doFree = TRUE;

		switch( msg->cm_Command )
		{
			case CMD_StartClient:
			{
				myCmd_HandleStartClient( cfg, msg );
				break;
			}

			case CMD_ClientFailed:
				ShowConnectionFailure(cfg, ((struct CommandStartClient *)msg)->csc_Client);
				break;

			case CMD_RFBRefresh:
			{
				GUI_RefreshRFB(cfg);
				FreeVec(msg);
				doFree = FALSE;
				break;
			}

			#if 0
			case CMD_Key:
			{
				doFree = myCmd_HandleKey( cfg, msg );
				break;
			} 

			case CMD_PxlFmt:
			{
				myGUI_PxlFmtMessage( cfg, (APTR) msg );
				break;
			}

			case CMD_Session:
			{
				myGUI_SessionMessage( cfg, (APTR) msg );
				break;
			} 

			case CMD_Encoding:
			{
				doFree = myCmd_HandleEncoding( cfg, msg );
				break;
			}

			case CMD_LogString:
			{
				doFree = myCmd_HandleLogString( cfg, msg );
				break;
			}

			case CMD_RefreshGUI:
			{
				myGUI_RefreshMessage( cfg, (APTR) msg );
				break;
			} 

			case CMD_ConnectStats:
			{
				myGUI_RefreshStats( cfg, (APTR) msg );
				break;
			} 
			#endif
		
			default:
			{
				break;
			}
		}

		if ( doFree )
		{
			myFree( msg );
		}
	}
}

// --

static void myHandle_Windows( struct Config *cfg )
{
	#if 0

// Problem as we remove the imsg from the MsgPort
// Then calling the WinObject with WM_HANDLEINPUT will fail.
// If its was a classic Intuition Window and not a Reaction
// window, we would handle each idcmp message one at a time.

struct IntuiMessage *msg;
void (*func)( struct Config *cfg );

	while( TRUE )
	{
		msg = (APTR) GetMsg( WinMsgPort );

		if ( msg == NULL )
		{
			break;
		}

		if (( msg->IDCMPWindow ) && (( func = (APTR) msg->IDCMPWindow->UserData )))
		{
			func( cfg );
		}

		ReplyMsg( & msg->ExecMessage );
	}

	#else

int cnt;

	for( cnt=0 ; cnt<WIN_LAST ; cnt++ )
	{
		if ( cfg->cfg_WinData[cnt].HandleWin )
		{
			cfg->cfg_WinData[cnt].HandleWin( cfg );
		}
	}

	#endif
}

// --
