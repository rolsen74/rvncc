
/*
** SPDX-License-Identifier: GPL-3.0-or-later
** Copyright (c) 2023-2024 Rene W. Olsen <renewolsen@gmail.com>
*/

// --

#include "rVNCc.h"
#include <intuition/pointerclass.h>
#include <interfaces/asl.h>
#include <libraries/asl.h>
#include "RFB_Media.h"

// --

enum GUI_ID
{
	GID_Window,
	GID_Root,
	GID_ClientPage,
	GID_ClientClickTab,
	GID_SendClipboard,
	GID_Reconnect,
	GID_ListFiles,
	GID_Download,
	GID_Upload,
	GID_SendAudio,
	GID_ReceiveAudio,
	GID_MediaStatus,

	GID_LAST
};

// --

static Object *					GUIObjects[GID_LAST];
static struct List 				ClientList;

// --

static Object *cursor_gadget;
static uint16 *blank_pointer;
static bool native_pointer_hidden;
static bool server_draws_cursor;
static struct Hook wheel_hook;
static char mediaStatus[128];
static bool viewerDisconnected;
static struct ClientNode *input_client;

static void release_remote_input(struct Window *window, struct ClientNode *cn);

static void show_shared_files(struct Window *win, char *files)
{
	struct EasyStruct request = {
		.es_StructSize = sizeof(request), .es_Title = "Shared files",
		.es_TextFormat = "%s", .es_GadgetFormat = "Next|Close"
	};
	char *page = files;
	do {
		char *end = page;
		for (unsigned int lines = 0; lines < 10 && *end; ++lines) {
			char *newline = strchr(end, '\n');
			end = newline ? newline + 1 : end + strlen(end);
		}
		char saved = *end;
		*end = 0;
		request.es_GadgetFormat = saved ? "Next|Close" : "Close";
		ULONG args[] = { (ULONG)(*page ? page : "No files are available.") };
		ULONG next = EasyRequestArgs(win, &request, NULL, args);
		*end = saved;
		if (!saved || !next)
			break;
		page = end;
	} while (*page);
}

static void hide_native_pointer(struct Window *win, bool hide)
{
	if (hide == native_pointer_hidden)
		return;

	const struct Library *intuition = (const struct Library *)IntuitionBase;
	if (intuition->lib_Version > 53 || intuition->lib_Revision >= 37) {
		SetWindowPointer(win, WA_PointerType, hide ? POINTERTYPE_NONE : POINTERTYPE_NORMAL, TAG_END);
	} else if (hide) {
		if (!blank_pointer)
			blank_pointer = AllocVecTags(6 * sizeof(*blank_pointer), AVT_Type, MEMF_CHIP,
				AVT_ClearWithValue, 0, TAG_END);
		if (!blank_pointer)
			return;
		SetPointer(win, blank_pointer, 1, 16, 0, 0);
	} else {
		ClearPointer(win);
	}
	native_pointer_hidden = hide;
}

static void set_viewer_pointer(struct Window *win, struct ClientNode *cn)
{
	if (!win)
		return;

	int x, y;
	if (!(win->Flags & WFLG_WINDOWACTIVE) ||
	    !GUI_PointerPosition(cn, win->MouseX, win->MouseY, false, &x, &y))
		cn = NULL;

	bool remote_cursor = false;
	if (cn) {
		ObtainSemaphore(&cn->cn_Sema);
		remote_cursor = cn->cn_CursorVersion != 0;
		ReleaseSemaphore(&cn->cn_Sema);
	}
	hide_native_pointer(win, cn && (remote_cursor || server_draws_cursor));
	Object *gadget = cn && remote_cursor && native_pointer_hidden ? cn->cn_ClickTab_DspGad : NULL;
	if (cursor_gadget && cursor_gadget != gadget) {
		struct DGTAGP_Cursor update = { .MethodID = DGTAGM_Cursor };
		DoGadgetMethodA((APTR)cursor_gadget, win, NULL, (Msg)&update);
	}
	if (gadget) {
		struct DGTAGP_Cursor update = { .MethodID = DGTAGM_Cursor, .Enabled = TRUE };
		DoGadgetMethodA((APTR)gadget, win, NULL, (Msg)&update);
	}
	cursor_gadget = gadget;
}

void GUI_RefreshRFB(struct Config *cfg)
{
	struct Window *win = cfg->cfg_WinData[WIN_Viewer].WindowAdr;
	if (!win)
		return;

	for (struct ClientNode *cn = (APTR)GetHead(&cfg->cfg_ClientHeader); cn;
	     cn = (APTR)GetSucc((APTR)cn)) {
		ObtainSemaphore(&cn->cn_Sema);
		bool pending = cn->cn_RefreshPending;
		cn->cn_RefreshPending = false;
		int width = cn->cn_GfxWidth, height = cn->cn_GfxHeight;
		ReleaseSemaphore(&cn->cn_Sema);

		if (pending && cn->cn_ClickTab_DspGad) {
			int old_width = 0, old_height = 0;
			GetAttrs(cn->cn_ClickTab_DspGad,
				 DGTAGA_ScreenWidth, &old_width, DGTAGA_ScreenHeight, &old_height, TAG_END);
			if (old_width != width || old_height != height) {
				RefreshSetGadgetAttrs((APTR)cn->cn_ClickTab_DspGad, win, NULL,
					DGTAGA_ScreenWidth, width, DGTAGA_ScreenHeight, height, TAG_END);
			}
			if (cn == GUI_ActiveClient(GUIObjects[GID_ClientClickTab]))
				DoGadgetMethod((APTR)cn->cn_ClickTab_DspGad, win, NULL,
					DGTAGM_Refresh, NULL, 0, 0, width, height);
		}
	}
	if (win) {
		struct ClientNode *active = GUI_ActiveClient(GUIObjects[GID_ClientClickTab]);
		if (active != input_client) {
			release_remote_input(win, input_client);
			input_client = active;
		}
		bool disconnected = false;
		char files[sizeof(active->cn_SharedFiles)] = "";
		bool showFiles = false;
		char status[sizeof(mediaStatus)] = "";
		if (active) {
			ObtainSemaphore(&active->cn_Sema);
			disconnected = active->cn_Disconnected;
			snprintf(status, sizeof(status), "%s",
				disconnected ? active->cn_NetReason : active->cn_MediaStatus);
			showFiles = active->cn_ShowSharedFiles;
			if (showFiles) {
				memcpy(files, active->cn_SharedFiles, sizeof(files));
				active->cn_ShowSharedFiles = false;
			}
			ReleaseSemaphore(&active->cn_Sema);
		}
		if (strcmp(mediaStatus, status)) {
			strcpy(mediaStatus, status);
			RefreshSetGadgetAttrs((APTR)GUIObjects[GID_MediaStatus], win, NULL,
				GA_Text, mediaStatus, TAG_END);
		}
		if (disconnected != viewerDisconnected) {
			viewerDisconnected = disconnected;
			RefreshSetGadgetAttrs((APTR)GUIObjects[GID_Reconnect], win, NULL,
				GA_Disabled, !disconnected, TAG_END);
			SetAttrs(GUIObjects[GID_Window],
				WA_Title, disconnected ? "rVNCc - Disconnected" : &VERSTAG[7], TAG_END);
		}
		set_viewer_pointer(win, active);
		if (showFiles)
			show_shared_files(win, files);
	}
}

static uint32 viewer_wheel(struct Hook *hook, Object *window UNUSED, struct IntuiMessage *msg)
{
	if (msg->Class == IDCMP_EXTENDEDMOUSE && msg->Code == IMSGCODE_INTUIWHEELDATA && msg->IAddress) {
		const struct IntuiWheelData *wheel = msg->IAddress;
		struct Config *cfg = hook->h_Data;
		if (wheel->Version == INTUIWHEELDATA_VERSION && msg->IDCMPWindow == cfg->cfg_WinData[WIN_Viewer].WindowAdr)
			GUI_QueueWheel(GUI_ActiveClient(GUIObjects[GID_ClientClickTab]), msg->MouseX, msg->MouseY,
			               wheel->WheelX, wheel->WheelY);
	}
	return WHOOKRSLT_IGNORE;
}

static bool pick_upload(struct Window *parent, char *path)
{
	bool chosen = false;
	struct Library *base = OpenLibrary("asl.library", 53);
	if (!base)
		return false;

	struct AslIFace *asl = (APTR)GetInterface(base, "main", 1, NULL);
	if (asl) {
		struct FileRequester *request = asl->AllocAslRequest(ASL_FileRequest, NULL);
		if (request) {
			struct TagItem tags[] = {
				{ASLFR_TitleText, (ULONG)"Upload a file"},
				{ASLFR_Window, (ULONG)parent}, {TAG_END, 0}
			};
			if (asl->AslRequest(request, tags) && request->fr_Drawer && request->fr_File &&
			    request->fr_File[0] && strlen(request->fr_Drawer) < RVNC_MEDIA_PATH) {
				strcpy(path, request->fr_Drawer);
				if (AddPart(path, request->fr_File, RVNC_MEDIA_PATH)) {
					BPTR file = Lock(path, SHARED_LOCK);
					if (file) {
						chosen = NameFromLock(file, path, RVNC_MEDIA_PATH) != 0;
						UnLock(file);
					}
				}
			}
			asl->FreeAslRequest(request);
		}
		DropInterface((APTR)asl);
	}
	CloseLibrary(base);
	return chosen;
}

static bool enter_download(char *path)
{
	Object *entry;
	Object *dialog = NewObject(WindowClass, NULL,
		WA_Title, "Download shared file", WA_Activate, TRUE, WA_CloseGadget, TRUE,
		WA_DragBar, TRUE, WINDOW_Position, WPOS_CENTERSCREEN,
		WINDOW_ParentGroup, NewObject(LayoutClass, NULL,
			LAYOUT_Orientation, LAYOUT_ORIENT_VERT,
			LAYOUT_AddChild, entry = NewObject(StringClass, NULL,
				GA_ID, 1, GA_RelVerify, TRUE, GA_TabCycle, TRUE,
				STRINGA_MaxChars, RVNC_MEDIA_NAME, STRINGA_MinVisible, 28,
			TAG_END),
			CHILD_Label, NewObject(LabelClass, NULL, LABEL_Text, "Remote file name", TAG_END),
			LAYOUT_AddChild, NewObject(ButtonClass, NULL,
				GA_ID, 2, GA_Text, "Download", GA_RelVerify, TRUE, GA_TabCycle, TRUE,
			TAG_END),
		TAG_END),
	TAG_END);
	if (!dialog)
		return false;

	bool chosen = false;
	struct Window *window = (APTR)IDoMethod(dialog, WM_OPEN, NULL);
	if (window) {
		uint32 signals = 0;
		GetAttrs(dialog, WINDOW_SigMask, &signals, TAG_END);
		if (entry)
			ActivateGadget((APTR)entry, window, NULL);
		bool done = false;
		while (signals && !done) {
			Wait(signals);
			uint32 result;
			uint16 code;
			while ((result = IDoMethod(dialog, WM_HANDLEINPUT, &code)) != WMHI_LASTMSG) {
				if ((result & WMHI_CLASSMASK) == WMHI_CLOSEWINDOW) {
					done = true;
					break;
				}
				if ((result & WMHI_CLASSMASK) == WMHI_GADGETUP) {
					char *name = NULL;
					GetAttrs(entry, STRINGA_TextVal, &name, TAG_END);
					if (name && *name) {
						snprintf(path, RVNC_MEDIA_PATH, "%s", name);
						chosen = true;
						done = true;
						break;
					}
				}
			}
		}
	}
	DisposeObject(dialog);
	return chosen;
}

static void request_media(struct Config *cfg, unsigned int op)
{
	struct ClientNode *cn = GUI_ActiveClient(GUIObjects[GID_ClientClickTab]);
	struct Window *window = cfg->cfg_WinData[WIN_Viewer].WindowAdr;
	if (!cn || !cn->cn_Send_Running || !window)
		return;

	char path[RVNC_MEDIA_PATH] = "";
	if (op == RVNC_PUT && !pick_upload(window, path))
		return;
	if (op == RVNC_GET && !enter_download(path))
		return;

	size_t size = strlen(path) + 1;
	struct ClientCmd *cmd = AllocVecTags(sizeof(*cmd) + size,
		AVT_Type, MEMF_SHARED, AVT_Clear, 0, TAG_END);
	if (!cmd)
		return;

	cmd->cc_Type = CCCmd_Media;
	cmd->cc_Data.cc_MediaOp = op;
	memcpy(cmd->cc_Path, path, size);
	ObtainSemaphore(&cn->cn_Sema);
	if (cn->cn_Send_Running) {
		AddTail(&cn->cn_Send_CmdList, &cmd->cc_Node);
		cn->cn_Send_GotCmd = TRUE;
		cmd = NULL;
	}
	ReleaseSemaphore(&cn->cn_Sema);
	FreeVec(cmd);
}

static void send_clipboard(void)
{
	struct ClientNode *cn = GUI_ActiveClient(GUIObjects[GID_ClientClickTab]);
	if (!cn || !cn->cn_Send_Running)
		return;
	uint32 length;
	char *text = RFBReadClipboard(&length);
	if (!text)
		return;
	struct ClientCmd *cmd = AllocVecTags(sizeof(*cmd) + length + 1,
		AVT_Type, MEMF_SHARED, TAG_END);
	if (cmd) {
		cmd->cc_Type = CCCmd_SendClipboard;
		cmd->cc_Data.cc_ClipboardLength = length;
		memcpy(cmd->cc_Path, text, length);
	}
	free(text);
	if (!cmd)
		return;
	ObtainSemaphore(&cn->cn_Sema);
	if (cn->cn_Send_Running) {
		AddTail(&cn->cn_Send_CmdList, &cmd->cc_Node);
		cn->cn_Send_GotCmd = TRUE;
		cmd = NULL;
	}
	ReleaseSemaphore(&cn->cn_Sema);
	FreeVec(cmd);
}

static void release_remote_input(struct Window *window, struct ClientNode *cn)
{
	unsigned int key;
	if (!cn || !cn->cn_Send_Running)
		return;
	if (window)
	{
		if (cn->cn_PointerButtons & 1)
			GUI_QueuePointer(cn, window->MouseX, window->MouseY, IECODE_LBUTTON | IECODE_UP_PREFIX);
		if (cn->cn_PointerButtons & 2)
			GUI_QueuePointer(cn, window->MouseX, window->MouseY, IECODE_MBUTTON | IECODE_UP_PREFIX);
		if (cn->cn_PointerButtons & 4)
			GUI_QueuePointer(cn, window->MouseX, window->MouseY, IECODE_RBUTTON | IECODE_UP_PREFIX);
	}
	ObtainSemaphore(&cn->cn_Sema);
	for (key = 0; cn->cn_Send_Running && key < sizeof(cn->cn_KeySymbols) / sizeof(cn->cn_KeySymbols[0]); ++key)
	{
		if (cn->cn_KeySymbols[key])
		{
			struct ClientCmd *cmd = RFBNewCommand(CCCmd_SendKey);
			if (cmd)
			{
				cmd->cc_Data.cc_Key.Down = FALSE;
				cmd->cc_Data.cc_Key.Key = cn->cn_KeySymbols[key];
				cn->cn_KeySymbols[key] = 0;
				AddTail(&cn->cn_Send_CmdList, &cmd->cc_Node);
				cn->cn_Send_GotCmd = TRUE;
			}
		}
	}
	ReleaseSemaphore(&cn->cn_Sema);
}

static void myRefreshClientTabList( struct Config *cfg )
{
struct ClientNode *cn;
struct Node *n;
Object *dsp;
Object *o;

	SetAttrs( GUIObjects[ GID_ClientClickTab ],
		CLICKTAB_Labels, NULL,
	TAG_END );

	cn = (APTR) GetHead( & cfg->cfg_ClientHeader );

	while( cn )
	{
		if ( cn->cn_ClickTab_Object == NULL )
		{
			#if 1

			o = dsp = (APTR) NewObject( DisplayClass, NULL,
				DGTAGA_ClientNode, cn,
				DGTAGA_ScreenWidth, cn->cn_GfxWidth,
				DGTAGA_ScreenHeight, cn->cn_GfxHeight,
			TAG_END );

			#else

			o = NewObject( LayoutClass, NULL,

				LAYOUT_AddChild, dsp = (APTR) NewObject( DisplayClass, NULL,
					DGTAGA_ClientNode, cn,
				TAG_END ),
			TAG_END );

			#endif

			n = AllocClickTabNode(
				TNA_CloseGadget, TRUE,
				TNA_UserData, cn,
				TNA_Text, cn->cn_ServerURL,
				TAG_END
			);

			if (( o ) && ( n ))
			{
				cn->cn_ClickTab_DspGad = dsp;
				cn->cn_ClickTab_Object = o;
				cn->cn_ClickTab_Node = n;

				SetAttrs( GUIObjects[ GID_ClientPage ],
					PAGE_Add, o,
					TAG_END
				);

				AddTail( & ClientList, n );
			}
			else
			{
				cn->cn_ClickTab_DspGad = NULL;
				cn->cn_ClickTab_Object = NULL;
				cn->cn_ClickTab_Node = NULL;

				if ( o )
				{
					DisposeObject( o );
				}

				if ( n )
				{
					FreeClickTabNode( n );
				}
			}
		}

		cn = (APTR) GetSucc( (APTR) cn );
	}

	RefreshSetGadgetAttrs( (APTR) GUIObjects[ GID_ClientClickTab ], cfg->cfg_WinData[WIN_Viewer].WindowAdr, NULL,
		CLICKTAB_Labels, & ClientList,
		TAG_END
	);
}

static void myFreeClientTabNode( struct Config *cfg, struct ClientNode *cn )
{
struct Node *n;
Object *o;

	if (( cfg == NULL ) || ( cn == NULL ))
	{
		goto bailout;
	}

	n = cn->cn_ClickTab_Node;
	o = cn->cn_ClickTab_Object;

	cn->cn_ClickTab_Node = NULL;
	cn->cn_ClickTab_Object = NULL;
	cn->cn_ClickTab_DspGad = NULL;

	if ( n )
	{
		Remove( n );

		FreeClickTabNode( n );
	}

	if ( o )
	{
		// This also Disposes the object
		SetAttrs( GUIObjects[ GID_ClientPage ],
			PAGE_Remove, o,
			TAG_END
		);
	}

bailout:

	return;
}

static void myFreeClientTabList( struct Config *cfg )
{
struct ClientNode *cn;

	SetAttrs( GUIObjects[ GID_ClientClickTab ],
		CLICKTAB_Labels, NULL,
		TAG_END
	);

	cn = (APTR) GetHead( & cfg->cfg_ClientHeader );

	while( cn )
	{
		myFreeClientTabNode( cfg, cn );

		cn = (APTR) GetSucc( (APTR) cn );
	}

	RefreshSetGadgetAttrs( (APTR) GUIObjects[ GID_ClientClickTab ], cfg->cfg_WinData[WIN_Viewer].WindowAdr, NULL,
		CLICKTAB_Labels, & ClientList,
		TAG_END
	);
}

void myGUI_RemoveViewerClient(struct Config *cfg, struct ClientNode *cn)
{
	if (input_client == cn)
		input_client = NULL;
	Remove(&cn->cn_Node);
	if (cn->cn_ClickTab_Node) {
		set_viewer_pointer(cfg->cfg_WinData[WIN_Viewer].WindowAdr, NULL);
		SetAttrs(GUIObjects[GID_ClientClickTab], CLICKTAB_Labels, NULL, TAG_END);
		myFreeClientTabNode(cfg, cn);
		myRefreshClientTabList(cfg);
	}
}

// --

int myGUI_OpenViewerWindow( struct Config *cfg )
{
int error;

	// --

	error = FALSE;

	if ( GUIObjects[ GID_Window ] )
	{
		if ( cfg->cfg_WinData[WIN_Viewer].WindowAdr == NULL )
		{
			if ( cfg->cfg_WinData[WIN_Viewer].Status == WINSTAT_Open )
			{
				cfg->cfg_WinData[WIN_Viewer].WindowAdr = (APTR) IDoMethod( GUIObjects[ GID_Window ], WM_OPEN, NULL );
				error = cfg->cfg_WinData[WIN_Viewer].WindowAdr == NULL;
			}
		}
		else
		{
			WindowToFront( cfg->cfg_WinData[WIN_Viewer].WindowAdr );
			ActivateWindow( cfg->cfg_WinData[WIN_Viewer].WindowAdr );
		}
		if (!error) {
			struct ClientNode *last = (APTR)GetTail(&cfg->cfg_ClientHeader);
			if (last && !last->cn_ClickTab_Node)
				myRefreshClientTabList(cfg);
			GUI_RefreshRFB(cfg);
		}
		goto bailout;
	}

	error = TRUE;

	// --

	NewList( & ClientList );
	mediaStatus[0] = 0;
	viewerDisconnected = false;
	char cursor_setting[8];
	server_draws_cursor = GetVar("RVNCC_SERVER_CURSOR", cursor_setting, sizeof(cursor_setting), 0) == 1 &&
		cursor_setting[0] == '1';

struct Screen *scr = LockPubScreen( NULL );
struct DrawInfo *dri = GetScreenDrawInfo( scr );

	wheel_hook.h_Entry = (HOOKFUNC)viewer_wheel;
	wheel_hook.h_Data = cfg;

	GUIObjects[ GID_Window ] = NewObject( WindowClass, NULL,
		WA_Activate,							    TRUE,
		WA_CloseGadget,							    TRUE,
		WA_DepthGadget,							    TRUE,
		WA_DragBar,								    TRUE,
		WA_SizeGadget,							    TRUE,
		WA_ReportMouse,								TRUE,
		WA_Title,								    & VERSTAG[7],
		WA_IDCMP,									IDCMP_MOUSEMOVE | IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY | IDCMP_EXTENDEDMOUSE | IDCMP_INACTIVEWINDOW | IDCMP_ACTIVEWINDOW | IDCMP_NEWSIZE,
		WA_RMBTrap, TRUE,
		WINDOW_IDCMPHook, &wheel_hook,
		WINDOW_IDCMPHookBits, IDCMP_EXTENDEDMOUSE,

		( cfg->cfg_WinData[WIN_Viewer].Width == 0 ) ?
		TAG_IGNORE : WA_Left, cfg->cfg_WinData[WIN_Viewer].XPos,

		( cfg->cfg_WinData[WIN_Viewer].Width == 0 ) ?
		TAG_IGNORE : WA_Top, cfg->cfg_WinData[WIN_Viewer].YPos,

		WA_Width, ( cfg->cfg_WinData[WIN_Viewer].Width != 0 ) ?
		cfg->cfg_WinData[WIN_Viewer].Width : 700,

		WA_Height, ( cfg->cfg_WinData[WIN_Viewer].Width != 0 ) ?
		cfg->cfg_WinData[WIN_Viewer].Height : 500,

		( cfg->cfg_WinData[WIN_Viewer].Width != 0 ) ?
		TAG_IGNORE : WINDOW_Position, WPOS_CENTERSCREEN,

		WINDOW_AppPort,								WinAppPort,
		WINDOW_SharedPort,							WinMsgPort,
		WINDOW_IconifyGadget,						TRUE,
		WINDOW_IconTitle,							"RVNC",
		WINDOW_ParentGroup,						    GUIObjects[ GID_Root ] = NewObject( LayoutClass, NULL,
			LAYOUT_Orientation,						LAYOUT_ORIENT_VERT,

			// Toolbar
			LAYOUT_AddChild,						NewObject( LayoutClass, NULL,
				LAYOUT_Orientation,					LAYOUT_ORIENT_HORIZ,

				LAYOUT_AddChild,					NewObject( ButtonClass, NULL,
					GA_ID, GID_SendClipboard,
					GA_Text, "Send Clipboard",
					GA_RelVerify, TRUE,
				TAG_END ),
				CHILD_WeightedWidth, 0,

				LAYOUT_AddChild, GUIObjects[GID_Reconnect] = NewObject(ButtonClass, NULL,
					GA_ID, GID_Reconnect, GA_Text, "Reconnect...",
					GA_RelVerify, TRUE, GA_Disabled, TRUE,
				TAG_END),
				CHILD_WeightedWidth, 0,

				LAYOUT_AddChild,					NewObject( LayoutClass, NULL,
				TAG_END ),
			TAG_END ),
			CHILD_WeightedHeight,				    0,

			LAYOUT_AddChild, NewObject(LayoutClass, NULL,
				LAYOUT_Orientation, LAYOUT_ORIENT_HORIZ,
				LAYOUT_AddChild, NewObject(ButtonClass, NULL,
					GA_ID, GID_ListFiles, GA_Text, "Shared Files", GA_RelVerify, TRUE,
				TAG_END),
				LAYOUT_AddChild, NewObject(ButtonClass, NULL,
					GA_ID, GID_Download, GA_Text, "Download...", GA_RelVerify, TRUE,
				TAG_END),
				LAYOUT_AddChild, NewObject(ButtonClass, NULL,
					GA_ID, GID_Upload, GA_Text, "Upload...", GA_RelVerify, TRUE,
				TAG_END),
				LAYOUT_AddChild, NewObject(ButtonClass, NULL,
					GA_ID, GID_SendAudio, GA_Text, "Toggle Send Audio", GA_RelVerify, TRUE,
				TAG_END),
				LAYOUT_AddChild, NewObject(ButtonClass, NULL,
					GA_ID, GID_ReceiveAudio, GA_Text, "Toggle Receive Audio", GA_RelVerify, TRUE,
				TAG_END),
			TAG_END),
			CHILD_WeightedHeight, 0,
			LAYOUT_AddChild, GUIObjects[GID_MediaStatus] = NewObject(ButtonClass, NULL,
				GA_Text, mediaStatus, GA_ReadOnly, TRUE, BUTTON_Transparent, TRUE,
				BUTTON_BevelStyle, BVS_NONE, BUTTON_Justification, BCJ_LEFT,
			TAG_END),
			CHILD_WeightedHeight, 0,

			// Clients
			LAYOUT_AddChild,						GUIObjects[ GID_ClientClickTab ] = NewObject( ClickTabClass, NULL,
				GA_ID, GID_ClientClickTab,
				GA_RelVerify, TRUE,
				CLICKTAB_LabelTruncate,				TRUE,
				CLICKTAB_EvenSize,					TRUE,
				CLICKTAB_AutoFit,					TRUE,
				CLICKTAB_Current,					0,
				CLICKTAB_PageGroup,					GUIObjects[ GID_ClientPage ] = NewObject( PageClass, NULL,
				TAG_END ),
				CLICKTAB_AutoTabNumbering,			TRUE,
				CLICKTAB_CloseImage, NewObject( NULL, "sysiclass",
					SYSIA_Which, TABCLOSEIMAGE,
					SYSIA_DrawInfo, dri,
				TAG_END ),
			TAG_END ),
		TAG_END ),
	TAG_END );

FreeScreenDrawInfo( scr, dri );
UnlockPubScreen( NULL, scr );

	if ( ! GUIObjects[ GID_Window ] )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Program: Error creating Viewer GUI Object" );
		goto bailout;
	}

	// --

	myRefreshClientTabList( cfg );

	// --

	if ( cfg->cfg_WinData[WIN_Viewer].Status == WINSTAT_Open )
	{
		cfg->cfg_WinData[WIN_Viewer].WindowAdr = (APTR) IDoMethod( GUIObjects[ GID_Window ], WM_OPEN, NULL );

		if ( cfg->cfg_WinData[WIN_Viewer].WindowAdr == NULL )
		{
			goto bailout;
		}

//		cfg->cfg_WinData[WIN_Viewer].WindowAdr->UserData = (APTR) myGUI_HandleViewerWindow;
	}
	else
	{
		if ( IDoMethod( GUIObjects[ GID_Window ], WM_ICONIFY, NULL ) == 0 )
		{
			goto bailout;
		}
	}

	error = FALSE;
	GUI_RefreshRFB(cfg);

bailout:

	return( error );
}

// --

void myGUI_CloseViewerWindow( struct Config *cfg UNUSED )
{
struct Window *win;

	if ( ! GUIObjects[ GID_Window ] )
	{
		goto bailout;
	}

	win = cfg->cfg_WinData[WIN_Viewer].WindowAdr;

	if ( win )
	{
		set_viewer_pointer(win, NULL);
		cfg->cfg_WinData[WIN_Viewer].XPos = win->LeftEdge;
		cfg->cfg_WinData[WIN_Viewer].YPos = win->TopEdge;
		cfg->cfg_WinData[WIN_Viewer].Width = win->Width - win->BorderLeft - win->BorderRight;
		cfg->cfg_WinData[WIN_Viewer].Height = win->Height - win->BorderTop - win->BorderBottom;
	}

	myFreeClientTabList( cfg );

	DisposeObject( GUIObjects[ GID_Window ] );
	FreeVec(blank_pointer);
	blank_pointer = NULL;
	cursor_gadget = NULL;
	input_client = NULL;
	native_pointer_hidden = false;
	GUIObjects[ GID_Window ] = NULL;
	cfg->cfg_WinData[WIN_Viewer].WindowAdr = NULL;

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

void myGUI_HandleViewerWindow( struct Config *cfg )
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

			case WMHI_ACTIVE:
			case WMHI_NEWSIZE:
				set_viewer_pointer(cfg->cfg_WinData[WIN_Viewer].WindowAdr,
					GUI_ActiveClient(GUIObjects[GID_ClientClickTab]));
				break;

			case WMHI_INACTIVE:
				set_viewer_pointer(cfg->cfg_WinData[WIN_Viewer].WindowAdr, NULL);
				release_remote_input(cfg->cfg_WinData[WIN_Viewer].WindowAdr,
					GUI_ActiveClient(GUIObjects[GID_ClientClickTab]));
				break;

			case WMHI_ICONIFY:
			{
				cfg->cfg_WinData[WIN_Viewer].Status = WINSTAT_Iconifyed;
				set_viewer_pointer(cfg->cfg_WinData[WIN_Viewer].WindowAdr, NULL);
				if ( IDoMethod( GUIObjects[ GID_Window ], WM_ICONIFY, NULL ))
				{
					cfg->cfg_WinData[WIN_Viewer].WindowAdr = NULL;
				}
				break;
			}

			case WMHI_UNICONIFY:
			{
				cfg->cfg_WinData[WIN_Viewer].Status = WINSTAT_Open;
				cfg->cfg_WinData[WIN_Viewer].WindowAdr = (APTR) IDoMethod( GUIObjects[ GID_Window ], WM_OPEN, NULL );
				GUI_RefreshRFB(cfg);
				break;
			}

			case WMHI_GADGETUP: {
				unsigned int id = result & WMHI_GADGETMASK;
				if (id == GID_SendClipboard)
					send_clipboard();
				if (id == GID_Reconnect) {
					struct ClientNode *active = GUI_ActiveClient(GUIObjects[GID_ClientClickTab]);
					if (active && (GetHead(&cfg->cfg_ClientHeader) != &active->cn_Node ||
					    GetSucc(&active->cn_Node))) {
						myGUI_RemoveViewerClient(cfg, active);
						myDeleteNode(cfg, active);
						cfg->cfg_WinData[WIN_Main].Status = WINSTAT_Open;
						myGUI_OpenMainWindow(cfg);
					} else {
						theend = TRUE;
					}
				}
				if (id == GID_ListFiles)
					request_media(cfg, RVNC_LIST);
				if (id == GID_Download)
					request_media(cfg, RVNC_GET);
				if (id == GID_Upload)
					request_media(cfg, RVNC_PUT);
				if (id == GID_SendAudio)
					request_media(cfg, CLIENT_AUDIO_SEND);
				if (id == GID_ReceiveAudio)
					request_media(cfg, CLIENT_AUDIO_RECEIVE);
				if (id == GID_ClientClickTab) {
					struct Node *tab = NULL;
					GetAttrs(GUIObjects[GID_ClientClickTab], CLICKTAB_NodeClosed, &tab, TAG_END);
					if (tab) {
						struct ClientNode *closed = (APTR)GetHead(&cfg->cfg_ClientHeader);
						while (closed && closed->cn_ClickTab_Node != tab)
							closed = (APTR)GetSucc(&closed->cn_Node);
						if (closed && GetHead(&cfg->cfg_ClientHeader) == &closed->cn_Node &&
						    !GetSucc(&closed->cn_Node))
							theend = TRUE;
						else if (closed) {
							myGUI_RemoveViewerClient(cfg, closed);
							myDeleteNode(cfg, closed);
						}
					}
				}
				GUI_RefreshRFB(cfg);
				break;
			}

			case WMHI_MOUSEBUTTONS:
			case WMHI_MOUSEMOVE:
			{
				struct Window *win = cfg->cfg_WinData[WIN_Viewer].WindowAdr;
				struct ClientNode *cn = GUI_ActiveClient(GUIObjects[GID_ClientClickTab]);
				if (win) {
					GUI_QueuePointer(cn, win->MouseX, win->MouseY,
						(result & WMHI_CLASSMASK) == WMHI_MOUSEBUTTONS ? code : 0);
					set_viewer_pointer(win, cn);
				}
				break;
			}

			case WMHI_RAWKEY:
			{
				GUI_Handle_Key( cfg, GUIObjects[ GID_ClientClickTab ], result & WMHI_KEYMASK );
				break;
			}

			default:
			{
				break;
			}
		}
		if (theend)
			break;
	}

	if ( theend )
	{
		myGUI_CloseViewerWindow( cfg );
		cfg->cfg_WinData[WIN_Viewer].Status = WINSTAT_Close;
		struct ClientNode *cn;
		while ((cn = (APTR)RemHead(&cfg->cfg_ClientHeader))) {
			myStop_Client(cfg, cn);
			myDeleteNode(cfg, cn);
		}
		cfg->cfg_WinData[WIN_Main].Status = WINSTAT_Open;
		myGUI_OpenMainWindow(cfg);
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
					TDR_Window, cfg->cfg_WinData[WIN_Viewer].WindowAdr,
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
		id = IDoMethod( ViewerMenuStrip, MM_NEXTSELECT, 0, id );
		
		if ( id == NO_MENU_ID )
		{
			break;
		}

		// Find Menu Object .. if needed
//		m = (APTR) IDoMethod( ViewerMenuStrip, MM_FINDID, 0, id );

		retval |= myGUI_MenuID( cfg, id );
	}

	return( retval );
}

// --

static int myGUI_CreateMenus( struct Config *cfg UNUSED )
{
	ViewerMenuStrip = NewObject( NULL,"menuclass",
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

	return( ( ViewerMenuStrip ) ? 1 : 0 );
}

// --

static void myGUI_DeleteMenus( struct Config *cfg UNUSED )
{
	if ( ViewerMenuStrip )
	{
		DisposeObject( ViewerMenuStrip );
		ViewerMenuStrip = NULL;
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
