#ifndef ASSETS_FORMATS_TGA_H
#define ASSETS_FORMATS_TGA_H

#include "assets/formats/file_clump.h"
#include "engine/core/types.h"

// RGBA pixel layout matching the TGA file format (stored as BGRA on disk).
// uc_orig: TGA_Pixel (fallen/DDLibrary/Headers/Tga.h)
typedef struct
{
    UBYTE blue;
    UBYTE green;
    UBYTE red;
    UBYTE alpha;

} TGA_Pixel;

// Metadata returned after loading a TGA: dimensions, validity flag, alpha presence.
// uc_orig: TGA_Info (fallen/DDLibrary/Headers/Tga.h)
typedef struct
{
    SLONG valid;
    SLONG width;
    SLONG height;
    SLONG contains_alpha;

} TGA_Info;

// Load a TGA from file or clump. If the image exceeds max_width/max_height it is rejected.
// When bCanShrink is UC_TRUE the image may be downscaled to fit. Returns TGA_Info with valid=0 on failure.
// uc_orig: TGA_load (fallen/DDLibrary/Headers/Tga.h)
TGA_Info TGA_load(
    const CBYTE* file,
    SLONG max_width,
    SLONG max_height,
    TGA_Pixel* data,
    ULONG id,
    BOOL bCanShrink = UC_TRUE);

// Save pixel data to a TGA file. Pass contains_alpha=UC_FALSE to write 24-bit without alpha.
// uc_orig: TGA_save (fallen/DDLibrary/Headers/Tga.h)
void TGA_save(
    const CBYTE* file,
    SLONG width,
    SLONG height,
    TGA_Pixel* data,
    SLONG contains_alpha);

// Open a texture clump archive for reading or writing.
// uc_orig: OpenTGAClump (fallen/DDLibrary/Headers/Tga.h)
void OpenTGAClump(const char* clumpfn, size_t maxid, bool readonly);

// Open a read-only multi-clump fallback index across all available clumps/*.txc
// archives when a level has no dedicated clumps/<leaf>.txc (e.g. cut/hidden
// levels or custom maps using vanilla textures). Prioritizes clumps matching
// `preferred_map_name` (exact .iam), then clumps matching `preferred_texture_set`
// (same world<N> tileset), then frontend.txc, then remaining clumps.
// Returns true if at least one entry was indexed.
bool OpenFallbackTGAClump(const char* preferred_map_name = nullptr, SLONG preferred_texture_set = -1);

// Read a raw entry by id from the active primary clump or fallback multi-clump
// index. Returns heap-allocated buffer (delete[] by caller) or NULL.
UBYTE* ReadTGAClumpEntry(ULONG id);

// Check whether a TGA entry exists (by filename when writing, by id when reading).
// uc_orig: DoesTGAExist (fallen/DDLibrary/Headers/Tga.h)
bool DoesTGAExist(const char* filename, ULONG id);

// Close and free the active texture clump.
// uc_orig: CloseTGAClump (fallen/DDLibrary/Headers/Tga.h)
void CloseTGAClump();

// Return the active texture clump pointer.
// uc_orig: GetTGAClump (fallen/DDLibrary/Headers/Tga.h)
FileClump* GetTGAClump();

// Configure whether a loose .tga on disk overrides the bundled clump for a page,
// decided separately for level content and engine assets by the page id:
//   id <  engine_first_page  -> for_levels        (world / characters / props)
//   id >= engine_first_page  -> for_engine_assets (fonts, effects, fog, …)
// The texture layer injects the policy (config flags + the page boundary) so this
// low-level loader stays free of config / page-numbering knowledge. Until set,
// the default is "everything overrides" (matches the pre-policy behaviour).
void TGA_set_override_policy(bool for_levels, bool for_engine_assets, ULONG engine_first_page, ULONG level_sky_page = 0xFFFFFFFFu);

#endif // ASSETS_FORMATS_TGA_H
