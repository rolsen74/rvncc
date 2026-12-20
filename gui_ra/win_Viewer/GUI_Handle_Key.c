
/*
** SPDX-License-Identifier: GPL-3.0-or-later
** Copyright (c) 2023-2024 Rene W. Olsen <renewolsen@gmail.com>
*/

// --

#include "rVNCc.h"

void GUI_Handle_Key(struct Config *cfg, APTR tabs, int keycode)
{
	struct ClientNode *cn = GUI_ActiveClient(tabs);

	if (cfg->cfg_WinData[WIN_Viewer].WindowAdr && cn && cn->cn_Config == cfg &&
	    cn->cn_ClickTab_DspGad)
		RFBQueueKey(cn, keycode, PeekQualifier());
}
