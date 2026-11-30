
/*
** SPDX-License-Identifier: GPL-3.0-or-later
** Copyright (c) 2023-2024 Rene W. Olsen <renewolsen@gmail.com>
*/

// --

#include "rVNCc.h"

// --

#define UPDATEF_Layout		1
#define UPDATEF_HScroll		2
#define UPDATEF_VScroll		4
#define UPDATEF_Render		8

struct Viewport
{
	int x, y, width, height;
	int source_x, source_y;
};

struct CursorBox
{
	int x, y, width, height;
	int source_x, source_y;
};

struct dgdata
{
	int					GadXPos;
	int					GadYPos;
	int					GadWidth;
	int					GadHeight;

	int					AreaXPos;
	int					AreaYPos;
	int					AreaWidth;
	int					AreaHeight;

	int					HScrollTop;
	int					HScrollXPos;
	int					HScrollYPos;
	int					HScrollWidth;
	int					HScrollHeight;
	int					HScrollActive;
	Object *			HScrollObject;
	int					HScrollChanged;
	int					HScrollStep;

	int					VScrollTop;
	int					VScrollXPos;
	int					VScrollYPos;
	int					VScrollWidth;
	int					VScrollHeight;
	int					VScrollActive;
	Object *			VScrollObject;
	int					VScrollChanged;
	int					VScrollStep;

	int					UpdateMask;

	struct Layer *		Layer;
    struct Layer_Info *	LayerInfo;

	struct Region *		Region;
	int					RegionStatus;

	struct ClientNode *	ClientNode;

	int					ScreenWidth;
	int					ScreenHeight;

	bool				CursorEnabled;
	uint32				CursorVersion;
	struct CursorBox	CursorBox;
};

// --

Class *	DisplayClass = NULL;

static const struct TagItem Map_Horiz_Scroll[] =
{
	{ SCROLLER_Top, DGTAGA_HScrollTop },
	{ TAG_END,		0 }
};

static const struct TagItem Map_Vert_Scroll[] =
{
	{ SCROLLER_Top, DGTAGA_VScrollTop },
	{ TAG_END,		0 }
};

// --

static uint32 VARARGS68K mySetAttrs( Object *obj, struct GadgetInfo *ginfo, ... )
{
struct opSet ops;
va_list tags;
uint32 retval;

	va_start( tags, ginfo );

	ops.MethodID		= OM_SET;
	ops.ops_AttrList	= va_getlinearva( tags, struct TagItem * );
	ops.ops_GInfo		= ginfo;

	retval = IDoMethodA( obj, (APTR) & ops );

	va_end( tags );

	return( retval );
}

// --

static void myLayoutUpdate( struct dgdata *data, struct GadgetInfo *GInfo, Object *obj )
{
struct Gadget *gad;
struct IBox box;

	gad = (APTR) obj;

	GadgetBox( gad, GInfo, GBD_GINFO, GBF_BOUNDS, & box );

// Space between Gadgets
#define SPACE	2
// Pixel Border of Area
#define BORDER	2

	// Total gadget size
	data->GadXPos		= box.Left;
	data->GadYPos		= box.Top;
	data->GadWidth		= box.Width;
	data->GadHeight		= box.Height;

	// Drawing area
	data->AreaXPos		= box.Left + BORDER * 1;
	data->AreaYPos		= box.Top  + BORDER * 1;
	data->AreaWidth		= box.Width  - data->VScrollWidth  - BORDER * 2 - SPACE;
	data->AreaHeight	= box.Height - data->HScrollHeight - BORDER * 2 - SPACE;

	// Horizontal Scroll
	data->HScrollXPos	= box.Left;
	data->HScrollYPos	= box.Top + box.Height - data->HScrollHeight;
	data->HScrollWidth	= box.Width - data->VScrollWidth - SPACE;
//	data->HScrollHeight	- Set in Dimentsion
	data->HScrollStep	= data->AreaWidth / 4;

	// Vertical Scroll
	data->VScrollXPos	= box.Left + box.Width - data->VScrollWidth;
	data->VScrollYPos	= box.Top;
//	data->VScrollWidth	- Set in Dimentsion
	data->VScrollHeight	= box.Height - data->HScrollHeight - SPACE;
	data->VScrollStep	= data->AreaHeight / 4;

#undef BORDER
#undef SPACE
}

// --

static void myVScrollUpdate( struct dgdata *data, struct GadgetInfo *GInfo )
{
struct gpLayout lmsg;
uint32 val;

	mySetAttrs( data->VScrollObject, GInfo,
		SCROLLER_ArrowDelta, data->VScrollStep,
		SCROLLER_Visible, data->AreaHeight,
		SCROLLER_Total,	data->ScreenHeight,
		SCROLLER_Top, data->VScrollTop,
		GA_Left,    data->VScrollXPos,
		GA_Top,     data->VScrollYPos,
		GA_Width,   data->VScrollWidth,
		GA_Height,  data->VScrollHeight,
		TAG_END
	);

	lmsg.MethodID	= GM_LAYOUT;
	lmsg.gpl_GInfo	= GInfo;
	lmsg.gpl_Initial= 0;

	IDoMethodA( data->VScrollObject, (APTR) & lmsg );

	GetAttrs( data->VScrollObject,
		SCROLLER_Top, & val,
		TAG_END
	);

	data->VScrollTop = val;
	data->VScrollChanged = TRUE;
}

// --

static void myHScrollUpdate( struct dgdata *data, struct GadgetInfo *GInfo )
{
struct gpLayout lmsg;
uint32 val;

	mySetAttrs( data->HScrollObject, GInfo,
		SCROLLER_ArrowDelta, data->HScrollStep,
		SCROLLER_Visible, data->AreaWidth,
		SCROLLER_Total, data->ScreenWidth,
		SCROLLER_Top, data->HScrollTop,
		GA_Left,    data->HScrollXPos,
		GA_Top,     data->HScrollYPos,
		GA_Width,   data->HScrollWidth,
		GA_Height,  data->HScrollHeight,
		TAG_END
	);

	lmsg.MethodID	= GM_LAYOUT;
	lmsg.gpl_GInfo	= GInfo;
	lmsg.gpl_Initial= 0;

	IDoMethodA( data->HScrollObject, (APTR) & lmsg );

	GetAttrs( data->HScrollObject,
		SCROLLER_Top, & val,
		TAG_END
	);

	data->HScrollTop = val;
	data->HScrollChanged = TRUE;
}

// --

static void myUpdate( struct dgdata *data, struct GadgetInfo *GInfo, Object *obj )
{
int mask;

	mask = data->UpdateMask;

	if (( ! mask )
	||	( ! GInfo )
	||	( ! obj ))
	{
		return;
	}

	data->UpdateMask = 0;

	if ( mask & UPDATEF_Layout )
	{
		myLayoutUpdate( data, GInfo, obj );
	}

	if ( mask & UPDATEF_VScroll )
	{
		myVScrollUpdate( data, GInfo );
	}

	if ( mask & UPDATEF_HScroll )
	{
		myHScrollUpdate( data, GInfo );
	}

	if ( mask & UPDATEF_Render )
	{
		DoRender( obj, GInfo, GREDRAW_UPDATE );
	}
}

// --

static void myDrawBorder( struct dgdata *data, struct RastPort *rp )
{
int x, y, w, h;

	x = data->AreaXPos   - 2;
	y = data->AreaYPos   - 2;
	w = data->AreaWidth  + 4;
	h = data->AreaHeight + 4;

	SetRPAttrs( rp,
		RPTAG_APenColor, 0xff000000,
		RPTAG_XPos, x,
		RPTAG_YPos, y,
		TAG_END
	);

	Draw( rp,
		x + w - 1,
		y
	);

	Draw( rp,
		x + w - 1,
		y + h - 1
	);

	Draw( rp,
		x,
		y + h - 1
	);

	Draw( rp,
		x,
		y
	);

	SetRPAttrs( rp,
		RPTAG_APenColor, 0xffffffff,
		RPTAG_XPos, x + 1,
		RPTAG_YPos, y + h - 2,
		TAG_END
	);

	Draw( rp,
		x + 1,
		y + 1
	);

	Draw( rp,
		x + w - 2,
		y + 1
	);

	SetRPAttrs( rp,
		RPTAG_APenColor, 0xff888888,
		TAG_END
	);

	Draw( rp,
		x + w - 2,
		y + h - 2
	);

	Draw( rp,
		x + 1,
		y + h - 2
	);
}

// --

static void myDrawDeadArea( struct dgdata *data, struct RastPort *rp )
{
	// -- Draw Dead Knob

	RectFillColor( rp,
		data->VScrollXPos + 2,
		data->HScrollYPos + 2,
		data->VScrollXPos + data->VScrollWidth  - 1 - 2,
		data->HScrollYPos + data->HScrollHeight - 1 - 2,
		0xffbbbbbb
	);

	SetRPAttrs( rp,
		RPTAG_APenColor, 0xff000000,
		RPTAG_XPos, data->VScrollXPos,
		RPTAG_YPos, data->HScrollYPos,
		TAG_END
	);

	Draw( rp,
		data->VScrollXPos + data->VScrollWidth - 1,
		data->HScrollYPos
	);

	Draw( rp,
		data->VScrollXPos + data->VScrollWidth  - 1,
		data->HScrollYPos + data->HScrollHeight - 1
	);

	Draw( rp,
		data->VScrollXPos,
		data->HScrollYPos + data->HScrollHeight - 1
	);

	Draw( rp,
		data->VScrollXPos,
		data->HScrollYPos
	);

	SetRPAttrs( rp,
		RPTAG_APenColor, 0xffffffff,
		RPTAG_XPos, data->VScrollXPos + 1,
		RPTAG_YPos, data->HScrollYPos + data->HScrollHeight - 2,
		TAG_END
	);

	Draw( rp,
		data->VScrollXPos + 1,
		data->HScrollYPos + 1
	);

	Draw( rp,
		data->VScrollXPos + data->VScrollWidth - 2,
		data->HScrollYPos + 1
	);

	SetRPAttrs( rp,
		RPTAG_APenColor, 0xff888888,
		TAG_END
	);

	Draw( rp,
		data->VScrollXPos + data->VScrollWidth - 2,
		data->HScrollYPos + data->HScrollHeight - 2
	);

	Draw( rp,
		data->VScrollXPos + 1,
		data->HScrollYPos + data->HScrollHeight - 2
	);

	// -- Clear Space between ScrollBars and Area

	// Horiz
	EraseRect( rp,
		data->GadXPos,
		data->AreaYPos + data->AreaHeight + 2,
		data->GadXPos  + data->GadWidth   - 1,
		data->HScrollYPos - 1
	);

	// Vert
	EraseRect( rp,
		data->AreaXPos + data->AreaWidth + 2,
		data->GadYPos,
		data->VScrollXPos - 1,
		data->GadYPos  + data->GadHeight - 1
	);
}

// --

// Call with the client semaphore held so the viewport and its pixels agree.
static struct Viewport framebuffer_view(struct dgdata *data, const struct ClientNode *cn)
{
	struct Viewport view = { .x = data->AreaXPos, .y = data->AreaYPos };
	if (cn && cn->cn_GfxMemory && data->AreaWidth > 0 && data->AreaHeight > 0) {
		int width = cn->cn_GfxWidth, height = cn->cn_GfxHeight;
		view.width = MIN(width, data->AreaWidth);
		view.height = MIN(height, data->AreaHeight);
		view.x += MAX((data->AreaWidth - width) / 2, 0);
		view.y += MAX((data->AreaHeight - height) / 2, 0);
		view.source_x = MIN(MAX(data->HScrollTop, 0), width - view.width);
		view.source_y = MIN(MAX(data->VScrollTop, 0), height - view.height);
	}
	return view;
}

static struct CursorBox cursor_box(struct dgdata *data, struct Window *win, struct Viewport view)
{
	struct ClientNode *cn = data->ClientNode;
	if (!data->CursorEnabled || !win || !(win->Flags & WFLG_WINDOWACTIVE) ||
	    !cn->cn_Send_Running || !cn->cn_CursorPixels)
		return (struct CursorBox){0};
	int mx = win->MouseX, my = win->MouseY;
	if (mx < view.x || my < view.y || mx >= view.x + view.width || my >= view.y + view.height)
		return (struct CursorBox){0};

	int left = mx - (int)cn->cn_CursorX, top = my - (int)cn->cn_CursorY;
	int x = MAX(left, view.x), y = MAX(top, view.y);
	int right = MIN(left + (int)cn->cn_CursorWidth, view.x + view.width);
	int bottom = MIN(top + (int)cn->cn_CursorHeight, view.y + view.height);
	return (struct CursorBox){x, y, right - x, bottom - y, x - left, y - top};
}

static void draw_cursor(struct RastPort *rp, const struct ClientNode *cn, struct Viewport view,
	struct CursorBox box)
{
	// Compose on a small tile. Cursor pixels never alter the remote framebuffer.
	enum { TILE = 32 };
	uint32_t tile[TILE * TILE];
	const uint32_t *fb = (const uint32_t *)cn->cn_GfxMemory;
	for (int top = 0; top < box.height; top += TILE) {
		int height = MIN(TILE, box.height - top);
		for (int left = 0; left < box.width; left += TILE) {
			int width = MIN(TILE, box.width - left);
			for (int row = 0; row < height; ++row) {
				int x = box.x + left, y = box.y + top + row;
				const uint32_t *pixels = fb + (size_t)(view.source_y + y - view.y) *
					cn->cn_GfxWidth + view.source_x + x - view.x;
				const uint32_t *cursor = cn->cn_CursorPixels +
					(size_t)(box.source_y + top + row) * cn->cn_CursorWidth + box.source_x + left;
				for (int col = 0; col < width; ++col)
					tile[row * TILE + col] = cursor[col] >> 24 ? cursor[col] : pixels[col];
			}
			WritePixelArray((uint8 *)tile, 0, 0, TILE * sizeof(*tile), PIXF_A8R8G8B8,
				rp, box.x + left, box.y + top, width, height);
		}
	}
}

static void myDrawGadget( struct dgdata *data, Object *obj, struct RastPort *rp, struct Window *win )
{
	struct ClientNode *cn = data->ClientNode;
	struct Gadget *gad = (APTR)obj;
	int area_width = data->AreaWidth, area_height = data->AreaHeight;
	if (area_width <= 0 || area_height <= 0)
		return;

	if (cn)
		ObtainSemaphore(&cn->cn_Sema);
	struct Viewport view = framebuffer_view(data, cn);
	if (view.width < area_width || view.height < area_height)
		RectFillColor(rp, data->AreaXPos, data->AreaYPos,
			      data->AreaXPos + area_width - 1, data->AreaYPos + area_height - 1, 0xffaaaaaa);
	if (view.width && view.height) {
		WritePixelArray(cn->cn_GfxMemory, view.source_x, view.source_y, cn->cn_GfxWidth * 4,
			PIXF_A8R8G8B8, rp, view.x, view.y, view.width, view.height);
		data->CursorBox = cursor_box(data, win, view);
		draw_cursor(rp, cn, view, data->CursorBox);
		data->CursorVersion = cn->cn_CursorVersion;
	} else {
		data->CursorBox = (struct CursorBox){0};
	}
	if (cn)
		ReleaseSemaphore(&cn->cn_Sema);

	// --

	if ( gad->Flags & GFLG_DISABLED )
	{
		static uint16 mydata[2] = { 0x2222, 0x8888 };

		SetABPenDrMd( rp, 1, 1, JAM1 );

		SetAfPt( rp, mydata, 1 );

		RectFill( rp,
			data->AreaXPos,
			data->AreaYPos,
			data->AreaXPos + data->AreaWidth  - 1,
			data->AreaYPos + data->AreaHeight - 1
		);

		SetAfPt( rp, NULL, 0 );
	}

	// --
}

// --

static uint32 myHandleMouse( struct dgdata *data, Object *obj UNUSED, struct gpInput *msg )
{
struct InputEvent *ie;
uint32 retval;
int mx;
int my;

	ie = msg->gpi_IEvent;
	mx = msg->gpi_Mouse.X + data->GadXPos;
	my = msg->gpi_Mouse.Y + data->GadYPos;

	if (ie->ie_Code != IECODE_NOBUTTON)
		GUI_QueuePointer(data->ClientNode, mx, my, ie->ie_Code);

	switch( ie->ie_Code )
	{
		case IECODE_NOBUTTON:
		{
DebugPrintF( "IECODE_NOBUTTON\n" );
		
			retval = GMR_MEACTIVE;
			break;
		}

		case IECODE_LBUTTON:
		{
			if (( data->AreaXPos <= mx )
			&&	( data->AreaXPos + data->AreaWidth > mx )
			&&	( data->AreaYPos <= my )
			&&	( data->AreaYPos + data->AreaHeight > my ))
			{
				// Click Inside Gadget

DebugPrintF( "Click Inside Gadget\n" );

				retval = GMR_MEACTIVE;
			}
			else
			{
				// Click Outside Gadget

DebugPrintF( "Click Outside Gadget\n" );

				retval = ( msg->MethodID != GM_GOACTIVE ) ? GMR_REUSE : GMR_NOREUSE;
			}
			break;
		}

		case IECODE_LBUTTON+IECODE_UP_PREFIX:
		{
			retval = GMR_NOREUSE;
			break;
		}

		case IECODE_RBUTTON:
		{
			retval = GMR_REUSE;
			break;
		}

		case IECODE_MBUTTON:
		{
			retval = GMR_REUSE;
			break;
		}

		default:
		{
DebugPrintF( "Mouse default\n" );
		
			retval = GMR_REUSE;
			break;
		}
	}

	return( retval );
}

// --

static uint32 myHandleInput( struct dgdata *data, Object *obj, struct gpInput *msg )
{
struct Gadget *gad;
uint32 retval;

	gad = (APTR) obj;

	if (( gad->Flags & GFLG_SELECTED ) == 0 )
	{
		return( GMR_NOREUSE );
	}

	/**/ if ( data->VScrollActive )
	{
		msg->gpi_Mouse.X -= ( data->VScrollXPos - data->GadXPos );

		retval = IDoMethodA( data->VScrollObject, (APTR)msg );
		retval &= ~GMR_VERIFY;

		msg->gpi_Mouse.X += ( data->VScrollXPos - data->GadXPos );
	}
	else if ( data->HScrollActive )
	{
		msg->gpi_Mouse.Y -= ( data->HScrollYPos - data->GadYPos );

		retval = IDoMethodA( data->HScrollObject, (APTR)msg );
		retval &= ~GMR_VERIFY;

		msg->gpi_Mouse.Y += ( data->HScrollYPos - data->GadYPos );
	}
	else
	{
		switch( msg->gpi_IEvent->ie_Class )
		{
			case IECLASS_RAWMOUSE:
		    {
				retval = myHandleMouse( data, obj, msg );
			    break;
			}

			#if 0
			case IECLASS_RAWMOUSE:
			case IECLASS_RAWKEY:
			case IECLASS_MOUSEWHEEL:
			case IECLASS_TIMER:
			#endif

			default:
			{
				retval = GMR_REUSE;
				break;
			}
		}

		myUpdate( data, msg->gpi_GInfo, obj );
	}

	return(	retval );
}

// --

static uint32 DSPGad_OM_New( Class *cl, Object *obj, struct opSet *msg )
{
struct ClientNode *cn;
struct TagItem *tags;
struct TagItem *tag;
struct dgdata *data;
struct Gadget *gad;

	// Set Default Values

	cn = NULL;

	// Check and Retrive Tags data

	tags = msg->ops_AttrList;

	while(( tag = NextTagItem( &tags )))
	{
		switch ( tag->ti_Tag )
		{
			case DGTAGA_ClientNode:
			{
				cn = (APTR) tag->ti_Data;
				break;
			}

			default:
			{
				break;
			}
		}
	}

	// Check for Needed/Missing Attributes

//	if ( cn == NULL )
//	{
//		return( 0 );
//	}

	// We passed let SuperMethod create our Object

	obj = (Object *) IDoSuperMethodA( cl, obj, (APTR) msg );

	if ( obj == NULL )
	{
		goto bailout;
	}

	// We got created lets Init our Data Area

	gad = (struct Gadget *)obj;

	data = INST_DATA( cl, obj );

	memset( data, 0, sizeof( struct dgdata ));

	data->ClientNode = cn;
	data->UpdateMask = -1;

	data->LayerInfo = NewLayerInfo();

	if ( data->LayerInfo == NULL )
	{
		goto bailout;
	}

	data->Region = NewRegion();

	if ( data->Region == NULL )
	{
		goto bailout;
	}

	data->HScrollObject = NewObject( ScrollerClass, NULL,
		GA_ID,					gad->GadgetID,
		SCROLLER_Arrows,		TRUE,
		SCROLLER_Orientation,	SORIENT_HORIZ,
		SCROLLER_Top,			0,
		SCROLLER_Visible,		1,
		SCROLLER_Total,			1,
		ICA_TARGET,				obj,
		ICA_MAP,				Map_Horiz_Scroll,
	TAG_END );

	if ( data->HScrollObject == NULL )
	{
		goto bailout;
	}

	data->VScrollObject = NewObject( ScrollerClass, NULL,
		GA_ID,					gad->GadgetID,
		SCROLLER_Arrows,		TRUE,
		SCROLLER_Orientation,	SORIENT_VERT,
		SCROLLER_Top,			0,
		SCROLLER_Visible,		1,
		SCROLLER_Total,			1,
		ICA_TARGET,				obj,
		ICA_MAP,				Map_Vert_Scroll,
	TAG_END );

	if ( data->VScrollObject == NULL )
	{
		goto bailout;
	}

	return(	(uint32) obj );

bailout:

	if ( obj )
	{
		ICoerceMethod( cl, obj, OM_DISPOSE );
	}

	return(	FALSE );
}

// --

static uint32 DSPGad_OM_Dispose( Class *cl, Object *obj, struct opSet *msg )
{
struct dgdata *data;
uint32 retval;

	data = INST_DATA( cl, obj );

	if ( data->LayerInfo )
	{
		DisposeLayerInfo( data->LayerInfo );
		data->LayerInfo = NULL;
	}

	if ( data->Region )
	{
		DisposeRegion( data->Region );
		data->Region = NULL;
	}

	if ( data->VScrollObject )
	{
		DisposeObject( data->VScrollObject );
		data->VScrollObject = NULL;
	}

	if ( data->HScrollObject )
	{
		DisposeObject( data->HScrollObject );
		data->HScrollObject = NULL;
	}

	retval = IDoSuperMethodA( cl, obj, (APTR) msg );

	return(	retval );
}

// --

static uint32 DSPGad_OM_Get( Class *cl, Object *obj, struct opGet *msg )
{
struct dgdata *data;
uint32 *store;
uint32 retval;

	data = INST_DATA( cl, obj );

	store = msg->opg_Storage;

	retval = TRUE;

	switch( msg->opg_AttrID )
	{
		case DGTAGA_ClientNode:
		{
			*store = (uint32) data->ClientNode;
			break;
		}

		// -- Visual .. x/y is the offsets

		case DGTAGA_VisualXPos:
		{
			*store = data->HScrollTop;
			break;
		}

		case DGTAGA_VisualYPos:
		{
			*store = data->VScrollTop;
			break;
		}

		// -- Screen .. is the total size

		case DGTAGA_ScreenWidth:
		{
			*store = data->ScreenWidth;
			break;
		}

		case DGTAGA_ScreenHeight:
		{
			*store = data->ScreenHeight;
			break;
		}

		// -- Gadget Area .. is what is shown (excluding scrollers + borders)

		case DGTAGA_AreaXPos:
		{
			*store = data->AreaXPos;
			break;
		}

		case DGTAGA_AreaYPos:
		{
			*store = data->AreaYPos;
			break;
		}

		case DGTAGA_AreaWidth:
		case DGTAGA_VisualWidth:
		{
			*store = data->AreaWidth;
			break;
		}

		case DGTAGA_AreaHeight:
		case DGTAGA_VisualHeight:
		{
			*store = data->AreaHeight;
			break;
		}

		default:
		{
			retval = IDoSuperMethodA( cl, obj, (Msg) msg );
			break;
		}
	}

	return( retval );
}

// --

static uint32 DSPGad_OM_Set( Class *cl, Object *obj, struct opSet *msg )
{
struct TagItem *tags;
struct TagItem *tag;
struct dgdata *data;
uint32 retval;
uint32 val;

	retval = IDoSuperMethodA( cl, obj, (Msg) msg );

	data = INST_DATA( cl, obj );

	tags = msg->ops_AttrList;

	while(( tag = NextTagItem( &tags )))
	{
		switch ( tag->ti_Tag )
		{
			case DGTAGA_ScreenWidth:
			{
				val = data->ScreenWidth;

				if ( val != tag->ti_Data )
				{
					data->ScreenWidth = tag->ti_Data;
					data->UpdateMask |= UPDATEF_HScroll | UPDATEF_Render;
				}
				break;
			}

			case DGTAGA_ScreenHeight:
			{
				val = data->ScreenHeight;

				if ( val != tag->ti_Data )
				{
					data->ScreenHeight = tag->ti_Data;
					data->UpdateMask |= UPDATEF_VScroll | UPDATEF_Render;
				}
				break;
			}

			case DGTAGA_HScrollTop:
			{
				val = data->HScrollTop;

				if ( val != tag->ti_Data )
				{
					data->HScrollTop = tag->ti_Data;
					data->UpdateMask |= UPDATEF_HScroll | UPDATEF_Render;
				}
				break;
			}

			case DGTAGA_VScrollTop:
			{
				val = data->VScrollTop;

				if ( val != tag->ti_Data )
				{
					data->VScrollTop = tag->ti_Data;
					data->UpdateMask |= UPDATEF_VScroll | UPDATEF_Render;
				}
				break;
			}

			default:
			{
				break;
			}
		}
	}

	myUpdate( data, msg->ops_GInfo, obj );

	return(	retval );
}

// --

static uint32 DSPGad_GM_Domain( Class *cl, Object *obj, struct gpDomain *msg )
{
struct gpDomain vmsg;
struct gpDomain hmsg;
struct dgdata *data;
int retval;

	retval = TRUE;

	data = INST_DATA( cl, obj );

	switch( msg->gpd_Which )
	{
		case GDOMAIN_MINIMUM:
		case GDOMAIN_NOMINAL:
		{
			// -- Make Scroll set its sizes first

			vmsg = *msg;
			IDoMethodA( data->VScrollObject, (APTR) & vmsg );

			hmsg = *msg;
			IDoMethodA( data->HScrollObject, (APTR) & hmsg );

			// -- Now calc size .. Scrollers plus space between gadgets

			if ( msg->gpd_Which == GDOMAIN_MINIMUM )
			{
				data->VScrollWidth	= vmsg.gpd_Domain.Width;
				data->HScrollHeight	= hmsg.gpd_Domain.Height;
			}

			msg->gpd_Domain.Width	= vmsg.gpd_Domain.Width  + hmsg.gpd_Domain.Width  + 15;
			msg->gpd_Domain.Height	= vmsg.gpd_Domain.Height + hmsg.gpd_Domain.Height + 15;
			break;
		}

		case GDOMAIN_MAXIMUM:
		{
			msg->gpd_Domain.Width   = 16384;
			msg->gpd_Domain.Height  = 16384;
			break;
		}

		default:
		{
			retval = FALSE;
			break;
		}
	}

	return(	retval );
}

// --

static uint32 DSPGad_GM_Layout( Class *cl, Object *obj, struct gpLayout *msg )
{
struct GadgetInfo *ginfo;
struct dgdata *data;

	ginfo = msg->gpl_GInfo;

	data = INST_DATA( cl, obj );

	data->UpdateMask |= UPDATEF_Layout | UPDATEF_VScroll | UPDATEF_HScroll | UPDATEF_Render;

	myUpdate( data, ginfo, obj );

	return(	TRUE );
}

// --

static uint32 DSPGad_GM_ClipRect( Class *cl, Object *obj, struct gpClipRect *msg )
{
struct dgdata *data;

	data = INST_DATA( cl, obj );

	ClearRegion( data->Region );
	data->RegionStatus = FALSE;

	if ( msg->gpc_ClipRect )
	{
		data->RegionStatus = TRUE;
		OrRectRegion( data->Region, msg->gpc_ClipRect );
	}

	return(	GMC_VISIBLE );
}

// --

static uint32 DSPGad_GM_Render( Class *cl, Object *obj, struct gpRender *msg )
{
struct gpRender rmsg;
struct RastPort *rp;
struct Region *oldRegion;
struct dgdata *data;

	// --

	rp = msg->gpr_RPort;

	data = INST_DATA( cl, obj );

	oldRegion = NULL;

	// --

	data->UpdateMask &= ~UPDATEF_Render;
	myUpdate( data, msg->gpr_GInfo, obj );

	// --

	if (( data->RegionStatus ) && ( rp->Layer ))
	{
		oldRegion = InstallClipRegion( rp->Layer, data->Region );
	}

	// --

	myDrawBorder( data, rp );
	myDrawGadget(data, obj, rp, msg->gpr_GInfo ? msg->gpr_GInfo->gi_Window : NULL);
	myDrawDeadArea( data, rp );

    // --

	if (( ! data->VScrollActive ) && ( data->VScrollChanged ))
	{
		rmsg = *msg;
		rmsg.gpr_Redraw = GREDRAW_REDRAW; // Full redraw
		IDoMethodA( data->VScrollObject, (APTR) & rmsg );
		data->VScrollChanged = 0;
	}

	if (( ! data->HScrollActive ) && ( data->HScrollChanged ))
	{
		rmsg = *msg;
		rmsg.gpr_Redraw = GREDRAW_REDRAW; // Full redraw
		IDoMethodA( data->HScrollObject, (APTR) & rmsg );
		data->HScrollChanged = 0;
	}

	// --

	if (( data->RegionStatus ) && ( rp->Layer ))
	{
		InstallClipRegion( rp->Layer, oldRegion );
	}

	// --

	return(	TRUE );
}

// --

static uint32 DSPGad_GM_GoActive( Class *cl, Object *obj, struct gpInput *msg )
{
struct dgdata *data;
struct Gadget *gad;
uint32 retval;
int mx;
int my;

	gad = (APTR) obj;

	if ( gad->Flags & GFLG_DISABLED )
	{
		return( GMR_NOREUSE );
	}

	gad->Flags |= GFLG_SELECTED;

	data = INST_DATA( cl, obj );

	mx = msg->gpi_Mouse.X + data->GadXPos;
	my = msg->gpi_Mouse.Y + data->GadYPos;

	if (( data->AreaXPos <= mx )
	&&	( data->AreaXPos + data->AreaWidth > mx )
	&&	( data->AreaYPos <= my )
	&&	( data->AreaYPos + data->AreaHeight > my ))
	{
		if ( msg->gpi_IEvent )
		{
			retval = myHandleInput( data, obj, msg );
		}
		else
		{
			retval = GMR_MEACTIVE;
		}
	}
	else
	if (( data->VScrollXPos <= mx )
	&&	( data->VScrollXPos + data->VScrollWidth > mx )
	&&	( data->VScrollYPos <= my )
	&&	( data->VScrollYPos + data->VScrollHeight > my ))
	{
		data->VScrollActive = TRUE;

		msg->gpi_Mouse.X -= ( data->VScrollXPos - data->GadXPos );

		retval = IDoMethodA( data->VScrollObject, (APTR) msg );
		retval &= ~GMR_VERIFY;

		msg->gpi_Mouse.X += ( data->VScrollXPos - data->GadXPos );
	}
	else
	if (( data->HScrollXPos <= mx )
	&&	( data->HScrollXPos + data->HScrollWidth > mx )
	&&	( data->HScrollYPos <= my )
	&&	( data->HScrollYPos + data->HScrollHeight > my ))
	{
		data->HScrollActive = TRUE;

		msg->gpi_Mouse.Y -= ( data->HScrollYPos - data->GadYPos );

		retval = IDoMethodA( data->HScrollObject, (APTR) msg );
		retval &= ~GMR_VERIFY;

		msg->gpi_Mouse.Y += ( data->HScrollYPos - data->GadYPos );
	}
	else
	{
		// Dead area
		retval = GMR_NOREUSE;
	}

	return(	retval );
}

// --

static uint32 DSPGad_GM_HandleInput( Class *cl, Object *obj, struct gpInput *msg )
{
struct dgdata *data;
struct Gadget *gad;
uint32 retval;

	gad = (APTR) obj;

	if (( gad->Flags & GFLG_SELECTED ) == 0 )
	{
		return( GMR_NOREUSE );
	}

	data = INST_DATA( cl, obj );

	/**/ if ( data->VScrollActive )
	{
		msg->gpi_Mouse.X -= ( data->VScrollXPos - data->GadXPos );

		retval = IDoMethodA( data->VScrollObject, (APTR) msg );
		retval &= ~GMR_VERIFY;

		msg->gpi_Mouse.X += ( data->VScrollXPos - data->GadXPos );
	}
	else if ( data->HScrollActive )
	{
		msg->gpi_Mouse.Y -= ( data->HScrollYPos - data->GadYPos );

		retval = IDoMethodA( data->HScrollObject, (APTR) msg );
		retval &= ~GMR_VERIFY;

		msg->gpi_Mouse.Y += ( data->HScrollYPos - data->GadYPos );
	}
	else
	{
		retval = myHandleInput( data, obj, msg );
	}

	return(	retval );
}

// --

static uint32 DSPGad_GM_GoInactive( Class *cl, Object *obj, struct gpGoInactive *msg )
{
struct dgdata *data;
struct Gadget *gad;
uint32 retval;

	data = INST_DATA( cl, obj );

	gad = (APTR) obj;

	gad->Flags &= ~GFLG_SELECTED;

	/**/ if ( data->VScrollActive )
	{
		data->VScrollActive = FALSE;

		retval = IDoMethodA( data->VScrollObject, (APTR) msg );
	}
	else if ( data->HScrollActive )
	{
		data->HScrollActive = FALSE;

		retval = IDoMethodA( data->HScrollObject, (APTR) msg );
	}
	else
	{
		retval = IDoSuperMethodA( cl, obj, (APTR) msg );
	}

	return(	retval );
}

// --

static uint32 DSPGad_Refresh( Class *cl, Object *obj, struct DGTAGP_Refresh *msg )
{
struct dgdata *data;

	data = INST_DATA( cl, obj );

	#if 0
DebugPrintF( "Scr: %5dx%5d %5dx%5d, Msg: %5dx%5d %5dx%5d\n", 
	data->HScrollTop,
	data->VScrollTop,
	data->ScreenWidth,
	data->ScreenHeight,
	msg->X,
	msg->Y,
	msg->W,
	msg->H 
);
	#endif

	data->UpdateMask |= UPDATEF_Render;

	myUpdate( data, msg->GInfo, obj );

	return( TRUE );
}

// --

static uint32 DSPGad_Cursor(Class *cl, Object *obj, const struct DGTAGP_Cursor *msg)
{
	struct dgdata *data = INST_DATA(cl, obj);
	struct ClientNode *cn = data->ClientNode;
	data->CursorEnabled = msg->Enabled != 0;
	if (!cn || !msg->GInfo)
		return FALSE;

	struct RastPort *rp = ObtainGIRPort(msg->GInfo);
	if (!rp)
		return FALSE;

	ObtainSemaphore(&cn->cn_Sema);
	struct Viewport view = framebuffer_view(data, cn);
	struct CursorBox old = data->CursorBox;
	struct CursorBox next = cursor_box(data, msg->GInfo->gi_Window, view);
	bool changed = old.x != next.x || old.y != next.y ||
		old.width != next.width || old.height != next.height ||
		old.source_x != next.source_x || old.source_y != next.source_y ||
		data->CursorVersion != cn->cn_CursorVersion;
	if (changed) {
		bool clip = data->RegionStatus && rp->Layer;
		struct Region *previous = clip ? InstallClipRegion(rp->Layer, data->Region) : NULL;
		int x = MAX(old.x, view.x), y = MAX(old.y, view.y);
		int right = MIN(old.x + old.width, view.x + view.width);
		int bottom = MIN(old.y + old.height, view.y + view.height);
		if (cn->cn_GfxMemory && right > x && bottom > y)
			WritePixelArray(cn->cn_GfxMemory, view.source_x + x - view.x, view.source_y + y - view.y,
				cn->cn_GfxWidth * 4, PIXF_A8R8G8B8, rp, x, y, right - x, bottom - y);
		draw_cursor(rp, cn, view, next);
		data->CursorBox = next;
		data->CursorVersion = cn->cn_CursorVersion;
		if (clip)
			InstallClipRegion(rp->Layer, previous);
	}
	ReleaseSemaphore(&cn->cn_Sema);
	ReleaseGIRPort(rp);
	return TRUE;
}

// --

static uint32 DSPGad_Dispatcher( Class *cl, Object *obj, Msg msg )
{
uint32 retval;

//DebugPrintF( "MethodID: %08x Start\n", msg->MethodID );

	switch( msg->MethodID )
	{
		/* BOOPSI methods */
		case OM_NEW:			retval = DSPGad_OM_New(			cl, obj, (APTR) msg );	break;
		case OM_DISPOSE:		retval = DSPGad_OM_Dispose(		cl, obj, (APTR) msg );	break;
		case OM_GET:			retval = DSPGad_OM_Get(			cl, obj, (APTR) msg );	break;
		case OM_SET:			retval = DSPGad_OM_Set(			cl, obj, (APTR) msg );	break;
		case OM_UPDATE:			retval = DSPGad_OM_Set(			cl, obj, (APTR) msg );	break;

		/* Only used for Gadgets */
		case GM_DOMAIN:			retval = DSPGad_GM_Domain(		cl, obj, (APTR) msg );	break;
		case GM_LAYOUT:			retval = DSPGad_GM_Layout(		cl, obj, (APTR) msg );	break;
		case GM_CLIPRECT:		retval = DSPGad_GM_ClipRect(	cl, obj, (APTR) msg );	break;
		case GM_RENDER:			retval = DSPGad_GM_Render(		cl, obj, (APTR) msg );	break;
		case GM_GOACTIVE:		retval = DSPGad_GM_GoActive(	cl, obj, (APTR) msg );	break;
		case GM_HANDLEINPUT:	retval = DSPGad_GM_HandleInput(	cl, obj, (APTR) msg );	break;
		case GM_GOINACTIVE:		retval = DSPGad_GM_GoInactive(	cl, obj, (APTR) msg );	break;

		/* Custom Display Methods */
		case DGTAGM_Cursor:	retval = DSPGad_Cursor(cl, obj, (APTR)msg); break;
		case DGTAGM_Refresh:	retval = DSPGad_Refresh(		cl, obj, (APTR) msg );	break;

		/* Unknown method -> delegate to SuperClass */
		default:				retval = IDoSuperMethodA( cl, obj, (APTR) msg ); break;
	}

//DebugPrintF( "MethodID: %08x Done\n", msg->MethodID );

	return( retval );
}

// --

int DisplayGadget_Create( struct Config *cfg  )
{
int err;

	err = TRUE;

	DisplayClass = MakeClass(
		NULL,
		"gadgetclass",
		NULL,
		sizeof( struct dgdata ),
		0
	);

	if ( DisplayClass == NULL )
	{
		printf( "Error creating gadget class\n" );
		goto bailout;
	}

	DisplayClass->cl_Dispatcher.h_Entry = (APTR) DSPGad_Dispatcher;
	DisplayClass->cl_UserData = (uint32) cfg;

//	AddClass( libBase->lib_Base.cl_Class );

	err = FALSE;

bailout:

	return(	err );
}

// --

int DisplayGadget_Delete( struct Config *cfg UNUSED )
{
int retval;

	retval = FALSE;

	if ( DisplayClass )
	{
		if ( FreeClass( DisplayClass ) == FALSE )
		{
			goto bailout;
		}

		DisplayClass = NULL;
	}

	retval = TRUE;

bailout:

	return(	retval );
}

// --
