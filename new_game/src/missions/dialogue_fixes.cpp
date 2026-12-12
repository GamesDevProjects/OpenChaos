#include "missions/dialogue_fixes.h"

#include <cstddef>
#include <cstdio>
#include <cstring>

#include "engine/audio/mfx.h"
#include "feature_flags.h"
#include "game/game_globals.h"
#include "missions/mission.h"

extern uint64_t sdl3_get_ticks(void);

namespace {

// Per-waypoint auxiliary state indexed by compacted EWAY_way[] index (1..EWAY_MAX_WAYS-1).
// Kept outside EWAY_Way to preserve sizeof(EWAY_Way) == 32 for quicksave compatibility.
UBYTE s_ref_person_used[EWAY_MAX_WAYS];
UBYTE s_hold_grace_ticks[EWAY_MAX_WAYS];
UBYTE s_deferred_message[EWAY_MAX_WAYS];
UWORD s_active_conv_way = 0;

// Pointer to EWAY's single voice-tail timestamp so camera skip, conversation skip,
// pause resume, and EWAY_process() stay in sync with dialogue_fixes.
uint64_t* s_voice_last_seen_ms = nullptr;

SLONG way_index(const EWAY_Way* ew)
{
    if (!ew || !EWAY_way) {
        return -1;
    }
    const ptrdiff_t idx = ew - EWAY_way;
    if (idx < 1 || idx >= EWAY_MAX_WAYS) {
        return -1;
    }
    return static_cast<SLONG>(idx);
}

const char* level_leaf(const char* path)
{
    if (!path) {
        return "";
    }
    const char* leaf = path;
    for (const char* p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            leaf = p + 1;
        }
    }
    return leaf;
}

void clear_way_state(EWAY_Way* ew)
{
    const SLONG idx = way_index(ew);
    if (idx < 0) {
        return;
    }

    s_deferred_message[idx] = 0;

    if (s_ref_person_used[idx]) {
        if (ew->flag & EWAY_FLAG_COUNTDOWN) {
            if (EWAY_timer && ew->timer < EWAY_MAX_TIMERS) {
                EWAY_timer[ew->timer] = 0;
            }
            ew->flag &= ~EWAY_FLAG_COUNTDOWN;
        }
        s_hold_grace_ticks[idx] = 0;
    }
}

} // namespace

void DIALOGUE_FIXES_init(uint64_t* voice_last_seen_ms)
{
    s_voice_last_seen_ms = voice_last_seen_ms;
    std::memset(s_ref_person_used, 0, sizeof(s_ref_person_used));
    std::memset(s_hold_grace_ticks, 0, sizeof(s_hold_grace_ticks));
    std::memset(s_deferred_message, 0, sizeof(s_deferred_message));
    s_active_conv_way = 0;
}

void DIALOGUE_FIXES_on_voice_started(void)
{
    if (!g_feature_flags.ext_dialogue_fixes || !s_voice_last_seen_ms) {
        return;
    }
    *s_voice_last_seen_ms = sdl3_get_ticks();
}

bool DIALOGUE_FIXES_voice_busy(bool include_tail)
{
    if (MFX_QUICK_still_playing()) {
        return true;
    }
    if (include_tail && s_voice_last_seen_ms && *s_voice_last_seen_ms != 0) {
        const uint64_t now = sdl3_get_ticks();
        if (now >= *s_voice_last_seen_ms
            && (now - *s_voice_last_seen_ms) < MFX_CUTSCENE_VOICE_TAIL_MS) {
            return true;
        }
    }
    return false;
}

SLONG DIALOGUE_FIXES_play_talk_fallback(const CBYTE* level, ULONG waypoint)
{
    if (!g_feature_flags.ext_dialogue_fixes || !level) {
        return 0;
    }

    SLONG fx = 0;
    SLONG amb = 0;
    SLONG mus = 0;
    MFX_get_volumes(&fx, &amb, &mus);
    if (fx <= 0) {
        return 0;
    }

    CBYTE fallback[128];
    std::snprintf(fallback, sizeof(fallback), "./talk2/%s.ucm %lu.wav", level, static_cast<unsigned long>(waypoint));
    return MFX_QUICK_play(fallback);
}

void DIALOGUE_FIXES_patch_event_point(const char* fname_level, SLONG ep_index, EventPoint* ep)
{
    if (!g_feature_flags.ext_dialogue_fixes || !ep) {
        return;
    }

    const char* leaf = level_leaf(fname_level);

    // police2.ucm ("The Jump"): EP#303 -> EP#304 (END_GAME_WIN) depended on EP#301
    // at 0.00 s, halting EWAY_process before Darci's reply EP#302 (254.wav) could run.
    if (ep_index == 303
        && oc_stricmp(leaf, "police2.ucm") == 0
        && ep->WaypointType == WPT_SIMPLE
        && ep->TriggeredBy == TT_DEPENDENCY
        && ep->EPRef == 301) {
        ep->EPRef = 302;
        return;
    }

    // mission2.ucm ("Southside Offensive"): EP#247 ("URBAN CHAOS!!!!", 107.wav)
    // depended on EP#448 (END_GAME_LOSE), but 247 < 448 so GS_LEVEL_LOST halted
    // EWAY_process before #247 ever ran. Swap them so #247 fires first on crime >= 99%.
    if (oc_stricmp(leaf, "mission2.ucm") == 0) {
        if (ep_index == 247
            && ep->WaypointType == WPT_MESSAGE
            && ep->TriggeredBy == TT_DEPENDENCY
            && ep->EPRef == 448) {
            ep->TriggeredBy = TT_CRIME_RATE_ABOVE;
            ep->EPRef = 0;
            ep->Radius = 9900;
            ep->Flags |= WPT_FLAGS_REFERENCED;
            return;
        }
        if (ep_index == 448
            && ep->WaypointType == WPT_END_GAME_LOSE
            && ep->TriggeredBy == TT_CRIME_RATE_ABOVE
            && ep->Radius == 9900) {
            ep->TriggeredBy = TT_DEPENDENCY;
            ep->EPRef = 247;
            ep->Radius = 0;
            return;
        }
    }

    // police4.ucm: post-argument WPT_ADJUST_ENEMY slots #7 and #10 set AI = PCOM_AI_ASSASIN (3)
    // targeting each other (#91 <-> #92), but left Data[3] = 0 (PCOM_MOVE_STILL), sending the
    // unarmed civilians into PCOM_AI_STATE_SNIPE instead of PCOM_MOVE_FOLLOW (Data[3] = 4).
    if (oc_stricmp(leaf, "police4.ucm") == 0) {
        if (ep_index == 7
            && ep->WaypointType == WPT_ADJUST_ENEMY
            && ep->TriggeredBy == TT_CONVERSATION_OVER
            && ep->EPRef == 4
            && ep->Data[3] == 0
            && (ep->Data[5] & 0xffff) == 3
            && ep->Data[6] == 91
            && ep->Data[7] == 92) {
            ep->Data[3] = 4; // PCOM_MOVE_FOLLOW - 1
            return;
        }
        if (ep_index == 10
            && ep->WaypointType == WPT_ADJUST_ENEMY
            && ep->TriggeredBy == TT_CONVERSATION_OVER
            && ep->EPRef == 4
            && ep->Data[3] == 0
            && (ep->Data[5] & 0xffff) == 3
            && ep->Data[6] == 92
            && ep->Data[7] == 91) {
            ep->Data[3] = 4; // PCOM_MOVE_FOLLOW - 1
            return;
        }
    }
}

void DIALOGUE_FIXES_patch_loaded_cond(
    const char* fname_level,
    SLONG ep_index,
    const EventPoint* ep,
    EWAY_Conddef* ecd,
    EWAY_Conddef* ecd2,
    EWAY_Do* ed)
{
    if (!g_feature_flags.ext_dialogue_fixes || !ep) {
        return;
    }

    const char* leaf = level_leaf(fname_level);

    if (oc_stricmp(leaf, "Gangorder2.ucm") == 0) {
        // EP#14 (BOOLEANAND(28, 23)) fed END_GAME_WIN (#56) on conversation #23's start
        // instead of waiting for conversation #23 to finish.
        if (ep_index == 14
            && ep->WaypointType == WPT_SIMPLE
            && ep->TriggeredBy == TT_BOOLEANAND
            && ep->EPRef == 28
            && ep->EPRefBool == 23
            && ecd && ecd->type == EWAY_COND_BOOL_AND
            && ecd2 && ecd2->type == EWAY_COND_DEPENDENT && ecd2->arg1 == 23) {
            ecd2->type = EWAY_COND_CONVERSE_END;
            return;
        }

        // EP#182 is an unvoiced duplicate of voiced conversation EP#62 (54A/B).
        // Applied after mess_count++ in elev.cpp so message indices stay aligned.
        if (ep_index == 182
            && ep->WaypointType == WPT_CONVERSATION
            && ep->TriggeredBy == TT_COUNTDOWN
            && ep->EPRef == 59
            && ep->Data[9] == 1127
            && ed) {
            ed->type = EWAY_DO_NOTHING;
            ed->subtype = 0;
            ed->arg1 = 0;
            ed->arg2 = 0;
            return;
        }
    }
}

void DIALOGUE_FIXES_on_way_created(const EventPoint* ep)
{
    if (!g_feature_flags.ext_dialogue_fixes || !ep || !EWAY_way) {
        return;
    }

    if (ep->TriggeredBy != TT_PERSON_USED
        || ep->WaypointType != WPT_MESSAGE
        || ep->OnTrigger != OT_ACTIVE_WHILE
        || !(ep->Flags & WPT_FLAGS_REFERENCED)) {
        return;
    }

    const SLONG idx = EWAY_way_upto - 1;
    if (idx < 1 || idx >= EWAY_MAX_WAYS) {
        return;
    }

    const EWAY_Way* ew = &EWAY_way[idx];
    if (ew->ec.type == EWAY_COND_PERSON_USED
        && ew->ed.type == EWAY_DO_MESSAGE
        && ew->es.type == EWAY_STAY_WHILE) {
        s_ref_person_used[idx] = 1;
    }
}

void DIALOGUE_FIXES_on_set_active(EWAY_Way* ew)
{
    if (!g_feature_flags.ext_dialogue_fixes) {
        return;
    }

    const SLONG idx = way_index(ew);
    if (idx < 0) {
        return;
    }

    s_deferred_message[idx] = 0;

    if (s_ref_person_used[idx] && ew->es.type == EWAY_STAY_WHILE) {
        if (ew->flag & EWAY_FLAG_COUNTDOWN) {
            if (EWAY_timer && ew->timer < EWAY_MAX_TIMERS) {
                EWAY_timer[ew->timer] = 0;
            }
            ew->flag &= ~EWAY_FLAG_COUNTDOWN;
        }

        if (EWAY_timer) {
            const UWORD seconds = ew->ed.subtype ? static_cast<UWORD>(ew->ed.subtype) : static_cast<UWORD>(8);
            for (UWORD slot = 0; slot < EWAY_MAX_TIMERS; ++slot) {
                if (EWAY_timer[slot] == 0) {
                    EWAY_timer[slot] = static_cast<UWORD>(seconds * 100);
                    ew->timer = slot;
                    ew->flag |= EWAY_FLAG_COUNTDOWN;
                    break;
                }
            }
        }

        s_hold_grace_ticks[idx] = 2;
    }
}

void DIALOGUE_FIXES_on_set_inactive(EWAY_Way* ew)
{
    if (!g_feature_flags.ext_dialogue_fixes) {
        return;
    }
    clear_way_state(ew);
}

void DIALOGUE_FIXES_on_waypoint_reset(EWAY_Way* ew)
{
    if (!g_feature_flags.ext_dialogue_fixes) {
        return;
    }
    clear_way_state(ew);
}

void DIALOGUE_FIXES_on_conv_start(const EWAY_Way* ew)
{
    const SLONG idx = way_index(ew);
    s_active_conv_way = (idx > 0) ? static_cast<UWORD>(idx) : 0;
}

void DIALOGUE_FIXES_on_conv_finish(void)
{
    s_active_conv_way = 0;
}

bool DIALOGUE_FIXES_should_hold_after_countdown(EWAY_Way* ew)
{
    if (!g_feature_flags.ext_dialogue_fixes) {
        return false;
    }

    const SLONG idx = way_index(ew);
    if (idx < 0 || !s_ref_person_used[idx] || ew->es.type != EWAY_STAY_WHILE) {
        return false;
    }

    // Hand off from the display-time countdown to the stay-while voice/grace hold.
    ew->flag &= ~EWAY_FLAG_COUNTDOWN;
    return true;
}

bool DIALOGUE_FIXES_should_hold_stay_while(EWAY_Way* ew)
{
    if (!g_feature_flags.ext_dialogue_fixes) {
        return false;
    }

    const SLONG idx = way_index(ew);
    if (idx < 0 || !s_ref_person_used[idx]) {
        return false;
    }

    if ((ew->flag & EWAY_FLAG_COUNTDOWN)
        && EWAY_timer
        && ew->timer < EWAY_MAX_TIMERS
        && EWAY_timer[ew->timer] != 0) {
        return true;
    }

    if (DIALOGUE_FIXES_voice_busy(true)) {
        s_hold_grace_ticks[idx] = 2;
        return true;
    }

    if (s_hold_grace_ticks[idx] > 0) {
        s_hold_grace_ticks[idx] -= 1;
        return true;
    }

    return false;
}

bool DIALOGUE_FIXES_should_defer_conversation(const EWAY_Way* ew)
{
    if (!g_feature_flags.ext_dialogue_fixes) {
        return MFX_QUICK_still_playing() != 0;
    }

    if (DIALOGUE_FIXES_voice_busy(true)) {
        return true;
    }

    if (EWAY_conv_active) {
        if (!EWAY_conv_ambient) {
            return true;
        }
        if (ew && ew->ed.type == EWAY_DO_AMBIENT_CONV) {
            return true;
        }
        const UWORD active_conv = s_active_conv_way ? s_active_conv_way : EWAY_conv_waypoint;
        if (ew && ew->ec.type == EWAY_COND_DEPENDENT && active_conv != 0 && ew->ec.arg1 == active_conv) {
            return true;
        }
    }

    return false;
}

void DIALOGUE_FIXES_filter_message_trigger(EWAY_Way* ew, SLONG* ans)
{
    if (!g_feature_flags.ext_dialogue_fixes || !ew || !ans) {
        return;
    }

    if (GAME_TURN < 1) {
        return;
    }

    if (ew->ed.type != EWAY_DO_MESSAGE) {
        return;
    }

    if (ew->flag & (EWAY_FLAG_ACTIVE | EWAY_FLAG_DEAD)) {
        return;
    }

    if (!WITHIN(ew->ed.arg1, 0, EWAY_MAX_MESSES - 1)) {
        return;
    }

    if (ew->ed.arg2 == EWAY_MESSAGE_WHO_STREETNAME || ew->ed.arg2 == EWAY_MESSAGE_WHO_TUTORIAL) {
        return;
    }

    if (ew->flag & EWAY_FLAG_WHY_LOST) {
        return;
    }

    const bool busy = DIALOGUE_FIXES_voice_busy(true)
        || (EWAY_conv_active && !EWAY_conv_ambient);

    if (EWAY_cam_active) {
        if (*ans && busy) {
            *ans = UC_FALSE;
        }
        return;
    }

    if (ew->es.type != EWAY_STAY_ALWAYS) {
        return;
    }

    const SLONG idx = way_index(ew);
    if (idx < 0) {
        return;
    }

    if (s_deferred_message[idx]) {
        *ans = UC_TRUE;
    }

    if (*ans) {
        if (busy) {
            s_deferred_message[idx] = 1;
            *ans = UC_FALSE;
        } else {
            s_deferred_message[idx] = 0;
        }
    }
}

bool DIALOGUE_FIXES_hold_end_menu(void)
{
    if (MFX_QUICK_still_playing()) {
        return true;
    }
    if (g_feature_flags.ext_dialogue_fixes && EWAY_conv_active && !EWAY_conv_ambient) {
        return true;
    }
    return false;
}
