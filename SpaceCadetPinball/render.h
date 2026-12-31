#pragma once
#include "gdrv.h"
#include "maths.h"
#include "zdrv.h"

enum class VisualTypes : char
{
	Background = 0,
	Sprite = 1,
	Ball = 2
};

struct render_sprite
{
	rectangle_type BmpRect{};
	gdrv_bitmap8* Bmp;
	zmap_header_type* ZMap;
	bool DeleteFlag;
	VisualTypes VisualType;
	uint16_t Depth;
	rectangle_type DirtyRectPrev{};
	int ZMapOffestY;
	int ZMapOffestX;
	rectangle_type DirtyRect{};
	std::vector<render_sprite*>* OccludedSprites;
	rectangle_type BoundingRect{};
	bool DirtyFlag{};
	// Smooth light changes: lights crossfade between their old and new look instead of snapping
	bool AllowFade{};
	uint32_t FadeMs = 70; // lights 70 ms; flippers about one frame (in-between positions at high frame rates)
	bool IsFlipper{};
	// Glow (Options > Graphics > Glow) blooms only these: lit lights and lamps. Flippers, ball and table art never glow.
	bool GlowSource{};
	bool FadePending{};
	uint32_t FadeStart{};
	rectangle_type FadeRect{};
	std::vector<ColorRgba> FadeFrom;

	render_sprite(VisualTypes visualType, gdrv_bitmap8* bmp, zmap_header_type* zMap,
	              int xPosition, int yPosition, rectangle_type* boundingRect);
	~render_sprite();
	void set(gdrv_bitmap8* bmp, zmap_header_type* zMap, int xPos, int yPos);
	void ball_set(gdrv_bitmap8* bmp, float depth, int xPos, int yPos);
};


class render
{
public:
	static gdrv_bitmap8 *vscreen, *background_bitmap;
	static zmap_header_type* background_zmap;
	static int zmap_offsetX, zmap_offsetY;
	static SDL_Rect DestinationRect;
	// Full Tilt 1-style side panel (Options > Graphics > Side Score Panel); zero size when off
	static SDL_Rect SidePanelRect;
	static SDL_Rect PanelBox(SDL_Rect box); // vscreen: where a converted table's message box is shown
	static SDL_Rect DisplayStripRect; // window: above the table, for the dot-matrix display (empty: not wanted)
	static SDL_Rect DisplayPlace; // vscreen: where a converted table's picture has the machine's display (empty: none)
	static constexpr float SidePanelShare = 0.34f;

	static void init(gdrv_bitmap8* bmp, int width, int height);
	static void uninit();
	static void recreate_screen_texture();
	// Paint a screen area back to the bare table: the background (or black), then every table sprite over it.
	// FT2 tables have no background picture (their art is all sprites), so this is how their score and message
	// boxes clear themselves without leaving black boxes on the table
	static void restore_area(int x, int y, int width, int height);
	// FT2 score and message boxes go to the side panel instead of the table while it is shown
	static bool BoxesInSidePanel();
	static void update();
	static void AddSprite(render_sprite& sprite);
	static void RemoveSprite(render_sprite& sprite);
	static void set_background_zmap(zmap_header_type* zMap, int offsetX, int offsetY);
	static void shift(int offsetX, int offsetY);
	static void build_occlude_list();
	static void SpriteViewer(bool* show);
	static void PresentVScreen();
	static const std::vector<render_sprite*>& Sprites() { return sprite_list; }
	static const std::vector<render_sprite*>& Balls() { return ball_list; }
	static zmap_header_type* ZScreen() { return zscreen; }
private:
	static std::vector<render_sprite*> sprite_list, ball_list;
	static int offset_x, offset_y;
	static rectangle_type vscreen_rect;
	static gdrv_bitmap8* ball_bitmap[64];
	static zmap_header_type* zscreen;

	static void repaint(const render_sprite& sprite);
	static void paint_balls();
	static void unpaint_balls();
};
