#ifndef UI_INPUT_GLYPHS_H
#define UI_INPUT_GLYPHS_H

#include "engine/core/types.h" // SLONG, UBYTE
#include "ui/input_glyphs/input_prompt_map.h" // GlyphDevice

// Input-prompt glyph atlases (Kenney Input Prompts, CC0).
//
// Embedded PNG atlases are decoded once at startup into their own GPU texture
// pages (TEXTURE_page_glyph_*). Atlases are named by glyph style rather than
// brand:
//   keyboard  — keyboard & mouse
//   generic   — Xbox-style face buttons (ABXY)
//   ps        — PlayStation-style face buttons
//   deck      — Steam Deck-style
// Individual glyphs are addressed by 0-based 64px grid cell (see input_prompt_map.h)
// and drawn in the caller's active UI scope (e.g. Settings -> Controls -> Key Bindings).

// Full opacity for single-glyph UI icons.
constexpr UBYTE INPUT_GLYPH_ALPHA_OPAQUE = 0xFFu;

// Decode the embedded glyph atlases and upload each to its texture page.
// Must be called once after the GL context and texture system are ready.
void input_glyphs_init(void);

// Returns the gamepad glyph set to display in UI prompts:
// GLYPH_DEV_PS if a DualSense controller is active or connected (unless an Xbox
// controller is currently active), otherwise GLYPH_DEV_XBOX.
GlyphDevice input_glyph_active_gamepad_device(void);

// Advance width (in virtual px) a square glyph occupies at the given line_height.
// Matches the advance returned by input_glyph_draw_cell / input_glyph_draw_by_id
// so callers can centre single icons or multi-icon chords before drawing.
float input_glyph_cell_advance(float line_height);

// Draw a glyph by raw atlas CELL (col, row) from the given device's atlas (all
// atlases are uniform 64px grids; cell is 0-based, row counted from the bottom).
// `alpha` sets opacity (0xFF = full opacity, 0 = invisible).
// Returns the advance width in virtual px.
float input_glyph_draw_cell(GlyphDevice dev, int col, int row,
    float x, float y, float line_height,
    UBYTE alpha = INPUT_GLYPH_ALPHA_OPAQUE);

// Look up a glyph by its NUL-terminated id in input_prompt_map (e.g. "xb_a",
// "ps_cross") and draw it at (x, y) within `line_height` virtual px.
// Returns the advance width in virtual px, or 0.0f if `id` is null or unknown.
float input_glyph_draw_by_id(const char* id,
    float x, float y, float line_height,
    UBYTE alpha = INPUT_GLYPH_ALPHA_OPAQUE);

#endif // UI_INPUT_GLYPHS_H
