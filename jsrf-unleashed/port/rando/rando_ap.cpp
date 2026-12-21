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
 * slot's unchecked locations, and "the Connected packet is fully handled". */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <system_error>
#include "Archipelago.h"
extern "C" {
#include "rando/rando.h"
#include "rando/rando_tables.h"
}

extern std::filesystem::path datapkg_cache_dir;          /* APCpp: where it keeps the item name lists */
extern int ap_player_team;                               /* APCpp: our team, from the Connected packet */
extern AP_RoomInfo lib_room_info;                        /* APCpp: the RoomInfo packet (AP_GetRoomInfo refuses it until
                                                            the Connected packet has been handled) */
std::string getItemName(std::string game, int64_t id);   /* APCpp */
AP_NetworkPlayer getPlayer(int team, int slot);          /* APCpp: a slot's player (team ignored) */

namespace {
struct Received { int index; int64_t item; bool notify; int flags, from; std::string name, finder; };
std::mutex g_mu;
std::deque<Received> g_received;          /* network thread -> game thread */
int g_next_index;                         /* network thread: the next item's place in the server's list */
std::string g_server, g_slot, g_password;
std::set<int64_t> g_missing, g_checked;   /* the slot's locations (network thread -> game thread) */
RandoSlotInfo g_info, g_pending;          /* g_info: what the game thread reads; g_pending: being filled */
int g_gen;                                /* Connected packets handled */
bool g_death_in;                          /* a death from another player, not taken yet */
std::string g_death_source;
struct Sent { std::string item, player; int flags; };
std::deque<Sent> g_sent;                  /* items this slot found for other players (network thread -> game thread) */
int g_sent_dropped;                       /* beyond SENT_KEEP waiting: counted, not kept */
const size_t SENT_KEEP = 64;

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
    std::string line;
    g_server.clear(); g_slot.clear(); g_password.clear();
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
        g_info.ready = 0;                 /* until the packet is fully handled */
        memset(&g_pending, 0, sizeof g_pending);
        g_pending.start_area = -1;
        g_pending.start_chars = RANDO_START_CHARS_DEFAULT;
        g_pending.character_unlocks = -1;
    });
    AP_SetLocationMissingCallback([](int64_t loc) {
        std::lock_guard<std::mutex> lock(g_mu);
        g_missing.insert(loc);
    });
    AP_SetConnectedCallback([] {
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
    });
    AP_SetLocationCheckedCallback([](int64_t loc) {   /* on Connected, and on each RoomUpdate after a check */
        std::lock_guard<std::mutex> lock(g_mu);
        g_checked.insert(loc);
        g_missing.erase(loc);
    });
    AP_SetLoggingCallback([](std::string s) { fprintf(stderr, "[AP] %s\n", s.c_str()); });
    /* The server's messages (APCpp's thread). Kept: an item this slot found going to another player. APCpp already
       leaves out the ones that come to us (those arrive as received items). */
    AP_SetMessageCallback([](const AP_Message &m) {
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
    AP_Shutdown();
    std::lock_guard<std::mutex> lock(g_mu);
    g_next_index = 0;
    g_received.clear();
    g_sent.clear(); g_sent_dropped = 0;
    g_missing.clear(); g_checked.clear();
    g_info.ready = 0;
    g_death_in = false;
    fprintf(stderr, "[RANDO] Archipelago connection stopped\n");
}

extern "C" int rando_ap_status(void)
{
    switch (AP_GetConnectionStatus()) {
    case AP_ConnectionStatus::Authenticated: return RANDO_AP_IN;
    case AP_ConnectionStatus::Connected: return RANDO_AP_CONNECTING;
    case AP_ConnectionStatus::ConnectionRefused: return RANDO_AP_REFUSED;
    default: return RANDO_AP_OFF;
    }
}

extern "C" void rando_ap_send(const int64_t *locations, int count)
{
    if (count <= 0) return;
    std::set<int64_t> s(locations, locations + count);
    AP_SendItem(s);
}

extern "C" int rando_ap_next(int *index, int64_t *item, int *notify, int *flags, int *from, char *finder, size_t finder_size,
                             char *name, size_t name_size)
{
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
    std::lock_guard<std::mutex> lock(g_mu);
    *out = g_info;
}

extern "C" void rando_ap_location_states(const int64_t *locations, uint8_t *state, int count)
{
    std::lock_guard<std::mutex> lock(g_mu);
    for (int i = 0; i < count; i++)
        state[i] = g_checked.count(locations[i]) ? RANDO_LOC_CHECKED : g_missing.count(locations[i]) ? RANDO_LOC_MISSING
                 : RANDO_LOC_NONE;
}

extern "C" void rando_ap_goal(void) { AP_StoryComplete(); }

extern "C" void rando_ap_death_send(const char *cause) { AP_DeathLinkSend(cause ? cause : ""); }

extern "C" int rando_ap_death_take(char *source, size_t size)
{
    std::lock_guard<std::mutex> lock(g_mu);
    if (!g_death_in) return 0;
    g_death_in = false;
    AP_DeathLinkClear();
    snprintf(source, size, "%s", g_death_source.c_str());
    return 1;
}

extern "C" const char *rando_ap_slot(void) { return g_slot.c_str(); }
extern "C" const char *rando_ap_server(void) { return g_server.c_str(); }
