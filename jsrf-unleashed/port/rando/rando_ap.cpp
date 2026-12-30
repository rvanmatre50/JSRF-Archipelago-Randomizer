/* Archipelago fork: the engine's Archipelago connection, through APCpp
 * (github.com/N00byKing/APCpp, LGPL-2.1, shipped as APCpp.dll).
 *
 * archipelago.txt in the engine's data folder (beside the settings file)
 * says where to connect:
 *     server=localhost:38281
 *     slot=YourSlotName
 *     password=
 * APCpp runs its own network thread. Its callbacks only queue what arrives;
 * the game thread takes items from the queue (rando_ap_next), reads the slot's
 * settings and location lists (rando_ap_slot_info, rando_ap_location_states)
 * and sends checks (rando_ap_send), so nothing here touches the game's memory.
 * Two callbacks are the fork's own additions to APCpp (apcpp-fork.patch): the
 * slot's unchecked locations, and "the Connected packet is fully handled".
 *
 * Play Offline: an offline=<name> line in archipelago.txt plays a seed made in the game instead (rando_local.c); each
 * call below then goes there, and APCpp is not started. */
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <system_error>
#include "Archipelago.h"
#include <json/json.h>                                   /* jsoncpp, built with APCpp */
extern "C" {
#include "rando/rando.h"
#include "rando/rando_tables.h"
#include "rando/rando_track.h"
#include "rando/rando_local.h"
}

extern std::filesystem::path datapkg_cache_dir;          /* APCpp: where it keeps the item name lists */
extern int ap_player_team;                               /* APCpp: our team, from the Connected packet */
extern AP_RoomInfo lib_room_info;                        /* APCpp: the RoomInfo packet (AP_GetRoomInfo refuses it until
                                                            the Connected packet has been handled) */
std::string getItemName(std::string game, int64_t id);   /* APCpp */
std::string getLocationName(std::string game, int64_t id);   /* APCpp */
AP_NetworkPlayer getPlayer(int team, int slot);          /* APCpp: a slot's player (team ignored) */

namespace {
struct Received { int index; int64_t item; bool notify; int flags, from; std::string name, finder; };
std::mutex g_mu;
std::deque<Received> g_received;          /* network thread -> game thread */
int g_next_index;                         /* network thread: the next item's place in the server's list */
std::string g_server, g_slot, g_password;
std::set<int64_t> g_missing, g_checked;   /* the slot's locations (network thread -> game thread) */
std::map<int64_t, int> g_loc_flags;       /* scouted locations' item flags (the souls, at connect) */
RandoSlotInfo g_info, g_pending;          /* g_info: what the game thread reads; g_pending: being filled */
int g_gen;                                /* Connected packets handled */
bool g_death_in;                          /* a death from another player, not taken yet */
std::string g_death_source;
struct Sent { std::string item, player; int flags; };
std::deque<Sent> g_sent;                  /* items this slot found for other players (network thread -> game thread) */
int g_sent_dropped;                       /* beyond SENT_KEEP waiting: counted, not kept */
const size_t SENT_KEEP = 64;

/* hints (see rando_track.h): the server's list for this slot, kept by the network thread */
RandoHints g_hints;
unsigned g_hints_serial;
std::string g_hint_key;                   /* "_read_hints_<team>_<slot>", watched since the Connected packet */
std::chrono::steady_clock::time_point g_asked;   /* when a hint was last asked for here */
const auto ANSWER_WINDOW = std::chrono::seconds(20);   /* the server's lines after an ask are its answer */

/* Hint Points (apworld data.py): items worth Hint Points Value percent of a hint each; the server can't add hint points,
   so this slot keeps the balance: server points + items x value% x cost - what it has spent itself, the last kept in the
   server's data storage (g_hp_key). A hint the server's own points can't pay for is made with CreateHints, which the
   server allows at no cost for this slot's own items, at the place slot data "hint_targets" names for the item. */
struct HintTarget { int player; int64_t location; };
std::map<int64_t, HintTarget> g_hint_targets;   /* item id -> where it is (slot data) */

/* The upgrade steps (rando.h rando_capacity): this release's, until the slot data gives the seed's own. */
static void steps_default(RandoSlotInfo *s)
{
    size_t k;
    for (k = 0; k < sizeof k_rando_health_steps / sizeof k_rando_health_steps[0]; k++) s->health_steps[k] = k_rando_health_steps[k];
    s->nhealth_steps = (int)k;
    for (k = 0; k < sizeof k_rando_can_steps / sizeof k_rando_can_steps[0]; k++) s->can_steps[k] = k_rando_can_steps[k];
    s->ncan_steps = (int)k;
}
/* a JSON list of numbers into steps (at most 16, each 1-9999); the count, or `keep` when it isn't one */
static int steps_parse(const std::string &v, int *steps, int keep)
{
    Json::Value list;
    Json::Reader reader;
    int n = 0;
    if (!reader.parse(v, list) || !list.isArray() || list.size() < 1 || list.size() > 16) return keep;
    for (const Json::Value &x : list) {
        if (!x.isNumeric() || x.asInt() < 1 || x.asInt() > 9999) return keep;
    }
    for (const Json::Value &x : list) steps[n++] = x.asInt();
    return n;
}
int g_hp_items;                                 /* Hint Points items received */
int g_hp_value = 25;                            /* percent of a hint each (slot data hint_points_value) */
int g_hp_spent;                                 /* points spent by CreateHints (data storage) */
std::string g_hp_key;                           /* "JSRF_hint_points_spent_<team>_<slot>" */

/* the server's points, what a hint costs, the bonus and the total, as rando_ap_hints shows them (under g_mu) */
void hint_points_now(int *server, int *cost, int *bonus, int *total)
{
    size_t locations = g_missing.size() + g_checked.size();
    int pct = lib_room_info.hint_cost;
    *server = AP_GetHintPoints();
    *cost = pct > 0 ? std::max(1, (int)(pct * 0.01 * (double)locations)) : 0;
    *bonus = (int)((int64_t)g_hp_items * g_hp_value * *cost / 100);
    *total = *server < 0 ? -1 : std::max(0, *server + *bonus - g_hp_spent);
}

void hints_reset()                        /* under g_mu */
{
    memset(&g_hints, 0, sizeof g_hints);
    g_hint_key.clear();
    g_hp_key.clear();
    g_hp_items = 0;
    g_hp_spent = 0;
    g_hints_serial++;
}

int item_index(int64_t id)
{
    for (size_t i = 0; i < sizeof k_rando_items / sizeof k_rando_items[0]; i++)
        if (k_rando_items[i].item == id) return (int)i;
    return -1;
}

int location_index(int64_t id)
{
    for (size_t i = 0; i < sizeof k_rando_locations / sizeof k_rando_locations[0]; i++)
        if (k_rando_locations[i].location == id) return (int)i;
    return -1;
}

/* the server's hint list (a JSON list of Hint objects: receiving_player, finding_player, location, item, found,
   entrance, item_flags, status), on the network thread: names looked up here, like APCpp does for its messages */
void hints_take(const std::string &json)
{
    Json::Value v;
    Json::CharReaderBuilder b;
    std::string err;
    std::unique_ptr<Json::CharReader> r(b.newCharReader());
    if (!r->parse(json.data(), json.data() + json.size(), &v, &err) || !v.isArray()) {
        fprintf(stderr, "[RANDO] the server's hint list could not be read (%s)\n", err.c_str());
        return;
    }
    int me = AP_GetPlayerID(), n = 0, mine = 0, here = 0, over = 0;
    static RandoHint list[RANDO_HINTS_MAX];
    for (const Json::Value &e : v) {
        if (!e.isObject()) continue;
        int recv = e.get("receiving_player", 0).asInt(), find = e.get("finding_player", 0).asInt();
        if (recv != me && find != me) continue;        /* the server only sends ours; just in case */
        if (n >= RANDO_HINTS_MAX) { over++; continue; }
        RandoHint &h = list[n++];
        memset(&h, 0, sizeof h);
        h.item = e.get("item", 0).asInt64();
        h.location = e.get("location", 0).asInt64();
        h.for_me = recv == me;
        h.in_my_world = find == me;
        h.found = e.get("found", false).asBool();
        h.status = (uint8_t)e.get("status", 0).asInt();
        h.flags = (uint8_t)e.get("item_flags", 0).asInt();
        h.item_index = (int16_t)(h.for_me ? item_index(h.item) : -1);
        h.loc_index = (int16_t)(h.in_my_world ? location_index(h.location) : -1);
        std::string item = h.item_index >= 0 ? k_rando_items[h.item_index].name : getItemName(getPlayer(0, recv).game, h.item);
        std::string where = h.loc_index >= 0 ? k_rando_locations[h.loc_index].name
                                             : getLocationName(getPlayer(0, find).game, h.location);
        std::string who = !h.for_me ? getPlayer(0, recv).alias : !h.in_my_world ? getPlayer(0, find).alias : std::string();
        snprintf(h.item_name, sizeof h.item_name, "%s", item.c_str());
        snprintf(h.location_name, sizeof h.location_name, "%s", where.c_str());
        snprintf(h.player, sizeof h.player, "%s", who.c_str());
        snprintf(h.entrance, sizeof h.entrance, "%s", e.get("entrance", "").asString().c_str());
        mine += h.for_me; here += h.in_my_world;
    }
    std::lock_guard<std::mutex> lock(g_mu);
    memcpy(g_hints.hint, list, sizeof list[0] * (size_t)n);
    g_hints.count = n;
    g_hints.on = 1;
    g_hints_serial++;
    fprintf(stderr, "[RANDO] hints: %d (%d for this slot, %d in its world)%s\n", n, mine, here,
            over ? ", more than the tracker keeps" : "");
}

/* "Dogenzaka Hill" (a JSON string) -> its index in k_rando_area_names, -1 if none */
int area_index(const std::string &json)
{
    size_t a = json.find('"'), b = json.rfind('"');
    if (a == std::string::npos || b <= a) return -1;
    std::string name = json.substr(a + 1, b - a - 1);
    for (int i = 0; i < RANDO_AREA_COUNT; i++)
        if (name == k_rando_area_names[i]) return i;
    return -1;
}

/* [1, 2, 6] (a JSON list of character ids) -> roster bits */
uint32_t char_mask(const std::string &json)
{
    uint32_t mask = 0;
    const char *p = json.c_str();
    while (*p) {
        if (*p >= '0' && *p <= '9') {
            char *end;
            long c = strtol(p, &end, 10);
            if (c >= 0 && c < 24) mask |= 1u << c;
            p = end;
        } else p++;
    }
    return mask;
}

std::string trim(const std::string &s)
{
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
}

extern "C" int rando_ap_init(const char *data_dir)
{
    std::filesystem::path dir = std::filesystem::u8path(data_dir ? data_dir : ".");
    std::filesystem::path file = dir / "archipelago.txt";
    std::ifstream in(file);
    std::string line, offline;
    g_server.clear(); g_slot.clear(); g_password.clear();
    rando_local_missing_clear();
    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_next_index = 0;
        g_received.clear();
        g_sent.clear(); g_sent_dropped = 0;
    }
    if (!in) {
        fprintf(stderr, "[RANDO] no %s: not connecting to Archipelago\n", file.u8string().c_str());
        return 0;
    }
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        if (key == "server") g_server = value;
        else if (key == "slot") g_slot = value;
        else if (key == "password") g_password = value;
        else if (key == "offline") offline = value;
    }
    if (!offline.empty()) {                       /* Play Offline: the seed made in the game, no server */
        std::error_code ec;
        std::filesystem::create_directories(dir / "ap-cache", ec);   /* rando_checks.c keeps its progress file there */
        if (rando_local_init(dir.u8string().c_str(), offline.c_str())) return 1;
        fprintf(stderr, "[RANDO] the offline seed %s could not be read: not playing it\n", offline.c_str());
        return 0;
    }
    if (g_server.empty() || g_slot.empty()) {
        fprintf(stderr, "[RANDO] %s needs server= and slot=: not connecting\n", file.u8string().c_str());
        return 0;
    }
    std::error_code ec;
    datapkg_cache_dir = dir / "ap-cache";
    std::filesystem::create_directories(datapkg_cache_dir, ec);
    AP_Init(g_server.c_str(), RANDO_GAME, g_slot.c_str(), g_password.c_str());
    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_missing.clear(); g_checked.clear();
        memset(&g_info, 0, sizeof g_info);
        g_info.start_area = -1;
    }
    /* The Connected packet: item clear first, then checked and missing locations, then the slot data, then
       "connected" (APCpp handles it on its own thread, in that order). */
    AP_SetItemClearCallback([] {
        std::lock_guard<std::mutex> lock(g_mu);
        g_next_index = 0;                 /* the server sends the whole list again */
        g_received.clear();
        g_missing.clear(); g_checked.clear();
        g_loc_flags.clear();
        g_info.ready = 0;                 /* until the packet is fully handled */
        memset(&g_pending, 0, sizeof g_pending);
        g_pending.start_area = -1;
        g_pending.start_chars = RANDO_START_CHARS_DEFAULT;
        g_pending.character_unlocks = -1;
        g_pending.base_health = RANDO_BASE_HEALTH;
        g_pending.base_cans = RANDO_BASE_CANS;
        steps_default(&g_pending);
        hints_reset();
    });
    AP_SetLocationMissingCallback([](int64_t loc) {
        std::lock_guard<std::mutex> lock(g_mu);
        g_missing.insert(loc);
    });
    AP_SetConnectedCallback([] {
        std::string key = "_read_hints_" + std::to_string(ap_player_team) + "_" + std::to_string(AP_GetPlayerID());
        std::string hp_key = "JSRF_hint_points_spent_" + std::to_string(ap_player_team) + "_" + std::to_string(AP_GetPlayerID());
        {
            std::lock_guard<std::mutex> lock(g_mu);
            g_hint_key = key;
            g_hp_key = hp_key;
        }
        AP_GetAndNotifyRaw(key);          /* the list now (Retrieved) and on every change (SetReply) */
        AP_GetAndNotifyRaw(hp_key);       /* the Hint Points spent here (null until the first) */
        {   /* what the souls not yet found hold, for their glow (rando_soul_glow): scouted, no hints made. Only this
               slot's own locations: the server takes none it doesn't know */
            std::set<int64_t> souls;
            {
                std::lock_guard<std::mutex> lock(g_mu);
                for (size_t i = 0; i < RANDO_SOUL_CHECKS; i++)
                    if (g_missing.count(k_rando_soul_checks[i].location)) souls.insert(k_rando_soul_checks[i].location);
            }
            if (!souls.empty()) AP_SendLocationScouts(souls, 0);
        }
        std::lock_guard<std::mutex> lock(g_mu);
        g_pending.team = ap_player_team;
        g_pending.slot_id = AP_GetPlayerID();
        snprintf(g_pending.seed, sizeof g_pending.seed, "%s", lib_room_info.seed_name.c_str());
        g_pending.gen = ++g_gen;
        g_pending.ready = 1;
        g_info = g_pending;
        fprintf(stderr, "[RANDO] slot %d team %d seed %s: %zu locations to find, %zu found; start area %d, "
                "characters 0x%X, tags %d, character unlocks %d; goal %s, souls %d, tags %d, challenges %d, jets %d\n",
                g_info.slot_id, g_info.team, g_info.seed, g_missing.size(), g_checked.size(), g_info.start_area,
                g_info.start_chars, g_info.include_tags, g_info.character_unlocks, g_info.goal_jets ? "jet ranks" : "Gouji",
                g_info.souls_required, g_info.tags_needed, g_info.challenges_needed, g_info.jets_needed);
    });
    AP_SetItemRecvFlagsCallback([](int64_t item, bool notify, int flags, int finder, int64_t location) {
        std::string name = getItemName(RANDO_GAME, item);   /* on APCpp's own thread, like its writes */
        /* who it came from: the starting inventory (location -2), the server (-1: /send, !getitem), this slot, or
           another player (by the name they connected with) */
        int from = location == -2 ? RANDO_FROM_START : location < 0 ? RANDO_FROM_SERVER
                 : finder == AP_GetPlayerID() ? RANDO_FROM_OWN : RANDO_FROM_PLAYER;
        std::string who = from == RANDO_FROM_PLAYER ? getPlayer(0, finder).alias : std::string();
        if (from == RANDO_FROM_PLAYER && who.empty()) from = RANDO_FROM_SERVER;
        std::lock_guard<std::mutex> lock(g_mu);
        g_received.push_back({g_next_index++, item, notify, flags, from, name, who});
        { int k = item_index(item);
          if (k >= 0 && k_rando_items[k].kind == RANDO_ITEM_HINT_POINTS) { g_hp_items++; g_hints_serial++; } }
    });
    AP_SetLocationInfoCallback([](std::vector<AP_NetworkItem> items) {   /* the souls' scout */
        std::lock_guard<std::mutex> lock(g_mu);
        for (const AP_NetworkItem &it : items) g_loc_flags[it.location] = it.flags;
        fprintf(stderr, "[RANDO] scouted %zu soul locations (for their glow)\n", items.size());
    });
    AP_SetLocationCheckedCallback([](int64_t loc) {   /* on Connected, and on each RoomUpdate after a check */
        std::lock_guard<std::mutex> lock(g_mu);
        g_checked.insert(loc);
        g_missing.erase(loc);
    });
    AP_SetRetrievedCallback([](std::string key, std::string json) {
        {
            std::lock_guard<std::mutex> lock(g_mu);
            if (key == g_hp_key && !key.empty()) {
                g_hp_spent = atoi(json.c_str());   /* "null" (never spent) reads 0 */
                g_hints_serial++;
                fprintf(stderr, "[RANDO] hint points spent by this slot (kept on the server): %d\n", g_hp_spent);
                return;
            }
            if (key != g_hint_key) return;
        }
        hints_take(json);
    });
    AP_RegisterSetReplyCallback([](AP_SetReply r) {
        {
            std::lock_guard<std::mutex> lock(g_mu);
            if (!r.value) return;
            if (r.key == g_hp_key && !r.key.empty()) {
                g_hp_spent = atoi(static_cast<std::string *>(r.value)->c_str());
                g_hints_serial++;
                return;
            }
            if (r.key != g_hint_key) return;
        }
        hints_take(*static_cast<std::string *>(r.value));
    });
    AP_SetLoggingCallback([](std::string s) { fprintf(stderr, "[AP] %s\n", s.c_str()); });
    /* The server's messages (APCpp's thread). Kept: an item this slot found going to another player. APCpp already
       leaves out the ones that come to us (those arrive as received items). */
    AP_SetMessageCallback([](const AP_Message &m) {
        /* the answer to a hint asked here: the hint itself (the item asked for, wherever it is), then maybe a line
           of the server's own ("Hint was previously used ...", "You can't afford the hint ...") */
        if ((m.type == AP_MessageType::Plaintext && m.json_type == "CommandResult") || m.type == AP_MessageType::Hint) {
            std::lock_guard<std::mutex> lock(g_mu);
            if (std::chrono::steady_clock::now() - g_asked > ANSWER_WINDOW) return;
            std::string line = m.text;
            if (m.type == AP_MessageType::Hint) {
                const AP_HintMessage &h = static_cast<const AP_HintMessage &>(m);
                if (!g_hints.asking[0] || h.item != g_hints.asking) return;
                std::string me = getPlayer(0, AP_GetPlayerID()).alias;
                line = h.item + (h.checked ? " was found at " : " is at ") + h.location +
                       (h.sendPlayer == me ? " in your world." : " in " + h.sendPlayer + "'s world.");
            }
            std::string answer = g_hints.asking[0] ? line : std::string(g_hints.answer) + " " + line;
            snprintf(g_hints.answer, sizeof g_hints.answer, "%s", answer.c_str());
            g_hints.asking[0] = 0;
            g_hints_serial++;
            fprintf(stderr, "[RANDO] hint answer: %s\n", line.c_str());
            return;
        }
        if (m.type != AP_MessageType::ItemSend) return;
        const AP_ItemSendMessage &s = static_cast<const AP_ItemSendMessage &>(m);
        if (s.cheat || s.sendSlot != AP_GetPlayerID() || s.recvSlot == s.sendSlot) return;
        fprintf(stderr, "[RANDO] sent %s to %s (location %lld)\n", s.item.c_str(), s.recvPlayer.c_str(),
                (long long)s.location);
        std::lock_guard<std::mutex> lock(g_mu);
        if (g_sent.size() < SENT_KEEP) g_sent.push_back({s.item, s.recvPlayer, s.flags});
        else g_sent_dropped++;
    });
    /* The jsrf apworld's slot data (on APCpp's thread, inside the Connected packet). */
    AP_RegisterSlotDataRawCallback("starting_area", [](std::string v) {
        std::lock_guard<std::mutex> lock(g_mu);
        g_pending.start_area = area_index(v);
    });
    AP_RegisterSlotDataRawCallback("start_characters", [](std::string v) {
        std::lock_guard<std::mutex> lock(g_mu);
        uint32_t m = char_mask(v);
        if (m) g_pending.start_chars = m;
    });
    AP_RegisterSlotDataIntCallback("include_tags", [](int v) { std::lock_guard<std::mutex> lock(g_mu); g_pending.include_tags = v; });
    AP_RegisterSlotDataIntCallback("character_unlocks", [](int v) { std::lock_guard<std::mutex> lock(g_mu); g_pending.character_unlocks = v; });
    AP_RegisterSlotDataIntCallback("tape_items", [](int v) { std::lock_guard<std::mutex> lock(g_mu); g_pending.tape_items = v; });
    AP_RegisterSlotDataRawCallback("goal", [](std::string v) {
        std::lock_guard<std::mutex> lock(g_mu);
        g_pending.goal_jets = v.find("jet") != std::string::npos;
    });
    AP_RegisterSlotDataIntCallback("souls_required", [](int v) { std::lock_guard<std::mutex> lock(g_mu); g_pending.souls_required = v; });
    AP_RegisterSlotDataIntCallback("tags_needed", [](int v) { std::lock_guard<std::mutex> lock(g_mu); g_pending.tags_needed = v; });
    AP_RegisterSlotDataIntCallback("challenges_needed", [](int v) { std::lock_guard<std::mutex> lock(g_mu); g_pending.challenges_needed = v; });
    AP_RegisterSlotDataIntCallback("jets_needed", [](int v) { std::lock_guard<std::mutex> lock(g_mu); g_pending.jets_needed = v; });
    AP_RegisterSlotDataIntCallback("death_link", [](int v) { std::lock_guard<std::mutex> lock(g_mu); g_pending.death_link = v; });
    AP_RegisterSlotDataIntCallback("base_health", [](int v) { std::lock_guard<std::mutex> lock(g_mu); if (v > 0 && v < 10000) g_pending.base_health = v; });
    AP_RegisterSlotDataIntCallback("base_cans", [](int v) { std::lock_guard<std::mutex> lock(g_mu); if (v > 0 && v < 1000) g_pending.base_cans = v; });
    AP_RegisterSlotDataIntCallback("health_upgrades", [](int v) { std::lock_guard<std::mutex> lock(g_mu); g_pending.health_upgrades = v < 0 ? 0 : v; });
    AP_RegisterSlotDataIntCallback("can_upgrades", [](int v) { std::lock_guard<std::mutex> lock(g_mu); g_pending.can_upgrades = v < 0 ? 0 : v; });
    AP_RegisterSlotDataRawCallback("health_steps", [](std::string v) {   /* [11, 28, ...]: the max with 0, 1 ... upgrades */
        std::lock_guard<std::mutex> lock(g_mu);
        g_pending.nhealth_steps = steps_parse(v, g_pending.health_steps, g_pending.nhealth_steps);
    });
    AP_RegisterSlotDataRawCallback("can_steps", [](std::string v) {
        std::lock_guard<std::mutex> lock(g_mu);
        g_pending.ncan_steps = steps_parse(v, g_pending.can_steps, g_pending.ncan_steps);
    });
    AP_RegisterSlotDataIntCallback("hint_points_value", [](int v) {
        std::lock_guard<std::mutex> lock(g_mu);
        g_hp_value = v > 0 ? v : 25;
    });
    AP_RegisterSlotDataRawCallback("hint_targets", [](std::string v) {   /* [[item, player, location], ...] */
        Json::Value list;
        Json::Reader reader;
        std::lock_guard<std::mutex> lock(g_mu);
        g_hint_targets.clear();
        if (!reader.parse(v, list) || !list.isArray()) return;
        for (const Json::Value &t : list)
            if (t.isArray() && t.size() == 3)
                g_hint_targets[t[0].asInt64()] = HintTarget{t[1].asInt(), t[2].asInt64()};
        fprintf(stderr, "[RANDO] hint targets: %zu of this slot's items\n", g_hint_targets.size());
    });
    AP_RegisterSlotDataRawCallback("hint_points_items", [](std::string) {});
    AP_RegisterSlotDataRawCallback("release", [](std::string v) {    /* JSON text: "1.0a" with its quotes */
        std::string r;
        for (char c : v) if (c != '"' && c != ' ' && c != '\n' && c != '\r') r += c;
        std::lock_guard<std::mutex> lock(g_mu);
        snprintf(g_pending.release, sizeof g_pending.release, "%s", r.c_str());
    });
    /* Death Link: APCpp turns it on from the slot data's death_link (it adds the DeathLink tag itself). */
    AP_SetDeathLinkSupported(true);
    AP_SetDeathLinkRecvCallback([](std::string source, std::string cause) {
        std::lock_guard<std::mutex> lock(g_mu);
        g_death_in = true;
        g_death_source = source;
        fprintf(stderr, "[RANDO] Death Link from %s: %s\n", source.c_str(), cause.c_str());
    });
    /* The rest is not used here yet; known so APCpp does not warn. */
    for (const char *key : {"include_jet_ranks", "include_mystery_tapes", "include_rival_battles",
                            "include_street_challenges", "souls_in_pool"})
        AP_RegisterSlotDataRawCallback(key, [](std::string) {});
    AP_Start();
    fprintf(stderr, "[RANDO] connecting to Archipelago at %s as %s\n", g_server.c_str(), g_slot.c_str());
    return 1;
}

/* Disconnects and forgets everything (APCpp's AP_Shutdown); rando_ap_init may follow. */
extern "C" void rando_ap_stop(void)
{
    if (rando_local_on()) { rando_local_stop(); return; }
    AP_Shutdown();
    std::lock_guard<std::mutex> lock(g_mu);
    g_next_index = 0;
    g_received.clear();
    g_sent.clear(); g_sent_dropped = 0;
    g_missing.clear(); g_checked.clear();
    g_info.ready = 0;
    g_death_in = false;
    hints_reset();
    fprintf(stderr, "[RANDO] Archipelago connection stopped\n");
}

extern "C" int rando_ap_status(void)
{
    if (rando_local_on()) return rando_local_status();
    switch (AP_GetConnectionStatus()) {
    case AP_ConnectionStatus::Authenticated: return RANDO_AP_IN;
    case AP_ConnectionStatus::Connected: return RANDO_AP_CONNECTING;
    case AP_ConnectionStatus::ConnectionRefused: return RANDO_AP_REFUSED;
    default: return RANDO_AP_OFF;
    }
}

extern "C" void rando_ap_send(const int64_t *locations, int count)
{
    if (rando_local_on()) { rando_local_send(locations, count); return; }
    if (count <= 0) return;
    std::set<int64_t> s(locations, locations + count);
    AP_SendItem(s);
}

extern "C" int rando_ap_location_flags(int64_t location)
{
    if (rando_local_on()) return rando_local_location_flags(location);
    std::lock_guard<std::mutex> lock(g_mu);
    auto it = g_loc_flags.find(location);
    if (it == g_loc_flags.end() || g_checked.count(location)) return -1;   /* found already: nothing to show */
    return it->second;
}

extern "C" int rando_ap_next(int *index, int64_t *item, int *notify, int *flags, int *from, char *finder, size_t finder_size,
                             char *name, size_t name_size)
{
    if (rando_local_on()) return rando_local_next(index, item, notify, flags, from, finder, finder_size, name, name_size);
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_received.empty()) return 0;
    const Received &r = g_received.front();
    *index = r.index;
    *item = r.item;
    *notify = r.notify ? 1 : 0;
    *flags = r.flags;
    *from = r.from;
    snprintf(finder, finder_size, "%s", r.finder.c_str());
    snprintf(name, name_size, "%s", r.name.c_str());
    g_received.pop_front();
    return 1;
}

extern "C" int rando_ap_next_sent(char *item, size_t item_size, char *player, size_t player_size, int *flags, int *dropped)
{
    if (rando_local_on()) return rando_local_next_sent(item, item_size, player, player_size, flags, dropped);
    std::lock_guard<std::mutex> lock(g_mu);
    *dropped = g_sent_dropped;
    g_sent_dropped = 0;
    if (g_sent.empty()) return 0;
    snprintf(item, item_size, "%s", g_sent.front().item.c_str());
    snprintf(player, player_size, "%s", g_sent.front().player.c_str());
    *flags = g_sent.front().flags;
    g_sent.pop_front();
    return 1;
}

extern "C" void rando_ap_slot_info(RandoSlotInfo *out)
{
    if (rando_local_on()) { rando_local_slot_info(out); return; }
    std::lock_guard<std::mutex> lock(g_mu);
    *out = g_info;
}

extern "C" void rando_ap_location_states(const int64_t *locations, uint8_t *state, int count)
{
    if (rando_local_on()) { rando_local_location_states(locations, state, count); return; }
    std::lock_guard<std::mutex> lock(g_mu);
    for (int i = 0; i < count; i++)
        state[i] = g_checked.count(locations[i]) ? RANDO_LOC_CHECKED : g_missing.count(locations[i]) ? RANDO_LOC_MISSING
                 : RANDO_LOC_NONE;
}

extern "C" void rando_ap_goal(void) { if (rando_local_on()) rando_local_goal(); else AP_StoryComplete(); }

extern "C" void rando_ap_death_send(const char *cause) { if (!rando_local_on()) AP_DeathLinkSend(cause ? cause : ""); }

extern "C" int rando_ap_death_take(char *source, size_t size)
{
    if (rando_local_on()) return 0;
    std::lock_guard<std::mutex> lock(g_mu);
    if (!g_death_in) return 0;
    g_death_in = false;
    AP_DeathLinkClear();
    snprintf(source, size, "%s", g_death_source.c_str());
    return 1;
}

extern "C" const char *rando_ap_slot(void) { return rando_local_on() ? rando_local_slot() : g_slot.c_str(); }
extern "C" const char *rando_ap_server(void) { return rando_local_on() ? rando_local_server() : g_server.c_str(); }

extern "C" unsigned rando_ap_hints(RandoHints *out)
{
    if (rando_local_on()) return rando_local_hints(out);
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_hints.asking[0] && std::chrono::steady_clock::now() - g_asked > ANSWER_WINDOW) {
        snprintf(g_hints.answer, sizeof g_hints.answer, "No answer from the server about %s. Try again in a moment.",
                 g_hints.asking);
        g_hints.asking[0] = 0;
        g_hints_serial++;
    }
    *out = g_hints;
    /* the server's get_hint_cost: hint_cost percent of the slot's locations, at least 1 (0 percent: free); points:
       the server's plus this slot's Hint Points balance */
    hint_points_now(&out->server_points, &out->cost, &out->bonus_points, &out->points);
    out->bonus_items = g_hp_items;
    out->bonus_value = g_hp_value;
    out->spent = g_hp_spent;
    if (!g_info.ready) out->on = 0;
    return g_hints_serial;
}

extern "C" int rando_ap_hint(const char *item_name)
{
    if (rando_local_on()) return rando_local_hint(item_name);
    int server, cost, bonus, total, own = 0, status = 30;
    HintTarget where{0, 0};
    std::string spend_key;
    if (!item_name || !*item_name || AP_GetConnectionStatus() != AP_ConnectionStatus::Authenticated) return 0;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (!g_info.ready) return 0;
        snprintf(g_hints.asking, sizeof g_hints.asking, "%s", item_name);
        g_hints.answer[0] = 0;
        g_asked = std::chrono::steady_clock::now();
        g_hints_serial++;
        /* The server's points pay when they can (its !hint takes them). Otherwise the whole balance may: the hint is
           made with CreateHints (no cost on the server) and its cost counted as spent here. */
        hint_points_now(&server, &cost, &bonus, &total);
        if (cost > 0 && server >= 0 && server < cost && total >= cost && !g_hp_key.empty()) {
            for (size_t i = 0; i < sizeof k_rando_items / sizeof k_rando_items[0]; i++)
                if (!strcmp(k_rando_items[i].name, item_name)) {
                    auto t = g_hint_targets.find(k_rando_items[i].item);
                    if (t != g_hint_targets.end()) {
                        where = t->second;
                        own = 1;
                        status = 30;   /* priority, as the server's !hint gives any item that isn't a trap */
                    }
                    break;
                }
            if (own) {
                g_hp_spent += cost;          /* at once, so a second click can't spend it again; the SetReply confirms */
                spend_key = g_hp_key;
            }
        }
    }
    if (own) {
        fprintf(stderr, "[RANDO] hint paid from the Hint Points balance (%d of %d; server %d, bonus %d): %s at %lld "
                "in player %d's world\n", cost, total, server, bonus, item_name, (long long)where.location, where.player);
        AP_CreateHints(where.player, std::vector<int64_t>{where.location}, status);
        AP_DataStorageAddInt(spend_key, cost);
        return 1;
    }
    fprintf(stderr, "[RANDO] asking the server for a hint: %s\n", item_name);
    AP_Say(std::string("!hint ") + item_name);
    return 1;
}

/* the game thread's cheap check: a number that changes whenever the hints do */
extern "C" unsigned rando_ap_hints_serial(void)
{
    if (rando_local_on()) return rando_local_hints_serial();
    std::lock_guard<std::mutex> lock(g_mu);
    return g_hints_serial;
}

/* bits[i] (i: index in k_rando_locations) for the places in this world that hold a hinted item not found yet */
extern "C" int rando_ap_hinted_places(uint8_t *bits, int count)
{
    if (rando_local_on()) return rando_local_hinted_places(bits, count);
    int n = 0;
    std::lock_guard<std::mutex> lock(g_mu);
    memset(bits, 0, (size_t)(count + 7) / 8);
    if (!g_info.ready) return 0;
    for (int k = 0; k < g_hints.count; k++) {
        const RandoHint &h = g_hints.hint[k];
        if (!h.in_my_world || h.found || h.loc_index < 0 || h.loc_index >= count) continue;
        bits[h.loc_index >> 3] |= (uint8_t)(1u << (h.loc_index & 7));
        n++;
    }
    return n;
}
