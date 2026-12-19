// L4D2 Versus Addon Installer - core logic (no GUI).
#pragma once
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace l4d2 {
// L4D2 Versus Addon Installer - core logic (no GUI).
#pragma once
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace l4d2 {

namespace fs = std::filesystem;
using LogFn = std::function<void(const std::string&)>;

// ---- config (flat JSON object of strings) --------------------------------
fs::path configFilePath();  // %LOCALAPPDATA%\L4D2VersusDownloader\l4d2_config.json
std::map<std::string, std::string> parseFlatJson(const std::string& text);
std::string writeFlatJson(const std::map<std::string, std::string>& m);
std::map<std::string, std::string> loadConfig(const fs::path& file);
bool saveConfig(const fs::path& file, std::map<std::string, std::string> cfg);

// ---- workshop ids ----------------------------------------------------------
// "https://steamcommunity.com/sharedfiles/filedetails/?id=123" or "123" -> "123"
std::string extractWorkshopId(const std::string& input);
// One entry per line; invalid lines skipped, duplicates removed (order kept).
std::vector<std::string> parseModIds(const std::string& text);

// ---- processes ---------------------------------------------------------------
struct ProcResult {
    bool started = false;
    int exitCode = -1;
    bool ok() const { return started && exitCode == 0; }
};
// argv[0] is the program. showConsole=true gives the child its own visible
// console (needed so SteamCMD can ask for a password / Steam Guard code).
ProcResult runProcess(const std::vector<std::string>& argv, bool showConsole);

// ---- game folder -------------------------------------------------------------
bool isValidGameDir(const fs::path& l4d2Dir);          // contains bin/vpk.exe
fs::path platformVpk(const fs::path& l4d2Dir);         // <dir>/platform/pak01_dir.vpk
fs::path platformBackup(const fs::path& l4d2Dir);      // ...pak01_dir.vpk.backup

// Auto-detection. normalizeGameDir accepts the game folder itself, its platform /
// left4dead2 / bin subfolder, a Steam library root, or steamapps/common; returns the
// real "Left 4 Dead 2" folder or an empty path.
fs::path normalizeGameDir(const fs::path& picked);
// Lenient version used by the GUI: also accepts a folder named "platform" (or one that
// contains a "platform" folder) even when bin/vpk.exe can't be found next to it.
// Returns the game root (the platform folder's parent) or an empty path.
fs::path resolveGameDir(const fs::path& picked);
// bin/vpk.exe under the game root (falls back to a shallow search); empty if missing.
fs::path findVpkExe(const fs::path& gameRoot);
// Paths of "path" entries in a Steam libraryfolders.vdf.
std::vector<fs::path> parseLibraryFolders(const std::string& vdfText);
// Looks through the given Steam install roots (and the libraries they list).
std::vector<fs::path> findGameDirsIn(const std::vector<fs::path>& steamRoots);
// Registry, default locations and every drive; all valid installs found.
std::vector<fs::path> findGameDirs();

// ---- steamcmd -----------------------------------------------------------------
// Returns empty path if not found.
fs::path findSteamcmd();
// findSteamcmd(), else tries `winget install Valve.SteamCMD` (Windows only).
fs::path ensureSteamcmd(const LogFn& log);

// ---- install -------------------------------------------------------------------
enum class PackMode { Replace, Merge };

// One thing to install: a Steam Workshop item, or a file downloaded from another
// site (.vpk, or a .zip/.7z/.rar that contains a .vpk or loose game files).
struct ModSource {
    std::string id;      // Workshop item id; empty for local files
    fs::path file;       // local file; empty for Workshop items
    std::string title;   // display name (may be empty)
    std::string desc;    // Workshop description (BBCode stripped later by the UI)
    long long fileSize = 0;  // bytes, 0 if unknown
    bool isWorkshop() const { return !id.empty(); }
    std::string label() const;  // title, else file name, else "Workshop item <id>"
};

enum class ModState { Queued, Downloading, Unpacking, Done, Failed };
struct Progress {
    int modIndex = -1;            // index into InstallOptions::mods, or -1 for overall
    ModState state = ModState::Queued;
    double fraction = -1;         // overall progress 0..1, or -1 = unchanged
    std::string stage;            // short status line, empty = unchanged
    std::string note;             // per-mod detail (e.g. why it failed)
};
using ProgressFn = std::function<void(const Progress&)>;

struct InstallOptions {
    fs::path l4d2Dir;
    fs::path steamcmd;              // only needed when a Workshop item is in the list
    std::string username;           // Steam account that owns L4D2 (Workshop items only)
    std::vector<ModSource> mods;    // installed in order; later ones win on file clashes
    PackMode mode = PackMode::Replace;
    fs::path workDir;               // temp dir; default: <temp>/l4d2_temp_download
    ProgressFn progress;            // optional
};

// ---- steam workshop lookups (no API key needed) --------------------------------
struct WorkshopInfo {
    std::string id, title, desc;
    long long fileSize = 0;
    int fileType = 0;   // 0 = normal item, 2 = collection
    int appId = 0;      // game the item belongs to (550 = Left 4 Dead 2)
    bool found = false;
    bool isCollection() const { return fileType == 2; }
};
// Parsers for the Steam Web API replies (exposed for testing).
std::vector<WorkshopInfo> parsePublishedFileDetails(const std::string& json);
std::vector<std::string> parseCollectionChildren(const std::string& json);
// Network calls (Windows only; return false + err elsewhere / on failure).
bool fetchWorkshopInfo(const std::vector<std::string>& ids, std::vector<WorkshopInfo>& out,
                       std::string& err);
bool fetchCollectionChildren(const std::string& collectionId, std::vector<std::string>& out,
                             std::string& err);

// ---- local files from other sites (GameBanana, GameMaps, ModDB, ...) ---------------
bool isSupportedModFile(const fs::path& file);  // .vpk .zip .7z .rar
struct LocalContent {
    std::vector<fs::path> vpks;       // packed addons found (already inside stageDir)
    std::vector<fs::path> looseDirs;  // folders holding loose game files (models/, maps/, ...)
    std::string error;
};
LocalContent prepareLocalFile(const fs::path& file, const fs::path& stageDir, const LogFn& log);

// Finds the downloaded .vpk (or renames *_legacy.bin to <id>.vpk). Empty if none.
fs::path locateDownloadedVpk(const std::string& modId,
                             const std::vector<fs::path>& searchRoots);

// Recursively copies src into dst, overwriting files that already exist.
void mergeFolders(const fs::path& src, const fs::path& dst);

// Full pipeline. Returns true when platform/pak01_dir.vpk was (re)written.
bool installMods(const InstallOptions& opt, const LogFn& log, std::string& error);

// ---- vanilla toggle -----------------------------------------------------------------
enum class VanillaState { Modded, VanillaWithBackup, VanillaNoBackup };
VanillaState vanillaState(const fs::path& l4d2Dir);

// Modded -> move pak01_dir.vpk to .backup (fails if backup exists unless overwrite).
bool disableModpack(const fs::path& l4d2Dir, bool overwriteBackup, std::string& error);
bool restoreModpack(const fs::path& l4d2Dir, std::string& error);
// Permanently deletes every mod pack the app manages in platform/: pak01_dir.vpk (active),
// pak01_dir.vpk.backup and any leftover pak01_dir.vpk.replacing / pak01_dir folder. Nothing else is touched.
// Returns the number of items removed; false + error if something could not be deleted.
bool deleteAllModpacks(const fs::path& l4d2Dir, int& removed, std::string& error);

}  // namespace l4d2

namespace fs = std::filesystem;
using LogFn = std::function<void(const std::string&)>;

// ---- config (flat JSON object of strings) --------------------------------
fs::path configFilePath();  // %LOCALAPPDATA%\L4D2VersusDownloader\l4d2_config.json
std::map<std::string, std::string> parseFlatJson(const std::string& text);
std::string writeFlatJson(const std::map<std::string, std::string>& m);
std::map<std::string, std::string> loadConfig(const fs::path& file);
bool saveConfig(const fs::path& file, std::map<std::string, std::string> cfg);

// ---- workshop ids ----------------------------------------------------------
// "https://steamcommunity.com/sharedfiles/filedetails/?id=123" or "123" -> "123"
std::string extractWorkshopId(const std::string& input);
// One entry per line; invalid lines skipped, duplicates removed (order kept).
std::vector<std::string> parseModIds(const std::string& text);

// ---- processes ---------------------------------------------------------------
struct ProcResult {
    bool started = false;
    int exitCode = -1;
    bool ok() const { return started && exitCode == 0; }
};
// argv[0] is the program. showConsole=true gives the child its own visible
// console (needed so SteamCMD can ask for a password / Steam Guard code).
ProcResult runProcess(const std::vector<std::string>& argv, bool showConsole);

// ---- game folder -------------------------------------------------------------
bool isValidGameDir(const fs::path& l4d2Dir);          // contains bin/vpk.exe
fs::path platformVpk(const fs::path& l4d2Dir);         // <dir>/platform/pak01_dir.vpk
fs::path platformBackup(const fs::path& l4d2Dir);      // ...pak01_dir.vpk.backup

// Auto-detection. normalizeGameDir accepts the game folder itself, its platform /
// left4dead2 / bin subfolder, a Steam library root, or steamapps/common; returns the
// real "Left 4 Dead 2" folder or an empty path.
fs::path normalizeGameDir(const fs::path& picked);
// Lenient version used by the GUI: also accepts a folder named "platform" (or one that
// contains a "platform" folder) even when bin/vpk.exe can't be found next to it.
// Returns the game root (the platform folder's parent) or an empty path.
fs::path resolveGameDir(const fs::path& picked);
// bin/vpk.exe under the game root (falls back to a shallow search); empty if missing.
fs::path findVpkExe(const fs::path& gameRoot);
// Paths of "path" entries in a Steam libraryfolders.vdf.
std::vector<fs::path> parseLibraryFolders(const std::string& vdfText);
// Looks through the given Steam install roots (and the libraries they list).
std::vector<fs::path> findGameDirsIn(const std::vector<fs::path>& steamRoots);
// Registry, default locations and every drive; all valid installs found.
std::vector<fs::path> findGameDirs();

// ---- steamcmd -----------------------------------------------------------------
// Returns empty path if not found.
fs::path findSteamcmd();
// findSteamcmd(), else tries `winget install Valve.SteamCMD` (Windows only).
fs::path ensureSteamcmd(const LogFn& log);

// ---- install -------------------------------------------------------------------
enum class PackMode { Replace, Merge };

// One thing to install: a Steam Workshop item, or a file downloaded from another
// site (.vpk, or a .zip/.7z/.rar that contains a .vpk or loose game files).
struct ModSource {
    std::string id;      // Workshop item id; empty for local files
    fs::path file;       // local file; empty for Workshop items
    std::string title;   // display name (may be empty)
    std::string desc;    // Workshop description (BBCode stripped later by the UI)
    long long fileSize = 0;  // bytes, 0 if unknown
    bool isWorkshop() const { return !id.empty(); }
    std::string label() const;  // title, else file name, else "Workshop item <id>"
};

enum class ModState { Queued, Downloading, Unpacking, Done, Failed };
struct Progress {
    int modIndex = -1;            // index into InstallOptions::mods, or -1 for overall
    ModState state = ModState::Queued;
    double fraction = -1;         // overall progress 0..1, or -1 = unchanged
    std::string stage;            // short status line, empty = unchanged
    std::string note;             // per-mod detail (e.g. why it failed)
};
using ProgressFn = std::function<void(const Progress&)>;

struct InstallOptions {
    fs::path l4d2Dir;
    fs::path steamcmd;              // only needed when a Workshop item is in the list
    std::string username;           // Steam account that owns L4D2 (Workshop items only)
    std::vector<ModSource> mods;    // installed in order; later ones win on file clashes
    PackMode mode = PackMode::Replace;
    fs::path workDir;               // temp dir; default: <temp>/l4d2_temp_download
    ProgressFn progress;            // optional
};

// ---- steam workshop lookups (no API key needed) --------------------------------
struct WorkshopInfo {
    std::string id, title, desc;
    long long fileSize = 0;
    int fileType = 0;   // 0 = normal item, 2 = collection
    int appId = 0;      // game the item belongs to (550 = Left 4 Dead 2)
    bool found = false;
    bool isCollection() const { return fileType == 2; }
};
// Parsers for the Steam Web API replies (exposed for testing).
std::vector<WorkshopInfo> parsePublishedFileDetails(const std::string& json);
std::vector<std::string> parseCollectionChildren(const std::string& json);
// Network calls (Windows only; return false + err elsewhere / on failure).
bool fetchWorkshopInfo(const std::vector<std::string>& ids, std::vector<WorkshopInfo>& out,
                       std::string& err);
bool fetchCollectionChildren(const std::string& collectionId, std::vector<std::string>& out,
                             std::string& err);

// ---- local files from other sites (GameBanana, GameMaps, ModDB, ...) ---------------
bool isSupportedModFile(const fs::path& file);  // .vpk .zip .7z .rar
struct LocalContent {
    std::vector<fs::path> vpks;       // packed addons found (already inside stageDir)
    std::vector<fs::path> looseDirs;  // folders holding loose game files (models/, maps/, ...)
    std::string error;
};
LocalContent prepareLocalFile(const fs::path& file, const fs::path& stageDir, const LogFn& log);

// Finds the downloaded .vpk (or renames *_legacy.bin to <id>.vpk). Empty if none.
fs::path locateDownloadedVpk(const std::string& modId,
                             const std::vector<fs::path>& searchRoots);

// Recursively copies src into dst, overwriting files that already exist.
void mergeFolders(const fs::path& src, const fs::path& dst);

// Full pipeline. Returns true when platform/pak01_dir.vpk was (re)written.
bool installMods(const InstallOptions& opt, const LogFn& log, std::string& error);

// ---- vanilla toggle -----------------------------------------------------------------
enum class VanillaState { Modded, VanillaWithBackup, VanillaNoBackup };
VanillaState vanillaState(const fs::path& l4d2Dir);

// Modded -> move pak01_dir.vpk to .backup (fails if backup exists unless overwrite).
bool disableModpack(const fs::path& l4d2Dir, bool overwriteBackup, std::string& error);
bool restoreModpack(const fs::path& l4d2Dir, std::string& error);

}  // namespace l4d2
