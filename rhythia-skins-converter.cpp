// Rhythia Skins Converter (rsc) - adds Rhythia skins (.rhs) made on Windows to the game on Linux.
//
// Windows-made skins store paths like C:\Users\...\CapoRhythia\skins\..., so on Linux the game
// fails with "File path contains a symbolic link or reparse point". This program rewrites those
// paths, copies the skin's textures into the game folder and adds the skin as a new settings profile.
//
// Build:     g++ -O2 -static -s -o rhythia-skins-converter rhythia-skins-converter.cpp
// Runtime:   needs `unzip`; the GUI needs `zenity` or `kdialog`.
//
// License:   MIT - see LICENSE.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>
#include <map>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <algorithm>
#include <cstdint>

static const char* VERSION = "1.4.1";
static const char* APP = "Rhythia Skins Converter";

// --------------------------------------------------------------------------- //
//  Small helpers
// --------------------------------------------------------------------------- //

struct Err { std::string msg; };
static void fail(const std::string& m) { throw Err{m}; }

static std::string lower(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}
static bool ends_with(const std::string& s, const std::string& suf) {
    return s.size() >= suf.size() && s.compare(s.size()-suf.size(), suf.size(), suf) == 0;
}
static bool starts_with(const std::string& s, const std::string& pre) {
    return s.size() >= pre.size() && s.compare(0, pre.size(), pre) == 0;
}
static std::string home() {
    const char* h = getenv("HOME");
    return h ? std::string(h) : std::string();
}
static std::string expand(std::string p) {       // ~ -> $HOME
    if (!p.empty() && p[0] == '~') p = home() + p.substr(1);
    return p;
}
static bool is_file(const std::string& p) {
    struct stat st; return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}
static bool is_dir(const std::string& p) {
    struct stat st; return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
static time_t mtime_of(const std::string& p) {
    struct stat st; return stat(p.c_str(), &st) == 0 ? st.st_mtime : 0;
}
static std::string basename_of(const std::string& p) {
    size_t s = p.find_last_of('/');
    return s == std::string::npos ? p : p.substr(s+1);
}
static std::string win_basename(const std::string& p) {
    size_t s = p.find_last_of("\\/");
    return s == std::string::npos ? p : p.substr(s+1);
}
static void mkpath(const std::string& dir) {     // mkdir -p
    std::string acc;
    for (size_t i = 0; i < dir.size(); ++i) {
        acc += dir[i];
        if (dir[i] == '/' && acc.size() > 1) mkdir(acc.c_str(), 0755);
    }
    mkdir(dir.c_str(), 0755);
}

// --------------------------------------------------------------------------- //
//  Running commands (no shell - safe with odd file names)
// --------------------------------------------------------------------------- //

// Returns the exit code; stdout goes to `out` (if not nullptr).
static int run(const std::vector<std::string>& args, std::string* out) {
    int pipefd[2];
    if (out && pipe(pipefd) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) { if (out) { close(pipefd[0]); close(pipefd[1]); } return -1; }
    if (pid == 0) {                               // child
        if (out) { dup2(pipefd[1], STDOUT_FILENO); close(pipefd[0]); close(pipefd[1]); }
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) { dup2(devnull, STDERR_FILENO); close(devnull); }
        std::vector<char*> argv;
        for (auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    if (out) {                                    // parent
        close(pipefd[1]);
        char buf[4096]; ssize_t n;
        while ((n = read(pipefd[0], buf, sizeof buf)) > 0) out->append(buf, (size_t)n);
        close(pipefd[0]);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
static bool have_cmd(const std::string& name) {
    return run({"sh", "-c", "command -v " + name + " >/dev/null 2>&1"}, nullptr) == 0;
}

// --------------------------------------------------------------------------- //
//  ZIP handling via the system `unzip`
// --------------------------------------------------------------------------- //

static std::vector<std::string> zip_list(const std::string& rhs) {
    std::string out;
    if (run({"unzip", "-Z1", rhs}, &out) != 0)
        fail(basename_of(rhs) + " is not a valid skin (could not open it as a zip archive).");
    std::vector<std::string> names;
    size_t i = 0;
    while (i < out.size()) {
        size_t e = out.find('\n', i);
        if (e == std::string::npos) e = out.size();
        std::string n = out.substr(i, e - i);
        while (!n.empty() && (n.back()=='\r')) n.pop_back();
        if (!n.empty() && !ends_with(n, "/")) names.push_back(n);
        i = e + 1;
    }
    return names;
}
static std::string zip_read(const std::string& rhs, const std::string& member) {
    std::string out;
    if (run({"unzip", "-p", rhs, member}, &out) != 0)
        fail("Could not read '" + member + "' from the skin.");
    return out;
}
// Extracts a zip member straight into the file `dest` (via `unzip -p > dest`).
static void zip_extract_to(const std::string& rhs, const std::string& member,
                           const std::string& dest) {
    mkpath(dest.substr(0, dest.find_last_of('/')));
    int fd = open(dest.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) fail("Cannot write file: " + dest);
    pid_t pid = fork();
    if (pid == 0) {
        dup2(fd, STDOUT_FILENO); close(fd);
        int dn = open("/dev/null", O_WRONLY); if (dn>=0){ dup2(dn,STDERR_FILENO); close(dn);}
        execlp("unzip", "unzip", "-p", rhs.c_str(), member.c_str(), (char*)nullptr);
        _exit(127);
    }
    close(fd);
    int st = 0; waitpid(pid, &st, 0);
    if (!(WIFEXITED(st) && WEXITSTATUS(st) == 0))
        fail("Could not extract '" + member + "'.");
}

// --------------------------------------------------------------------------- //
//  Mini JSON: splits an object {"k":value,...} into (key, raw_value) pairs.
//  Values are kept as raw text (numbers, arrays, objects are not interpreted).
// --------------------------------------------------------------------------- //

static std::string json_decode_string(const std::string& tok) {
    // tok includes the quotes: "....".
    std::string r;
    for (size_t i = 1; i + 1 < tok.size(); ++i) {
        char c = tok[i];
        if (c == '\\' && i + 2 < tok.size()) {
            char n = tok[++i];
            switch (n) {
                case 'n': r += '\n'; break; case 't': r += '\t'; break;
                case 'r': r += '\r'; break; case 'b': r += '\b'; break;
                case 'f': r += '\f'; break; case '/': r += '/';  break;
                case '\\': r += '\\'; break; case '"': r += '"'; break;
                case 'u': {
                    if (i + 4 < tok.size()) {
                        int cp = (int)strtol(tok.substr(i+1,4).c_str(), nullptr, 16);
                        i += 4;
                        if (cp < 0x80) r += (char)cp;
                        else if (cp < 0x800) { r += (char)(0xC0|(cp>>6)); r += (char)(0x80|(cp&0x3F)); }
                        else { r += (char)(0xE0|(cp>>12)); r += (char)(0x80|((cp>>6)&0x3F)); r += (char)(0x80|(cp&0x3F)); }
                    }
                    break;
                }
                default: r += n;
            }
        } else r += c;
    }
    return r;
}
static std::string json_encode_string(const std::string& s) {
    std::string r = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"':  r += "\\\""; break;
            case '\\': r += "\\\\"; break;
            case '\n': r += "\\n";  break;
            case '\r': r += "\\r";  break;
            case '\t': r += "\\t";  break;
            default:
                if (c < 0x20) { char b[8]; snprintf(b,sizeof b,"\\u%04x",c); r += b; }
                else r += (char)c;
        }
    }
    r += "\"";
    return r;
}

// Splits the first {...} object in the text into key -> raw value pairs.
static std::vector<std::pair<std::string,std::string>> json_members(const std::string& text) {
    std::vector<std::pair<std::string,std::string>> out;
    size_t i = text.find('{');
    if (i == std::string::npos) fail("Not a JSON object.");
    ++i;
    auto skip_ws = [&]{ while (i < text.size() && isspace((unsigned char)text[i])) ++i; };
    while (true) {
        skip_ws();
        if (i >= text.size()) break;
        if (text[i] == '}') break;
        if (text[i] != '"') fail("Broken JSON (expected a key).");
        // key
        size_t ks = i++;
        while (i < text.size()) { if (text[i]=='\\') i+=2; else if (text[i]=='"'){++i;break;} else ++i; }
        std::string key = json_decode_string(text.substr(ks, i - ks));
        skip_ws();
        if (i >= text.size() || text[i] != ':') fail("Broken JSON (missing ':').");
        ++i; skip_ws();
        // value - raw text up to the next comma/closing brace at depth 0
        size_t vs = i; int depth = 0; bool inStr = false;
        while (i < text.size()) {
            char c = text[i];
            if (inStr) { if (c=='\\') ++i; else if (c=='"') inStr=false; }
            else {
                if (c=='"') inStr=true;
                else if (c=='{'||c=='[') ++depth;
                else if (c=='}'||c==']') { if (depth==0) break; --depth; }
                else if (c==',' && depth==0) break;
            }
            ++i;
        }
        size_t ve = i;
        while (ve > vs && isspace((unsigned char)text[ve-1])) --ve;
        out.push_back({key, text.substr(vs, ve - vs)});
        skip_ws();
        if (i < text.size() && text[i]==',') { ++i; continue; }
        break;
    }
    return out;
}
// --------------------------------------------------------------------------- //
//  Conversion logic
// --------------------------------------------------------------------------- //

static bool is_windows_path(const std::string& v) {
    if (v.size() < 3) return false;
    if (v[1]==':' && isalpha((unsigned char)v[0]) && (v[2]=='\\'||v[2]=='/')) return true;
    return starts_with(v, "\\\\");
}

static std::map<std::string,std::string> default_subdirs() {
    return {
        {"borderskin","skins/borders"},{"cursorskin","skins/cursors"},{"cursortrailskin","skins/cursors"},
        {"colorset","skins/colorsets"},{"noteskin","skins/notes"},{"hitsound","skins/sounds"},
        {"misssound","skins/sounds"},{"failsound","skins/sounds"},{"retrysound","skins/sounds"},
        {"interfacefont","skins/fonts"},{"backgroundimages","backgrounds/images"},
    };
}

static std::vector<std::string> split_path(const std::string& p) {
    std::vector<std::string> parts; std::string cur;
    for (char c : p) {
        if (c=='\\'||c=='/') { if(!cur.empty()&&cur!="."&&cur!="..") parts.push_back(cur); cur.clear(); }
        else cur += c;
    }
    if (!cur.empty() && cur!="." && cur!="..") parts.push_back(cur);
    return parts;
}

// Where a file from the skin goes, relative to the CapoRhythia folder, e.g.
// "skins/borders/file.png" or "backgrounds/images/bg.png". The original path is
// mirrored below its CapoRhythia folder, but only into skins/ or backgrounds/.
// "." and ".." components are dropped, so a crafted skin can't write anywhere else
// (not even over rhythia.db or a profile). Returns "" if there's no usable file name.
static std::string target_rel(const std::string& key, const std::string& foreignPath) {
    std::vector<std::string> parts = split_path(foreignPath);
    if (parts.empty()) return "";
    std::vector<std::string> low; for (auto& x : parts) low.push_back(lower(x));
    auto join_from = [&](size_t from) {
        std::string r;
        for (size_t k = from; k < parts.size(); ++k) { if (!r.empty()) r += "/"; r += parts[k]; }
        return r;
    };
    // .../CapoRhythia/skins/... or .../CapoRhythia/backgrounds/...
    for (size_t j = low.size(); j-- > 0; ) {
        if (low[j] == "caporhythia") {
            if (j + 2 < parts.size() && (low[j+1] == "skins" || low[j+1] == "backgrounds"))
                return low[j+1] + "/" + join_from(j + 2);
            break;
        }
    }
    // no CapoRhythia folder in the path, but a skins folder
    for (size_t j = low.size(); j-- > 0; )
        if (low[j] == "skins" && j + 1 < parts.size()) return "skins/" + join_from(j + 1);
    // fallback: known folder for this setting + file name
    auto subs = default_subdirs();
    auto it = subs.find(lower(key));
    return (it != subs.end() ? it->second : "skins/" + lower(key)) + "/" + parts.back();
}

// Finds the file inside the skin package that belongs to a setting. `hint` is a
// folder to try first (e.g. "backgrounds/0/" for the first background image).
static std::string find_in_zip(const std::vector<std::string>& names, const std::string& key,
                               const std::string& foreignPath, const std::string& hint) {
    std::string base = lower(win_basename(foreignPath));
    std::string folder = lower(key);                 // BorderSkin -> borderskin
    if (!hint.empty())
        for (auto& n : names) if (lower(n) == lower(hint) + base) return n;
    for (auto& n : names) if (lower(n) == folder + "/" + base) return n;
    for (auto& n : names) if (lower(basename_of(n)) == base) return n;
    std::string found; int cnt = 0;
    for (auto& n : names) if (starts_with(lower(n), folder + "/")) { found = n; ++cnt; }
    return cnt == 1 ? found : "";
}

struct Copy { std::string key, member, dest; };
struct Plan {
    std::string skinPath, dataDir, skinsDir;
    std::vector<Copy> copies;
    std::vector<std::string> warnings;
    std::vector<std::pair<std::string,std::string>> merge;  // key -> final raw value
};

// Splits a JSON array [a,b,...] into raw items.
static std::vector<std::string> json_items(const std::string& text) {
    std::vector<std::string> out;
    size_t i = text.find('[');
    if (i == std::string::npos) return out;
    ++i;
    while (i < text.size()) {
        while (i < text.size() && isspace((unsigned char)text[i])) ++i;
        if (i >= text.size() || text[i] == ']') break;
        size_t vs = i; int depth = 0; bool inStr = false;
        while (i < text.size()) {
            char c = text[i];
            if (inStr) { if (c=='\\') ++i; else if (c=='"') inStr=false; }
            else {
                if (c=='"') inStr=true;
                else if (c=='{'||c=='[') ++depth;
                else if (c=='}'||c==']') { if (depth==0) break; --depth; }
                else if (c==',' && depth==0) break;
            }
            ++i;
        }
        size_t ve = i;
        while (ve > vs && isspace((unsigned char)text[ve-1])) --ve;
        out.push_back(text.substr(vs, ve - vs));
        if (i < text.size() && text[i] == ',') ++i;
    }
    return out;
}

// Rewrites every foreign file path inside a raw JSON value - plain strings as well as
// strings nested in arrays/objects (e.g. BackgroundImages: [{"Path":"C:\\..."}]).
// Returns false if a referenced file is missing from the skin.
static bool rewrite_paths(Plan& p, const std::vector<std::string>& names, const std::string& key,
                          const std::string& label, const std::string& hint, std::string& raw) {
    if (raw.empty()) return true;
    if (raw[0] == '"') {
        std::string val = json_decode_string(raw);
        // a Windows path, or a path from someone else's Linux (file doesn't exist here)
        bool foreign = is_windows_path(val) || (!val.empty() && val[0] == '/' && !is_file(val));
        if (!foreign) return true;
        std::string member = find_in_zip(names, key, val, hint);
        std::string rel = target_rel(key, val);
        if (member.empty() || rel.empty()) {
            p.warnings.push_back(key + ": file '" + win_basename(val) +
                                 "' is missing from the skin - this setting is skipped");
            return false;
        }
        std::string dest = p.dataDir + "/" + rel;
        p.copies.push_back({label, member, dest});
        raw = json_encode_string(dest);
        return true;
    }
    if (raw[0] == '{') {
        auto members = json_members(raw);
        std::string out = "{";
        for (size_t i = 0; i < members.size(); ++i) {
            if (!rewrite_paths(p, names, key, label, hint, members[i].second)) return false;
            if (i) out += ",";
            out += json_encode_string(members[i].first) + ":" + members[i].second;
        }
        raw = out + "}";
        return true;
    }
    if (raw[0] == '[') {
        auto items = json_items(raw);
        std::string out = "[";
        for (size_t i = 0; i < items.size(); ++i) {
            // backgrounds are packed as backgrounds/<index>/<file>
            std::string h = lower(key) == "backgroundimages" ? "backgrounds/" + std::to_string(i) + "/" : hint;
            if (!rewrite_paths(p, names, key, label + "[" + std::to_string(i) + "]", h, items[i])) return false;
            if (i) out += ",";
            out += items[i];
        }
        raw = out + "]";
        return true;
    }
    return true;                                         // numbers, true/false, null
}

static void build_plan(Plan& p) {
    p.skinsDir = p.dataDir + "/skins";
    std::vector<std::string> names = zip_list(p.skinPath);
    bool hasConfig = false; for (auto& n : names) if (n == "config") hasConfig = true;
    if (!hasConfig) fail("This file has no 'config' inside - is it really a Rhythia skin?");
    std::string skinCfg = zip_read(p.skinPath, "config");

    for (auto& kv : json_members(skinCfg)) {
        std::string raw = kv.second;                     // e.g. {"Value":"C:\\..."}
        size_t before = p.copies.size();
        if (!rewrite_paths(p, names, kv.first, kv.first, "", raw)) {
            p.copies.resize(before);                     // skip the whole setting
            continue;
        }
        p.merge.push_back({kv.first, raw});
    }
}

static std::string plan_text(const Plan& p) {
    std::string s = "Skin:        " + basename_of(p.skinPath) + "\n"
                    "Game folder: " + p.dataDir + "\n\n";
    if (!p.copies.empty()) {
        s += "Files to fix:\n";
        for (auto& c : p.copies) {
            std::string rel = c.dest.substr(p.dataDir.size()+1);
            s += "  " + c.key + "  ->  " + rel + "\n";
        }
    } else s += "No Windows paths in this skin - settings will be copied as they are.\n";
    s += "Settings in skin: " + std::to_string(p.merge.size()) + "\n";
    for (auto& w : p.warnings) s += "WARNING: " + w + "\n";
    return s;
}

// A game config is <profile name>.json (e.g. config.json, myprofile.json).
// We take the most recently modified .json that looks like a game config.
static std::string active_config(const std::string& dir) {
    std::string best; time_t bestT = 0;
    DIR* d = opendir(dir.c_str());
    if (!d) fail("Cannot open game folder: " + dir);
    struct dirent* e;
    while ((e = readdir(d))) {
        std::string n = e->d_name;
        if (!ends_with(n, ".json") || n == "userconfig.json" || n == "framework.json") continue;
        std::string path = dir + "/" + n;
        FILE* f = fopen(path.c_str(), "rb"); if (!f) continue;
        char buf[65536]; size_t len = fread(buf, 1, sizeof buf, f); fclose(f);
        if (std::string(buf, len).find("\"NoteSkin\"") == std::string::npos) continue;
        time_t t = mtime_of(path);
        if (best.empty() || t > bestT) { best = path; bestT = t; }
    }
    closedir(d);
    if (best.empty()) fail("No game config (*.json) found in " + dir + ". Start the game once.");
    return best;
}

static std::string stem_of(const std::string& p) {
    std::string b = basename_of(p);
    if (ends_with(lower(b), ".rhs")) b = b.substr(0, b.size() - 4);
    return b;
}


// New profile name = skin file name; if taken -> "Name 2", "Name 3"...
static std::string profile_name_for(const std::string& dataDir, const std::string& skinPath) {
    std::string name = stem_of(skinPath);
    for (char& c : name) if (c == '/' || c == '\\' || (unsigned char)c < 0x20) c = '_';
    while (!name.empty() && (name[0] == '.' || name[0] == ' ')) name.erase(0, 1);
    while (!name.empty() && name.back() == ' ') name.pop_back();
    if (name.empty()) name = "Imported skin";
    std::string base = name;
    for (int i = 2; is_file(dataDir + "/" + name + ".json"); ++i) name = base + " " + std::to_string(i);
    return name;
}

// Adds the skin as a NEW game profile: <name>.json in the CapoRhythia folder.
// The game lists every such file in the profile dropdown in Settings, so the
// "Import settings" dialog (which fails under Flatpak with the symlink error) isn't needed.
// Base = the player's current profile (their volume, sensitivity etc. stay),
// with the skin's settings on top. Existing profiles are never overwritten.
static std::string create_profile(Plan& p) {
    std::string name = profile_name_for(p.dataDir, p.skinPath);
    std::string path = p.dataDir + "/" + name + ".json";

    std::string basePath = active_config(p.dataDir);
    FILE* f = fopen(basePath.c_str(), "rb");
    if (!f) fail("Cannot open game config: " + basePath);
    std::string game; char buf[4096]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) game.append(buf, n);
    fclose(f);

    for (auto& c : p.copies) zip_extract_to(p.skinPath, c.member, c.dest);

    auto members = json_members(game);
    std::map<std::string,size_t> idx;
    for (size_t i = 0; i < members.size(); ++i) idx[members[i].first] = i;
    for (auto& kv : p.merge) {
        auto it = idx.find(kv.first);
        if (it != idx.end()) members[it->second].second = kv.second;
        else { idx[kv.first] = members.size(); members.push_back(kv); }
    }
    std::string out = "{";
    for (size_t i = 0; i < members.size(); ++i) {
        if (i) out += ",";
        out += json_encode_string(members[i].first) + ":" + members[i].second;
    }
    out += "}";

    std::string tmp = path + ".tmp";
    FILE* o = fopen(tmp.c_str(), "wb");
    if (!o) fail("Cannot write profile: " + path);
    fwrite(out.data(), 1, out.size(), o); fclose(o);
    if (rename(tmp.c_str(), path.c_str()) != 0) fail("Cannot write profile: " + path);
    return name;
}

// --------------------------------------------------------------------------- //
//  Game folder
// --------------------------------------------------------------------------- //

struct Found { std::string label, path; };
// The game folder is recognised by skins/ or rhythia.db (the config name depends on the profile).
static bool looks_like_data_dir(const std::string& p) {
    return is_dir(p + "/skins") || is_file(p + "/rhythia.db") || is_file(p + "/userconfig.json");
}
static std::vector<Found> find_data_dirs() {
    const char* xdg = getenv("XDG_CONFIG_HOME");
    std::string cfg = (xdg && *xdg) ? std::string(xdg) : home()+"/.config";
    std::vector<Found> cand = {
        {"Steam (Flatpak)", home()+"/.var/app/com.valvesoftware.Steam/.config/CapoRhythia"},
        {"Steam (native)", cfg+"/CapoRhythia"},
        {"Steam (native)", home()+"/.config/CapoRhythia"},
        {"Steam (Snap)", home()+"/snap/steam/common/.config/CapoRhythia"},
    };
    std::vector<Found> out;
    for (auto& c : cand) {
        bool dup=false; for (auto& o:out) if (o.path==c.path) dup=true;
        if (!dup && looks_like_data_dir(c.path)) out.push_back(c);
    }
    // most recently used first
    std::sort(out.begin(), out.end(), [](const Found& a, const Found& b) {
        return mtime_of(a.path) > mtime_of(b.path);
    });
    return out;
}
static std::string check_data_dir(const std::string& path) {
    std::string p = expand(path);
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    if (!looks_like_data_dir(p))
        fail(p + " has no skins folder or rhythia.db - is it really the CapoRhythia folder?");
    return p;
}
static std::string find_data_dir() {
    auto f = find_data_dirs();
    if (f.empty()) fail("Game folder not found. Start Rhythia at least once or use --data-dir.");
    return f[0].path;
}

// Is the game running? Looks only at process names (/proc/<pid>/comm), not whole
// command lines, so an editor or shell with "rhythia" in its arguments doesn't count.
static bool game_running() {
    DIR* d = opendir("/proc");
    if (!d) return false;
    pid_t me = getpid();
    bool found = false;
    struct dirent* e;
    while (!found && (e = readdir(d))) {
        if (!isdigit((unsigned char)e->d_name[0])) continue;
        if (atol(e->d_name) == (long)me) continue;
        FILE* f = fopen((std::string("/proc/") + e->d_name + "/comm").c_str(), "rb");
        if (!f) continue;
        char buf[64]; size_t n = fread(buf, 1, sizeof buf - 1, f); fclose(f);
        std::string comm = lower(std::string(buf, n));
        if (comm.find("rhythia") != std::string::npos && !starts_with(comm, "rhythia-skins"))
            found = true;                                // e.g. "rhythia", "rhythia.x86_64"
    }
    closedir(d);
    return found;
}

// --------------------------------------------------------------------------- //
//  GUI via zenity / kdialog
// --------------------------------------------------------------------------- //

enum Gui { G_NONE, G_ZENITY, G_KDIALOG };
static Gui detect_gui() {
    if (have_cmd("zenity")) return G_ZENITY;
    if (have_cmd("kdialog")) return G_KDIALOG;
    return G_NONE;
}
static void gui_info(Gui g, const std::string& msg) {
    if (g==G_ZENITY) run({"zenity","--info","--width=440","--title=Rhythia Skins Converter","--text",msg}, nullptr);
    else if (g==G_KDIALOG) run({"kdialog","--title",APP,"--msgbox",msg}, nullptr);
}
static void gui_error(Gui g, const std::string& msg) {
    if (g==G_ZENITY) run({"zenity","--error","--width=440","--title=Rhythia Skins Converter","--text",msg}, nullptr);
    else if (g==G_KDIALOG) run({"kdialog","--title",APP,"--error",msg}, nullptr);
}
static bool gui_yesno(Gui g, const std::string& msg) {
    if (g==G_ZENITY) return run({"zenity","--question","--width=440","--title=Rhythia Skins Converter",
                                 "--ok-label=Add skin","--cancel-label=Cancel","--text",msg}, nullptr)==0;
    if (g==G_KDIALOG) return run({"kdialog","--title",APP,"--yes-label","Add skin","--no-label","Cancel",
                                  "--yesno",msg}, nullptr)==0;
    return false;
}
static std::string trim_nl(std::string s) {
    while (!s.empty() && (s.back()=='\n'||s.back()=='\r')) s.pop_back();
    return s;
}
static std::string gui_pick_file(Gui g) {
    std::string out, start;
    { std::string o; if (run({"xdg-user-dir","DOWNLOAD"}, &o)==0) start = trim_nl(o); }
    if (start.empty() || !is_dir(start)) start = home()+"/Downloads";
    if (!is_dir(start)) start = home();
    if (g==G_ZENITY) {
        if (run({"zenity","--file-selection","--title=Choose a Rhythia skin (.rhs)",
                 "--filename",start+"/","--file-filter=Rhythia skins | *.rhs",
                 "--file-filter=All files | *"}, &out)!=0) return "";
    } else if (g==G_KDIALOG) {
        if (run({"kdialog","--title","Choose a Rhythia skin (.rhs)","--getopenfilename",start,"*.rhs"}, &out)!=0) return "";
    }
    return trim_nl(out);
}
static std::string gui_pick_dir(Gui g) {
    std::string out;
    if (g==G_ZENITY) {
        if (run({"zenity","--file-selection","--directory","--title=Select the CapoRhythia folder",
                 "--filename",home()+"/"}, &out)!=0) return "";
    } else if (g==G_KDIALOG) {
        if (run({"kdialog","--title","Select the CapoRhythia folder","--getexistingdirectory",home()}, &out)!=0) return "";
    }
    return trim_nl(out);
}

static const char* NEED_GUI =
    "The graphical version needs zenity or kdialog:\n"
    "  Arch:          sudo pacman -S zenity\n"
    "  Debian/Ubuntu: sudo apt install zenity\n"
    "  Fedora:        sudo dnf install zenity\n"
    "  (KDE: kdialog works too)\n"
    "The terminal version works without them:  rsc your-skin.rhs\n";

static std::string done_text(const std::string& prof) {
    std::string s = "Added to Rhythia as profile \"" + prof + "\".\n\n";
    if (game_running())
        s += "Rhythia is running - close it completely and start it again.\n";
    else
        s += "Start Rhythia.\n";
    s += "Then open Settings and pick \"" + prof + "\" in the profile list at the top.";
    return s;
}

static int run_gui(const std::string& initialSkin, const std::string& dataDirArg) {
    Gui g = detect_gui();
    if (g == G_NONE) {
        fprintf(stderr, "%s", NEED_GUI);
        // started from the app menu (no terminal) - at least show a notification
        run({"notify-send","Rhythia Skins Converter",
             "Install zenity to use the graphical version (Arch: sudo pacman -S zenity)."}, nullptr);
        return 1;
    }
    // game folder
    std::string dataDir;
    try { dataDir = dataDirArg.empty() ? find_data_dir() : check_data_dir(dataDirArg); }
    catch (Err&) { dataDir.clear(); }
    if (dataDir.empty()) {
        if (!gui_yesno(g, "Rhythia's game folder (CapoRhythia) was not found.\n"
                          "Start the game at least once, or select the folder manually.\n\n"
                          "Select it now?"))
            return 1;
        std::string d = gui_pick_dir(g);
        if (d.empty()) return 1;
        try { dataDir = check_data_dir(d); }
        catch (Err& e) { gui_error(g, e.msg); return 1; }
    }
    // skin
    std::string skin = initialSkin.empty() ? gui_pick_file(g) : initialSkin;
    if (skin.empty()) return 0;

    try {
        Plan p; p.skinPath = skin; p.dataDir = dataDir;
        build_plan(p);
        std::string prof = profile_name_for(dataDir, skin);
        std::string msg = "Skin: " + basename_of(skin) + "\n\n";
        if (!p.copies.empty()) {
            msg += "Windows paths to fix: " + std::to_string(p.copies.size()) + " (";
            for (size_t i = 0; i < p.copies.size(); ++i) msg += (i ? ", " : "") + p.copies[i].key;
            msg += ")\n";
        } else msg += "No Windows paths - the skin will be added as it is.\n";
        for (auto& w : p.warnings) msg += "Warning: " + w + "\n";
        msg += "\nIt will appear in Rhythia as profile \"" + prof + "\".\n"
               "Your other profiles stay untouched.";
        if (!gui_yesno(g, msg)) return 0;
        prof = create_profile(p);
        gui_info(g, "Done!\n\n" + done_text(prof));
    } catch (Err& e) {
        gui_error(g, "Could not add the skin:\n\n" + e.msg);
        return 1;
    }
    return 0;
}

// --------------------------------------------------------------------------- //
//  Terminal
// --------------------------------------------------------------------------- //

static void usage() {
    printf(
"Rhythia Skins Converter %s\n"
"Adds Rhythia skins (.rhs) made on Windows to the game on Linux.\n\n"
"Usage (command: rsc or rhythia-skins-converter):\n"
"  rsc SKIN.rhs             add the skin to Rhythia (as a new settings profile)\n"
"  rsc SKIN.rhs --dry-run   only show what would happen\n"
"  rsc                      open the graphical version (same as rsc --gui)\n"
"  rsc --where              show where the game folder is\n\n"
"Options:\n"
"  --data-dir FOLDER        the CapoRhythia folder, if it is not found automatically\n"
"  --version                show version\n"
"  --help                   show this help\n\n"
"After adding a skin: restart Rhythia, open Settings and pick the skin\n"
"in the profile list at the top.\n", VERSION);
}

int main(int argc, char** argv) {
    std::string skin, dataDir;
    bool fGui=false, fDry=false, fWhere=false;

    for (int i=1;i<argc;++i) {
        std::string a = argv[i];
        if (a=="--gui") fGui=true;
        else if (a=="--dry-run") fDry=true;
        else if (a=="--where") fWhere=true;
        else if (a=="--version") { printf("rhythia-skins-converter %s\n", VERSION); return 0; }
        else if (a=="--help"||a=="-h") { usage(); return 0; }
        else if (a=="--data-dir") { if(i+1<argc) dataDir=argv[++i]; }
        else if (starts_with(a,"--data-dir=")) dataDir=a.substr(11);
        else if (!a.empty() && a[0]=='-') { fprintf(stderr,"Unknown option: %s (see --help)\n",a.c_str()); return 1; }
        else skin=a;
    }

    try {
        // no file and no other options -> GUI
        if (fGui || (skin.empty() && !fWhere))
            return run_gui(skin.empty() ? "" : expand(skin), dataDir);

        if (fWhere) {
            auto f = find_data_dirs();
            if (f.empty()) fail("Game folder not found. Start Rhythia at least once.");
            for (size_t i=0;i<f.size();++i)
                printf("%s %-17s %s\n", i==0?"->":"  ", f[i].label.c_str(), f[i].path.c_str());
            return 0;
        }

        std::string dd = dataDir.empty() ? find_data_dir() : check_data_dir(dataDir);
        Plan p; p.skinPath = expand(skin); p.dataDir = dd;
        if (!is_file(p.skinPath)) fail("File not found: " + p.skinPath);
        build_plan(p);
        printf("%s", plan_text(p).c_str());
        std::string prof = profile_name_for(dd, p.skinPath);
        printf("New profile: %s\n", prof.c_str());
        if (fDry) { printf("\n--dry-run: nothing was changed.\n"); return 0; }
        prof = create_profile(p);
        printf("\nDone! %s\n", done_text(prof).c_str());
        return 0;
    } catch (Err& e) {
        fprintf(stderr, "ERROR: %s\n", e.msg.c_str());
        return 1;
    }
}
