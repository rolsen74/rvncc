/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "rVNCc.h"

#include <proto/cybergraphics.h>
#include <proto/gadtools.h>
#include <cybergraphx/cybergraphics.h>
#include <intuition/screens.h>
#include <libraries/gadtools.h>
#include <libraries/keymap.h>

#ifndef RAWKEY_WHEEL_UP
#define RAWKEY_WHEEL_UP 0x7a
#define RAWKEY_WHEEL_RIGHT 0x7d
#endif

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *GadToolsBase, *CyberGfxBase, *KeymapBase, *IFFParseBase;
struct Device *TimerBase;
struct MsgPort *CmdMsgPort;
int ProgramRunning;

enum { CONNECT = 1, ADDRESS, SHARED };

static const char version[] = VERSTAG;
static struct Screen *screen;
static APTR visual;
static struct MsgPort *timerPort;
static struct timerequest *timerRequest;
static struct Config config;
static char endpoint[22];
static bool shared = true;

void *myCalloc(int size)
{
	return RFBAllocShared(size, true);
}

void myFree(void *memory)
{
	FreeVec(memory);
}

char *myStrdup(char *source)
{
	size_t size = strlen(source) + 1;
	char *result = RFBAllocShared(size, false);
	if (result)
		memcpy(result, source, size);
	return result;
}

char *myStrError(int error)
{
	return strerror(error);
}

void Log_PrintF(struct Config *cfg UNUSED, int type UNUSED, const char *format UNUSED, ...)
{
	// Workers can only report to the GUI. A Workbench launch has no console.
}

static void alert(struct Window *window, const char *message)
{
	struct EasyStruct request = { sizeof(request), 0, "rVNCc", "%s", "OK" };
	ULONG args[] = {(ULONG)message};
	EasyRequestArgs(window, &request, NULL, args);
}

static bool open_system(void)
{
	IntuitionBase = (APTR)OpenLibrary("intuition.library", 39);
	GfxBase = (APTR)OpenLibrary("graphics.library", 39);
	GadToolsBase = OpenLibrary("gadtools.library", 39);
	CyberGfxBase = OpenLibrary("cybergraphics.library", 40);
	KeymapBase = OpenLibrary("keymap.library", 36);
	IFFParseBase = OpenLibrary("iffparse.library", 37);
	if (!IntuitionBase || !GfxBase || !GadToolsBase || !CyberGfxBase || !KeymapBase || !IFFParseBase)
		return false;

	screen = LockPubScreen(NULL);
	if (!screen)
		return false;
	struct BitMap *bitmap = screen->RastPort.BitMap;
	if (!GetCyberMapAttr(bitmap, CYBRMATTR_ISCYBERGFX) || GetCyberMapAttr(bitmap, CYBRMATTR_DEPTH) <= 8)
		return false;
	visual = GetVisualInfo(screen, TAG_END);
	CmdMsgPort = CreateMsgPort();
	timerPort = CreateMsgPort();
	if (timerPort)
		timerRequest = (APTR)CreateIORequest(timerPort, sizeof(*timerRequest));
	if (timerRequest && !OpenDevice("timer.device", UNIT_ECLOCK, (APTR)timerRequest, 0))
		TimerBase = timerRequest->tr_node.io_Device;
	return visual && CmdMsgPort && TimerBase;
}

static void close_system(void)
{
	if (TimerBase)
		CloseDevice((APTR)timerRequest);
	if (timerRequest)
		DeleteIORequest((APTR)timerRequest);
	if (timerPort)
		DeleteMsgPort(timerPort);
	if (CmdMsgPort)
		DeleteMsgPort(CmdMsgPort);
	if (visual)
		FreeVisualInfo(visual);
	if (screen)
		UnlockPubScreen(NULL, screen);
	if (IFFParseBase)
		CloseLibrary(IFFParseBase);
	if (KeymapBase)
		CloseLibrary(KeymapBase);
	if (CyberGfxBase)
		CloseLibrary(CyberGfxBase);
	if (GadToolsBase)
		CloseLibrary(GadToolsBase);
	if (GfxBase)
		CloseLibrary((APTR)GfxBase);
	if (IntuitionBase)
		CloseLibrary((APTR)IntuitionBase);
}

static bool valid_ipv4(const char *text)
{
	for (int octet = 0; octet < 4; ++octet) {
		unsigned int value = 0, digits = 0;
		while (*text >= '0' && *text <= '9') {
			value = value * 10 + *text++ - '0';
			++digits;
		}
		if (!digits || digits > 3 || value > 255 || (digits > 1 && text[-(int)digits] == '0'))
			return false;
		if (octet != 3 && *text++ != '.')
			return false;
	}
	return *text == 0;
}

static struct ClientNode *connection_form(void)
{
	struct Gadget *list = NULL;
	struct Gadget *context = CreateContext(&list);
	const struct TextAttr *font = screen->Font;
	struct NewGadget address = {105, 27, 154, 18, "VNC Server", font, ADDRESS, PLACETEXT_LEFT, visual};
	struct NewGadget share = {105, 49, 26, 13, "Shared session", font, SHARED, PLACETEXT_RIGHT, visual};
	struct NewGadget connect = {105, 72, 90, 19, "Connect", font, CONNECT, PLACETEXT_IN, visual};
	struct Gadget *field = NULL;
	struct Gadget *checkbox = NULL;
	struct Gadget *button = NULL;
	if (context)
		field = CreateGadget(STRING_KIND, context, &address, GTST_String, endpoint, GTST_MaxChars, 21, TAG_END);
	if (field)
		checkbox = CreateGadget(CHECKBOX_KIND, field, &share, GTCB_Checked, shared, TAG_END);
	if (checkbox)
		button = CreateGadget(BUTTON_KIND, checkbox, &connect, TAG_END);

	struct ClientNode *cn = NULL;
	struct Window *window = NULL;
	if (button)
		window = OpenWindowTags(NULL, WA_Title, version + 7, WA_PubScreen, screen,
			WA_Left, (screen->Width - 285) / 2, WA_Top, (screen->Height - 106) / 2,
			WA_Width, 285, WA_Height, 106, WA_Gadgets, list, WA_Activate, TRUE,
			WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE,
			WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_GADGETUP | IDCMP_GADGETDOWN | IDCMP_REFRESHWINDOW, TAG_END);
	if (!window) {
		alert(NULL, "Could not open the connection window.");
		FreeGadgets(list);
		return NULL;
	}

	GT_RefreshWindow(window, NULL);
	ActivateGadget(field, window, NULL);
	bool done = false;
	while (!done) {
		WaitPort(window->UserPort);
		struct IntuiMessage *message;
		while (!done && (message = GT_GetIMsg(window->UserPort))) {
			ULONG event = message->Class;
			UWORD code = message->Code;
			struct Gadget *gadget = message->IAddress;
			GT_ReplyIMsg(message);
			if (event == IDCMP_CLOSEWINDOW)
				done = true;
			else if (event == IDCMP_REFRESHWINDOW) {
				GT_BeginRefresh(window);
				GT_EndRefresh(window, TRUE);
			} else if (event == IDCMP_GADGETUP || event == IDCMP_GADGETDOWN) {
				if (gadget == checkbox)
					shared = code != 0;
				else if (event == IDCMP_GADGETUP && (gadget == button || gadget == field)) {
					struct StringInfo *value = field->SpecialInfo;
					cn = myCreateNode(&config);
					if (cn && !RFBParseEndpoint(cn, value->Buffer) && valid_ipv4(cn->cn_ServerURL)) {
						snprintf(endpoint, sizeof(endpoint), "%s:%d", cn->cn_ServerURL, cn->cn_ServerPort);
						cn->cn_Shared = shared;
						done = true;
					} else {
						alert(window, cn ? "Enter an IPv4 address with an optional port." : "Out of memory.");
						myDeleteNode(&config, cn);
						cn = NULL;
					}
				}
			}
		}
	}
	CloseWindow(window);
	FreeGadgets(list);
	return cn;
}

static bool read_password(struct ClientNode *cn)
{
	struct Window *window = OpenWindowTags(NULL, WA_Title, "VNC password",
		WA_PubScreen, screen, WA_Left, (screen->Width - 300) / 2,
		WA_Top, (screen->Height - 80) / 2, WA_Width, 300, WA_Height, 80,
		WA_Activate, TRUE, WA_CloseGadget, TRUE, WA_DragBar, TRUE,
		WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_VANILLAKEY | IDCMP_REFRESHWINDOW, TAG_END);
	if (!window) {
		alert(NULL, "Could not open the password window.");
		return false;
	}

	unsigned int length = 0;
	bool accepted = false, done = false;
	while (!done) {
		char masked[8];
		memset(masked, '*', sizeof(masked));
		struct RastPort *rp = window->RPort;
		SetAPen(rp, 0);
		RectFill(rp, 12, 24, 285, 67);
		SetAPen(rp, 1);
		Move(rp, 15, 36);
		Text(rp, "Press Enter for no password", 27);
		Move(rp, 15, 59);
		Text(rp, masked, length);

		WaitPort(window->UserPort);
		struct IntuiMessage *message;
		while (!done && (message = (APTR)GetMsg(window->UserPort))) {
			ULONG event = message->Class;
			UWORD key = message->Code;
			ReplyMsg((APTR)message);
			if (event == IDCMP_CLOSEWINDOW || (event == IDCMP_VANILLAKEY && key == 27))
				done = true;
			else if (event == IDCMP_VANILLAKEY) {
				if (key == '\r') {
					accepted = true;
					done = true;
				} else if (key == '\b' && length) {
					cn->cn_Password[--length] = 0;
				} else if (key >= 32 && key != 127 && length < sizeof(cn->cn_Password)) {
					cn->cn_Password[length++] = key;
				}
			} else if (event == IDCMP_REFRESHWINDOW) {
				BeginRefresh(window);
				EndRefresh(window, TRUE);
			}
		}
	}
	CloseWindow(window);
	cn->cn_HasPassword = length != 0;
	return accepted;
}

struct ClientView {
	struct Window *window;
	int x, y;
	int lastX, lastY;
};

static void display_frame(struct ClientView *view, struct ClientNode *cn)
{
	struct Window *win = view->window;
	struct RastPort *rp = win->RPort;
	int left = win->BorderLeft, top = win->BorderTop;
	int width = win->Width - left - win->BorderRight;
	int height = win->Height - top - win->BorderBottom;

	ObtainSemaphore(&cn->cn_Sema);
	view->x = MIN(MAX(view->x, 0), MAX(cn->cn_GfxWidth - width, 0));
	view->y = MIN(MAX(view->y, 0), MAX(cn->cn_GfxHeight - height, 0));
	int drawnWidth = cn->cn_GfxMemory ? MIN(width, cn->cn_GfxWidth) : 0;
	int drawnHeight = cn->cn_GfxMemory ? MIN(height, cn->cn_GfxHeight) : 0;
	if (drawnWidth > 0 && drawnHeight > 0)
		WritePixelArray(cn->cn_GfxMemory, view->x, view->y, cn->cn_GfxWidth * 4,
			rp, left, top, drawnWidth, drawnHeight, RECTFMT_ARGB);
	ReleaseSemaphore(&cn->cn_Sema);
	SetAPen(rp, 0);
	if (drawnWidth < width && height > 0)
		RectFill(rp, left + drawnWidth, top, left + width - 1, top + height - 1);
	if (drawnHeight < height && drawnWidth > 0)
		RectFill(rp, left, top + drawnHeight, left + drawnWidth - 1, top + height - 1);
}

static void enqueue(struct ClientNode *cn, struct ClientCmd *cmd, struct ClientCmd *release)
{
	if (!cmd)
		return;
	ObtainSemaphore(&cn->cn_Sema);
	if (cn->cn_Send_Running) {
		AddTail(&cn->cn_Send_CmdList, &cmd->cc_Node);
		if (release)
			AddTail(&cn->cn_Send_CmdList, &release->cc_Node);
		cn->cn_Send_GotCmd = true;
		cmd = release = NULL;
	}
	ReleaseSemaphore(&cn->cn_Sema);
	FreeVec(cmd);
	FreeVec(release);
}

static void pointer_event(struct ClientView *view, struct ClientNode *cn, int x, int y, UWORD code, unsigned int wheel)
{
	unsigned int bit = 0;
	switch (code & ~IECODE_UP_PREFIX) {
		case IECODE_LBUTTON: bit = 1; break;
		case IECODE_MBUTTON: bit = 2; break;
		case IECODE_RBUTTON: bit = 4; break;
	}
	ObtainSemaphore(&cn->cn_Sema);
	int width = MIN(cn->cn_GfxWidth - view->x,
		view->window->Width - view->window->BorderLeft - view->window->BorderRight);
	int height = MIN(cn->cn_GfxHeight - view->y,
		view->window->Height - view->window->BorderTop - view->window->BorderBottom);
	ReleaseSemaphore(&cn->cn_Sema);
	x -= view->window->BorderLeft;
	y -= view->window->BorderTop;
	if (width <= 0 || height <= 0 ||
	    ((!cn->cn_PointerButtons) && (x < 0 || y < 0 || x >= width || y >= height)))
		return;

	struct ClientCmd *cmd = RFBNewCommand(CCCmd_SendMouse);
	struct ClientCmd *release = wheel ? RFBNewCommand(CCCmd_SendMouse) : NULL;
	if (!cmd || (wheel && !release)) {
		FreeVec(cmd);
		FreeVec(release);
		return;
	}
	cn->cn_PointerButtons = code & IECODE_UP_PREFIX ?
		cn->cn_PointerButtons & ~bit : cn->cn_PointerButtons | bit;
	view->lastX = view->x + MIN(MAX(x, 0), width - 1);
	view->lastY = view->y + MIN(MAX(y, 0), height - 1);
	cmd->cc_Data.cc_MouseMove = (struct ClintCmd_MouseMove){
		view->lastX, view->lastY, cn->cn_PointerButtons | wheel
	};
	if (release)
		release->cc_Data.cc_MouseMove = (struct ClintCmd_MouseMove){
			view->lastX, view->lastY, cn->cn_PointerButtons
		};
	enqueue(cn, cmd, release);
}

static void release_input(struct ClientView *view, struct ClientNode *cn)
{
	for (int key = 0; key < 128; ++key)
		if (cn->cn_KeySymbols[key])
			RFBQueueKey(cn, key | IECODE_UP_PREFIX, 0);
	if (cn->cn_PointerButtons) {
		struct ClientCmd *cmd = RFBNewCommand(CCCmd_SendMouse);
		if (cmd) {
			cmd->cc_Data.cc_MouseMove = (struct ClintCmd_MouseMove){view->lastX, view->lastY, 0};
			cn->cn_PointerButtons = 0;
			enqueue(cn, cmd, NULL);
		}
	}
}

static bool pan(struct ClientView *view, int key, unsigned int qualifier)
{
	if ((qualifier & IEQUALIFIER_CONTROL) == 0 ||
	    (qualifier & (IEQUALIFIER_LALT | IEQUALIFIER_RALT)) == 0)
		return false;
	int step = key & IECODE_UP_PREFIX ? 0 : 48;
	switch (key & ~IECODE_UP_PREFIX) {
		case 0x4c: view->y -= step; return true;
		case 0x4d: view->y += step; return true;
		case 0x4e: view->x += step; return true;
		case 0x4f: view->x -= step; return true;
	}
	return false;
}

static void send_clipboard(struct Window *window, struct ClientNode *cn)
{
	uint32 length;
	char *text = RFBReadClipboard(&length);
	if (!text) {
		alert(window, "No supported clipboard text is available.");
		return;
	}
	struct ClientCmd *cmd = RFBAllocShared(sizeof(*cmd) + length, true);
	if (cmd) {
		cmd->cc_Type = CCCmd_SendClipboard;
		cmd->cc_Data.cc_ClipboardLength = length;
		memcpy(cmd->cc_Path, text, length);
		enqueue(cn, cmd, NULL);
	}
	free(text);
}

static void drain_commands(struct ClientNode *cn, bool *failed)
{
	struct CommandMessage *msg;
	while ((msg = (APTR)GetMsg(CmdMsgPort))) {
		if (msg->cm_Command == CMD_RFBRefresh) {
			ObtainSemaphore(&cn->cn_Sema);
			cn->cn_RefreshPending = false;
			ReleaseSemaphore(&cn->cn_Sema);
			FreeVec(msg);
		} else {
			if (msg->cm_Command == CMD_ClientFailed)
				*failed = true;
			myFree(msg);
		}
	}
}

static void view_session(struct ClientNode *cn)
{
	static struct NewMenu definition[] = {
		{NM_TITLE, "Session", NULL, 0, 0, NULL},
		{NM_ITEM, "Send Clipboard", "V", 0, 0, NULL},
		{NM_ITEM, "Disconnect", "Q", 0, 0, NULL},
		{NM_END}
	};
	struct Menu *menus = CreateMenus(definition, TAG_END);
	if (menus && !LayoutMenus(menus, visual, TAG_END)) {
		FreeMenus(menus);
		menus = NULL;
	}
	struct ClientView view = {0};
	view.window = OpenWindowTags(NULL, WA_Title, "rVNCc - Connecting", WA_PubScreen, screen,
		WA_Left, 8, WA_Top, screen->BarHeight + 3, WA_Width, MIN(720, screen->Width - 16),
		WA_Height, MIN(520, screen->Height - screen->BarHeight - 12),
		WA_MinWidth, 200, WA_MinHeight, 100, WA_MaxWidth, screen->Width, WA_MaxHeight, screen->Height,
		WA_Activate, TRUE, WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE,
		WA_SizeGadget, TRUE, WA_SizeBRight, TRUE, WA_ReportMouse, TRUE,
		WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_NEWSIZE | IDCMP_RAWKEY |
			IDCMP_MOUSEMOVE | IDCMP_MOUSEBUTTONS | IDCMP_INACTIVEWINDOW | IDCMP_MENUPICK, TAG_END);
	if (!view.window) {
		if (menus)
			FreeMenus(menus);
		alert(NULL, "Could not open the viewer window.");
		return;
	}
	if (menus)
		SetMenuStrip(view.window, menus);

	bool failed = myStart_Client(&config, cn);
	bool finished = false, established = false;
	struct MsgPort *port = view.window->UserPort;
	ULONG windows = 1UL << port->mp_SigBit;
	ULONG commands = 1UL << CmdMsgPort->mp_SigBit;
	while (!failed && !finished) {
		ULONG ready = Wait(windows | commands | SIGBREAKF_CTRL_C);
		if (ready & SIGBREAKF_CTRL_C)
			finished = true;
		if (ready & commands) {
			drain_commands(cn, &failed);
			ObtainSemaphore(&cn->cn_Sema);
			bool connected = cn->cn_Established;
			bool disconnected = cn->cn_Disconnected;
			ReleaseSemaphore(&cn->cn_Sema);
			if (connected && !established) {
				SetWindowTitles(view.window, version + 7, (APTR)-1);
				established = true;
			}
			if (disconnected)
				failed = true;
			display_frame(&view, cn);
		}
		struct IntuiMessage *msg;
		while (!failed && !finished && (msg = (APTR)GetMsg(port))) {
			ULONG event = msg->Class;
			UWORD code = msg->Code, qualifier = msg->Qualifier;
			int x = msg->MouseX, y = msg->MouseY;
			ReplyMsg((APTR)msg);
			switch (event) {
				case IDCMP_CLOSEWINDOW: finished = true; break;
				case IDCMP_REFRESHWINDOW:
					BeginRefresh(view.window);
					display_frame(&view, cn);
					EndRefresh(view.window, TRUE);
					break;
				case IDCMP_NEWSIZE: display_frame(&view, cn); break;
				case IDCMP_RAWKEY: {
					unsigned int key = code & ~IECODE_UP_PREFIX;
					if (key >= RAWKEY_WHEEL_UP && key <= RAWKEY_WHEEL_RIGHT) {
						if (!(code & IECODE_UP_PREFIX))
							pointer_event(&view, cn, x, y, 0, 8U << (key - RAWKEY_WHEEL_UP));
					} else if (pan(&view, code, qualifier))
						display_frame(&view, cn);
					else
						RFBQueueKey(cn, code, qualifier);
					break;
				}
				case IDCMP_MOUSEMOVE: pointer_event(&view, cn, x, y, 0, 0); break;
				case IDCMP_MOUSEBUTTONS: pointer_event(&view, cn, x, y, code, 0); break;
				case IDCMP_INACTIVEWINDOW: release_input(&view, cn); break;
				case IDCMP_MENUPICK:
					if (code != MENUNULL) {
						if (ITEMNUM(code) == 0)
							send_clipboard(view.window, cn);
						if (ITEMNUM(code) == 1)
							finished = true;
					}
					break;
			}
		}
	}
	myStop_Client(&config, cn);
	drain_commands(cn, &failed);
	if (failed)
		alert(view.window, cn->cn_NetReason[0] ? cn->cn_NetReason : "Could not start the VNC session.");
	if (menus) {
		ClearMenuStrip(view.window);
		FreeMenus(menus);
	}
	CloseWindow(view.window);
}

int main(int argc, char **argv)
{
	if (argc > 1 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
		puts(version + 7);
		puts("The AmigaOS 3 connection form takes an IPv4 address and optional port.");
		return 0;
	}
	if (!open_system()) {
		if (IntuitionBase)
			alert(NULL, "Could not initialize rVNCc. A true-color RTG Workbench and the standard AmigaOS libraries are required.");
		close_system();
		return 20;
	}
	InitSemaphore(&config.cfg_ServerSema);
	ProgramRunning = true;
	struct ClientNode *cn;
	while ((cn = connection_form())) {
		if (read_password(cn))
			view_session(cn);
		myDeleteNode(&config, cn);
	}
	ProgramRunning = false;
	close_system();
	return 0;
}
