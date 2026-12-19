#include <map>
#include "core.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <regex>#include <map>
#include "core.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <cstdio>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace l4d2 {

static const char* kAppId = "550";  // Left 4 Dead 2

// =============================================================================
// Config: minimal flat-JSON reader/writer (string values only)
// =============================================================================
namespace {

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

struct JsonCursor {
    const std::string& s;
    size_t i = 0;
    explicit JsonCursor(const std::string& str) : s(str) {}
    bool eof() const { return i >= s.size(); }
    void ws() {
        while (!eof() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    }
    bool eat(char c) {
        ws();
        if (!eof() && s[i] == c) {
            ++i;
            return true;
        }
        return false;
    }

    bool hex4(uint32_t& out) {
        if (i + 4 > s.size()) return false;
        out = 0;
        for (int k = 0; k < 4; ++k) {
            char c = s[i + k];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= c - '0';
            else if (c >= 'a' && c <= 'f') out |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') out |= c - 'A' + 10;
            else return false;
        }
        i += 4;
        return true;
    }

    bool str(std::string& out) {
        ws();
        if (eof() || s[i] != '"') return false;
        ++i;
        out.clear();
        while (!eof()) {
            char c = s[i++];
            if (c == '"') return true;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (eof()) return false;
            char e = s[i++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    uint32_t cp;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.size() && s[i] == '\\' &&
                        s[i + 1] == 'u') {
                        i += 2;
                        uint32_t lo;
                        if (!hex4(lo)) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default: return false;
            }
        }
        return false;
    }

    // Skip any JSON value (used for non-string values we don't care about).
    void skipValue() {
        ws();
        int depth = 0;
        while (!eof()) {
            char c = s[i];
            if (c == '"') {
                std::string tmp;
                if (!str(tmp)) return;
                if (depth == 0) return;
                continue;
            }
            if (c == '{' || c == '[') ++depth;
            else if (c == '}' || c == ']') {
                if (depth == 0) return;
                --depth;
                if (depth == 0) {
                    ++i;
                    return;
                }
            } else if (c == ',' && depth == 0) {
                return;
            }
            ++i;
        }
    }
};

std::string jsonEscape(const std::string& in) {
    std::string out;
    for (unsigned char c : in) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out;
}

}  // namespace

std::map<std::string, std::string> parseFlatJson(const std::string& text) {
    std::map<std::string, std::string> result;
    JsonCursor cur(text);
    if (!cur.eat('{')) return result;
    while (true) {
        cur.ws();
        if (cur.eof() || cur.eat('}')) break;
        std::string key, value;
        if (!cur.str(key)) break;
        if (!cur.eat(':')) break;
        cur.ws();
        if (!cur.eof() && cur.s[cur.i] == '"') {
            if (!cur.str(value)) break;
            result[key] = value;
        } else {
            cur.skipValue();
        }
        cur.eat(',');
    }
    return result;
}

std::string writeFlatJson(const std::map<std::string, std::string>& m) {
    std::string out = "{\n";
    size_t n = 0;
    for (const auto& [k, v] : m) {
        out += "    \"" + jsonEscape(k) + "\": \"" + jsonEscape(v) + "\"";
        out += (++n < m.size()) ? ",\n" : "\n";
    }
    out += "}\n";
    return out;
}

fs::path configFilePath() {
    fs::path base;
#ifdef _WIN32
    if (const char* la = std::getenv("LOCALAPPDATA")) base = fs::u8path(la);
    else if (const char* up = std::getenv("USERPROFILE")) base = fs::u8path(up) / "AppData" / "Local";
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME")) base = xdg;
    else if (const char* home = std::getenv("HOME")) base = fs::path(home) / ".config";
#endif
    if (base.empty()) base = fs::temp_directory_path();
    return base / "L4D2VersusDownloader" / "l4d2_config.json";
}

std::map<std::string, std::string> loadConfig(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    std::stringstream ss;
    ss << in.rdbuf();
    return parseFlatJson(ss.str());
}

bool saveConfig(const fs::path& file, std::map<std::string, std::string> cfg) {
    // Older versions of the Python tool stored the Steam password in plain text.
    // Never keep it around.
    cfg.erase("steam_password");
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << writeFlatJson(cfg);
    return static_cast<bool>(out);
}

// =============================================================================
// Workshop ids
// =============================================================================
std::string extractWorkshopId(const std::string& input) {
    // trim
    size_t b = 0, e = input.size();
    while (b < e && std::isspace(static_cast<unsigned char>(input[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(input[e - 1]))) --e;
    std::string t = input.substr(b, e - b);
    if (t.empty()) return "";

    static const std::regex re(R"(id=(\d+))");
    std::smatch m;
    if (std::regex_search(t, m, re)) return m[1].str();

    if (std::all_of(t.begin(), t.end(), [](unsigned char c) { return std::isdigit(c) != 0; }))
        return t;
    return "";
}

std::vector<std::string> parseModIds(const std::string& text) {
    std::vector<std::string> ids;
    std::set<std::string> seen;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        std::string id = extractWorkshopId(line);
        if (!id.empty() && seen.insert(id).second) ids.push_back(id);
    }
    return ids;
}

// =============================================================================
// Minimal JSON DOM (for Steam Web API replies)
// =============================================================================
namespace {

struct JValue {
    enum Type { Null, Bool, Num, Str, Arr, Obj } t = Null;
    double n = 0;
    bool b = false;
    std::string s;
    std::vector<JValue> a;
    std::vector<std::pair<std::string, JValue>> o;

    const JValue* get(const std::string& k) const {
        if (t != Obj) return nullptr;
        for (const auto& kv : o)
            if (kv.first == k) return &kv.second;
        return nullptr;
    }
    std::string asId() const {
        if (t == Str) return s;
        if (t == Num) {
            char buf[40];
            std::snprintf(buf, sizeof buf, "%.0f", n);
            return buf;
        }
        return "";
    }
    int asInt() const {
        if (t == Num) return static_cast<int>(n);
        if (t == Str) return std::atoi(s.c_str());
        return 0;
    }
};

bool parseValue(JsonCursor& c, JValue& v, int depth) {
    if (depth > 64) return false;
    c.ws();
    if (c.eof()) return false;
    char ch = c.s[c.i];
    if (ch == '{') {
        ++c.i;
        v.t = JValue::Obj;
        if (c.eat('}')) return true;
        while (true) {
            std::string key;
            if (!c.str(key) || !c.eat(':')) return false;
            JValue child;
            if (!parseValue(c, child, depth + 1)) return false;
            v.o.emplace_back(std::move(key), std::move(child));
            if (c.eat(',')) continue;
            return c.eat('}');
        }
    }
    if (ch == '[') {
        ++c.i;
        v.t = JValue::Arr;
        if (c.eat(']')) return true;
        while (true) {
            JValue child;
            if (!parseValue(c, child, depth + 1)) return false;
            v.a.push_back(std::move(child));
            if (c.eat(',')) continue;
            return c.eat(']');
        }
    }
    if (ch == '"') {
        v.t = JValue::Str;
        return c.str(v.s);
    }
    auto lit = [&](const char* word) {
        size_t len = std::strlen(word);
        if (c.s.compare(c.i, len, word) == 0) {
            c.i += len;
            return true;
        }
        return false;
    };
    if (lit("true")) { v.t = JValue::Bool; v.b = true; return true; }
    if (lit("false")) { v.t = JValue::Bool; v.b = false; return true; }
    if (lit("null")) { v.t = JValue::Null; return true; }
    size_t j = c.i;
    while (j < c.s.size() && std::strchr("+-0123456789.eE", c.s[j])) ++j;
    if (j == c.i) return false;
    v.t = JValue::Num;
    v.n = std::strtod(c.s.substr(c.i, j - c.i).c_str(), nullptr);
    c.i = j;
    return true;
}

}  // namespace

std::vector<WorkshopInfo> parsePublishedFileDetails(const std::string& json) {
    std::vector<WorkshopInfo> out;
    JValue root;
    JsonCursor cur(json);
    if (!parseValue(cur, root, 0)) return out;
    const JValue* resp = root.get("response");
    const JValue* arr = resp ? resp->get("publishedfiledetails") : nullptr;
    if (!arr || arr->t != JValue::Arr) return out;
    for (const auto& e : arr->a) {
        WorkshopInfo w;
        if (auto p = e.get("publishedfileid")) w.id = p->asId();
        if (auto p = e.get("title")) w.title = p->s;
        if (auto p = e.get("description")) w.desc = p->s;
        if (auto p = e.get("file_size")) w.fileSize = std::atoll(p->asId().c_str());
        if (auto p = e.get("file_type")) w.fileType = p->asInt();
        if (auto p = e.get("consumer_app_id")) w.appId = p->asInt();
        if (w.appId == 0)
            if (auto p = e.get("creator_app_id")) w.appId = p->asInt();
        if (auto p = e.get("result")) w.found = p->asInt() == 1;
        else w.found = !w.title.empty();
        if (!w.id.empty()) out.push_back(std::move(w));
    }
    return out;
}

std::vector<std::string> parseCollectionChildren(const std::string& json) {
    std::vector<std::string> out;
    JValue root;
    JsonCursor cur(json);
    if (!parseValue(cur, root, 0)) return out;
    const JValue* resp = root.get("response");
    const JValue* arr = resp ? resp->get("collectiondetails") : nullptr;
    if (!arr || arr->t != JValue::Arr || arr->a.empty()) return out;
    const JValue* kids = arr->a[0].get("children");
    if (!kids || kids->t != JValue::Arr) return out;
    for (const auto& k : kids->a)
        if (auto p = k.get("publishedfileid")) {
            std::string id = p->asId();
            if (!id.empty()) out.push_back(id);
        }
    return out;
}

// =============================================================================
// Steam Web API (WinHTTP)
// =============================================================================
#ifdef _WIN32
namespace {

bool httpPostForm(const wchar_t* host, const wchar_t* path, const std::string& body,
                  std::string& response, std::string& err) {
    response.clear();
    HINTERNET ses = WinHttpOpen(L"L4D2AddonInstaller/4.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) {
        err = "Could not start the network client.";
        return false;
    }
    WinHttpSetTimeouts(ses, 10000, 10000, 15000, 20000);
    HINTERNET con = WinHttpConnect(ses, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET req = con ? WinHttpOpenRequest(con, L"POST", path, nullptr, WINHTTP_NO_REFERER,
                                             WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                        : nullptr;
    bool ok = false;
    if (req) {
        const wchar_t* hdr = L"Content-Type: application/x-www-form-urlencoded";
        ok = WinHttpSendRequest(req, hdr, static_cast<DWORD>(-1), const_cast<char*>(body.data()),
                                static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()),
                                0) &&
             WinHttpReceiveResponse(req, nullptr);
        if (!ok) {
            err = "Could not reach Steam (error " + std::to_string(GetLastError()) + ").";
        } else {
            DWORD status = 0, sz = sizeof status;
            WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz,
                                WINHTTP_NO_HEADER_INDEX);
            if (status != 200) {
                err = "Steam answered with HTTP " + std::to_string(status) + ".";
                ok = false;
            }
        }
        while (ok) {
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(req, &avail) || avail == 0) break;
            std::string chunk(avail, '\0');
            DWORD got = 0;
            if (!WinHttpReadData(req, chunk.data(), avail, &got) || got == 0) break;
            response.append(chunk.data(), got);
        }
    } else {
        err = "Could not reach Steam.";
    }
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return ok;
}

}  // namespace
#endif

bool fetchWorkshopInfo(const std::vector<std::string>& ids, std::vector<WorkshopInfo>& out,
                       std::string& err) {
    out.clear();
#ifdef _WIN32
    for (size_t start = 0; start < ids.size(); start += 100) {
        size_t n = std::min<size_t>(100, ids.size() - start);
        std::string body = "itemcount=" + std::to_string(n);
        for (size_t i = 0; i < n; ++i)
            body += "&publishedfileids%5B" + std::to_string(i) + "%5D=" + ids[start + i];
        std::string resp;
        if (!httpPostForm(L"api.steampowered.com",
                          L"/ISteamRemoteStorage/GetPublishedFileDetails/v1/", body, resp, err))
            return false;
        auto part = parsePublishedFileDetails(resp);
        out.insert(out.end(), part.begin(), part.end());
    }
    return true;
#else
    (void)ids;
    err = "Steam lookups are only available on Windows.";
    return false;
#endif
}

bool fetchCollectionChildren(const std::string& id, std::vector<std::string>& out,
                             std::string& err) {
    out.clear();
#ifdef _WIN32
    std::string resp;
    std::string body = "collectioncount=1&publishedfileids%5B0%5D=" + id;
    if (!httpPostForm(L"api.steampowered.com", L"/ISteamRemoteStorage/GetCollectionDetails/v1/",
                      body, resp, err))
        return false;
    out = parseCollectionChildren(resp);
    return true;
#else
    (void)id;
    err = "Steam lookups are only available on Windows.";
    return false;
#endif
}

// =============================================================================
// Local files (GameBanana / GameMaps / ModDB downloads)
// =============================================================================
std::string ModSource::label() const {
    if (!title.empty()) return title;
    if (!file.empty()) return file.filename().u8string();
    return "Workshop item " + id;
}

bool isSupportedModFile(const fs::path& file) {
    std::string e = file.extension().u8string();
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char ch) { return std::tolower(ch); });
    return e == ".vpk" || e == ".zip" || e == ".7z" || e == ".rar";
}

namespace {

bool looksLikeGameContent(const fs::path& dir) {
    static const char* names[] = {"models",  "materials", "sound",    "scripts",
                                  "maps",    "particles", "resource", "scenes",
                                  "missions", "cfg",      "media",    "expressions"};
    std::error_code ec;
    for (const char* n : names)
        if (fs::is_directory(dir / n, ec)) return true;
    return fs::exists(dir / "addoninfo.txt", ec);
}

// Shallowest folder (depth <= 3) that directly contains game folders.
fs::path findLooseRoot(const fs::path& dir, int depth) {
    std::error_code ec;
    if (looksLikeGameContent(dir)) return dir;
    if (depth >= 3) return {};
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (!e.is_directory(ec)) continue;
        fs::path r = findLooseRoot(e.path(), depth + 1);
        if (!r.empty()) return r;
    }
    return {};
}

}  // namespace

LocalContent prepareLocalFile(const fs::path& file, const fs::path& stageDir, const LogFn& log) {
    LocalContent r;
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) {
        r.error = "File not found: " + file.u8string();
        return r;
    }
    if (!isSupportedModFile(file)) {
        r.error = "Unsupported file type (use .vpk, .zip, .7z or .rar).";
        return r;
    }
    fs::remove_all(stageDir, ec);
    fs::create_directories(stageDir, ec);

    std::string ext = file.extension().u8string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return std::tolower(ch); });

    if (ext == ".vpk") {
        fs::path dest = stageDir / file.filename();
        fs::copy_file(file, dest, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            r.error = "Could not copy " + file.filename().u8string() + ": " + ec.message();
            return r;
        }
        r.vpks.push_back(dest);
        return r;
    }

    // Archive: extract with the bsdtar that ships with Windows 10/11 (handles zip/7z/rar).
    fs::path outDir = stageDir / "extracted";
    fs::create_directories(outDir, ec);
    std::vector<std::string> cmd;
#ifdef _WIN32
    std::string tarExe = "tar";
    if (const char* root = std::getenv("SystemRoot")) {
        fs::path p = fs::u8path(root) / "System32" / "tar.exe";
        if (fs::exists(p, ec)) tarExe = p.u8string();
    }
    cmd = {tarExe, "-xf", file.u8string(), "-C", outDir.u8string()};
#else
    if (ext == ".zip") cmd = {"unzip", "-q", "-o", file.u8string(), "-d", outDir.u8string()};
    else cmd = {"tar", "-xf", file.u8string(), "-C", outDir.u8string()};
#endif
    log("Extracting archive: " + file.filename().u8string());
    ProcResult pr = runProcess(cmd, false);
    if (!pr.ok()) {
        r.error = "Could not extract " + file.filename().u8string() +
                  (ext == ".rar" || ext == ".7z"
                       ? ". Extract it with 7-Zip yourself and add the .vpk instead."
                       : ".");
        return r;
    }
    std::vector<fs::path> found;
    for (fs::recursive_directory_iterator it(outDir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        std::string e = it->path().extension().u8string();
        std::transform(e.begin(), e.end(), e.begin(), [](unsigned char ch) { return std::tolower(ch); });
        if (e == ".vpk") found.push_back(it->path());
    }
    std::sort(found.begin(), found.end());
    if (!found.empty()) {
        r.vpks = std::move(found);
        return r;
    }
    fs::path loose = findLooseRoot(outDir, 0);
    if (!loose.empty()) {
        r.looseDirs.push_back(loose);
        return r;
    }
    r.error = "No .vpk or game files (models, materials, maps, ...) found inside the archive.";
    return r;
}

// =============================================================================
// Processes
// =============================================================================
#ifdef _WIN32
namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

// Quoting that round-trips through CommandLineToArgvW.
std::wstring quoteArg(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\n\v\"") == std::wstring::npos) return a;
    std::wstring r = L"\"";
    size_t backslashes = 0;
    for (wchar_t c : a) {
        if (c == L'\\') {
            ++backslashes;
        } else if (c == L'"') {
            r.append(backslashes * 2 + 1, L'\\');
            r.push_back(L'"');
            backslashes = 0;
        } else {
            r.append(backslashes, L'\\');
            backslashes = 0;
            r.push_back(c);
        }
    }
    r.append(backslashes * 2, L'\\');
    r.push_back(L'"');
    return r;
}

}  // namespace

ProcResult runProcess(const std::vector<std::string>& argv, bool showConsole) {
    ProcResult res;
    if (argv.empty()) return res;
    std::wstring cmd;
    for (size_t i = 0; i < argv.size(); ++i) {
        if (i) cmd += L' ';
        cmd += quoteArg(widen(argv[i]));
    }
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    DWORD flags = showConsole ? CREATE_NEW_CONSOLE : CREATE_NO_WINDOW;
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, flags, nullptr, nullptr, &si,
                        &pi))
        return res;
    res.started = true;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    res.exitCode = static_cast<int>(code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return res;
}
#else
ProcResult runProcess(const std::vector<std::string>& argv, bool) {
    ProcResult res;
    if (argv.empty()) return res;
    pid_t pid = fork();
    if (pid < 0) return res;
    if (pid == 0) {
        std::vector<char*> args;
        for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
        args.push_back(nullptr);
        execvp(args[0], args.data());
        _exit(127);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    res.started = true;
    res.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    if (res.exitCode == 127) res.started = false;  // exec failed
    return res;
}
#endif

// =============================================================================
// Game folder
// =============================================================================
bool isValidGameDir(const fs::path& d) {
    std::error_code ec;
    return fs::exists(d / "bin" / "vpk.exe", ec);
}
fs::path platformVpk(const fs::path& d) { return d / "platform" / "pak01_dir.vpk"; }
fs::path platformBackup(const fs::path& d) { return d / "platform" / "pak01_dir.vpk.backup"; }


fs::path normalizeGameDir(const fs::path& picked) {
    std::error_code ec;
    if (picked.empty()) return {};
    fs::path p = picked.lexically_normal();
    while (!p.empty() && p.filename().empty()) p = p.parent_path();  // strip trailing slash
    // The pick itself, or a few folders above it (platform, left4dead2, bin ...).
    fs::path up = p;
    for (int i = 0; i < 3 && !up.empty(); ++i) {
        if (isValidGameDir(up)) return up;
        if (up == up.parent_path()) break;
        up = up.parent_path();
    }
    // Or something that contains the game: library root, steamapps, steamapps/common.
    const fs::path rels[] = {"Left 4 Dead 2", "common/Left 4 Dead 2",
                             "steamapps/common/Left 4 Dead 2"};
    for (const auto& r : rels)
        if (isValidGameDir(p / r)) return p / r;
    return {};
}

namespace {
std::string lowerStr(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) { return std::tolower(ch); });
    return s;
}
}  // namespace

fs::path resolveGameDir(const fs::path& picked) {
    std::error_code ec;
    fs::path strict = normalizeGameDir(picked);
    if (!strict.empty()) return strict;
    if (picked.empty()) return {};
    fs::path p = picked.lexically_normal();
    while (!p.empty() && p.filename().empty()) p = p.parent_path();
    if (lowerStr(p.filename().u8string()) == "platform" && !p.parent_path().empty() &&
        p.parent_path() != p)
        return p.parent_path();
    if (fs::is_directory(p / "platform", ec)) return p;
    return {};
}

fs::path findVpkExe(const fs::path& root) {
    std::error_code ec;
    fs::path direct = root / "bin" / "vpk.exe";
    if (fs::exists(direct, ec)) return direct;
    // shallow search (depth <= 2) for odd layouts
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (it.depth() > 2) {
            it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file(ec) && lowerStr(it->path().filename().u8string()) == "vpk.exe")
            return it->path();
    }
    return {};
}

std::vector<fs::path> parseLibraryFolders(const std::string& text) {
    // Lines look like:   "path"        "D:\\SteamLibrary"
    std::vector<fs::path> out;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        size_t a = line.find('"');
        if (a == std::string::npos) continue;
        size_t b = line.find('"', a + 1);
        if (b == std::string::npos || line.substr(a + 1, b - a - 1) != "path") continue;
        size_t c = line.find('"', b + 1);
        if (c == std::string::npos) continue;
        std::string val;
        size_t i = c + 1;
        for (; i < line.size() && line[i] != '"'; ++i) {
            if (line[i] == '\\' && i + 1 < line.size()) ++i;  // VDF escapes backslashes
            val += line[i];
        }
        if (!val.empty()) out.push_back(fs::u8path(val));
    }
    return out;
}

std::vector<fs::path> findGameDirsIn(const std::vector<fs::path>& steamRoots) {
    std::vector<fs::path> libs, found;
    std::set<std::string> seen;
    auto addLib = [&](const fs::path& p) {
        std::string key = p.lexically_normal().generic_string();
        std::transform(key.begin(), key.end(), key.begin(),
                       [](unsigned char ch) { return std::tolower(ch); });
        while (key.size() > 1 && key.back() == '/') key.pop_back();
        if (seen.insert(key).second) libs.push_back(p);
    };
    for (const auto& root : steamRoots) {
        std::error_code ec;
        if (!fs::is_directory(root, ec)) continue;
        addLib(root);
        for (const char* vdf : {"steamapps/libraryfolders.vdf", "config/libraryfolders.vdf"}) {
            std::ifstream in(root / vdf, std::ios::binary);
            if (!in) continue;
            std::stringstream ss;
            ss << in.rdbuf();
            for (const auto& lib : parseLibraryFolders(ss.str())) addLib(lib);
        }
    }
    std::set<std::string> dup;
    for (const auto& lib : libs) {
        std::vector<fs::path> cands = {lib / "steamapps" / "common" / "Left 4 Dead 2"};
        // appmanifest_550.acf names the real install folder
        std::ifstream mf(lib / "steamapps" / "appmanifest_550.acf", std::ios::binary);
        if (mf) {
            std::string line;
            while (std::getline(mf, line)) {
                size_t k = line.find("\"installdir\"");
                if (k == std::string::npos) continue;
                size_t a = line.find('"', k + 12);
                size_t b = (a == std::string::npos) ? a : line.find('"', a + 1);
                if (b != std::string::npos)
                    cands.push_back(lib / "steamapps" / "common" / fs::u8path(line.substr(a + 1, b - a - 1)));
            }
        }
        for (const auto& c : cands) {
            if (!isValidGameDir(c)) continue;
            std::string key = c.lexically_normal().generic_string();
            std::transform(key.begin(), key.end(), key.begin(),
                           [](unsigned char ch) { return std::tolower(ch); });
            if (dup.insert(key).second) found.push_back(c);
        }
    }
    return found;
}

std::vector<fs::path> findGameDirs() {
    std::vector<fs::path> roots;
#ifdef _WIN32
    auto regStr = [](HKEY root, const wchar_t* sub, const wchar_t* name) -> fs::path {
        wchar_t buf[MAX_PATH * 2];
        DWORD size = sizeof buf;
        if (RegGetValueW(root, sub, name, RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS)
            return fs::path(buf);
        return {};
    };
    fs::path p;
    if (!(p = regStr(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath")).empty()) roots.push_back(p);
    if (!(p = regStr(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath")).empty()) roots.push_back(p);
    if (!(p = regStr(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath")).empty()) roots.push_back(p);
    DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(drives & (1u << i))) continue;
        fs::path d = std::wstring(1, static_cast<wchar_t>(L'A' + i)) + L":\\";
        for (const char* sub : {"Program Files (x86)\\Steam", "Program Files\\Steam", "Steam",
                                "SteamLibrary", "Games\\Steam", "Games\\SteamLibrary"})
            roots.push_back(d / sub);
    }
#else
    if (const char* home = std::getenv("HOME")) {
        roots.push_back(fs::path(home) / ".steam" / "steam");
        roots.push_back(fs::path(home) / ".local" / "share" / "Steam");
    }
#endif
    return findGameDirsIn(roots);
}

// =============================================================================
// SteamCMD
// =============================================================================
namespace {

[[maybe_unused]] fs::path envPath(const char* name) {
    const char* v = std::getenv(name);
    return v ? fs::u8path(v) : fs::path();
}

#ifdef _WIN32
const char* kSteamcmdName = "steamcmd.exe";
const char kPathSep = ';';
#else
const char* kSteamcmdName = "steamcmd";
const char kPathSep = ':';
#endif

}  // namespace

fs::path findSteamcmd() {
    std::error_code ec;
    std::vector<fs::path> candidates;
#ifdef _WIN32
    fs::path local = envPath("LOCALAPPDATA");
    if (!local.empty())
        candidates.push_back(local / "Microsoft" / "WinGet" / "Packages" /
                             "Valve.SteamCMD_Microsoft.Winget.Source_8wekyb3d8bbwe" /
                             kSteamcmdName);
    candidates.push_back(fs::path("C:\\steamcmd") / kSteamcmdName);
#endif
    if (const char* p = std::getenv("PATH")) {
        std::string path = p;
        size_t start = 0;
        while (start <= path.size()) {
            size_t end = path.find(kPathSep, start);
            if (end == std::string::npos) end = path.size();
            if (end > start) candidates.push_back(fs::u8path(path.substr(start, end - start)) / kSteamcmdName);
            start = end + 1;
        }
    }
    for (const auto& c : candidates)
        if (fs::is_regular_file(c, ec)) return c;
    return {};
}

fs::path ensureSteamcmd(const LogFn& log) {
    fs::path p = findSteamcmd();
    if (!p.empty()) return p;
#ifdef _WIN32
    log("SteamCMD was not found on your PC.");
    log("Attempting to automatically install SteamCMD using WinGet...");
    ProcResult r = runProcess({"winget", "install", "-e", "--id", "Valve.SteamCMD",
                               "--accept-source-agreements", "--accept-package-agreements"},
                              true);
    if (r.ok()) {
        p = findSteamcmd();
        if (!p.empty()) {
            log("SteamCMD was installed successfully!");
            return p;
        }
    }
    log("Automatic WinGet installation failed.");
#else
    log("SteamCMD was not found.");
#endif
    return {};
}

// =============================================================================
// Install
// =============================================================================
fs::path locateDownloadedVpk(const std::string& modId, const std::vector<fs::path>& roots) {
    std::error_code ec;
    for (const auto& root : roots) {
        // steamcmd stores workshop items at <root>/steamapps/workshop/content/<appid>/<id>
        fs::path dir = root / "steamapps" / "workshop" / "content" / kAppId / modId;
        if (!fs::is_directory(dir, ec)) continue;

        fs::path legacy;
        for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            std::string name = it->path().filename().u8string();
            if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".vpk") == 0)
                return it->path();
            if (name.size() >= 11 && name.compare(name.size() - 11, 11, "_legacy.bin") == 0)
                legacy = it->path();
        }
        if (!legacy.empty()) {
            // Old-style workshop items ship as a renamed VPK.
            fs::path renamed = legacy.parent_path() / (modId + ".vpk");
            fs::remove(renamed, ec);
            fs::rename(legacy, renamed, ec);
            if (!ec) return renamed;
        }
    }
    return {};
}

void mergeFolders(const fs::path& src, const fs::path& dst) {
    fs::create_directories(dst);
    for (fs::recursive_directory_iterator it(src), end; it != end; ++it) {
        fs::path rel = fs::relative(it->path(), src);
        fs::path target = dst / rel;
        if (it->is_directory()) {
            fs::create_directories(target);
        } else if (it->is_regular_file()) {
            fs::create_directories(target.parent_path());
            fs::copy_file(it->path(), target, fs::copy_options::overwrite_existing);
        }
    }
}

namespace {

std::string u8(const fs::path& p) { return p.u8string(); }

void removeAllQuiet(const fs::path& p) {
    std::error_code ec;
    fs::remove_all(p, ec);
}

}  // namespace

bool installMods(const InstallOptions& opt, const LogFn& log, std::string& error) {
    error.clear();
    auto emit = [&](int idx, ModState st, double frac, const std::string& stage,
                    const std::string& note = std::string()) {
        if (!opt.progress) return;
        Progress p;
        p.modIndex = idx;
        p.state = st;
        p.fraction = frac;
        p.stage = stage;
        p.note = note;
        opt.progress(p);
    };

    if (opt.mods.empty()) {
        error = "The mod list is empty. Add a Workshop link, ID or file first.";
        return false;
    }
    const bool anyWorkshop = std::any_of(opt.mods.begin(), opt.mods.end(),
                                         [](const ModSource& m) { return m.isWorkshop(); });
    const fs::path platformDir = opt.l4d2Dir / "platform";
    std::error_code ec0;
    if (!fs::is_directory(platformDir, ec0)) {
        error = "The platform folder does not exist:\n" + u8(platformDir);
        return false;
    }
    const fs::path vpkExe = findVpkExe(opt.l4d2Dir);
    if (vpkExe.empty()) {
        error = "Could not find vpk.exe. It is normally at:\n" + u8(opt.l4d2Dir / "bin" / "vpk.exe");
        return false;
    }
    if (anyWorkshop && opt.steamcmd.empty()) {
        error = "SteamCMD is not available.";
        return false;
    }
    if (anyWorkshop && opt.username.empty()) {
        error = "Please enter your Steam username (the account must own Left 4 Dead 2).";
        return false;
    }

    const size_t total = opt.mods.size();
    const fs::path destVpk = platformVpk(opt.l4d2Dir);  // platform/pak01_dir.vpk (final result)
    const fs::path workDir =
        opt.workDir.empty() ? fs::temp_directory_path() / "l4d2_temp_download" : opt.workDir;
    const fs::path packDir = platformDir / "pak01_dir";  // vpk.exe packs this folder -> pak01_dir.vpk
    fs::path oldTmp = destVpk;
    oldTmp += ".replacing";

    try {
        emit(-1, ModState::Queued, 0.02, "Preparing workspace...");
        removeAllQuiet(workDir);
        removeAllQuiet(packDir);
        fs::create_directories(workDir);

        std::error_code ec;
        const bool existing = fs::exists(destVpk, ec);

        // --- merge mode: unpack the current mod pack into platform/pak01_dir first -----
        if (opt.mode == PackMode::Merge && existing) {
            log("Option chosen: MERGE. Unpacking current modpack to mix with new mods...");
            emit(-1, ModState::Queued, 0.04, "Unpacking your current mod pack...");
            ProcResult r = runProcess({u8(vpkExe), u8(destVpk)}, false);  // -> platform/pak01_dir
            if (r.ok() && fs::is_directory(packDir, ec)) {
                log("Successfully extracted existing mod pack into workspace!");
            } else {
                removeAllQuiet(packDir);
                log("[WARNING] Failed to extract the existing pak01_dir.vpk. Defaulting to clean compile.");
            }
        }
        fs::create_directories(packDir);

        // --- download all Workshop items in one SteamCMD session ----------------------
        double unpackStart = 0.10;
        if (anyWorkshop) {
            size_t n = 0;
            for (size_t i = 0; i < total; ++i)
                if (opt.mods[i].isWorkshop()) {
                    ++n;
                    emit(static_cast<int>(i), ModState::Downloading, -1, "");
                }
            log("Starting batch process for " + std::to_string(n) + " Workshop mod(s)...");
            log("Logging into Steam and processing batch queue (Check Steam Guard now if prompted)...");
            emit(-1, ModState::Queued, 0.08,
                 "Downloading from Steam - enter your password / Steam Guard code in the SteamCMD window");
            // No password on the command line: SteamCMD asks for it in its own window
            // (and for the Steam Guard code), then remembers the login for next time.
            std::vector<std::string> cmd = {u8(opt.steamcmd), "+force_install_dir", u8(workDir),
                                            "+login", opt.username};
            for (const auto& m : opt.mods) {
                if (!m.isWorkshop()) continue;
                cmd.push_back("+workshop_download_item");
                cmd.push_back(kAppId);
                cmd.push_back(m.id);
            }
            cmd.push_back("+quit");
            ProcResult dl = runProcess(cmd, true);
            if (!dl.started) {
                error = "Could not start SteamCMD.";
                removeAllQuiet(packDir);
                return false;
            }
            if (dl.exitCode != 0) {
                error = "SteamCMD batch download failed (exit code " + std::to_string(dl.exitCode) + ").";
                removeAllQuiet(packDir);
                return false;
            }
            unpackStart = 0.50;
        }

        // --- unpack each mod and merge it into platform/pak01_dir ------------------------
        std::vector<fs::path> roots = {workDir, opt.steamcmd.parent_path()};
        if (const char* up = std::getenv("USERPROFILE")) roots.push_back(fs::u8path(up) / "Steam");
        roots.push_back("C:\\Program Files (x86)\\Steam");
        roots.push_back("C:\\Steam");

        size_t merged = 0;
        for (size_t i = 0; i < total; ++i) {
            const ModSource& mod = opt.mods[i];
            const int mi = static_cast<int>(i);
            const double frac = unpackStart + (0.90 - unpackStart) * (static_cast<double>(i) / total);
            log("[" + std::to_string(i + 1) + "/" + std::to_string(total) + "] Unpacking and merging: " +
                mod.label());
            emit(mi, ModState::Unpacking, frac,
                 "Unpacking " + std::to_string(i + 1) + " of " + std::to_string(total) + ": " + mod.label());

            std::vector<fs::path> vpks, loose;
            std::string why;
            if (mod.isWorkshop()) {
                fs::path v = locateDownloadedVpk(mod.id, roots);
                if (v.empty()) why = "Steam did not download any files for this item (does your account own L4D2?)";
                else vpks.push_back(v);
            } else {
                LocalContent lc = prepareLocalFile(mod.file, workDir / ("local" + std::to_string(i)), log);
                why = lc.error;
                vpks = lc.vpks;
                loose = lc.looseDirs;
            }

            size_t parts = 0;
            for (const auto& vpk : vpks) {
                try {
                    log("Extracting VPK: " + u8(vpk.filename()));
                    ProcResult r = runProcess({u8(vpkExe), u8(vpk)}, false);
                    fs::path folder = vpk;
                    folder.replace_extension("");  // vpk.exe unpacks next to the file, same name
                    std::error_code e2;
                    if (!r.ok() || !fs::is_directory(folder, e2))
                        throw std::runtime_error("vpk.exe could not unpack " + u8(vpk.filename()));
                    mergeFolders(folder, packDir);
                    removeAllQuiet(folder);
                    ++parts;
                } catch (const std::exception& e) {
                    why = e.what();
                }
            }
            for (const auto& dir : loose) {
                try {
                    log("Adding loose game files from: " + u8(dir.filename()));
                    mergeFolders(dir, packDir);
                    ++parts;
                } catch (const std::exception& e) {
                    why = e.what();
                }
            }
            if (parts > 0) {
                ++merged;
                emit(mi, ModState::Done, -1, "");
            } else {
                if (why.empty()) why = "nothing to install";
                log("[WARNING] " + mod.label() + ": " + why);
                emit(mi, ModState::Failed, -1, "", why);
            }
        }
        if (merged == 0) {
            error = "None of the selected mods could be installed. Nothing was changed.";
            removeAllQuiet(packDir);
            removeAllQuiet(workDir);
            return false;
        }

        // --- pack: vpk.exe on platform/pak01_dir -> platform/pak01_dir.vpk ----------------
        log("Compiling and packing mods in the platform folder...");
        emit(-1, ModState::Queued, 0.92, "Packing everything into pak01_dir.vpk...");
        fs::remove(oldTmp, ec);
        bool movedOld = false;
        if (fs::exists(destVpk, ec)) {  // keep the old pack until the new one is proven good
            fs::rename(destVpk, oldTmp);
            movedOld = true;
        }
        ProcResult pk = runProcess({u8(vpkExe), u8(packDir)}, false);
        if (!pk.ok() || !fs::exists(destVpk, ec)) {
            fs::remove(destVpk, ec);
            if (movedOld) fs::rename(oldTmp, destVpk, ec);
            removeAllQuiet(packDir);
            error = "vpk.exe failed to build the new mod pack. Your existing pack was not touched.";
            return false;
        }
        if (movedOld) fs::remove(oldTmp, ec);
        removeAllQuiet(packDir);
        removeAllQuiet(workDir);
        emit(-1, ModState::Queued, 1.0, "Done - saved to platform/pak01_dir.vpk");
        log("Success! Compiled all mods and saved to platform/pak01_dir.vpk!");
        if (merged < total)
            log("Note: " + std::to_string(total - merged) + " mod(s) were skipped (see warnings above).");
        return true;
    } catch (const std::exception& e) {
        std::error_code ec;
        if (!fs::exists(destVpk, ec) && fs::exists(oldTmp, ec)) fs::rename(oldTmp, destVpk, ec);
        error = std::string("An error occurred during install: ") + e.what();
        removeAllQuiet(packDir);
        return false;
    }
}

// =============================================================================
// Vanilla toggle
// =============================================================================
VanillaState vanillaState(const fs::path& d) {
    std::error_code ec;
    if (fs::exists(platformVpk(d), ec)) return VanillaState::Modded;
    if (fs::exists(platformBackup(d), ec)) return VanillaState::VanillaWithBackup;
    return VanillaState::VanillaNoBackup;
}

bool disableModpack(const fs::path& d, bool overwriteBackup, std::string& error) {
    std::error_code ec;
    fs::path vpk = platformVpk(d), bak = platformBackup(d);
    if (!fs::exists(vpk, ec)) {
        error = "No custom mod pack was detected in your platform directory.";
        return false;
    }
    if (fs::exists(bak, ec)) {
        if (!overwriteBackup) {
            error = "A backup already exists.";
            return false;
        }
        fs::remove(bak, ec);
    }
    fs::rename(vpk, bak, ec);
    if (ec) {
        error = "Failed to back up the mod pack: " + ec.message();
        return false;
    }
    return true;
}

bool deleteAllModpacks(const fs::path& d, int& removed, std::string& error) {
    removed = 0;
    std::error_code ec;
    fs::path vpk = platformVpk(d), bak = platformBackup(d);
    fs::path repl = vpk;
    repl += ".replacing";
    fs::path folder = vpk.parent_path() / "pak01_dir";
    for (const fs::path& f : {vpk, bak, repl}) {
        if (!fs::exists(f, ec)) continue;
        if (!fs::remove(f, ec) || ec) {
            error = "Could not delete " + u8(f.filename()) + ": " + ec.message() +
                    "\nIs Left 4 Dead 2 still running?";
            return false;
        }
        ++removed;
    }
    if (fs::is_directory(folder, ec)) {
        removeAllQuiet(folder);
        ++removed;
    }
    return true;
}

bool restoreModpack(const fs::path& d, std::string& error) {
    std::error_code ec;
    fs::path vpk = platformVpk(d), bak = platformBackup(d);
    if (!fs::exists(bak, ec)) {
        error = "No backup was found.";
        return false;
    }
    if (fs::exists(vpk, ec)) {
        error = "A mod pack is already active.";
        return false;
    }
    fs::rename(bak, vpk, ec);
    if (ec) {
        error = "Failed to restore backup: " + ec.message();
        return false;
    }
    return true;
}

}  // namespace l4d2

#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <cstdio>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace l4d2 {

static const char* kAppId = "550";  // Left 4 Dead 2

// =============================================================================
// Config: minimal flat-JSON reader/writer (string values only)
// =============================================================================
namespace {

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

struct JsonCursor {
    const std::string& s;
    size_t i = 0;
    explicit JsonCursor(const std::string& str) : s(str) {}
    bool eof() const { return i >= s.size(); }
    void ws() {
        while (!eof() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    }
    bool eat(char c) {
        ws();
        if (!eof() && s[i] == c) {
            ++i;
            return true;
        }
        return false;
    }

    bool hex4(uint32_t& out) {
        if (i + 4 > s.size()) return false;
        out = 0;
        for (int k = 0; k < 4; ++k) {
            char c = s[i + k];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= c - '0';
            else if (c >= 'a' && c <= 'f') out |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') out |= c - 'A' + 10;
            else return false;
        }
        i += 4;
        return true;
    }

    bool str(std::string& out) {
        ws();
        if (eof() || s[i] != '"') return false;
        ++i;
        out.clear();
        while (!eof()) {
            char c = s[i++];
            if (c == '"') return true;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (eof()) return false;
            char e = s[i++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    uint32_t cp;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.size() && s[i] == '\\' &&
                        s[i + 1] == 'u') {
                        i += 2;
                        uint32_t lo;
                        if (!hex4(lo)) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default: return false;
            }
        }
        return false;
    }

    // Skip any JSON value (used for non-string values we don't care about).
    void skipValue() {
        ws();
        int depth = 0;
        while (!eof()) {
            char c = s[i];
            if (c == '"') {
                std::string tmp;
                if (!str(tmp)) return;
                if (depth == 0) return;
                continue;
            }
            if (c == '{' || c == '[') ++depth;
            else if (c == '}' || c == ']') {
                if (depth == 0) return;
                --depth;
                if (depth == 0) {
                    ++i;
                    return;
                }
            } else if (c == ',' && depth == 0) {
                return;
            }
            ++i;
        }
    }
};

std::string jsonEscape(const std::string& in) {
    std::string out;
    for (unsigned char c : in) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out;
}

}  // namespace

std::map<std::string, std::string> parseFlatJson(const std::string& text) {
    std::map<std::string, std::string> result;
    JsonCursor cur(text);
    if (!cur.eat('{')) return result;
    while (true) {
        cur.ws();
        if (cur.eof() || cur.eat('}')) break;
        std::string key, value;
        if (!cur.str(key)) break;
        if (!cur.eat(':')) break;
        cur.ws();
        if (!cur.eof() && cur.s[cur.i] == '"') {
            if (!cur.str(value)) break;
            result[key] = value;
        } else {
            cur.skipValue();
        }
        cur.eat(',');
    }
    return result;
}

std::string writeFlatJson(const std::map<std::string, std::string>& m) {
    std::string out = "{\n";
    size_t n = 0;
    for (const auto& [k, v] : m) {
        out += "    \"" + jsonEscape(k) + "\": \"" + jsonEscape(v) + "\"";
        out += (++n < m.size()) ? ",\n" : "\n";
    }
    out += "}\n";
    return out;
}

fs::path configFilePath() {
    fs::path base;
#ifdef _WIN32
    if (const char* la = std::getenv("LOCALAPPDATA")) base = fs::u8path(la);
    else if (const char* up = std::getenv("USERPROFILE")) base = fs::u8path(up) / "AppData" / "Local";
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME")) base = xdg;
    else if (const char* home = std::getenv("HOME")) base = fs::path(home) / ".config";
#endif
    if (base.empty()) base = fs::temp_directory_path();
    return base / "L4D2VersusDownloader" / "l4d2_config.json";
}

std::map<std::string, std::string> loadConfig(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    std::stringstream ss;
    ss << in.rdbuf();
    return parseFlatJson(ss.str());
}

bool saveConfig(const fs::path& file, std::map<std::string, std::string> cfg) {
    // Older versions of the Python tool stored the Steam password in plain text.
    // Never keep it around.
    cfg.erase("steam_password");
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << writeFlatJson(cfg);
    return static_cast<bool>(out);
}

// =============================================================================
// Workshop ids
// =============================================================================
std::string extractWorkshopId(const std::string& input) {
    // trim
    size_t b = 0, e = input.size();
    while (b < e && std::isspace(static_cast<unsigned char>(input[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(input[e - 1]))) --e;
    std::string t = input.substr(b, e - b);
    if (t.empty()) return "";

    static const std::regex re(R"(id=(\d+))");
    std::smatch m;
    if (std::regex_search(t, m, re)) return m[1].str();

    if (std::all_of(t.begin(), t.end(), [](unsigned char c) { return std::isdigit(c) != 0; }))
        return t;
    return "";
}

std::vector<std::string> parseModIds(const std::string& text) {
    std::vector<std::string> ids;
    std::set<std::string> seen;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        std::string id = extractWorkshopId(line);
        if (!id.empty() && seen.insert(id).second) ids.push_back(id);
    }
    return ids;
}

// =============================================================================
// Minimal JSON DOM (for Steam Web API replies)
// =============================================================================
namespace {

struct JValue {
    enum Type { Null, Bool, Num, Str, Arr, Obj } t = Null;
    double n = 0;
    bool b = false;
    std::string s;
    std::vector<JValue> a;
    std::vector<std::pair<std::string, JValue>> o;

    const JValue* get(const std::string& k) const {
        if (t != Obj) return nullptr;
        for (const auto& kv : o)
            if (kv.first == k) return &kv.second;
        return nullptr;
    }
    std::string asId() const {
        if (t == Str) return s;
        if (t == Num) {
            char buf[40];
            std::snprintf(buf, sizeof buf, "%.0f", n);
            return buf;
        }
        return "";
    }
    int asInt() const {
        if (t == Num) return static_cast<int>(n);
        if (t == Str) return std::atoi(s.c_str());
        return 0;
    }
};

bool parseValue(JsonCursor& c, JValue& v, int depth) {
    if (depth > 64) return false;
    c.ws();
    if (c.eof()) return false;
    char ch = c.s[c.i];
    if (ch == '{') {
        ++c.i;
        v.t = JValue::Obj;
        if (c.eat('}')) return true;
        while (true) {
            std::string key;
            if (!c.str(key) || !c.eat(':')) return false;
            JValue child;
            if (!parseValue(c, child, depth + 1)) return false;
            v.o.emplace_back(std::move(key), std::move(child));
            if (c.eat(',')) continue;
            return c.eat('}');
        }
    }
    if (ch == '[') {
        ++c.i;
        v.t = JValue::Arr;
        if (c.eat(']')) return true;
        while (true) {
            JValue child;
            if (!parseValue(c, child, depth + 1)) return false;
            v.a.push_back(std::move(child));
            if (c.eat(',')) continue;
            return c.eat(']');
        }
    }
    if (ch == '"') {
        v.t = JValue::Str;
        return c.str(v.s);
    }
    auto lit = [&](const char* word) {
        size_t len = std::strlen(word);
        if (c.s.compare(c.i, len, word) == 0) {
            c.i += len;
            return true;
        }
        return false;
    };
    if (lit("true")) { v.t = JValue::Bool; v.b = true; return true; }
    if (lit("false")) { v.t = JValue::Bool; v.b = false; return true; }
    if (lit("null")) { v.t = JValue::Null; return true; }
    size_t j = c.i;
    while (j < c.s.size() && std::strchr("+-0123456789.eE", c.s[j])) ++j;
    if (j == c.i) return false;
    v.t = JValue::Num;
    v.n = std::strtod(c.s.substr(c.i, j - c.i).c_str(), nullptr);
    c.i = j;
    return true;
}

}  // namespace

std::vector<WorkshopInfo> parsePublishedFileDetails(const std::string& json) {
    std::vector<WorkshopInfo> out;
    JValue root;
    JsonCursor cur(json);
    if (!parseValue(cur, root, 0)) return out;
    const JValue* resp = root.get("response");
    const JValue* arr = resp ? resp->get("publishedfiledetails") : nullptr;
    if (!arr || arr->t != JValue::Arr) return out;
    for (const auto& e : arr->a) {
        WorkshopInfo w;
        if (auto p = e.get("publishedfileid")) w.id = p->asId();
        if (auto p = e.get("title")) w.title = p->s;
        if (auto p = e.get("description")) w.desc = p->s;
        if (auto p = e.get("file_size")) w.fileSize = std::atoll(p->asId().c_str());
        if (auto p = e.get("file_type")) w.fileType = p->asInt();
        if (auto p = e.get("consumer_app_id")) w.appId = p->asInt();
        if (w.appId == 0)
            if (auto p = e.get("creator_app_id")) w.appId = p->asInt();
        if (auto p = e.get("result")) w.found = p->asInt() == 1;
        else w.found = !w.title.empty();
        if (!w.id.empty()) out.push_back(std::move(w));
    }
    return out;
}

std::vector<std::string> parseCollectionChildren(const std::string& json) {
    std::vector<std::string> out;
    JValue root;
    JsonCursor cur(json);
    if (!parseValue(cur, root, 0)) return out;
    const JValue* resp = root.get("response");
    const JValue* arr = resp ? resp->get("collectiondetails") : nullptr;
    if (!arr || arr->t != JValue::Arr || arr->a.empty()) return out;
    const JValue* kids = arr->a[0].get("children");
    if (!kids || kids->t != JValue::Arr) return out;
    for (const auto& k : kids->a)
        if (auto p = k.get("publishedfileid")) {
            std::string id = p->asId();
            if (!id.empty()) out.push_back(id);
        }
    return out;
}

// =============================================================================
// Steam Web API (WinHTTP)
// =============================================================================
#ifdef _WIN32
namespace {

bool httpPostForm(const wchar_t* host, const wchar_t* path, const std::string& body,
                  std::string& response, std::string& err) {
    response.clear();
    HINTERNET ses = WinHttpOpen(L"L4D2AddonInstaller/4.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) {
        err = "Could not start the network client.";
        return false;
    }
    WinHttpSetTimeouts(ses, 10000, 10000, 15000, 20000);
    HINTERNET con = WinHttpConnect(ses, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET req = con ? WinHttpOpenRequest(con, L"POST", path, nullptr, WINHTTP_NO_REFERER,
                                             WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                        : nullptr;
    bool ok = false;
    if (req) {
        const wchar_t* hdr = L"Content-Type: application/x-www-form-urlencoded";
        ok = WinHttpSendRequest(req, hdr, static_cast<DWORD>(-1), const_cast<char*>(body.data()),
                                static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()),
                                0) &&
             WinHttpReceiveResponse(req, nullptr);
        if (!ok) {
            err = "Could not reach Steam (error " + std::to_string(GetLastError()) + ").";
        } else {
            DWORD status = 0, sz = sizeof status;
            WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz,
                                WINHTTP_NO_HEADER_INDEX);
            if (status != 200) {
                err = "Steam answered with HTTP " + std::to_string(status) + ".";
                ok = false;
            }
        }
        while (ok) {
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(req, &avail) || avail == 0) break;
            std::string chunk(avail, '\0');
            DWORD got = 0;
            if (!WinHttpReadData(req, chunk.data(), avail, &got) || got == 0) break;
            response.append(chunk.data(), got);
        }
    } else {
        err = "Could not reach Steam.";
    }
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return ok;
}

}  // namespace
#endif

bool fetchWorkshopInfo(const std::vector<std::string>& ids, std::vector<WorkshopInfo>& out,
                       std::string& err) {
    out.clear();
#ifdef _WIN32
    for (size_t start = 0; start < ids.size(); start += 100) {
        size_t n = std::min<size_t>(100, ids.size() - start);
        std::string body = "itemcount=" + std::to_string(n);
        for (size_t i = 0; i < n; ++i)
            body += "&publishedfileids%5B" + std::to_string(i) + "%5D=" + ids[start + i];
        std::string resp;
        if (!httpPostForm(L"api.steampowered.com",
                          L"/ISteamRemoteStorage/GetPublishedFileDetails/v1/", body, resp, err))
            return false;
        auto part = parsePublishedFileDetails(resp);
        out.insert(out.end(), part.begin(), part.end());
    }
    return true;
#else
    (void)ids;
    err = "Steam lookups are only available on Windows.";
    return false;
#endif
}

bool fetchCollectionChildren(const std::string& id, std::vector<std::string>& out,
                             std::string& err) {
    out.clear();
#ifdef _WIN32
    std::string resp;
    std::string body = "collectioncount=1&publishedfileids%5B0%5D=" + id;
    if (!httpPostForm(L"api.steampowered.com", L"/ISteamRemoteStorage/GetCollectionDetails/v1/",
                      body, resp, err))
        return false;
    out = parseCollectionChildren(resp);
    return true;
#else
    (void)id;
    err = "Steam lookups are only available on Windows.";
    return false;
#endif
}

// =============================================================================
// Local files (GameBanana / GameMaps / ModDB downloads)
// =============================================================================
std::string ModSource::label() const {
    if (!title.empty()) return title;
    if (!file.empty()) return file.filename().u8string();
    return "Workshop item " + id;
}

bool isSupportedModFile(const fs::path& file) {
    std::string e = file.extension().u8string();
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char ch) { return std::tolower(ch); });
    return e == ".vpk" || e == ".zip" || e == ".7z" || e == ".rar";
}

namespace {

bool looksLikeGameContent(const fs::path& dir) {
    static const char* names[] = {"models",  "materials", "sound",    "scripts",
                                  "maps",    "particles", "resource", "scenes",
                                  "missions", "cfg",      "media",    "expressions"};
    std::error_code ec;
    for (const char* n : names)
        if (fs::is_directory(dir / n, ec)) return true;
    return fs::exists(dir / "addoninfo.txt", ec);
}

// Shallowest folder (depth <= 3) that directly contains game folders.
fs::path findLooseRoot(const fs::path& dir, int depth) {
    std::error_code ec;
    if (looksLikeGameContent(dir)) return dir;
    if (depth >= 3) return {};
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (!e.is_directory(ec)) continue;
        fs::path r = findLooseRoot(e.path(), depth + 1);
        if (!r.empty()) return r;
    }
    return {};
}

}  // namespace

LocalContent prepareLocalFile(const fs::path& file, const fs::path& stageDir, const LogFn& log) {
    LocalContent r;
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) {
        r.error = "File not found: " + file.u8string();
        return r;
    }
    if (!isSupportedModFile(file)) {
        r.error = "Unsupported file type (use .vpk, .zip, .7z or .rar).";
        return r;
    }
    fs::remove_all(stageDir, ec);
    fs::create_directories(stageDir, ec);

    std::string ext = file.extension().u8string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return std::tolower(ch); });

    if (ext == ".vpk") {
        fs::path dest = stageDir / file.filename();
        fs::copy_file(file, dest, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            r.error = "Could not copy " + file.filename().u8string() + ": " + ec.message();
            return r;
        }
        r.vpks.push_back(dest);
        return r;
    }

    // Archive: extract with the bsdtar that ships with Windows 10/11 (handles zip/7z/rar).
    fs::path outDir = stageDir / "extracted";
    fs::create_directories(outDir, ec);
    std::vector<std::string> cmd;
#ifdef _WIN32
    std::string tarExe = "tar";
    if (const char* root = std::getenv("SystemRoot")) {
        fs::path p = fs::u8path(root) / "System32" / "tar.exe";
        if (fs::exists(p, ec)) tarExe = p.u8string();
    }
    cmd = {tarExe, "-xf", file.u8string(), "-C", outDir.u8string()};
#else
    if (ext == ".zip") cmd = {"unzip", "-q", "-o", file.u8string(), "-d", outDir.u8string()};
    else cmd = {"tar", "-xf", file.u8string(), "-C", outDir.u8string()};
#endif
    log("Extracting archive: " + file.filename().u8string());
    ProcResult pr = runProcess(cmd, false);
    if (!pr.ok()) {
        r.error = "Could not extract " + file.filename().u8string() +
                  (ext == ".rar" || ext == ".7z"
                       ? ". Extract it with 7-Zip yourself and add the .vpk instead."
                       : ".");
        return r;
    }
    std::vector<fs::path> found;
    for (fs::recursive_directory_iterator it(outDir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        std::string e = it->path().extension().u8string();
        std::transform(e.begin(), e.end(), e.begin(), [](unsigned char ch) { return std::tolower(ch); });
        if (e == ".vpk") found.push_back(it->path());
    }
    std::sort(found.begin(), found.end());
    if (!found.empty()) {
        r.vpks = std::move(found);
        return r;
    }
    fs::path loose = findLooseRoot(outDir, 0);
    if (!loose.empty()) {
        r.looseDirs.push_back(loose);
        return r;
    }
    r.error = "No .vpk or game files (models, materials, maps, ...) found inside the archive.";
    return r;
}

// =============================================================================
// Processes
// =============================================================================
#ifdef _WIN32
namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

// Quoting that round-trips through CommandLineToArgvW.
std::wstring quoteArg(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\n\v\"") == std::wstring::npos) return a;
    std::wstring r = L"\"";
    size_t backslashes = 0;
    for (wchar_t c : a) {
        if (c == L'\\') {
            ++backslashes;
        } else if (c == L'"') {
            r.append(backslashes * 2 + 1, L'\\');
            r.push_back(L'"');
            backslashes = 0;
        } else {
            r.append(backslashes, L'\\');
            backslashes = 0;
            r.push_back(c);
        }
    }
    r.append(backslashes * 2, L'\\');
    r.push_back(L'"');
    return r;
}

}  // namespace

ProcResult runProcess(const std::vector<std::string>& argv, bool showConsole) {
    ProcResult res;
    if (argv.empty()) return res;
    std::wstring cmd;
    for (size_t i = 0; i < argv.size(); ++i) {
        if (i) cmd += L' ';
        cmd += quoteArg(widen(argv[i]));
    }
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    DWORD flags = showConsole ? CREATE_NEW_CONSOLE : CREATE_NO_WINDOW;
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, flags, nullptr, nullptr, &si,
                        &pi))
        return res;
    res.started = true;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    res.exitCode = static_cast<int>(code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return res;
}
#else
ProcResult runProcess(const std::vector<std::string>& argv, bool) {
    ProcResult res;
    if (argv.empty()) return res;
    pid_t pid = fork();
    if (pid < 0) return res;
    if (pid == 0) {
        std::vector<char*> args;
        for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
        args.push_back(nullptr);
        execvp(args[0], args.data());
        _exit(127);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    res.started = true;
    res.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    if (res.exitCode == 127) res.started = false;  // exec failed
    return res;
}
#endif

// =============================================================================
// Game folder
// =============================================================================
bool isValidGameDir(const fs::path& d) {
    std::error_code ec;
    return fs::exists(d / "bin" / "vpk.exe", ec);
}
fs::path platformVpk(const fs::path& d) { return d / "platform" / "pak01_dir.vpk"; }
fs::path platformBackup(const fs::path& d) { return d / "platform" / "pak01_dir.vpk.backup"; }


fs::path normalizeGameDir(const fs::path& picked) {
    std::error_code ec;
    if (picked.empty()) return {};
    fs::path p = picked.lexically_normal();
    while (!p.empty() && p.filename().empty()) p = p.parent_path();  // strip trailing slash
    // The pick itself, or a few folders above it (platform, left4dead2, bin ...).
    fs::path up = p;
    for (int i = 0; i < 3 && !up.empty(); ++i) {
        if (isValidGameDir(up)) return up;
        if (up == up.parent_path()) break;
        up = up.parent_path();
    }
    // Or something that contains the game: library root, steamapps, steamapps/common.
    const fs::path rels[] = {"Left 4 Dead 2", "common/Left 4 Dead 2",
                             "steamapps/common/Left 4 Dead 2"};
    for (const auto& r : rels)
        if (isValidGameDir(p / r)) return p / r;
    return {};
}

namespace {
std::string lowerStr(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) { return std::tolower(ch); });
    return s;
}
}  // namespace

fs::path resolveGameDir(const fs::path& picked) {
    std::error_code ec;
    fs::path strict = normalizeGameDir(picked);
    if (!strict.empty()) return strict;
    if (picked.empty()) return {};
    fs::path p = picked.lexically_normal();
    while (!p.empty() && p.filename().empty()) p = p.parent_path();
    if (lowerStr(p.filename().u8string()) == "platform" && !p.parent_path().empty() &&
        p.parent_path() != p)
        return p.parent_path();
    if (fs::is_directory(p / "platform", ec)) return p;
    return {};
}

fs::path findVpkExe(const fs::path& root) {
    std::error_code ec;
    fs::path direct = root / "bin" / "vpk.exe";
    if (fs::exists(direct, ec)) return direct;
    // shallow search (depth <= 2) for odd layouts
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (it.depth() > 2) {
            it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file(ec) && lowerStr(it->path().filename().u8string()) == "vpk.exe")
            return it->path();
    }
    return {};
}

std::vector<fs::path> parseLibraryFolders(const std::string& text) {
    // Lines look like:   "path"        "D:\\SteamLibrary"
    std::vector<fs::path> out;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        size_t a = line.find('"');
        if (a == std::string::npos) continue;
        size_t b = line.find('"', a + 1);
        if (b == std::string::npos || line.substr(a + 1, b - a - 1) != "path") continue;
        size_t c = line.find('"', b + 1);
        if (c == std::string::npos) continue;
        std::string val;
        size_t i = c + 1;
        for (; i < line.size() && line[i] != '"'; ++i) {
            if (line[i] == '\\' && i + 1 < line.size()) ++i;  // VDF escapes backslashes
            val += line[i];
        }
        if (!val.empty()) out.push_back(fs::u8path(val));
    }
    return out;
}

std::vector<fs::path> findGameDirsIn(const std::vector<fs::path>& steamRoots) {
    std::vector<fs::path> libs, found;
    std::set<std::string> seen;
    auto addLib = [&](const fs::path& p) {
        std::string key = p.lexically_normal().generic_string();
        std::transform(key.begin(), key.end(), key.begin(),
                       [](unsigned char ch) { return std::tolower(ch); });
        while (key.size() > 1 && key.back() == '/') key.pop_back();
        if (seen.insert(key).second) libs.push_back(p);
    };
    for (const auto& root : steamRoots) {
        std::error_code ec;
        if (!fs::is_directory(root, ec)) continue;
        addLib(root);
        for (const char* vdf : {"steamapps/libraryfolders.vdf", "config/libraryfolders.vdf"}) {
            std::ifstream in(root / vdf, std::ios::binary);
            if (!in) continue;
            std::stringstream ss;
            ss << in.rdbuf();
            for (const auto& lib : parseLibraryFolders(ss.str())) addLib(lib);
        }
    }
    std::set<std::string> dup;
    for (const auto& lib : libs) {
        std::vector<fs::path> cands = {lib / "steamapps" / "common" / "Left 4 Dead 2"};
        // appmanifest_550.acf names the real install folder
        std::ifstream mf(lib / "steamapps" / "appmanifest_550.acf", std::ios::binary);
        if (mf) {
            std::string line;
            while (std::getline(mf, line)) {
                size_t k = line.find("\"installdir\"");
                if (k == std::string::npos) continue;
                size_t a = line.find('"', k + 12);
                size_t b = (a == std::string::npos) ? a : line.find('"', a + 1);
                if (b != std::string::npos)
                    cands.push_back(lib / "steamapps" / "common" / fs::u8path(line.substr(a + 1, b - a - 1)));
            }
        }
        for (const auto& c : cands) {
            if (!isValidGameDir(c)) continue;
            std::string key = c.lexically_normal().generic_string();
            std::transform(key.begin(), key.end(), key.begin(),
                           [](unsigned char ch) { return std::tolower(ch); });
            if (dup.insert(key).second) found.push_back(c);
        }
    }
    return found;
}

std::vector<fs::path> findGameDirs() {
    std::vector<fs::path> roots;
#ifdef _WIN32
    auto regStr = [](HKEY root, const wchar_t* sub, const wchar_t* name) -> fs::path {
        wchar_t buf[MAX_PATH * 2];
        DWORD size = sizeof buf;
        if (RegGetValueW(root, sub, name, RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS)
            return fs::path(buf);
        return {};
    };
    fs::path p;
    if (!(p = regStr(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath")).empty()) roots.push_back(p);
    if (!(p = regStr(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath")).empty()) roots.push_back(p);
    if (!(p = regStr(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath")).empty()) roots.push_back(p);
    DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(drives & (1u << i))) continue;
        fs::path d = std::wstring(1, static_cast<wchar_t>(L'A' + i)) + L":\\";
        for (const char* sub : {"Program Files (x86)\\Steam", "Program Files\\Steam", "Steam",
                                "SteamLibrary", "Games\\Steam", "Games\\SteamLibrary"})
            roots.push_back(d / sub);
    }
#else
    if (const char* home = std::getenv("HOME")) {
        roots.push_back(fs::path(home) / ".steam" / "steam");
        roots.push_back(fs::path(home) / ".local" / "share" / "Steam");
    }
#endif
    return findGameDirsIn(roots);
}

// =============================================================================
// SteamCMD
// =============================================================================
namespace {

[[maybe_unused]] fs::path envPath(const char* name) {
    const char* v = std::getenv(name);
    return v ? fs::u8path(v) : fs::path();
}

#ifdef _WIN32
const char* kSteamcmdName = "steamcmd.exe";
const char kPathSep = ';';
#else
const char* kSteamcmdName = "steamcmd";
const char kPathSep = ':';
#endif

}  // namespace

fs::path findSteamcmd() {
    std::error_code ec;
    std::vector<fs::path> candidates;
#ifdef _WIN32
    fs::path local = envPath("LOCALAPPDATA");
    if (!local.empty())
        candidates.push_back(local / "Microsoft" / "WinGet" / "Packages" /
                             "Valve.SteamCMD_Microsoft.Winget.Source_8wekyb3d8bbwe" /
                             kSteamcmdName);
    candidates.push_back(fs::path("C:\\steamcmd") / kSteamcmdName);
#endif
    if (const char* p = std::getenv("PATH")) {
        std::string path = p;
        size_t start = 0;
        while (start <= path.size()) {
            size_t end = path.find(kPathSep, start);
            if (end == std::string::npos) end = path.size();
            if (end > start) candidates.push_back(fs::u8path(path.substr(start, end - start)) / kSteamcmdName);
            start = end + 1;
        }
    }
    for (const auto& c : candidates)
        if (fs::is_regular_file(c, ec)) return c;
    return {};
}

fs::path ensureSteamcmd(const LogFn& log) {
    fs::path p = findSteamcmd();
    if (!p.empty()) return p;
#ifdef _WIN32
    log("SteamCMD was not found on your PC.");
    log("Attempting to automatically install SteamCMD using WinGet...");
    ProcResult r = runProcess({"winget", "install", "-e", "--id", "Valve.SteamCMD",
                               "--accept-source-agreements", "--accept-package-agreements"},
                              true);
    if (r.ok()) {
        p = findSteamcmd();
        if (!p.empty()) {
            log("SteamCMD was installed successfully!");
            return p;
        }
    }
    log("Automatic WinGet installation failed.");
#else
    log("SteamCMD was not found.");
#endif
    return {};
}

// =============================================================================
// Install
// =============================================================================
fs::path locateDownloadedVpk(const std::string& modId, const std::vector<fs::path>& roots) {
    std::error_code ec;
    for (const auto& root : roots) {
        // steamcmd stores workshop items at <root>/steamapps/workshop/content/<appid>/<id>
        fs::path dir = root / "steamapps" / "workshop" / "content" / kAppId / modId;
        if (!fs::is_directory(dir, ec)) continue;

        fs::path legacy;
        for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            std::string name = it->path().filename().u8string();
            if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".vpk") == 0)
                return it->path();
            if (name.size() >= 11 && name.compare(name.size() - 11, 11, "_legacy.bin") == 0)
                legacy = it->path();
        }
        if (!legacy.empty()) {
            // Old-style workshop items ship as a renamed VPK.
            fs::path renamed = legacy.parent_path() / (modId + ".vpk");
            fs::remove(renamed, ec);
            fs::rename(legacy, renamed, ec);
            if (!ec) return renamed;
        }
    }
    return {};
}

void mergeFolders(const fs::path& src, const fs::path& dst) {
    fs::create_directories(dst);
    for (fs::recursive_directory_iterator it(src), end; it != end; ++it) {
        fs::path rel = fs::relative(it->path(), src);
        fs::path target = dst / rel;
        if (it->is_directory()) {
            fs::create_directories(target);
        } else if (it->is_regular_file()) {
            fs::create_directories(target.parent_path());
            fs::copy_file(it->path(), target, fs::copy_options::overwrite_existing);
        }
    }
}

namespace {

std::string u8(const fs::path& p) { return p.u8string(); }

void removeAllQuiet(const fs::path& p) {
    std::error_code ec;
    fs::remove_all(p, ec);
}

}  // namespace

bool installMods(const InstallOptions& opt, const LogFn& log, std::string& error) {
    error.clear();
    auto emit = [&](int idx, ModState st, double frac, const std::string& stage,
                    const std::string& note = std::string()) {
        if (!opt.progress) return;
        Progress p;
        p.modIndex = idx;
        p.state = st;
        p.fraction = frac;
        p.stage = stage;
        p.note = note;
        opt.progress(p);
    };

    if (opt.mods.empty()) {
        error = "The mod list is empty. Add a Workshop link, ID or file first.";
        return false;
    }
    const bool anyWorkshop = std::any_of(opt.mods.begin(), opt.mods.end(),
                                         [](const ModSource& m) { return m.isWorkshop(); });
    const fs::path platformDir = opt.l4d2Dir / "platform";
    std::error_code ec0;
    if (!fs::is_directory(platformDir, ec0)) {
        error = "The platform folder does not exist:\n" + u8(platformDir);
        return false;
    }
    const fs::path vpkExe = findVpkExe(opt.l4d2Dir);
    if (vpkExe.empty()) {
        error = "Could not find vpk.exe. It is normally at:\n" + u8(opt.l4d2Dir / "bin" / "vpk.exe");
        return false;
    }
    if (anyWorkshop && opt.steamcmd.empty()) {
        error = "SteamCMD is not available.";
        return false;
    }
    if (anyWorkshop && opt.username.empty()) {
        error = "Please enter your Steam username (the account must own Left 4 Dead 2).";
        return false;
    }

    const size_t total = opt.mods.size();
    const fs::path destVpk = platformVpk(opt.l4d2Dir);  // platform/pak01_dir.vpk (final result)
    const fs::path workDir =
        opt.workDir.empty() ? fs::temp_directory_path() / "l4d2_temp_download" : opt.workDir;
    const fs::path packDir = platformDir / "pak01_dir";  // vpk.exe packs this folder -> pak01_dir.vpk
    fs::path oldTmp = destVpk;
    oldTmp += ".replacing";

    try {
        emit(-1, ModState::Queued, 0.02, "Preparing workspace...");
        removeAllQuiet(workDir);
        removeAllQuiet(packDir);
        fs::create_directories(workDir);

        std::error_code ec;
        const bool existing = fs::exists(destVpk, ec);

        // --- merge mode: unpack the current mod pack into platform/pak01_dir first -----
        if (opt.mode == PackMode::Merge && existing) {
            log("Option chosen: MERGE. Unpacking current modpack to mix with new mods...");
            emit(-1, ModState::Queued, 0.04, "Unpacking your current mod pack...");
            ProcResult r = runProcess({u8(vpkExe), u8(destVpk)}, false);  // -> platform/pak01_dir
            if (r.ok() && fs::is_directory(packDir, ec)) {
                log("Successfully extracted existing mod pack into workspace!");
            } else {
                removeAllQuiet(packDir);
                log("[WARNING] Failed to extract the existing pak01_dir.vpk. Defaulting to clean compile.");
            }
        }
        fs::create_directories(packDir);

        // --- download all Workshop items in one SteamCMD session ----------------------
        double unpackStart = 0.10;
        if (anyWorkshop) {
            size_t n = 0;
            for (size_t i = 0; i < total; ++i)
                if (opt.mods[i].isWorkshop()) {
                    ++n;
                    emit(static_cast<int>(i), ModState::Downloading, -1, "");
                }
            log("Starting batch process for " + std::to_string(n) + " Workshop mod(s)...");
            log("Logging into Steam and processing batch queue (Check Steam Guard now if prompted)...");
            emit(-1, ModState::Queued, 0.08,
                 "Downloading from Steam - enter your password / Steam Guard code in the SteamCMD window");
            // No password on the command line: SteamCMD asks for it in its own window
            // (and for the Steam Guard code), then remembers the login for next time.
            std::vector<std::string> cmd = {u8(opt.steamcmd), "+force_install_dir", u8(workDir),
                                            "+login", opt.username};
            for (const auto& m : opt.mods) {
                if (!m.isWorkshop()) continue;
                cmd.push_back("+workshop_download_item");
                cmd.push_back(kAppId);
                cmd.push_back(m.id);
            }
            cmd.push_back("+quit");
            ProcResult dl = runProcess(cmd, true);
            if (!dl.started) {
                error = "Could not start SteamCMD.";
                removeAllQuiet(packDir);
                return false;
            }
            if (dl.exitCode != 0) {
                error = "SteamCMD batch download failed (exit code " + std::to_string(dl.exitCode) + ").";
                removeAllQuiet(packDir);
                return false;
            }
            unpackStart = 0.50;
        }

        // --- unpack each mod and merge it into platform/pak01_dir ------------------------
        std::vector<fs::path> roots = {workDir, opt.steamcmd.parent_path()};
        if (const char* up = std::getenv("USERPROFILE")) roots.push_back(fs::u8path(up) / "Steam");
        roots.push_back("C:\\Program Files (x86)\\Steam");
        roots.push_back("C:\\Steam");

        size_t merged = 0;
        for (size_t i = 0; i < total; ++i) {
            const ModSource& mod = opt.mods[i];
            const int mi = static_cast<int>(i);
            const double frac = unpackStart + (0.90 - unpackStart) * (static_cast<double>(i) / total);
            log("[" + std::to_string(i + 1) + "/" + std::to_string(total) + "] Unpacking and merging: " +
                mod.label());
            emit(mi, ModState::Unpacking, frac,
                 "Unpacking " + std::to_string(i + 1) + " of " + std::to_string(total) + ": " + mod.label());

            std::vector<fs::path> vpks, loose;
            std::string why;
            if (mod.isWorkshop()) {
                fs::path v = locateDownloadedVpk(mod.id, roots);
                if (v.empty()) why = "Steam did not download any files for this item (does your account own L4D2?)";
                else vpks.push_back(v);
            } else {
                LocalContent lc = prepareLocalFile(mod.file, workDir / ("local" + std::to_string(i)), log);
                why = lc.error;
                vpks = lc.vpks;
                loose = lc.looseDirs;
            }

            size_t parts = 0;
            for (const auto& vpk : vpks) {
                try {
                    log("Extracting VPK: " + u8(vpk.filename()));
                    ProcResult r = runProcess({u8(vpkExe), u8(vpk)}, false);
                    fs::path folder = vpk;
                    folder.replace_extension("");  // vpk.exe unpacks next to the file, same name
                    std::error_code e2;
                    if (!r.ok() || !fs::is_directory(folder, e2))
                        throw std::runtime_error("vpk.exe could not unpack " + u8(vpk.filename()));
                    mergeFolders(folder, packDir);
                    removeAllQuiet(folder);
                    ++parts;
                } catch (const std::exception& e) {
                    why = e.what();
                }
            }
            for (const auto& dir : loose) {
                try {
                    log("Adding loose game files from: " + u8(dir.filename()));
                    mergeFolders(dir, packDir);
                    ++parts;
                } catch (const std::exception& e) {
                    why = e.what();
                }
            }
            if (parts > 0) {
                ++merged;
                emit(mi, ModState::Done, -1, "");
            } else {
                if (why.empty()) why = "nothing to install";
                log("[WARNING] " + mod.label() + ": " + why);
                emit(mi, ModState::Failed, -1, "", why);
            }
        }
        if (merged == 0) {
            error = "None of the selected mods could be installed. Nothing was changed.";
            removeAllQuiet(packDir);
            removeAllQuiet(workDir);
            return false;
        }

        // --- pack: vpk.exe on platform/pak01_dir -> platform/pak01_dir.vpk ----------------
        log("Compiling and packing mods in the platform folder...");
        emit(-1, ModState::Queued, 0.92, "Packing everything into pak01_dir.vpk...");
        fs::remove(oldTmp, ec);
        bool movedOld = false;
        if (fs::exists(destVpk, ec)) {  // keep the old pack until the new one is proven good
            fs::rename(destVpk, oldTmp);
            movedOld = true;
        }
        ProcResult pk = runProcess({u8(vpkExe), u8(packDir)}, false);
        if (!pk.ok() || !fs::exists(destVpk, ec)) {
            fs::remove(destVpk, ec);
            if (movedOld) fs::rename(oldTmp, destVpk, ec);
            removeAllQuiet(packDir);
            error = "vpk.exe failed to build the new mod pack. Your existing pack was not touched.";
            return false;
        }
        if (movedOld) fs::remove(oldTmp, ec);
        removeAllQuiet(packDir);
        removeAllQuiet(workDir);
        emit(-1, ModState::Queued, 1.0, "Done - saved to platform/pak01_dir.vpk");
        log("Success! Compiled all mods and saved to platform/pak01_dir.vpk!");
        if (merged < total)
            log("Note: " + std::to_string(total - merged) + " mod(s) were skipped (see warnings above).");
        return true;
    } catch (const std::exception& e) {
        std::error_code ec;
        if (!fs::exists(destVpk, ec) && fs::exists(oldTmp, ec)) fs::rename(oldTmp, destVpk, ec);
        error = std::string("An error occurred during install: ") + e.what();
        removeAllQuiet(packDir);
        return false;
    }
}

// =============================================================================
// Vanilla toggle
// =============================================================================
VanillaState vanillaState(const fs::path& d) {
    std::error_code ec;
    if (fs::exists(platformVpk(d), ec)) return VanillaState::Modded;
    if (fs::exists(platformBackup(d), ec)) return VanillaState::VanillaWithBackup;
    return VanillaState::VanillaNoBackup;
}

bool disableModpack(const fs::path& d, bool overwriteBackup, std::string& error) {
    std::error_code ec;
    fs::path vpk = platformVpk(d), bak = platformBackup(d);
    if (!fs::exists(vpk, ec)) {
        error = "No custom mod pack was detected in your platform directory.";
        return false;
    }
    if (fs::exists(bak, ec)) {
        if (!overwriteBackup) {
            error = "A backup already exists.";
            return false;
        }
        fs::remove(bak, ec);
    }
    fs::rename(vpk, bak, ec);
    if (ec) {
        error = "Failed to back up the mod pack: " + ec.message();
        return false;
    }
    return true;
}

bool restoreModpack(const fs::path& d, std::string& error) {
    std::error_code ec;
    fs::path vpk = platformVpk(d), bak = platformBackup(d);
    if (!fs::exists(bak, ec)) {
        error = "No backup was found.";
        return false;
    }
    if (fs::exists(vpk, ec)) {
        error = "A mod pack is already active.";
        return false;
    }
    fs::rename(bak, vpk, ec);
    if (ec) {
        error = "Failed to restore backup: " + ec.message();
        return false;
    }
    return true;
}

}  // namespace l4d2
