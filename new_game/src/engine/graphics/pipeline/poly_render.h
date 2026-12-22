#ifndef ENGINE_GRAPHICS_PIPELINE_POLY_RENDER_H
#define ENGINE_GRAPHICS_PIPELINE_POLY_RENDER_H

// All public declarations (POLY_init_render_states, POLY_reset_render_states,
// POLY_init_texture_flags, POLY_load_texture_flags) are in poly.h.
// This file exists for include-path consistency.
#include "engine/graphics/pipeline/poly.h"

// Reset RenderStates_OK and immediately rebuild per-page render states so
// live texture-filter changes (bilinear <-> nearest) take effect at once.
void POLY_reinit_render_states(void);

#endif // ENGINE_GRAPHICS_PIPELINE_POLY_RENDER_H
