// Pipeline test using a fake vpk.exe and a fake steamcmd (POSIX shell scripts).
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "core.hpp"
using namespace l4d2;

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::cerr << "FAIL line " << __LINE__ << ": " #c "\n"; ++fails; } } while (0)

static void write(const fs::path& p, const std::string& s, bool exec = false) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << s;
    if (exec) fs::permissions(p, fs::perms::owner_all);
}
static std::vector<ModSource> W(std::initializer_list<const char*> ids) {
    std::vector<ModSource> v;
    for (auto* id : ids) { ModSource m; m.id = id; v.push_back(m); }
    return v;
}
static std::string read(const fs::path& p) { std::ifstream i(p); std::string s((std::istreambuf_iterator<char>(i)), {}); return s; }

int main() {

    // ---- ids
    CHECK(extractWorkshopId("https://steamcommunity.com/sharedfiles/filedetails/?id=123456789&searchtext=") == "123456789");
    CHECK(extractWorkshopId("  987  ") == "987");
    CHECK(extractWorkshopId("hello") == "");
    CHECK(extractWorkshopId("12 34") == "");
    auto ids = parseModIds("111\nhttps://x/?id=222\n\nbad\n111\r\n333\n");
    CHECK((ids == std::vector<std::string>{"111", "222", "333"}));

    // ---- config (incl. old plaintext password gets dropped, \u escapes + backslashes survive)
    auto m = parseFlatJson(R"({"l4d2_path": "C:\\Games\\L4D2", "steam_username": "caf\u00e9", "steam_password": "x", "n": 5})");
    CHECK(m["l4d2_path"] == "C:\\Games\\L4D2");
    CHECK(m["steam_username"] == "caf\xc3\xa9");
    CHECK(m.size() == 3);
    fs::path cfg = fs::temp_directory_path() / "l4d2test_cfg" / "c.json";
    CHECK(saveConfig(cfg, m));
    auto m2 = loadConfig(cfg);
    CHECK(m2["l4d2_path"] == "C:\\Games\\L4D2" && !m2.count("steam_password"));

    // ---- pipeline with fakes
    fs::path root = fs::temp_directory_path() / "l4d2test_game";
    fs::remove_all(root);
    fs::path game = root / "Left 4 Dead 2";
    // fake vpk.exe: dir -> writes <dir>.vpk (text listing); file.vpk -> unpacks "<file>/" from its text body
    write(game / "bin" / "vpk.exe", R"SH(#!/bin/sh
t="$1"
if [ -d "$t" ]; then
  out="${t%/}.vpk"; : > "$out"
  (cd "$t" && find . -type f | sort | while read f; do echo "$f=$(cat "$f")" >> "$out"; done)
else
  d="${t%.vpk}"; mkdir -p "$d"
  while IFS= read -r line; do f="${line%%=*}"; c="${line#*=}"; mkdir -p "$d/$(dirname "$f")"; printf '%s' "$c" > "$d/$f"; done < "$t"
fi
)SH", true);
    // fake steamcmd: creates workshop content for each +workshop_download_item; id 333 never "downloads"; 555 is legacy
    fs::path steamcmd = root / "steamcmd" / "steamcmd";
    write(steamcmd, R"SH(#!/bin/sh
dir=""; while [ $# -gt 0 ]; do
  case "$1" in
    +force_install_dir) dir="$2"; shift;;
    +workshop_download_item) id="$3"; shift 2
      c="$dir/steamapps/workshop/content/550/$id"; mkdir -p "$c"
      case "$id" in
        333) rmdir "$c";;
        555) printf 'materials/m%s.vmt=legacy\n' "$id" > "$c/${id}_legacy.bin";;
        *)   printf 'models/m%s.mdl=data%s\nscripts/shared.txt=from%s\n' "$id" "$id" "$id" > "$c/x.vpk";;
      esac;;
  esac; shift
done
exit 0
)SH", true);

    InstallOptions o;
    o.l4d2Dir = game; o.steamcmd = steamcmd; o.username = "someone";
    o.workDir = root / "work";
    o.mods = W({"111", "222", "333", "555"});
    std::string err;
    std::vector<std::string> logs;
    auto log = [&](const std::string& s) { logs.push_back(s); };

    fs::create_directories(game / "platform");
    CHECK(isValidGameDir(game));
    CHECK(resolveGameDir(game / "platform") == game);
    CHECK(vanillaState(game) == VanillaState::VanillaNoBackup);
    CHECK(installMods(o, log, err));
    CHECK(err.empty());
    CHECK(fs::exists(platformVpk(game)));
    std::string pack = read(platformVpk(game));
    CHECK(pack.find("./models/m111.mdl=data111") != std::string::npos);
    CHECK(pack.find("./models/m222.mdl=data222") != std::string::npos);
    CHECK(pack.find("./materials/m555.vmt=legacy") != std::string::npos);   // legacy .bin path
    CHECK(pack.find("scripts/shared.txt=from222") != std::string::npos);    // later mod wins
    CHECK(pack.find("from111") == std::string::npos);
    CHECK(!fs::exists(game / "platform" / "pak01_dir") && !fs::exists(game / "pak01_dir.vpk"));
    CHECK(!fs::exists(game / "platform" / "pak01_dir.vpk.replacing"));
    CHECK(!fs::exists(o.workDir));
    bool warned = false; for (auto& s : logs) if (s.find("333") != std::string::npos && s.find("WARNING") != std::string::npos) warned = true;
    CHECK(warned);

    // merge mode keeps the old content, adds new
    o.mods = W({"777"}); o.mode = PackMode::Merge; logs.clear();
    CHECK(installMods(o, log, err));
    pack = read(platformVpk(game));
    CHECK(pack.find("m111.mdl") != std::string::npos && pack.find("m777.mdl") != std::string::npos);

    // replace mode drops old content
    o.mode = PackMode::Replace; o.mods = W({"888"});
    CHECK(installMods(o, log, err));
    pack = read(platformVpk(game));
    CHECK(pack.find("m111.mdl") == std::string::npos && pack.find("m888.mdl") != std::string::npos);

    // all-failed download must NOT touch the existing pack
    std::string before = read(platformVpk(game));
    o.mods = W({"333"});
    CHECK(!installMods(o, log, err));
    CHECK(read(platformVpk(game)) == before);
    CHECK(!fs::exists(game / "platform" / "pak01_dir"));

    // vanilla toggle
    CHECK(vanillaState(game) == VanillaState::Modded);
    CHECK(disableModpack(game, false, err));
    CHECK(vanillaState(game) == VanillaState::VanillaWithBackup);
    CHECK(restoreModpack(game, err));
    CHECK(read(platformVpk(game)) == before);
    CHECK(disableModpack(game, false, err));
    write(platformVpk(game), "other");
    CHECK(!disableModpack(game, false, err));        // backup exists, no overwrite
    CHECK(disableModpack(game, true, err));          // overwrite allowed

    // ---- local files from other sites, no steamcmd/username needed
    {
        fs::path dl = root / "downloads";
        fs::create_directories(dl);
        write(dl / "mapA.vpk", "maps/a.bsp=bspA\nscripts/shared.txt=fromA\n");
        write(dl / "loose" / "mymod" / "models" / "x.mdl", "mdlX");
        write(dl / "loose" / "mymod" / "readme.txt", "hi");
        std::system(("cd '" + (dl / "loose").string() + "' && zip -qr ../looseMod.zip mymod").c_str());
        write(dl / "pk" / "inner" / "campaign.vpk", "maps/c1.bsp=bspC\nscripts/shared.txt=fromC\n");
        std::system(("cd '" + (dl / "pk").string() + "' && zip -qr ../withVpk.zip inner").c_str());
        write(dl / "junk" / "notes.txt", "nothing useful");
        std::system(("cd '" + (dl / "junk").string() + "' && zip -qr ../junk.zip .").c_str());
        write(dl / "bad.exe", "x");

        CHECK(isSupportedModFile("a/b.VPK") && isSupportedModFile("x.zip") && !isSupportedModFile("x.exe"));
        InstallOptions lo;
        lo.l4d2Dir = game; lo.workDir = root / "work2";   // no steamcmd, no username
        lo.mode = PackMode::Replace;
        for (auto n : {"mapA.vpk", "looseMod.zip", "withVpk.zip", "junk.zip", "bad.exe"}) {
            ModSource m; m.file = dl / n; lo.mods.push_back(m);
        }
        std::vector<Progress> events;
        lo.progress = [&](const Progress& p) { events.push_back(p); };
        CHECK(installMods(lo, log, err));
        pack = read(platformVpk(game));
        CHECK(pack.find("maps/a.bsp=bspA") != std::string::npos);
        CHECK(pack.find("models/x.mdl=mdlX") != std::string::npos);        // loose files from zip
        CHECK(pack.find("maps/c1.bsp=bspC") != std::string::npos);         // vpk inside zip
        CHECK(pack.find("scripts/shared.txt=fromC") != std::string::npos); // later wins
        CHECK(!fs::exists(game / "platform" / "pak01_dir"));
        auto stateOf = [&](int idx) { ModState s = ModState::Queued; for (auto& e : events) if (e.modIndex == idx) s = e.state; return s; };
        CHECK(stateOf(0) == ModState::Done && stateOf(1) == ModState::Done && stateOf(2) == ModState::Done);
        CHECK(stateOf(3) == ModState::Failed && stateOf(4) == ModState::Failed);
        double last = 0; bool mono = true, hit1 = false;
        for (auto& e : events) if (e.fraction >= 0) { if (e.fraction + 1e-9 < last) mono = false; last = e.fraction; if (e.fraction == 1.0) hit1 = true; }
        CHECK(mono && hit1);
        // a list with only unusable files changes nothing
        std::string keep = read(platformVpk(game));
        lo.mods.clear(); { ModSource m; m.file = dl / "junk.zip"; lo.mods.push_back(m); }
        CHECK(!installMods(lo, log, err));
        CHECK(read(platformVpk(game)) == keep);
    }

    // ---- steam api replies
    {
        auto infos = parsePublishedFileDetails(R"({"response":{"result":1,"resultcount":3,"publishedfiledetails":[
            {"publishedfileid":"111","result":1,"creator":"7656","creator_app_id":550,"consumer_app_id":550,"title":"Cool \"Campaign\" \u00e9","file_type":0},
            {"publishedfileid":"222","result":1,"consumer_app_id":550,"title":"My Pack","file_type":2},
            {"publishedfileid":"333","result":9}]}})");
        CHECK(infos.size() == 3);
        CHECK(infos[0].id == "111" && infos[0].found && infos[0].appId == 550 && !infos[0].isCollection());
        CHECK(infos[0].title == "Cool \"Campaign\" \xc3\xa9");
        CHECK(infos[1].isCollection() && infos[1].title == "My Pack");
        CHECK(!infos[2].found);
        auto kids = parseCollectionChildren(R"({"response":{"result":1,"resultcount":1,"collectiondetails":[
            {"publishedfileid":"222","result":1,"children":[{"publishedfileid":"111","sortorder":1,"filetype":0},{"publishedfileid":3456789012,"sortorder":2,"filetype":0}]}]}})");
        CHECK((kids == std::vector<std::string>{"111", "3456789012"}));
        CHECK(parseCollectionChildren("not json").empty());
        CHECK(parsePublishedFileDetails("{}").empty());
        CHECK(parsePublishedFileDetails("[[[[").empty());
    }

    // bad inputs
    o.mods = W({}); CHECK(!installMods(o, log, err));
    o.mods = W({"1"}); o.username = ""; CHECK(!installMods(o, log, err));

    // ---- lenient platform-folder resolution (no vpk.exe next to it)
    fs::path odd = fs::temp_directory_path() / "l4d2test_odd" / "Left 4 Dead 2";
    fs::remove_all(odd.parent_path());
    fs::create_directories(odd / "platform");
    CHECK(!isValidGameDir(odd));
    CHECK(resolveGameDir(odd / "platform") == odd);
    CHECK(resolveGameDir(odd) == odd);
    CHECK(resolveGameDir(fs::temp_directory_path() / "l4d2test_nothing").empty());
    CHECK(findVpkExe(odd).empty());
    write(odd / "tools" / "vpk.exe", "x");
    CHECK(findVpkExe(odd) == odd / "tools" / "vpk.exe");
    fs::remove_all(odd.parent_path());

    // ---- auto-detect
    fs::path steam = fs::temp_directory_path() / "l4d2test_steam";
    fs::remove_all(steam);
    fs::path lib2 = steam / "OtherDrive" / "SteamLibrary";
    write(steam / "root" / "steamapps" / "libraryfolders.vdf",
          "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"" + steam.generic_string() + "/root\"\n\t}\n"
          "\t\"1\"\n\t{\n\t\t\"path\"\t\t\"" + lib2.generic_string() + "\"\n\t\t\"label\"\t\t\"\"\n\t}\n}\n");
    write(lib2 / "steamapps" / "common" / "Left 4 Dead 2" / "bin" / "vpk.exe", "x");
    write(lib2 / "steamapps" / "common" / "Left 4 Dead 2" / "platform" / "dummy.txt", "x");
    auto dirs = findGameDirsIn({steam / "root", steam / "missing"});
    CHECK(dirs.size() == 1 && dirs[0] == lib2 / "steamapps" / "common" / "Left 4 Dead 2");
    auto vdf = parseFlatJson("{}");  // unrelated sanity
    auto libs = parseLibraryFolders("\t\t\"path\"\t\t\"D:\\\\SteamLibrary\"\n");
    CHECK(libs.size() == 1 && libs[0].generic_string() == "D:\\SteamLibrary");
    fs::path g = lib2 / "steamapps" / "common" / "Left 4 Dead 2";
    CHECK(normalizeGameDir(g) == g);
    CHECK(normalizeGameDir(g / "platform") == g);
    CHECK(normalizeGameDir(g / "bin") == g);
    CHECK(normalizeGameDir(lib2) == g);
    CHECK(normalizeGameDir(lib2 / "steamapps" / "common") == g);
    CHECK(normalizeGameDir(steam / "root").empty());
    fs::remove_all(steam);

    fs::remove_all(root); fs::remove_all(cfg.parent_path());
    std::cout << (fails ? "FAILED\n" : "all tests passed\n");
    return fails ? 1 : 0;
}
