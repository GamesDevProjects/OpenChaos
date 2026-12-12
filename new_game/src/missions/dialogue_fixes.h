#ifndef MISSIONS_DIALOGUE_FIXES_H
#define MISSIONS_DIALOGUE_FIXES_H

#include <cstdint>

#include "missions/eway_globals.h"

struct EventPoint;

// Resets all per-level dialogue-fix state and binds EWAY's voice-tail timestamp.
// Called from EWAY_init().
void DIALOGUE_FIXES_init(uint64_t* voice_last_seen_ms);

// Records that a voice WAV just started playing (prevents same-tick collapse).
// Called from EWAY_talk() and EWAY_talk_conv() when MFX_QUICK_play() succeeds.
void DIALOGUE_FIXES_on_voice_started(void);

// Returns true if speech is currently playing, or (when include_tail is true)
// within MFX_CUTSCENE_VOICE_TAIL_MS of the most recently observed voice playback.
bool DIALOGUE_FIXES_voice_busy(bool include_tail);

// Fallback for editions shipping "./talk2/<level>.ucm <id>.wav" (e.g. e3.ucm 66.wav).
// Called from EWAY_talk() only when the primary MFX_QUICK_play() returned 0.
SLONG DIALOGUE_FIXES_play_talk_fallback(const CBYTE* level, ULONG waypoint);

// Load-time mission graph fixups applied right after reading an EventPoint in elev.cpp.
void DIALOGUE_FIXES_patch_event_point(const char* fname_level, SLONG ep_index, EventPoint* ep);

// Load-time condition/action fixups applied right before EWAY_create() in elev.cpp
// (after mess_count++ has run so message indices remain aligned).
void DIALOGUE_FIXES_patch_loaded_cond(
    const char* fname_level,
    SLONG ep_index,
    const EventPoint* ep,
    EWAY_Conddef* ecd,
    EWAY_Conddef* ecd2,
    EWAY_Do* ed);

// Records referenced PERSON_USED + MESSAGE + STAY_WHILE waypoints after EWAY_create().
void DIALOGUE_FIXES_on_way_created(const EventPoint* ep);

// Updates hold timers and clears deferred-message latches on waypoint activation.
void DIALOGUE_FIXES_on_set_active(EWAY_Way* ew);

// Cleans up hold timers and deferred-message latches on waypoint deactivation.
void DIALOGUE_FIXES_on_set_inactive(EWAY_Way* ew);

// Cleans up hold timers and deferred-message latches when a waypoint is killed or reset.
void DIALOGUE_FIXES_on_waypoint_reset(EWAY_Way* ew);

// Tracks the currently active conversation waypoint index.
void DIALOGUE_FIXES_on_conv_start(const EWAY_Way* ew);
void DIALOGUE_FIXES_on_conv_finish(void);

// When an EWAY_FLAG_COUNTDOWN timer expires on a held referenced PERSON_USED+STAY_WHILE
// waypoint, clears EWAY_FLAG_COUNTDOWN and returns true to hand off to stay-while voice hold.
bool DIALOGUE_FIXES_should_hold_after_countdown(EWAY_Way* ew);

// Returns true while a referenced PERSON_USED+STAY_WHILE waypoint must remain ACTIVE
// (waiting for display timer, voice + tail, and post-quiet grace ticks).
bool DIALOGUE_FIXES_should_hold_stay_while(EWAY_Way* ew);

// Returns true if a conversation waypoint should defer activation this tick.
bool DIALOGUE_FIXES_should_defer_conversation(const EWAY_Way* ew);

// Applies cutscene and non-cutscene voice deferral / latching for EWAY_DO_MESSAGE.
void DIALOGUE_FIXES_filter_message_trigger(EWAY_Way* ew, SLONG* ans);

// Returns true while GAMEMENU_process() should hold the won/lost overlay delay timer.
bool DIALOGUE_FIXES_hold_end_menu(void);

#endif // MISSIONS_DIALOGUE_FIXES_H
