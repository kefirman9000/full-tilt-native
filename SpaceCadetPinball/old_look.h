#pragma once
#include "gdrv.h"

// Options > Graphics > 1995 Look, for tables converted from Visual Pinball (vpx/): shows their true colour picture as
// the Full Tilt tables were drawn: 256 colours chosen for the table, mixed by dithering; at strength 2 also in larger
// pixels, 960 x 720, smoothed before the dithering (640 x 480 was too coarse for the user). The Full Tilt tables
// themselves are made that way and stay as they are.
namespace old_look
{
	bool On();
	// the picture in the old look, width pixels a row; source has `stride` pixels a row
	ColorRgba* Apply(const ColorRgba* source, int width, int height, int stride);
}
