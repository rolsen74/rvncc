/*
** SPDX-License-Identifier: GPL-3.0-or-later
** Copyright (c) 2023-2024 Rene W. Olsen <renewolsen@gmail.com>
*/

#include "rVNCc.h"

struct ClientNode *GUI_ActiveClient(APTR tabs)
{
	struct Node *node = NULL;
	struct ClientNode *cn = NULL;
	if (tabs) {
		GetAttrs(tabs, CLICKTAB_CurrentNode, &node, TAG_END);
		if (node)
			GetClickTabNodeAttrs(node, TNA_UserData, &cn, TAG_END);
	}
	return cn;
}

bool GUI_PointerPosition(struct ClientNode *cn, int mx, int my, bool clamp, int *x, int *y)
{
	int left = 0, top = 0, width = 0, height = 0, sx = 0, sy = 0;
	int fb_width = 0, fb_height = 0;
	if (!cn || !cn->cn_ClickTab_DspGad || !cn->cn_Send_Running)
		return false;

	GetAttrs(cn->cn_ClickTab_DspGad,
		DGTAGA_AreaXPos, &left, DGTAGA_AreaYPos, &top,
		DGTAGA_AreaWidth, &width, DGTAGA_AreaHeight, &height,
		DGTAGA_ScreenWidth, &fb_width, DGTAGA_ScreenHeight, &fb_height,
		DGTAGA_VisualXPos, &sx, DGTAGA_VisualYPos, &sy, TAG_END);
	if (width <= 0 || height <= 0 || fb_width <= 0 || fb_height <= 0)
		return false;

	if (fb_width < width) {
		left += (width - fb_width) / 2;
		width = fb_width;
		sx = 0;
	}
	if (fb_height < height) {
		top += (height - fb_height) / 2;
		height = fb_height;
		sy = 0;
	}

	mx -= left;
	my -= top;
	if (!clamp && (mx < 0 || my < 0 || mx >= width || my >= height))
		return false;

	*x = MIN(MAX(sx + MIN(MAX(mx, 0), width - 1), 0), fb_width - 1);
	*y = MIN(MAX(sy + MIN(MAX(my, 0), height - 1), 0), fb_height - 1);
	return true;
}

static struct ClientCmd *make_pointer(int x, int y, uint8 mask)
{
	struct ClientCmd *cmd = RFBNewCommand(CCCmd_SendMouse);
	if (cmd) {
		cmd->cc_Data.cc_MouseMove = (struct ClintCmd_MouseMove){x, y, mask};
	}
	return cmd;
}

static void enqueue_pointer(struct ClientNode *cn, struct ClientCmd *press, struct ClientCmd *release)
{
	ObtainSemaphore(&cn->cn_Sema);
	if (cn->cn_Send_Running) {
		AddTail(&cn->cn_Send_CmdList, &press->cc_Node);
		if (release)
			AddTail(&cn->cn_Send_CmdList, &release->cc_Node);
		cn->cn_Send_GotCmd = TRUE;
		press = NULL;
		release = NULL;
	}
	ReleaseSemaphore(&cn->cn_Sema);
	FreeVec(press);
	FreeVec(release);
}

void GUI_QueuePointer(struct ClientNode *cn, int mx, int my, int code)
{
	uint8 bit = 0;
	int x, y;
	if (!cn)
		return;
	switch (code & ~IECODE_UP_PREFIX) {
		case IECODE_LBUTTON: bit = 1; break;
		case IECODE_MBUTTON: bit = 2; break;
		case IECODE_RBUTTON: bit = 4; break;
	}
	bool clear = code & IECODE_UP_PREFIX;
	uint8 previous = cn->cn_PointerButtons;
	uint8 buttons = clear ? previous & ~bit : previous | bit;
	// Some Intuition button events reach both the active gadget and the window.
	if ((bit && buttons == previous) ||
	    !GUI_PointerPosition(cn, mx, my, previous != 0, &x, &y))
		return;

	struct ClientCmd *cmd = make_pointer(x, y, buttons);
	if (cmd) {
		cn->cn_PointerButtons = buttons;
		enqueue_pointer(cn, cmd, NULL);
	}
}

void GUI_QueueWheel(struct ClientNode *cn, int mx, int my, int dx, int dy)
{
	int x, y;
	if (!GUI_PointerPosition(cn, mx, my, false, &x, &y))
		return;

	const int delta[2] = {dy, dx};
	for (unsigned int axis = 0; axis < 2; ++axis) {
		int ticks = delta[axis];
		uint8 bit = (ticks < 0 ? 8 : 16) << (axis * 2);
		for (int i = 0; i < abs(ticks); ++i) {
			struct ClientCmd *press = make_pointer(x, y, cn->cn_PointerButtons | bit);
			struct ClientCmd *release = make_pointer(x, y, cn->cn_PointerButtons);
			if (!press || !release) {
				FreeVec(press);
				FreeVec(release);
				return;
			}
			enqueue_pointer(cn, press, release);
		}
	}
}
