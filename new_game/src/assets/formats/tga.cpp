#include "assets/formats/tga.h"
#include "assets/formats/tga_globals.h"
#include "engine/io/file.h"
#include "engine/io/user_data.h" // TGA_save writes to the user data folder, USERDATA_root
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Multi-clump read-only fallback index (used when a level has no dedicated
// clumps/<leaf>.txc, e.g. cut/hidden .ucm levels and custom maps).
// ---------------------------------------------------------------------------

constexpr ULONG FALLBACK_CLUMP_MAX_ID_CAP = 65536u;
// Offset of MapName[_MAX_PATH] in a .ucm file: version(4) + flags(4) + Brief(260) + Light(260).
constexpr long UCM_MAPNAME_OFFSET = 4 + 4 + 260 + 260;
// Trailing psx_textures_xy payload in save_type >= 25 .iam files (level_loader.cpp:374).
constexpr long IAM_PSX_TEXTURES_BYTES = 2 * 200 * 5;

struct ClumpCatalogFile {
    std::string path;
    std::string stem_lower;
    std::string map_name_lower;
    SLONG texture_set = -1;
    ULONG max_id = 0;
    std::vector<uint32_t> offsets;
    std::vector<uint32_t> lengths;
};

struct FallbackClumpEntry {
    int catalog_idx = -1;
    uint32_t offset = 0;
    uint32_t length = 0;
};

static bool s_catalog_built = false;
static std::vector<ClumpCatalogFile> s_catalog;
static bool s_fallback_active = false;
static std::vector<FallbackClumpEntry> s_fallback_entries;
static int s_fallback_open_idx = -1;
static FILE* s_fallback_open_fd = nullptr;

static void close_fallback_fd()
{
    if (s_fallback_open_fd) {
        fclose(s_fallback_open_fd);
        s_fallback_open_fd = nullptr;
    }
    s_fallback_open_idx = -1;
}

static std::string to_lower_norm_path(const char* raw)
{
    if (!raw || !raw[0])
        return {};
    std::string s(raw);
    for (char& c : s) {
        if (c == '\\')
            c = '/';
        else if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
    }
    while (s.size() >= 2 && s[0] == '.' && s[1] == '/')
        s.erase(0, 2);
    return s;
}

// Open a retail game file directly via USERDATA_root() or cwd, deliberately
// bypassing MF_Fopen / EXTRA_MISSIONS_resolve_asset so an active custom pack
// cannot pollute the session-cached retail clump catalog.
static FILE* open_retail_file(const std::string& rel_path)
{
    if (rel_path.empty())
        return nullptr;
    const char* user_root = USERDATA_root();
    if (user_root && user_root[0]) {
        const std::string u = std::string(user_root) + rel_path;
        FILE* f = fopen_ci(u.c_str(), "rb");
        if (f)
            return f;
    }
    return fopen_ci(rel_path.c_str(), "rb");
}

static std::string probe_ucm_map_name_lower(const std::string& stem_lower)
{
    if (stem_lower.empty() || stem_lower == "frontend")
        return {};
    const std::string ucm_path = std::string("levels/") + stem_lower + ".ucm";
    FILE* f = open_retail_file(ucm_path);
    if (!f)
        return {};
    char map_buf[260] = {};
    bool ok = (fseek(f, UCM_MAPNAME_OFFSET, SEEK_SET) == 0)
        && (fread(map_buf, 1, sizeof(map_buf), f) == sizeof(map_buf));
    fclose(f);
    if (!ok)
        return {};
    map_buf[sizeof(map_buf) - 1] = '\0';
    return to_lower_norm_path(map_buf);
}

// Probe the world texture_set (0..21) from a retail .iam map file using the
// exact tail layout from load_game_map() (level_loader.cpp:343-376):
//   save_type < 20 : implicit texture_set = 1
//   20 <= save_type <= 24 : 4-byte SLONG texture_set at file_size - 4
//   save_type >= 25 : 4-byte SLONG texture_set at file_size - 4 - 2000
//                     (followed only by psx_textures_xy[2*200*5]).
// Returns -1 if unreadable, truncated, or out of [0, 21].
static SLONG probe_iam_texture_set(const std::string& map_name_lower)
{
    if (map_name_lower.empty()
        || map_name_lower[0] == '/'
        || map_name_lower.find(':') != std::string::npos
        || map_name_lower.find("..") != std::string::npos) {
        return -1;
    }

    FILE* f = open_retail_file(map_name_lower);
    if (!f && map_name_lower.compare(0, 5, "data/") != 0)
        f = open_retail_file(std::string("data/") + map_name_lower);
    if (!f)
        return -1;

    SLONG result = -1;
    if (fseek(f, 0, SEEK_END) == 0) {
        const long fsize = ftell(f);
        SLONG save_type = 0;
        if (fsize >= (long)sizeof(SLONG)
            && fseek(f, 0, SEEK_SET) == 0
            && fread(&save_type, sizeof(SLONG), 1, f) == 1) {
            if (save_type < 20) {
                result = 1;
            } else {
                const long tail_bytes = (save_type >= 25)
                    ? ((long)sizeof(SLONG) + IAM_PSX_TEXTURES_BYTES)
                    : (long)sizeof(SLONG);
                if (fsize >= (long)sizeof(SLONG) + tail_bytes
                    && fseek(f, fsize - tail_bytes, SEEK_SET) == 0) {
                    SLONG ts = -1;
                    if (fread(&ts, sizeof(SLONG), 1, f) == 1 && ts >= 0 && ts <= 21)
                        result = ts;
                }
            }
        }
    }
    fclose(f);
    return result;
}

static void scan_clumps_dir(const std::filesystem::path& dir, std::vector<std::string>& seen_stems)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::is_directory(dir, ec))
        return;

    std::vector<fs::path> files;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ec2;
        if (!it->is_regular_file(ec2))
            continue;
        const std::u8string u8 = it->path().filename().u8string();
        std::string fname((const char*)u8.data(), u8.size());
        if (fname.size() <= 4)
            continue;
        std::string lower = to_lower_norm_path(fname.c_str());
        if (lower.compare(lower.size() - 4, 4, ".txc") != 0)
            continue;
        files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());

    for (const fs::path& fp : files) {
        const std::u8string fn_u8 = fp.filename().u8string();
        std::string fn((const char*)fn_u8.data(), fn_u8.size());
        std::string stem = to_lower_norm_path(fn.substr(0, fn.size() - 4).c_str());
        if (std::find(seen_stems.begin(), seen_stems.end(), stem) != seen_stems.end())
            continue;

        const std::u8string full_u8 = fp.generic_u8string();
        std::string full_path((const char*)full_u8.data(), full_u8.size());

        FILE* f = fopen_ci(full_path.c_str(), "rb");
        if (!f)
            continue;
        if (fseek(f, 0, SEEK_END) != 0) {
            fclose(f);
            continue;
        }
        const long fsize = ftell(f);
        if (fsize < (long)sizeof(ULONG) || fseek(f, 0, SEEK_SET) != 0) {
            fclose(f);
            continue;
        }

        ULONG max_id = 0;
        if (fread(&max_id, sizeof(ULONG), 1, f) != 1 || max_id == 0 || max_id > FALLBACK_CLUMP_MAX_ID_CAP) {
            fclose(f);
            continue;
        }

        const uint64_t header_bytes = sizeof(ULONG) + 2ull * (uint64_t)max_id * sizeof(uint32_t);
        if ((uint64_t)fsize < header_bytes) {
            fclose(f);
            continue;
        }

        ClumpCatalogFile entry;
        entry.path = std::move(full_path);
        entry.stem_lower = stem;
        entry.max_id = max_id;
        entry.offsets.resize(max_id);
        entry.lengths.resize(max_id);

        const bool read_ok = (fread(entry.offsets.data(), sizeof(uint32_t), max_id, f) == max_id)
            && (fread(entry.lengths.data(), sizeof(uint32_t), max_id, f) == max_id);
        fclose(f);
        if (!read_ok)
            continue;

        // Sanitize out-of-bounds offset/length pairs.
        for (ULONG i = 0; i < max_id; i++) {
            const uint64_t off = entry.offsets[i];
            const uint64_t len = entry.lengths[i];
            if (off == 0 || len == 0 || off + len > (uint64_t)fsize) {
                entry.offsets[i] = 0;
                entry.lengths[i] = 0;
            }
        }

        entry.map_name_lower = probe_ucm_map_name_lower(stem);
        entry.texture_set = probe_iam_texture_set(entry.map_name_lower);
        seen_stems.push_back(stem);
        s_catalog.push_back(std::move(entry));
    }
}

static void ensure_clump_catalog()
{
    if (s_catalog_built)
        return;
    s_catalog_built = true;

    std::vector<std::string> seen;
    const char* user_root = USERDATA_root();
    if (user_root && user_root[0]) {
        const std::string u = std::string(user_root) + "clumps";
        scan_clumps_dir(std::filesystem::path(std::u8string((const char8_t*)u.data(), u.size())), seen);
    }
    scan_clumps_dir(std::filesystem::path("clumps"), seen);
}

static void merge_catalog_file(int catalog_idx)
{
    const ClumpCatalogFile& cf = s_catalog[(size_t)catalog_idx];
    if (s_fallback_entries.size() < cf.max_id)
        s_fallback_entries.resize(cf.max_id);
    for (ULONG i = 0; i < cf.max_id; i++) {
        if (s_fallback_entries[i].length == 0 && cf.offsets[i] != 0 && cf.lengths[i] != 0) {
            s_fallback_entries[i].catalog_idx = catalog_idx;
            s_fallback_entries[i].offset = cf.offsets[i];
            s_fallback_entries[i].length = cf.lengths[i];
        }
    }
}

} // namespace

// Forward declarations.
// uc_orig: TGA_load_from_file (fallen/DDLibrary/Source/Tga.cpp)
TGA_Info TGA_load_from_file(const CBYTE* file, SLONG max_width, SLONG max_height, TGA_Pixel* data, BOOL bCanShrink = UC_TRUE);

// uc_orig: TGA_make_conversion_tables (fallen/DDLibrary/Source/Tga.cpp)
static void TGA_make_conversion_tables(void);

// uc_orig: TGA_write_compressed (fallen/DDLibrary/Source/Tga.cpp)
static void TGA_write_compressed(const TGA_Info& ti, TGA_Pixel* data, ULONG id);

// uc_orig: TGA_read_compressed (fallen/DDLibrary/Source/Tga.cpp)
static TGA_Info TGA_read_compressed(TGA_Pixel* data, ULONG id, SLONG max_width, SLONG max_height);

// Open a texture clump archive. Initialises colour conversion tables on first call.
// uc_orig: OpenTGAClump (fallen/DDLibrary/Source/Tga.cpp)
void OpenTGAClump(const char* clumpfn, size_t maxid, bool readonly)
{
    if (!init_convert) {
        TGA_make_conversion_tables();
        init_convert = true;
    }

    s_fallback_active = false;
    close_fallback_fd();

    delete tclump;
    tclump = NULL;

    writing = !readonly;

    tclump = new FileClump(clumpfn, maxid, readonly);
}

bool OpenFallbackTGAClump(const char* preferred_map_name, SLONG preferred_texture_set)
{
    if (!init_convert) {
        TGA_make_conversion_tables();
        init_convert = true;
    }

    delete tclump;
    tclump = NULL;
    writing = false;
    close_fallback_fd();
    s_fallback_entries.clear();
    s_fallback_active = false;

    ensure_clump_catalog();
    if (s_catalog.empty())
        return false;

    const std::string want_map = to_lower_norm_path(preferred_map_name);

    // Pass 1: clumps whose level shares the exact same .iam map.
    if (!want_map.empty()) {
        for (size_t i = 0; i < s_catalog.size(); i++) {
            if (!s_catalog[i].map_name_lower.empty() && s_catalog[i].map_name_lower == want_map)
                merge_catalog_file((int)i);
        }
    }

    // Pass 1.5: clumps sharing the same world<N> texture_set (so building facades,
    // ground tiles, interiors, and sky match even on unshared .iam maps).
    if (preferred_texture_set >= 0) {
        for (size_t i = 0; i < s_catalog.size(); i++) {
            if (s_catalog[i].texture_set == preferred_texture_set)
                merge_catalog_file((int)i);
        }
    }

    // Pass 2: frontend.txc (shared UI, fonts, and engine assets).
    for (size_t i = 0; i < s_catalog.size(); i++) {
        if (s_catalog[i].stem_lower == "frontend")
            merge_catalog_file((int)i);
    }

    // Pass 3: remaining retail clumps in alphabetical order to cover every page ID.
    for (size_t i = 0; i < s_catalog.size(); i++) {
        merge_catalog_file((int)i);
    }

    for (const FallbackClumpEntry& e : s_fallback_entries) {
        if (e.length > 0) {
            s_fallback_active = true;
            break;
        }
    }
    return s_fallback_active;
}

UBYTE* ReadTGAClumpEntry(ULONG id)
{
    if (tclump)
        return tclump->Read(id);
    if (!s_fallback_active || id >= s_fallback_entries.size())
        return NULL;

    const FallbackClumpEntry& e = s_fallback_entries[id];
    if (e.length == 0 || e.catalog_idx < 0 || (size_t)e.catalog_idx >= s_catalog.size())
        return NULL;

    if (s_fallback_open_idx != e.catalog_idx || !s_fallback_open_fd) {
        close_fallback_fd();
        s_fallback_open_fd = fopen_ci(s_catalog[(size_t)e.catalog_idx].path.c_str(), "rb");
        if (!s_fallback_open_fd)
            return NULL;
        s_fallback_open_idx = e.catalog_idx;
    }

    // +2 zero-padding matches FileClump::Read for ReadSquished's trailing bit-stream read.
    UBYTE* buffer = new UBYTE[(size_t)e.length + 2]();
    if (!buffer)
        return NULL;

    if (fseek(s_fallback_open_fd, (long)e.offset, SEEK_SET) != 0
        || fread(buffer, 1, e.length, s_fallback_open_fd) != e.length) {
        delete[] buffer;
        return NULL;
    }
    return buffer;
}

// Free the active texture clump.
// uc_orig: CloseTGAClump (fallen/DDLibrary/Source/Tga.cpp)
void CloseTGAClump()
{
    s_fallback_active = false;
    close_fallback_fd();
    delete tclump;
    tclump = NULL;
}

// Return the active texture clump pointer.
// uc_orig: GetTGAClump (fallen/DDLibrary/Source/Tga.cpp)
FileClump* GetTGAClump()
{
    return tclump;
}

// Loose-.tga-overrides-clump policy, injected by the texture layer (see
// TGA_set_override_policy in the header). Defaults reproduce the pre-policy
// behaviour: everything overrides (engine_first_page so high that every real
// page id counts as "level"), so any path that loads before the texture layer
// sets the policy keeps the old behaviour rather than silently disabling reads.
static bool s_override_for_levels = true;
static bool s_override_for_engine = true;
static ULONG s_engine_first_page = 0xFFFFFFFFu;
static ULONG s_level_sky_page = 0xFFFFFFFFu;

void TGA_set_override_policy(bool for_levels, bool for_engine_assets, ULONG engine_first_page, ULONG level_sky_page)
{
    s_override_for_levels = for_levels;
    s_override_for_engine = for_engine_assets;
    s_engine_first_page = engine_first_page;
    s_level_sky_page = level_sky_page;
}

// Whether a loose file is allowed to override the clump for this page id.
static bool tga_loose_overrides_clump(ULONG id)
{
    if (id == s_level_sky_page)
        return s_override_for_levels;
    return (id < s_engine_first_page) ? s_override_for_levels : s_override_for_engine;
}

// Check whether a TGA exists. In write mode checks the filesystem; in read mode checks the clump.
// uc_orig: DoesTGAExist (fallen/DDLibrary/Source/Tga.cpp)
bool DoesTGAExist(const char* filename, ULONG id)
{
    if (writing) {
        FILE* fd = MF_Fopen(filename, "rb");
        if (fd) {
            MF_Fclose(fd);
            return true;
        }
        return false;
    } else if (tclump) {
        return tclump->Exists(id);
    } else if (s_fallback_active) {
        return id < s_fallback_entries.size() && s_fallback_entries[id].length > 0;
    } else {
        return false;
    }
}

// Dispatch TGA load: read directly from file, compress into clump, or read from clump.
// uc_orig: TGA_load (fallen/DDLibrary/Source/Tga.cpp)
TGA_Info TGA_load(const CBYTE* file, SLONG max_width, SLONG max_height, TGA_Pixel* data, ULONG id, BOOL bCanShrink)
{
    const bool has_clump = (tclump != NULL) || s_fallback_active;
    if (!has_clump || (id == (ULONG)-1)) {
        // read directly from file
        return TGA_load_from_file(file, max_width, max_height, data, bCanShrink);
    }

    if (writing) {
        // read from file, then write compressed
        TGA_Info ti = TGA_load_from_file(file, max_width, max_height, data);
        TGA_write_compressed(ti, data, id);
        return ti;
    }

    // Texture priority: a loose .tga on disk may win over the bundled clump. The
    // clump is keyed by page id and ignores the path, so without this a custom
    // map's loose texture (not present in a campaign clump) would never be read
    // and the page would render white. Probe the loose file; if it exists, read
    // it directly. The clump is the fallback in BOTH cases: the loose file is
    // absent, or it is present but fails to decode (corrupt / unsupported). World
    // pages have no loose files in a normal install, so the probe fails fast and
    // they still come from the clump (the fast path). The extra per-page file
    // probe only costs at level load, not per frame.
    //
    // Gated by policy (TGA_set_override_policy): on by default for level content,
    // off by default for engine assets (fonts/effects) so a stale loose copy
    // can't shadow the clump — e.g. a localisation whose font lives in the clump.
    if (file && file[0] && tga_loose_overrides_clump(id)) {
        FILE* fd = MF_Fopen(file, "rb");
        if (fd) {
            MF_Fclose(fd);
            TGA_Info ti = TGA_load_from_file(file, max_width, max_height, data, bCanShrink);
            if (ti.valid)
                return ti;
            // Loose file present but failed to load — fall through to the clump.
        }
    }

    // read compressed
    return TGA_read_compressed(data, id, max_width, max_height);
}

// Read a TGA directly from disk into data[]. Returns TGA_Info with valid=0 on failure.
// Supports 32-bit RGBA, 24-bit RGB, and 8-bit paletted images.
// The image is vertically flipped to match expected top-down orientation.
// uc_orig: TGA_load_from_file (fallen/DDLibrary/Source/Tga.cpp)
TGA_Info TGA_load_from_file(const CBYTE* file, SLONG max_width, SLONG max_height, TGA_Pixel* data, BOOL bCanShrink)
{

    SLONG i;
    SLONG x;
    SLONG y;
    SLONG y1;
    SLONG y2;

    SLONG tga_pixel_depth;
    SLONG tga_image_type;
    SLONG tga_id_length;

    SLONG tga_pal;

    UBYTE header[18];
    UBYTE definitely_no_alpha;

    FILE* fd;

    TGA_Info ans;
    UBYTE pal[256 * 3];

    fd = MF_Fopen(file, "rb");
    if (!fd) {
        ans.valid = 0;
        return ans;
    }

    if (fread(header, 1, 18, fd) != 18)
        goto file_error;

    tga_id_length = header[0x0];
    tga_pal = header[1];
    tga_image_type = header[0x2];
    tga_width = header[0xc] + header[0xd] * 256;
    tga_height = header[0xe] + header[0xf] * 256;
    tga_pixel_depth = header[0x10];

    ans.valid = 0;
    ans.width = tga_width;
    ans.height = tga_height;
    ans.contains_alpha = 0;

    if (tga_image_type != 2 && tga_pal != 1) {
        MF_Fclose(fd);
        return ans;
    }

    if (tga_pixel_depth != 32 && tga_pixel_depth != 24 && tga_pal != 1) {
        MF_Fclose(fd);
        return ans;
    }

    if (tga_width > max_width || tga_height > max_height) {
        MF_Fclose(fd);
        return ans;
    }

    ans.valid = 1;

    fseek(fd, tga_id_length, SEEK_CUR);

    if (header[0x1]) {
        UBYTE col;

        SLONG entries = header[5] + header[6] * 256;
        SLONG bitsperentry = header[7];
        ULONG length;

        length = (entries * bitsperentry + 7) >> 3;

        if (fread(&pal[0], 1, length, fd) != length)
            goto file_error;

        UBYTE* buffer = new UBYTE[tga_width * tga_height];
        if (fread(buffer, 1, tga_width * tga_height, fd) != tga_width * tga_height)
            goto file_error;
        UBYTE* bp = buffer;

        for (i = 0; i < tga_width * tga_height; i++) {
            col = *bp++;

            data[i].red = pal[col * 3 + 2];
            data[i].green = pal[col * 3 + 1];
            data[i].blue = pal[col * 3 + 0];
            data[i].alpha = 255;

            definitely_no_alpha = 1;
        }

        delete[] buffer;
    } else {

        if (tga_pixel_depth == 32) {
            if (fread(data, 1, sizeof(TGA_Pixel) * tga_width * tga_height, fd) != sizeof(TGA_Pixel) * tga_width * tga_height)
                goto file_error;

            definitely_no_alpha = 0;
        } else {
            // Load 24-bit pixels one at a time, inserting a full alpha channel.
            UBYTE* buffer = new UBYTE[3 * tga_width * tga_height];
            if (fread(buffer, 1, 3 * tga_width * tga_height, fd) != 3 * tga_width * tga_height)
                goto file_error;
            UBYTE* bp = buffer;

            for (i = 0; i < tga_width * tga_height; i++) {
                data[i].blue = *bp++;
                data[i].green = *bp++;
                data[i].red = *bp++;
                data[i].alpha = 255;
            }

            delete[] buffer;

            definitely_no_alpha = 1;
        }
    }

    MF_Fclose(fd);

    if (definitely_no_alpha == 0) {
        for (i = 0; i < tga_width * tga_height; i++) {
            if (data[i].alpha != 255) {
                ans.contains_alpha = 1;
                break;
            }
        }
    } else {
        ans.contains_alpha = 0;
    }

    // TGA files are stored bottom-up; flip vertically to get top-down order.
    TGA_Pixel spare;

    for (y = 0; y < tga_height / 2; y++) {
        y1 = y;
        y2 = tga_height - 1 - y;

        for (x = 0; x < tga_width; x++) {
            spare = data[x + y1 * tga_width];
            data[x + y1 * tga_width] = data[x + y2 * tga_width];
            data[x + y2 * tga_width] = spare;
        }
    }

    return ans;

file_error:;

    MF_Fclose(fd);
    ans.valid = 0;

    return ans;
}

// Write a 16-bit pixel buffer to the clump, applying bit-packing compression if it saves space.
// The buffer header (words 0-2) is always written verbatim; only pixel data (words 3+) is compressed.
// uc_orig: WriteSquished (fallen/DDLibrary/Source/Tga.cpp)
static void WriteSquished(UWORD* buffer, size_t nwords, ULONG id)
{
    UWORD used[65536];
    UWORD mapping[65536];

    memset(used, 0, 65536 * 2);

    UWORD total = 0;

    for (size_t ii = 3; ii < nwords; ii++) {
        if (!used[buffer[ii]]) {
            used[buffer[ii]] = total + 1;
            mapping[total] = buffer[ii];
            total++;
        }
    }

    int bits = 1;

    while (total > (1 << bits))
        bits++;

    int bits_required = bits * (nwords - 3) + (5 + total) * 16;
    int bits_normal = 16 * nwords;

    if (bits_required < bits_normal) {
        UWORD* squished = new UWORD[(bits_required + 15) / 16];
        UWORD* sptr = squished;

        *sptr++ = 0xFFFF; // marker for compressed file
        *sptr++ = buffer[0];
        *sptr++ = buffer[1];
        *sptr++ = buffer[2];
        *sptr++ = total;

        for (size_t ii = 0; ii < total; ii++) {
            *sptr++ = mapping[ii];
        }

        // Write pixel indices as a packed bit stream.
        // e.g. with 10-bit values A,B,C,D packed into 16-bit words:
        // 0xAAAAAAAAAABBBBBB 0xBBBBCCCCCCCCCCDD 0xDDDDDDDD00000000

        UWORD cword = 0; // current output word being filled
        UWORD cbits = 0; // number of valid bits accumulated in cword

        for (size_t ii = 3; ii < nwords; ii++) {
            UWORD encoded = used[buffer[ii]] - 1;

            if (cbits + bits > 16) {
                // fill the current word and flush it, carry remaining bits over
                cword <<= (16 - cbits);
                cword |= encoded >> (bits - (16 - cbits));
                *sptr++ = cword;
                cword = encoded;
                cbits = bits - (16 - cbits);
            } else {
                // append bits to the current word
                cword <<= bits;
                cword |= encoded;
                cbits += bits;
            }
        }

        if (cbits)
            *sptr++ = (cword << (16 - cbits));

        tclump->Write(squished, 2 * (sptr - squished), id);
        delete[] squished;
    } else {
        tclump->Write(buffer, 2 * nwords, id);
    }
}

// Read a compressed or uncompressed pixel buffer from the clump.
// Returns a heap-allocated buffer that must be freed by the caller.
// uc_orig: ReadSquished (fallen/DDLibrary/Source/Tga.cpp)
static UBYTE* ReadSquished(ULONG id)
{
    UBYTE* buffer = ReadTGAClumpEntry(id);
    if (!buffer)
        return NULL;

    UWORD* bptr = (UWORD*)buffer;

    if (*bptr != 0xFFFF)
        return buffer; // not compressed, return as-is

    bptr++;

    // compute the uncompressed pixel count from the stored width and height
    size_t nwords = bptr[1] * bptr[2];

    UBYTE* output = new UBYTE[2 * (nwords + 3)];
    UWORD* optr = (UWORD*)output;

    // copy the three-word header (contains_alpha, width, height)
    *optr++ = *bptr++;
    *optr++ = *bptr++;
    *optr++ = *bptr++;

    // read the palette mapping table
    UWORD total = *bptr++;
    UWORD mapping[65536];

    for (size_t ii = 0; ii < total; ii++) {
        mapping[ii] = *bptr++;
    }

    int bits = 1;

    while (total > (1 << bits))
        bits++;

    // decode the packed bit stream
    int cbits = 16;
    UWORD cword = *bptr++;

    for (size_t ii = 0; ii < nwords; ii++) {
        UWORD encoded;

        if (cbits > bits) {
            // enough bits available in the current word
            encoded = cword >> (16 - bits);
            cword <<= bits;
            cbits -= bits;
        } else {
            // straddles word boundary; read remaining bits from next word
            int xbits = bits - cbits;
            encoded = cword >> (16 - bits);
            cword = *bptr++;
            cbits = 16;
            encoded |= (cword >> (16 - xbits));
            cword <<= xbits;
            cbits -= xbits;
        }

        *optr++ = mapping[encoded];
    }

    delete[] buffer;

    return output;
}

// Populate the 8-bit <-> 4/5/6-bit conversion lookup tables.
// uc_orig: TGA_make_conversion_tables (fallen/DDLibrary/Source/Tga.cpp)
static void TGA_make_conversion_tables(void)
{
    int ii;

    for (ii = 0; ii < 256; ii++) {
        C8to4[ii] = (((ii * 30) / 256) + 1) / 2;
        C8to5[ii] = (((ii * 62) / 256) + 1) / 2;
        C8to6[ii] = (((ii * 126) / 256) + 1) / 2;
    }

    for (ii = 0; ii < 16; ii++)
        C4to8[ii] = (ii << 4) | ii;
    for (ii = 0; ii < 32; ii++)
        C5to8[ii] = (ii << 3) | (ii >> 2);
    for (ii = 0; ii < 64; ii++)
        C6to8[ii] = (ii << 2) | (ii >> 4);
}

// Quantise RGBA pixel data to 16-bit (4:4:4:4 or 5:6:5) and write it into the clump.
// Skips the write if the clump entry already exists.
// uc_orig: TGA_write_compressed (fallen/DDLibrary/Source/Tga.cpp)
static void TGA_write_compressed(const TGA_Info& ti, TGA_Pixel* data, ULONG id)
{
    if (!ti.valid)
        return;
    if (tclump->Exists(id))
        return;

    UWORD* buffer = new UWORD[ti.width * ti.height + 3];
    UWORD* bptr = buffer;

    *bptr++ = (UWORD)ti.contains_alpha;
    *bptr++ = (UWORD)ti.width;
    *bptr++ = (UWORD)ti.height;

    if (ti.contains_alpha) {
        // compress to 4:4:4:4
        for (int ii = 0; ii < ti.width * ti.height; ii++) {
            UWORD pix;

            pix = C8to4[data->blue];
            pix |= C8to4[data->green] << 4;
            pix |= C8to4[data->red] << 8;
            pix |= C8to4[data->alpha] << 12;

            *bptr++ = pix;
            data++;
        }
    } else {
        // compress to 5:6:5
        for (int ii = 0; ii < ti.width * ti.height; ii++) {
            UWORD pix;

            pix = C8to5[data->blue];
            pix |= C8to6[data->green] << 5;
            pix |= C8to5[data->red] << 11;

            *bptr++ = pix;
            data++;
        }
    }

    WriteSquished(buffer, ti.width * ti.height + 3, id);
    delete[] buffer;
}

// Decompress a clump entry back to 32-bit RGBA pixels.
// uc_orig: TGA_read_compressed (fallen/DDLibrary/Source/Tga.cpp)
static TGA_Info TGA_read_compressed(TGA_Pixel* data, ULONG id, SLONG max_width, SLONG max_height)
{
    TGA_Info ti;

    ti.valid = 0;

    if (!DoesTGAExist("", id))
        return ti;

    UBYTE* buffer = ReadSquished(id);
    if (!buffer)
        return ti;
    UWORD* bptr = (UWORD*)buffer;

    ti.valid = 1;
    ti.contains_alpha = *bptr++;
    ti.width = *bptr++;
    ti.height = *bptr++;

    if (ti.contains_alpha) {
        // expand from 4:4:4:4
        for (int ii = 0; ii < ti.width * ti.height; ii++) {
            UWORD pix = *bptr++;

            data->blue = C4to8[pix & 0xF];
            data->green = C4to8[(pix >> 4) & 0xF];
            data->red = C4to8[(pix >> 8) & 0xF];
            data->alpha = C4to8[(pix >> 12) & 0xF];
            data++;
        }
    } else {
        // expand from 5:6:5
        for (int ii = 0; ii < ti.width * ti.height; ii++) {
            UWORD pix = *bptr++;

            data->blue = C5to8[pix & 0x1F];
            data->green = C6to8[(pix >> 5) & 0x3F];
            data->red = C5to8[(pix >> 11) & 0x1F];
            data->alpha = 0;
            data++;
        }
    }

    delete[] buffer;
    return ti;
}

// Write pixel data to a TGA file. Rows are written bottom-up as required by the TGA spec.
// Pass contains_alpha=UC_FALSE to save as 24-bit RGB (no alpha channel).
// uc_orig: TGA_save (fallen/DDLibrary/Source/Tga.cpp)
void TGA_save(
    const CBYTE* file,
    SLONG width,
    SLONG height,
    TGA_Pixel* data,
    SLONG contains_alpha)
{
    SLONG x;
    SLONG y;

    UBYTE header[18];

    FILE* handle;

    // TGA_save is only used for debug dumps; route writes to the user data
    // folder (creating any parent dirs), mirroring the relative path.
    char wpath[512];
    handle = fopen_ci(USERDATA_resolve_write(file, wpath, sizeof(wpath)), "wb");

    if (handle == NULL) {
        return;
    }

    SLONG i;

    for (i = 0; i < 18; i++) {
        header[i] = TGA_header[i];
    }

    header[0xc] = width & 0xff;
    header[0xd] = width >> 8;
    header[0xe] = height & 0xff;
    header[0xf] = height >> 8;

    header[0x10] = (contains_alpha) ? 32 : 24;

    fwrite(&header, sizeof(UBYTE), 18, handle);

    // Write rows from bottom to top to match the TGA bottom-up convention.
    for (y = height - 1; y >= 0; y--)
        for (x = 0; x < width; x++) {
            if (contains_alpha) {
                fwrite(&data[x + y * width].alpha, sizeof(UBYTE), 1, handle);
            }

            fwrite(&data[x + y * width].blue, sizeof(UBYTE), 1, handle);
            fwrite(&data[x + y * width].green, sizeof(UBYTE), 1, handle);
            fwrite(&data[x + y * width].red, sizeof(UBYTE), 1, handle);
        }

    MF_Fclose(handle);
}
