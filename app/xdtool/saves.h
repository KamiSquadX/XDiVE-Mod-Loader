#pragma once
// Steam (PC) save import. Both versions store each save slot as the same base64 text, under a key name
// MD5("LOCAL-<slot>-<player id>") (upper-case hex). On PC the player id is the SteamID64 and every slot is a file
// named by its key; on Android the slots are PlayerPrefs strings in shared_prefs and the id is the game's own
// (the Google Play player id, or "00000" when not signed in). LOCAL-BRIEF-<id> is the slot list shown in the game.
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace saves {
extern const char* const kSlots[6];   // AUTO_SAVE, SAVE_DATA_1 .. SAVE_DATA_5
std::string slotKey(const std::string& slot, const std::string& playerId);

// slot: empty when the Steam account is not known (the user then picks the target slot)
struct SlotInfo { std::string slot, key, file; double exp = 0, playTime = 0, stage = 0, saveTime = 0; bool listed = false; };
struct Steam {
    std::string steamId, error, note; bool matched = false; int files = 0;
    std::vector<SlotInfo> slots;            // slots that have a save file
    std::string briefJson;                  // the PC slot list (JSON)
};
// Reads the PC save files under <dir> (any depth). The Steam account comes from <userId> (a SteamID64 found before), a folder named
// by the account number, or else is worked out from the slot list's file name (see findSteamId).
Steam readSteam(const std::string& dir, const std::string& userId);
std::string steamJson(const Steam& s, bool androidKeysKnown);

// Copies the chosen saves into the game's PlayerPrefs XML text. androidKeys: slot name (and "BRIEF") -> key.
// Each choice is a slot name (same slot, needs the Steam account) or "<file name>><target slot>".
int applyToPrefs(const Steam& s, const std::vector<std::string>& slots, const std::map<std::string, std::string>& androidKeys, std::string& xml,
                 const std::function<void(const std::string&)>& log);
std::string prefString(const std::string& xml, const std::string& name);   // decoded value, empty if missing
std::vector<std::string> prefTexts(const std::string& xml);              // every stored string value as text (base64 + UTF-16 decoded, non-ASCII dropped)
}  // namespace saves
