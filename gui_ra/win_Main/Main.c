
/*
** SPDX-License-Identifier: GPL-3.0-or-later
** Copyright (c) 2023-2024 Rene W. Olsen <renewolsen@gmail.com>
*/

// --

#include "rVNCc.h"

// --

enum GUI_ID
{
	GID_Window,
	GID_Root,
	GID_Connect,
	GID_URL,
	GID_UseLast,
	GID_Password,
	GID_Shared,

	GID_LAST
};

// --

static Object *					GUIObjects[GID_LAST];
static char LastEndpoint[22];

// --

int myGUI_OpenMainWindow( struct Config *cfg )
{
int error;

	// --

	error = FALSE;

	if ( GUIObjects[ GID_Window ] )
	{
		if ( cfg->cfg_WinData[WIN_Main].WindowAdr == NULL )
		{
			if ( cfg->cfg_WinData[WIN_Main].Status == WINSTAT_Open )
			{
				cfg->cfg_WinData[WIN_Main].WindowAdr = (APTR) IDoMethod( GUIObjects[ GID_Window ], WM_OPEN, NULL );
			}
		}
		else
		{
			WindowToFront( cfg->cfg_WinData[WIN_Main].WindowAdr );
			ActivateWindow( cfg->cfg_WinData[WIN_Main].WindowAdr );
		}
		goto bailout;
	}

	error = TRUE;

	// --

	GUIObjects[ GID_Window ] = NewObject( WindowClass, NULL,
		WA_Activate,							    TRUE,
		WA_CloseGadget,							    TRUE,
		WA_DepthGadget,							    TRUE,
		WA_DragBar,								    TRUE,
		WA_SizeGadget,							    TRUE,
		WA_Title,								    & VERSTAG[7],

		( cfg->cfg_WinData[WIN_Main].Width == 0 ) ?
		TAG_IGNORE : WA_Left, cfg->cfg_WinData[WIN_Main].XPos,

		( cfg->cfg_WinData[WIN_Main].Width == 0 ) ?
		TAG_IGNORE : WA_Top, cfg->cfg_WinData[WIN_Main].YPos,

		WA_Width, ( cfg->cfg_WinData[WIN_Main].Width != 0 ) ?
		cfg->cfg_WinData[WIN_Main].Width : 450,

		WA_Height, ( cfg->cfg_WinData[WIN_Main].Width != 0 ) ?
		cfg->cfg_WinData[WIN_Main].Height : 200,

		( cfg->cfg_WinData[WIN_Main].Width != 0 ) ?
		TAG_IGNORE : WINDOW_Position, WPOS_CENTERSCREEN,

		WINDOW_AppPort,								WinAppPort,
		WINDOW_SharedPort,							WinMsgPort,
		WINDOW_IconifyGadget,						TRUE,
		WINDOW_IconTitle,							"RVNC",
		WINDOW_ParentGroup,						    GUIObjects[ GID_Root ] = NewObject( LayoutClass, NULL,
			LAYOUT_Orientation,						LAYOUT_ORIENT_VERT,

			LAYOUT_AddChild,						NewObject( LayoutClass, NULL,
				LAYOUT_BevelStyle,					BVS_DISPLAY,

				LAYOUT_AddChild,					NewObject( ButtonClass, NULL,
					GA_Text,						"Amiga VNC Client",
					GA_ReadOnly,					TRUE,
					BUTTON_BevelStyle,				BVS_NONE,
					BUTTON_Transparent,				TRUE,
					BUTTON_Justification,			BCJ_CENTER,
				TAG_END ),

			TAG_END ),
			CHILD_WeightedHeight,					0,
			CHILD_MinHeight,						50,

			LAYOUT_AddChild,						NewObject( LayoutClass, NULL,
			TAG_END ),
			CHILD_MinHeight,						10,
			CHILD_MaxHeight,						10,

			LAYOUT_AddChild,						NewObject( LayoutClass, NULL,
				LAYOUT_Orientation,					LAYOUT_ORIENT_HORIZ,

				LAYOUT_AddChild,					NewObject( LayoutClass, NULL,
				TAG_END ),
				CHILD_MinWidth,						40,
				CHILD_WeightedWidth,				0,

				LAYOUT_AddChild,					NewObject( LayoutClass, NULL,
					LAYOUT_Orientation,				LAYOUT_ORIENT_VERT,

					LAYOUT_AddChild,				NewObject( LayoutClass, NULL,
						LAYOUT_Orientation,			LAYOUT_ORIENT_HORIZ,

						LAYOUT_AddChild,			GUIObjects[ GID_URL ] = NewObject( StringClass, NULL,
							GA_TabCycle, TRUE,
						TAG_END ),

						LAYOUT_AddChild,			NewObject( ButtonClass, NULL,
							GA_ID,					GID_UseLast,
							GA_Text,				"Use Last",
							GA_RelVerify,			TRUE,
							GA_Disabled,			!LastEndpoint[0],
						TAG_END ),
						CHILD_WeightedWidth,		0,
					TAG_END ),
					CHILD_WeightedHeight,			0,
					CHILD_Label,					NewObject( LabelClass, NULL,
						LABEL_Text,					"VNC Server:  ",
					TAG_END ),

					LAYOUT_AddChild, GUIObjects[GID_Password] = NewObject(StringClass, NULL,
						STRINGA_HookType, SHK_PASSWORD,
						STRINGA_MaxChars, 128,
						TAG_END),
					CHILD_WeightedHeight, 0,
					CHILD_Label, NewObject(LabelClass, NULL,
						LABEL_Text, "VNC password:",
						TAG_END),

					LAYOUT_AddChild, GUIObjects[GID_Shared] = NewObject(ButtonClass, NULL,
						GA_ToggleSelect, TRUE,
						GA_RelVerify, TRUE,
						GA_Text, "Request shared session",
						TAG_END),
					CHILD_WeightedHeight, 0,
				TAG_END ),
			TAG_END ),

			LAYOUT_AddChild,						NewObject( LayoutClass, NULL,
			TAG_END ),
			CHILD_MinHeight,						5,
			CHILD_MaxHeight,						5,

			LAYOUT_AddChild,						NewObject( LayoutClass, NULL,
				LAYOUT_BevelStyle,					BVS_SBAR_VERT,
			TAG_END ),
			CHILD_WeightedHeight,					0,

			LAYOUT_AddChild,						NewObject( LayoutClass, NULL,
			TAG_END ),
			CHILD_MinHeight,						5,
			CHILD_MaxHeight,						5,

			LAYOUT_AddChild,						NewObject( LayoutClass, NULL,
				LAYOUT_Orientation,					LAYOUT_ORIENT_HORIZ,

				LAYOUT_AddChild,					NewObject( LayoutClass, NULL,
				TAG_END ),
				CHILD_MinWidth,						10,
				CHILD_MaxWidth,						10,

				LAYOUT_AddChild,					GUIObjects[ GID_Connect ] = NewObject( ButtonClass, NULL,
					GA_ID,							GID_Connect,
					GA_Text,						"Connect",
					GA_RelVerify,					TRUE,
//					BUTTON_Justification,			BCJ_CENTER,
				TAG_END ),

				LAYOUT_AddChild,					NewObject( LayoutClass, NULL,
				TAG_END ),
				CHILD_MinWidth,						10,
				CHILD_MaxWidth,						10,

				LAYOUT_AddChild,					NewObject( ButtonClass, NULL,
					GA_Text,						"About",
					GA_RelVerify,					TRUE,
					GA_Disabled,					TRUE,
				TAG_END ),

				LAYOUT_AddChild,					NewObject( LayoutClass, NULL,
				TAG_END ),
				CHILD_MinWidth,						10,
				CHILD_MaxWidth,						10,

				LAYOUT_AddChild,					NewObject( ButtonClass, NULL,
					GA_Text,						"Options",
					GA_RelVerify,					TRUE,
					GA_Disabled,					TRUE,
				TAG_END ),

				LAYOUT_AddChild,					NewObject( LayoutClass, NULL,
				TAG_END ),
				CHILD_MinWidth,						10,
				CHILD_MaxWidth,						10,

				LAYOUT_AddChild,					NewObject( ButtonClass, NULL,
					GA_Text,						"Close",
					GA_RelVerify,					TRUE,
					GA_Disabled,					TRUE,
				TAG_END ),

				LAYOUT_AddChild,					NewObject( LayoutClass, NULL,
				TAG_END ),
				CHILD_MinWidth,						10,
				CHILD_MaxWidth,						10,
			TAG_END ),
			CHILD_WeightedHeight,				    0,

			LAYOUT_AddChild,						NewObject( LayoutClass, NULL,
			TAG_END ),
			CHILD_MinHeight,						7,
			CHILD_MaxHeight,						7,
		TAG_END ),
	TAG_END );

	if ( ! GUIObjects[ GID_Window ] )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Program: Error creating Main GUI Object" );
		goto bailout;
	}

	if ( cfg->cfg_WinData[WIN_Main].Status == WINSTAT_Open )
	{
		cfg->cfg_WinData[WIN_Main].WindowAdr = (APTR) IDoMethod( GUIObjects[ GID_Window ], WM_OPEN, NULL );

		if ( cfg->cfg_WinData[WIN_Main].WindowAdr == NULL )
		{
			goto bailout;
		}

//		cfg->cfg_WinData[WIN_Main].WindowAdr->UserData = (APTR) myGUI_HandleMainWindow;
	}
	else
	{
		if ( IDoMethod( GUIObjects[ GID_Window ], WM_ICONIFY, NULL ) == 0 )
		{
			goto bailout;
		}
	}

	error = FALSE;

bailout:

	return( error );
}

// --

void myGUI_CloseMainWindow( struct Config *cfg UNUSED )
{
struct Window *win;

	if ( ! GUIObjects[ GID_Window ] )
	{
		goto bailout;
	}

	win = cfg->cfg_WinData[WIN_Main].WindowAdr;

	if ( win )
	{
		cfg->cfg_WinData[WIN_Main].XPos = win->LeftEdge;
		cfg->cfg_WinData[WIN_Main].YPos = win->TopEdge;
		cfg->cfg_WinData[WIN_Main].Width = win->Width - win->BorderLeft - win->BorderRight;
		cfg->cfg_WinData[WIN_Main].Height = win->Height - win->BorderTop - win->BorderBottom;
	}

	DisposeObject( GUIObjects[ GID_Window ] );
	GUIObjects[ GID_Window ] = NULL;
	cfg->cfg_WinData[WIN_Main].WindowAdr = NULL;

//	myGUI_DeleteMenus( cfg );
//
//	if ( AslHandle )
//	{
//		FreeAslRequest( AslHandle );
//		AslHandle = NULL;
//	}

bailout:

	return;
}

// --

static int myParseURL(struct ClientNode *cn, const char *text)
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

// --

static void GUIFunc_StartClient( struct Config *cfg )
{
struct CommandStartClient *msg;
struct ClientNode *cn;
char *str;
int err;

	// --

	err = TRUE;
	str = NULL;

	GetAttrs( GUIObjects[ GID_URL ],
		STRINGA_TextVal, & str,
		TAG_END
	);

	// --

//	cn = (APTR) GetHead( & cfg->cfg_ClientHeader );
	cn = myCreateNode( cfg );

	if ( cn == NULL )
	{
		printf( "Error Creating Client Node\n" );
		goto bailout;
	}

	if ( myParseURL( cn, str ))
	{
		struct EasyStruct request = {.es_StructSize = sizeof(request), .es_Title = "rVNCc",
			.es_TextFormat = "Enter an IPv4 address and an optional port from 1 to 65535.", .es_GadgetFormat = "OK"};
		EasyRequestArgs(cfg->cfg_WinData[WIN_Main].WindowAdr, &request, NULL, NULL);
		goto bailout;
	}

	char *password = NULL;
	uint32 shared = 0;
	GetAttrs(GUIObjects[GID_Password], STRINGA_TextVal, &password, TAG_END);
	GetAttrs(GUIObjects[GID_Shared], GA_Selected, &shared, TAG_END);
	if (password && *password) {
		memcpy(cn->cn_Password, password, MIN(strlen(password), sizeof(cn->cn_Password)));
		cn->cn_HasPassword = TRUE;
	}
	cn->cn_Shared = shared != 0;
	SetAttrs(GUIObjects[GID_Password], STRINGA_TextVal, "", TAG_END);

	// --

	msg = myCalloc( sizeof( struct CommandStartClient ));

	if ( msg == NULL )
	{
		printf( "Error Allocating Memory\n" );
		goto bailout;
	}

	AddTail( & cfg->cfg_ClientHeader, & cn->cn_Node );
	snprintf(LastEndpoint, sizeof(LastEndpoint), "%s:%lu",
		cn->cn_ServerURL, (unsigned long)cn->cn_ServerPort);

	// --

	msg->csc_Command = CMD_StartClient;
	msg->csc_Client = cn;

	PutMsg( CmdMsgPort, & msg->csc_Message );

	myGUI_CloseMainWindow( cfg );

	err = FALSE;

bailout:

	if (( err ) && ( cn ))
	{
		myDeleteNode( cfg, cn );
	}

	return;
}

// --

void myGUI_HandleMainWindow( struct Config *cfg )
{
uint32 result;
uint16 code;
BOOL theend;

    theend = FALSE;

	while(( result = IDoMethod( GUIObjects[ GID_Window ], WM_HANDLEINPUT, &code )) != WMHI_LASTMSG )
	{
		switch( result & WMHI_CLASSMASK )
		{
			case WMHI_CLOSEWINDOW:
			{
				theend = TRUE;
				break;
			}

			case WMHI_MENUPICK:
			{
//				myGUI_MenuPick( cfg );
				break;
			}

			case WMHI_ICONIFY:
			{
				cfg->cfg_WinData[WIN_Main].Status = WINSTAT_Iconifyed;
				if ( IDoMethod( GUIObjects[ GID_Window ], WM_ICONIFY, NULL ))
				{
					cfg->cfg_WinData[WIN_Main].WindowAdr = NULL;
				}
				break;
			}

			case WMHI_UNICONIFY:
			{
				cfg->cfg_WinData[WIN_Main].Status = WINSTAT_Open;
				cfg->cfg_WinData[WIN_Main].WindowAdr = (APTR) IDoMethod( GUIObjects[ GID_Window ], WM_OPEN, NULL );
				break;
			}

			case WMHI_GADGETUP:
			{
				switch( result & WMHI_GADGETMASK )
				{
					case GID_Connect:
					{
						GUIFunc_StartClient( cfg );
						break;
					}

					case GID_UseLast:
						RefreshSetGadgetAttrs((APTR)GUIObjects[GID_URL],
							cfg->cfg_WinData[WIN_Main].WindowAdr, NULL,
							STRINGA_TextVal, LastEndpoint, TAG_END);
						break;

					default:
					{
						break;
					}
				}
			}

			default:
			{
				break;
			}
		}
	}

	if ( theend )
	{
		myGUI_CloseMainWindow( cfg );
	}
}

// --

#if 0
static void myMenu_Reset( struct Config *cfg )
{
	Config_Reset( cfg );

	myGUI_RefreshSettings( cfg );
}

// --

static int myGUI_MenuID( struct Config *cfg, uint32 id )
{
int retval;

	retval = FALSE;

	switch( id )
	{
		case MENUID_KeyLogger:
		{
			cfg->cfg_WinData[WIN_KeyLogger].Status = WINSTAT_Open;
			cfg->cfg_WinData[WIN_KeyLogger].OpenWin( cfg );
			break;
		}

		case MENUID_Encodings:
		{
			cfg->cfg_WinData[WIN_Encodings].Status = WINSTAT_Open;
			cfg->cfg_WinData[WIN_Encodings].OpenWin( cfg );
			break;
		}

		case MENUID_PixelFormat:
		{
			cfg->cfg_WinData[WIN_PixelFormat].Status = WINSTAT_Open;
			cfg->cfg_WinData[WIN_PixelFormat].OpenWin( cfg );
			break;
		}

		case MENUID_Session:
		{
			cfg->cfg_WinData[WIN_Session].Status = WINSTAT_Open;
			cfg->cfg_WinData[WIN_Session].OpenWin( cfg );
			break;
		}

		case MENUID_About:
		{
			cfg->cfg_WinData[WIN_About].Status = WINSTAT_Open;
			cfg->cfg_WinData[WIN_About].OpenWin( cfg );
			break;
		}

		case MENUID_Quit:
		{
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
			{
				ProgramRunning = FALSE;
			}
			break;
		}

		case MENUID_Load:
		{
			myMenu_Load( cfg );
			break;
		}

		case MENUID_Save:
		{
			Config_Save( cfg, cfg->cfg_Config_FileName );
			break;
		}

		case MENUID_SaveAS:
		{
			myMenu_SaveAS( cfg );
			break;
		}

		case MENUID_SaveDefault:
		{
			Config_Save( cfg, NULL );
			break;
		}

		case MENUID_Reset:
		{
			myMenu_Reset( cfg );
			break;
		}

		default:
		{
			break;
		}
	}

	return( retval );
}

// --

static int myGUI_MenuPick( struct Config *cfg )
{
//Object *m;
uint32 id;
int retval;

	id = NO_MENU_ID;

	retval = FALSE;

	while( TRUE )
	{
		id = IDoMethod( MainMenuStrip, MM_NEXTSELECT, 0, id );
		
		if ( id == NO_MENU_ID )
		{
			break;
		}

		// Find Menu Object .. if needed
//		m = (APTR) IDoMethod( MainMenuStrip, MM_FINDID, 0, id );

		retval |= myGUI_MenuID( cfg, id );
	}

	return( retval );
}

// --

static int myGUI_CreateMenus( struct Config *cfg UNUSED )
{
	MainMenuStrip = NewObject( NULL,"menuclass",
		MA_Type,				T_ROOT,

		MA_AddChild,			NewObject( NULL,"menuclass",
			MA_Type,			T_MENU,
			MA_Label,			"Project",

// -- 			  MA_AddChild,		  NewObject( NULL,"menuclass",
// -- 				  MA_ID,		  MENUID_SaveDefaultLog,
// -- 				  MA_Type,		  T_ITEM,
// -- 				  MA_Label,		  GSTR(STR_MENU_PROJECT_SAVE_LOG),
// -- 				  MA_Key,		  GSTR(STR_MENU_PROJECT_SAVE_LOG_SHORTCUT),
// -- 			  End,

			MA_AddChild,				NewObject( NULL,"menuclass",
				MA_Type,				T_ITEM,
				MA_Separator,			TRUE,
			TAG_END ),

 			MA_AddChild,				NewObject( NULL,"menuclass",
 				MA_Type,				T_ITEM,
 				MA_Label,				"Debug",


 				MA_AddChild,			NewObject( NULL,"menuclass",
 					MA_ID,				MENUID_Encodings,
 					MA_Type,			T_ITEM,
					MA_Label,			"Encodings",
//					MA_Key,				GSTR(STR_MENU_VIEW_ALL_SHORTCUT),
				TAG_END ),

 				MA_AddChild,			NewObject( NULL,"menuclass",
 					MA_ID,				MENUID_KeyLogger,
 					MA_Type,			T_ITEM,
					MA_Label,			"Key Logger",
//					MA_Key,				GSTR(STR_MENU_VIEW_ALL_SHORTCUT),
				TAG_END ),

 				MA_AddChild,			NewObject( NULL,"menuclass",
 					MA_ID,				MENUID_PixelFormat,
 					MA_Type,			T_ITEM,
					MA_Label,			"Pixel Format",
//					MA_Key,				GSTR(STR_MENU_VIEW_ALL_SHORTCUT),
				TAG_END ),

 				MA_AddChild,			NewObject( NULL,"menuclass",
 					MA_ID,				MENUID_Session,
 					MA_Type,			T_ITEM,
					MA_Label,			"Session Info",
//					MA_Key,				GSTR(STR_MENU_VIEW_ALL_SHORTCUT),
				TAG_END ),


			TAG_END ),

			MA_AddChild,				NewObject( NULL,"menuclass",
				MA_Type,				T_ITEM,
				MA_Separator,			TRUE,
			TAG_END ),

			MA_AddChild,				NewObject( NULL,"menuclass",
				MA_ID,					MENUID_About,
				MA_Type,				T_ITEM,
				MA_Label,				"About",
				MA_Key,					"?",
			TAG_END ),

			MA_AddChild,				NewObject( NULL,"menuclass",
				MA_Type,				T_ITEM,
				MA_Separator,			TRUE,
			TAG_END ),

			MA_AddChild,				NewObject( NULL,"menuclass",
				MA_ID,					MENUID_Quit,
				MA_Type,				T_ITEM,
				MA_Label,				"Quit",
				MA_Key,					"Q",
			TAG_END ),
		TAG_END ),

		MA_AddChild,					NewObject( NULL,"menuclass",
			MA_Type,					T_MENU,
			MA_Label,					"Preferences",

			MA_AddChild,				NewObject( NULL,"menuclass",
				MA_Type,				T_ITEM,
				MA_Separator,			TRUE,
			TAG_END ),

			MA_AddChild,				NewObject( NULL,"menuclass",
				MA_ID,					MENUID_Load,
				MA_Type,				T_ITEM,
				MA_Label,				"Load Settings",
			TAG_END ),

			MA_AddChild,				NewObject( NULL,"menuclass",
				MA_ID,					MENUID_Save,
				MA_Type,				T_ITEM,
				MA_Label,				"Save Settings",
			TAG_END ),

			MA_AddChild,				NewObject( NULL,"menuclass",
				MA_ID,					MENUID_SaveAS,
				MA_Type,				T_ITEM,
				MA_Label,				"Save Settings as",
			TAG_END ),

			MA_AddChild,				NewObject( NULL,"menuclass",
				MA_ID,					MENUID_SaveDefault,
				MA_Type,				T_ITEM,
				MA_Label,				"Save Settings as default",
			TAG_END ),

			MA_AddChild,				NewObject( NULL,"menuclass",
				MA_Type,				T_ITEM,
				MA_Separator,			TRUE,
			TAG_END ),

			MA_AddChild,				NewObject( NULL,"menuclass",
				MA_Type,				T_ITEM,
				MA_Label,				"Reset Settings",

				MA_AddChild,			NewObject( NULL,"menuclass",
					MA_ID,				MENUID_Reset,
					MA_Type,			T_ITEM,
					MA_Label,			"Confirm",
				TAG_END ),
			TAG_END ),
		TAG_END ),
	TAG_END );

	return( ( MainMenuStrip ) ? 1 : 0 );
}

// --

static void myGUI_DeleteMenus( struct Config *cfg UNUSED )
{
	if ( MainMenuStrip )
	{
		DisposeObject( MainMenuStrip );
		MainMenuStrip = NULL;
	}
}

// --

void myGUI_AddLogStringMessage( struct Config *cfg UNUSED, struct CommandLogString *msg )
{
char *str;
APTR n;

	if ( ! GUIObjects[ GID_Window ] )
	{
		return;
	}

	mySetTags( cfg, GUIObjects[ GID_Status ],
		LISTBROWSER_Labels,	NULL,
		TAG_END
	);

	/**/ if (( msg->cl_Type & 0x0f ) == LOGTYPE_Error )
	{
		str = "Error";
	}
	else if (( msg->cl_Type & 0xf ) == LOGTYPE_Warning )
	{
		str = "Warning";
	}
	else // Info
	{
		str = "Info";
	}

	// Can't use WordWrap and AutoFit at the same time
	n = AllocListBrowserNode( 3,
		LBNA_Column, 0,
			LBNCA_Text, msg->cl_Time,
		LBNA_Column, 1,
			LBNCA_Text, str,
		LBNA_Column, 2,
			LBNCA_Text, msg->cl_String,
//			LBNCA_WordWrap, TRUE,
		TAG_END
	);

	if ( n )
	{
		AddTail( & StatusList, n );
		StatusListCount++;

		while( MAX_LogListNodes < StatusListCount )
		{
			n = RemHead( & StatusList );
			FreeListBrowserNode( n );
			StatusListCount--;
		}
	}

	mySetTags( cfg, GUIObjects[ GID_Status ],
		LISTBROWSER_Labels,	& StatusList,
		LISTBROWSER_Position, LBP_BOTTOM,
		LISTBROWSER_AutoFit, TRUE,
		TAG_END
	);
};

// --

void myGUI_RefreshMessage( struct Config *cfg, struct CommandRefresh *msg UNUSED )
{
	if ( ! GUIObjects[ GID_Window ] )
	{
		return;
	}

	myGUI_RefreshSettings( cfg );
};

// --

void myGUI_RefreshStats( struct Config *cfg, struct CommandRefresh *msg UNUSED )
{
	if ( ! GUIObjects[ GID_Window ] )
	{
		return;
	}

	mySetTags( cfg, GUIObjects[ GID_Stats_Accecpted ],
		BUTTON_Integer,	cfg->Connect_Accecpted,
		TAG_END
	);

	mySetTags( cfg, GUIObjects[ GID_Stats_Rejected ],
		BUTTON_Integer,	cfg->Connect_Rejected,
		TAG_END
	);

	mySetTags( cfg, GUIObjects[ GID_Stats_Whitelisted ],
		BUTTON_Integer,	cfg->Connect_WhiteListed,
		TAG_END
	);

	mySetTags( cfg, GUIObjects[ GID_Stats_Blacklisted ],
		BUTTON_Integer,	cfg->Connect_BlackListed,
		TAG_END
	);

};
#endif

// --
