
/*
** SPDX-License-Identifier: GPL-3.0-or-later
** Copyright (c) 2023-2024 Rene W. Olsen <renewolsen@gmail.com>
*/

// --

#include "rVNCc.h"

// -- Key Types

#define KT_Dead			0	// or just Undefinded for now
#define KT_Normal		1
#define KT_Qualifier	2
#define KT_NumPad		3
#define KT_Arrow		4
#define KT_FKey			5
#define KT_Control		6

// Comments is based on US Qwerty Layout
static const int AmigaKeyTypes[128] = 
{
	KT_Normal,			// 0x00 `
	KT_Normal,			// 0x01 1
	KT_Normal,			// 0x02 2
	KT_Normal,			// 0x03 3
	KT_Normal,			// 0x04 4
	KT_Normal,			// 0x05 5
	KT_Normal,			// 0x06 6
	KT_Normal,			// 0x07 7
	KT_Normal,			// 0x08 8
	KT_Normal,			// 0x09 9
	KT_Normal,			// 0x0A 0
	KT_Normal,			// 0x0B -
	KT_Normal,			// 0x0C =
	KT_Dead,			// 0x0D (Backslash)
	KT_Dead,			// 0x0E
	KT_NumPad,			// 0x0F 0 NumPad

	KT_Normal,			// 0x10 Q
	KT_Normal,			// 0x11 W
	KT_Normal,			// 0x12 E
	KT_Normal,			// 0x13 R
	KT_Normal,			// 0x14 T
	KT_Normal,			// 0x15 Y
	KT_Normal,			// 0x16 U
	KT_Normal,			// 0x17 I
	KT_Normal,			// 0x18 O
	KT_Normal,			// 0x19 P
	KT_Normal,			// 0x1A [
	KT_Normal,			// 0x1B ]
	KT_Dead,			// 0x1C
	KT_NumPad,			// 0x1D 1 NumPad
	KT_NumPad,			// 0x1E 2 NumPad
	KT_NumPad,			// 0x1F 3 NumPad

	KT_Normal,			// 0x20 A
	KT_Normal,			// 0x21 S
	KT_Normal,			// 0x22 D
	KT_Normal,			// 0x23 F
	KT_Normal,			// 0x24 G
	KT_Normal,			// 0x25 H
	KT_Normal,			// 0x26 J
	KT_Normal,			// 0x27 K
	KT_Normal,			// 0x28 L
	KT_Normal,			// 0x29 ;
	KT_Normal,			// 0x2A ´
	KT_Dead,			// 0x2B
	KT_Dead,			// 0x2C
	KT_NumPad,			// 0x2D 4 NumPad
	KT_NumPad,			// 0x2E 5 NumPad
	KT_NumPad,			// 0x2F 6 NumPad

	KT_Dead,			// 0x30
	KT_Normal,			// 0x31 Z
	KT_Normal,			// 0x32 X
	KT_Normal,			// 0x33 C
	KT_Normal,			// 0x34 V
	KT_Normal,			// 0x35 B
	KT_Normal,			// 0x36 N
	KT_Normal,			// 0x37 M
	KT_Normal,			// 0x38 ,
	KT_Normal,			// 0x39 .
	KT_Normal,			// 0x3A /
	KT_Dead,			// 0x3B
	KT_NumPad,			// 0x3C . NumPad
	KT_NumPad,			// 0x3D 7 NumPad
	KT_NumPad,			// 0x3E 8 NumPad
	KT_NumPad,			// 0x3F 9 NumPad

	KT_Control,			// 0x40 Space
	KT_Control,			// 0x41 Backspace
	KT_Control,			// 0x42 Tab
	KT_Control,			// 0x43 Enter
	KT_Control,			// 0x44 Return
	KT_Control,			// 0x45 Esc
	KT_Control,			// 0x46 Del
	KT_Dead,			// 0x47
	KT_Dead,			// 0x48
	KT_Dead,			// 0x49
	KT_NumPad,			// 0x4A * NumPad
	KT_Dead,			// 0x4B
	KT_Arrow,			// 0x4C Arrow Up
	KT_Arrow,			// 0x4D Arrow Down
	KT_Arrow,			// 0x4E Arrow Right
	KT_Arrow,			// 0x4F Arrow Left

	KT_FKey,			// 0x50 F1
	KT_FKey,			// 0x51 F2
	KT_FKey,			// 0x52 F3
	KT_FKey,			// 0x53 F4
	KT_FKey,			// 0x54 F5
	KT_FKey,			// 0x55 F6
	KT_FKey,			// 0x56 F7
	KT_FKey,			// 0x57 F8
	KT_FKey,			// 0x58 F9
	KT_FKey,			// 0x59 F10
	KT_NumPad,			// 0x5A [ NumPad
	KT_NumPad,			// 0x5B ] NumPad
	KT_NumPad,			// 0x5C / NumPad
	KT_NumPad,			// 0x5D * NumPad
	KT_NumPad,			// 0x5E + NumPad
	KT_Dead,			// 0x5F Help

	KT_Qualifier,		// 0x60 Shift Left
	KT_Qualifier,		// 0x61 Shift Right
	KT_Control,			// 0x62 Caps Lock
	KT_Qualifier,		// 0x63 CTRL
	KT_Qualifier,		// 0x64 Alt Left
	KT_Qualifier,		// 0x65 Alt Right
	KT_Qualifier,		// 0x66 Amiga Left
	KT_Qualifier,		// 0x67 Amiga Right
	KT_Dead,			// 0x68
	KT_Dead,			// 0x69
	KT_Dead,			// 0x6A
	KT_Dead,			// 0x6B
	KT_Dead,			// 0x6C
	KT_Dead,			// 0x6D
	KT_Dead,			// 0x6E
	KT_Dead,			// 0x6F

	KT_Dead,			// 0x70
	KT_Dead,			// 0x71
	KT_Dead,			// 0x72
	KT_Dead,			// 0x73
	KT_Dead,			// 0x74
	KT_Dead,			// 0x75
	KT_Dead,			// 0x76
	KT_Dead,			// 0x77
	KT_Dead,			// 0x78
	KT_Dead,			// 0x79
	KT_Dead,			// 0x7A
	KT_Dead,			// 0x7B
	KT_Dead,			// 0x7C
	KT_Dead,			// 0x7D
	KT_Dead,			// 0x7E
	KT_Dead,			// 0x7F
};

struct CtrlKey
{
	int		Amiga;
	int		XTerm;
};

// Amiga to XTerm convert Table
static const struct CtrlKey CtrlKeys[] =
{
{ 0x40,	0x0020 },	// Space
{ 0x41,	0xff08 },	// Backspace
{ 0x42,	0xff09 },	// Tab
{ 0x43,	0xff8d },	// Enter
{ 0x44,	0xff0d },	// Return
{ 0x45,	0xff1b },	// Esc
{ 0x46,	0xffff },	// Del
{ 0x4c,	0xff52 },	// Arrow Up
{ 0x4d,	0xff54 },	// Arrow Down
{ 0x4e,	0xff53 },	// Arrow Right
{ 0x4f,	0xff51 },	// Arrow Left
{ 0x50,	0xffbe },	// F1
{ 0x51,	0xffbf },	// F2
{ 0x52,	0xffc0 },	// F3
{ 0x53,	0xffc1 },	// F4
{ 0x54,	0xffc2 },	// F5
{ 0x55,	0xffc3 },	// F6
{ 0x56,	0xffc4 },	// F7
{ 0x57,	0xffc5 },	// F8
{ 0x58,	0xffc6 },	// F9
{ 0x59,	0xffc7 },	// F10
{ 0x60,	0xffe1 },	// Shift Left
{ 0x61,	0xffe2 },	// Shift Right
{ 0x62,	0xffe5 },	// Caps Lock
{ 0x63,	0xffe3 },	// Ctrl (Left)
{ 0x64,	0xffe9 },	// Alt   Left
{ 0x65,	0xffea },	// Alt   Right
{ 0x66,	0xffeb },	// Amiga Left
{ 0x67,	0xffec },	// Amiga Right
{ -1,	-1 },
};

// -- Send Key

void GUI_Handle_Key( struct Config *cfg, APTR CTObject, int keycode )
{
struct InputEvent ie;
struct ClientNode *cn;
struct ClientCmd *cc;
struct Window *win;
struct Gadget *gad;
struct Node *n;
char buf[8];
int keystat;
int keyid;
int stat;
int key;
int pos;

	// --

	if (( keycode < 0 ) || ( keycode > 255 ))
	{
		printf( "Illegal keycode %d\n", keycode );
		goto bailout;
	}

	keystat = ( keycode & IECODE_UP_PREFIX ) == 0;
	key = ( keycode & 0x7f );

	// -- Check if Window is Open

	win = cfg->cfg_WinData[WIN_Viewer].WindowAdr;

	if ( ! win )
	{
		goto bailout;
	}

	// -- Get Active Client

	n = NULL;

	GetAttrs( CTObject,
		CLICKTAB_CurrentNode, & n,
		TAG_END
	);

	if ( ! n )
	{
		printf( "hmm 1\n" );
		goto bailout;
	}

	cn = NULL;

	GetClickTabNodeAttrs( n,
		TNA_UserData, & cn,
		TAG_END
	);

	if ( ! cn )
	{
		printf( "hmm 2\n" );
		goto bailout;
	}

	if ( cn->cn_Config != cfg )
	{
		printf( "hmm 3\n" );
		goto bailout;
	}

	gad = (APTR) cn->cn_ClickTab_DspGad;

	if ( ! gad )
	{
		printf( "hmm 4\n" );
		goto bailout;
	}

	// Reuse the keysym from key-down even if the qualifiers changed.
	keyid = cn->cn_KeySymbols[key];

	if ( ! keyid )
	{
		if ( ! keystat )
		{
			goto bailout;
		}

		switch( AmigaKeyTypes[ key ] )
		{
			case KT_Normal:
			case KT_NumPad:
			{
				memset( & ie, 0, sizeof( ie ));

				ie.ie_Class		= IECLASS_RAWKEY;
				ie.ie_Code		= key;
				ie.ie_Qualifier = PeekQualifier() & ~( IEQUALIFIER_CONTROL | IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND );

				stat = MapRawKey( & ie, buf, 8, NULL );

				if ( stat <= 0 )
				{
					printf( "Error converting Rawkey (%d) Rawkey $%02x\n", stat, keycode );
					goto bailout;
				}

				if ( stat > 1 )
				{
					printf( "Hmm more than one char in buffer\n" );
				}

				keyid = (uint8) buf[0];
				break;
			}

			case KT_FKey:
			case KT_Arrow:
			case KT_Control:
			case KT_Qualifier:
			{
				pos = 0;

				while( CtrlKeys[pos].Amiga != -1 )
				{
					if ( CtrlKeys[pos].Amiga == key )
					{
						break;
					}
					else
					{
						pos++;
					}
				}

				if ( CtrlKeys[pos].Amiga == -1 )
				{
					printf( "Unknown keycode $%02x\n", keycode );
					goto bailout;
				}

				keyid = CtrlKeys[pos].XTerm;
				break;
			}

			default:
			{
				printf( "Unmapped key : Type %d : Keycode $%02x\n", AmigaKeyTypes[ key ], keycode );
				goto bailout;
			}
		}
	}

	cc = RFBNewCommand(CCCmd_SendKey);

	if ( cc )
	{
		cc->cc_Data.cc_Key.Down	= keystat;
		cc->cc_Data.cc_Key.Key	= keyid;

		ObtainSemaphore( & cn->cn_Sema );
		if (cn->cn_Send_Running) {
			cn->cn_KeySymbols[key] = keystat ? keyid : 0;
			AddTail(&cn->cn_Send_CmdList, &cc->cc_Node);
			cn->cn_Send_GotCmd = TRUE;
			cc = NULL;
		}
		ReleaseSemaphore( & cn->cn_Sema );
		FreeVec(cc);
	}

bailout:

	return;
}
