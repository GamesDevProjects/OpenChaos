#include "achievements/achievements_catalog.h"

#include <cstring>

namespace {

constexpr AchievementDef kCatalog[ACHIEVEMENT_COUNT] = {
    // =========================================================================
    // A. Gameplay Mechanics (13 — active in campaign and Extra Missions)
    // =========================================================================
    {
        "mech_can_juggle",
        AchievementCategory::General,
        nullptr, nullptr,
        "Tin Can Juggler",
        "Shoot a thrown can twice before it hits the ground.",
        1, false, 0
    },
    {
        "mech_goomba_stomp",
        AchievementCategory::General,
        nullptr, nullptr,
        "Special Delivery",
        "Land on an enemy's head from up high.",
        1, false, 1
    },
    {
        "mech_car_surf",
        AchievementCategory::General,
        nullptr, nullptr,
        "Roof Patrol",
        "Take down an enemy while riding on the roof of a moving car.",
        1, false, 2
    },
    {
        "mech_lamppost_kill",
        AchievementCategory::General,
        nullptr, nullptr,
        "Lights Out",
        "Hurt an enemy with an exploding streetlamp.",
        1, false, 3
    },
    {
        "mech_jump_hazard",
        AchievementCategory::General,
        nullptr, nullptr,
        "Hopscotch",
        "You don't always have to walk around a mine or laser tripwire.",
        1, false, 4
    },
    {
        "mech_mib_collateral",
        AchievementCategory::General,
        nullptr, nullptr,
        "Friendly Fire",
        "Hurt an enemy with a cultist's explosion.",
        1, false, 5
    },
    {
        "mech_can_stealth_ko",
        AchievementCategory::General,
        nullptr, nullptr,
        "What's That Noise?",
        "Distract an enemy with an empty can and quietly knock them out.",
        1, false, 6
    },
    {
        "mech_block_sweep",
        AchievementCategory::General,
        nullptr, nullptr,
        "Kung Fu",
        "Counter a blow with a leg sweep.",
        1, false, 7
    },
    {
        "mech_disarm_arrest",
        AchievementCategory::General,
        nullptr, nullptr,
        "Disarmed & Booked",
        "Knock the gun out of their hands, then close the case with cuffs.",
        1, false, 8
    },
    {
        "mech_iron_roper",
        AchievementCategory::General,
        nullptr, nullptr,
        "Iron Man",
        "As Roper, jump from maximum height (make sure you have enough health).",
        1, false, 9
    },
    {
        "mech_slide_bowling",
        AchievementCategory::General,
        nullptr, nullptr,
        "Strike!",
        "Take down two or more enemies in a single slide.",
        1, false, 10
    },
    {
        "mech_bench_sit",
        AchievementCategory::General,
        nullptr, nullptr,
        "Let the World Wait",
        "Take a quiet breather while everything around you burns.",
        1, false, 39
    },
    {
        "mech_flying_kick",
        AchievementCategory::General,
        nullptr, nullptr,
        "Airborne Assault",
        "Take down an enemy with a flying kick.",
        1, false, 40
    },

    // =========================================================================
    // B. Campaign Missions, Secrets & Branches (24 — vanilla campaign only)
    // =========================================================================
    {
        "miss_clean_driver",
        AchievementCategory::Missions,
        "testdrive1a|testdrive2|testdrive3",
        "Driving Exam",
        "Cone Conservationist",
        "Pass a driving exam without touching a single cone.",
        1, true, 11
    },
    {
        "miss_by_the_book",
        AchievementCategory::Missions,
        "fight1|fight2",
        "Combat Exam",
        "By the Book",
        "Pass a combat exam without a single kill.",
        1, true, 12
    },
    {
        "miss_caught_short",
        AchievementCategory::Missions,
        "police1|wstores1",
        "RTA / Arms Breaker",
        "Caught Short",
        "Arrest the guy taking a leak in public.",
        1, true, 13
    },
    {
        "miss_police1_all_muggers",
        AchievementCategory::Missions,
        "police1",
        "RTA",
        "Full Sweep",
        "One mugger will do for the report. Arrest all three.",
        3, true, 14
    },
    {
        "miss_police1_witnesses",
        AchievementCategory::Missions,
        "police1",
        "RTA",
        "Two, Three, or Four?",
        "Question the witnesses at the crime scene.",
        1, true, 15
    },
    {
        "miss_police2_mucky",
        AchievementCategory::Missions,
        "police2",
        "The Jump",
        "Who's the Muckiest?",
        "A streetlamp and a mailbox hide a secret test - no second chances.",
        1, true, 16
    },
    {
        "miss_police2_miles",
        AchievementCategory::Missions,
        "police2",
        "The Jump",
        "You Owe Me One",
        "Help a fellow officer find his car.",
        1, true, 17
    },
    {
        "miss_police3_pigeons",
        AchievementCategory::Missions,
        "police3",
        "Gun Hunt",
        "Save the Pigeons",
        "Save the birds by arresting the poacher.",
        1, true, 18
    },
    {
        "miss_bball2_stash",
        AchievementCategory::Missions,
        "bball2",
        "Gatecrasher",
        "Lion's Share",
        "A stone lion and a couple of trees need your attention.",
        1, true, 19
    },
    {
        "miss_bball2_corpse",
        AchievementCategory::Missions,
        "bball2",
        "Gatecrasher",
        "Cold Case",
        "Find out where that smell is coming from.",
        1, true, 20
    },
    {
        "miss_wstores1_mary",
        AchievementCategory::Missions,
        "wstores1",
        "Arms Breaker",
        "Bloody Mary",
        "Arrest Mary Schwartz - the precinct wants her alive.",
        1, true, 21
    },
    {
        "miss_e3_jumper",
        AchievementCategory::Missions,
        "e3",
        "Media Trouble",
        "Crisis Counselor",
        "Bring a rooftop panicker back down to earth - the safe way.",
        1, true, 22
    },
    {
        "miss_westcrime1_schwarz",
        AchievementCategory::Missions,
        "westcrime1",
        "Urban Shakedown",
        "Partner in Arms",
        "Fight alongside Schwartz and keep him alive.",
        1, true, 23
    },
    {
        "miss_carbomb1_tape",
        AchievementCategory::Missions,
        "carbomb1",
        "Auto-Destruct",
        "Caught on Tape",
        "Evidence must be found. It's evidence. You've got to find evidence!",
        1, true, 24
    },
    {
        "miss_botanicc_tourist",
        AchievementCategory::Missions,
        "botanicc",
        "Grim Gardens",
        "Culture Vulture",
        "Check out the sights in the botanical gardens.",
        6, true, 25
    },
    {
        "miss_semtex_rooftop",
        AchievementCategory::Missions,
        "semtex",
        "Semtex",
        "Close Call",
        "Cancel an unauthorized flight.",
        1, true, 26
    },
    {
        "miss_awol1_knock",
        AchievementCategory::Missions,
        "awol1",
        "Cop Killers",
        "Knock and Run!",
        "Not every door in this neighborhood welcomes visitors - test your luck.",
        1, true, 27
    },
    {
        "miss_awol1_challenge",
        AchievementCategory::Missions,
        "awol1",
        "Cop Killers",
        "Asked For It",
        "One loudmouth punk is practically begging to be cuffed. Don't disappoint him.",
        1, true, 28
    },
    {
        "miss_park2_bonus_squads",
        AchievementCategory::Missions,
        "park2",
        "Psycho Park",
        "Park Cleanup",
        "Take down two extra gangs in the park the briefing forgot to mention.",
        2, true, 29
    },
    {
        "miss_skymiss2_no_losses",
        AchievementCategory::Missions,
        "skymiss2",
        "Stern Revenge",
        "No Hostage Left Behind",
        "Finish the operation with every hostage alive.",
        1, true, 30
    },
    {
        "miss_gordout1_civilian",
        AchievementCategory::Missions,
        "gordout1",
        "Headline Hostage",
        "Extra Passenger",
        "Gordansky isn't the only captive here. Find the other one and keep him alive.",
        1, true, 31
    },
    {
        "miss_baalrog3_badge",
        AchievementCategory::Missions,
        "baalrog3",
        "Insane Assault",
        "Under the Beast's Nose",
        "The heat brought a reward - grab it before you walk past.",
        1, true, 32
    },
    {
        "miss_gangorder2_plan_b",
        AchievementCategory::Missions,
        "gangorder2",
        "Rat Catch",
        "Plan B",
        "Don't babysit the kid. Cause some chaos!",
        1, true, 33
    },
    {
        "miss_alien_contacts",
        AchievementCategory::Missions,
        "police2|wstores1|carbomb1",
        "3 Missions",
        "Close Encounters of the Third Kind",
        "Make contact with three UFO believers.",
        3, true, 34
    },

    // =========================================================================
    // C. Mission & General Gag Achievements (4)
    // =========================================================================
    {
        "joke_gordansky",
        AchievementCategory::Missions,
        "botanicc|gordout1",
        "Grim Gardens / Headline Hostage",
        "Press Under Arrest",
        "Sometimes it's simpler to arrest the reporter than rescue her.",
        1, true, 35
    },
    {
        "joke_deeks",
        AchievementCategory::Missions,
        "police3|semtex",
        "Gun Hunt / Semtex",
        "Informant Turnover",
        "Thanks for the tip, Deeks. Hands behind your back!",
        1, true, 36
    },
    {
        "joke_friendly_cuff",
        AchievementCategory::Missions,
        "testdrive1a|testdrive2|testdrive3",
        "Driving Exam",
        "Supervisory Review",
        "Practice your arrests on the instructor. That's what he's here for.",
        1, true, 37
    },
    {
        "joke_hot_potato",
        AchievementCategory::General,
        nullptr, nullptr,
        "Hot Potato",
        "Instructions: pull pin, throw. You skipped step two.",
        1, false, 38
    },
};

} // namespace

const AchievementDef* ACHIEVEMENTS_catalog(void)
{
    return kCatalog;
}

int ACHIEVEMENTS_find_index(const char* api_name)
{
    if (!api_name || !api_name[0])
        return -1;
    for (size_t i = 0; i < ACHIEVEMENT_COUNT; ++i) {
        if (std::strcmp(kCatalog[i].api_name, api_name) == 0)
            return static_cast<int>(i);
    }
    return -1;
}

bool ACHIEVEMENTS_matches_mission(const AchievementDef& def, const char* mission_leaf)
{
    if (!def.mission_leaf || !mission_leaf || !mission_leaf[0])
        return false;

    const char* p = def.mission_leaf;
    const size_t target_len = std::strlen(mission_leaf);
    while (*p) {
        const char* sep = std::strchr(p, '|');
        const size_t seg_len = sep ? static_cast<size_t>(sep - p) : std::strlen(p);
        if (seg_len == target_len && std::strncmp(p, mission_leaf, seg_len) == 0)
            return true;
        if (!sep)
            break;
        p = sep + 1;
    }
    return false;
}
