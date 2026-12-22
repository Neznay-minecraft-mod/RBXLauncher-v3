// RbxLauncher: лаунчер для Roblox. Dear ImGui + DirectX 11. Всё в одном файле.
// Берёт уже установленные Roblox Player и Roblox Studio, ничего своего не качает.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
using std::min;
using std::max;
#include <objidl.h>
#include <gdiplus.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <winhttp.h>
#include <array>
#include <cctype>
#include <cfloat>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <regex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include <nlohmann/json.hpp>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace fs = std::filesystem;
using json = nlohmann::json;

// ===================== утилиты =====================
static std::string W2U(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}
static std::wstring U2W(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}
static fs::path P(const std::string& s) { return fs::path(U2W(s)); }
static std::string S(const fs::path& p) { return W2U(p.wstring()); }
static fs::path envPath(const wchar_t* n, const wchar_t* def = L"") {
    wchar_t b[2048];
    DWORD l = GetEnvironmentVariableW(n, b, 2048);
    return (l && l < 2048) ? fs::path(std::wstring(b, l)) : fs::path(def);
}
static std::string lower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
static std::string readFile(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream o; o << f.rdbuf(); return o.str();
}
static bool writeFile(const fs::path& p, const std::string& d) {
    SetFileAttributesW(p.wstring().c_str(), FILE_ATTRIBUTE_NORMAL);
    std::ofstream f(p, std::ios::binary);
    if (!f) return false;
    f.write(d.data(), (std::streamsize)d.size());
    return (bool)f;
}
static void setStr(char* dst, size_t n, const std::string& s) { snprintf(dst, n, "%s", s.c_str()); }

static fs::path BASE, CFGF, BACKUP, SKIES, AVATARF;
static const char* FACES[6] = {"bk", "dn", "ft", "lf", "rt", "up"};
typedef std::array<fs::path, 6> FaceSet;

// ===================== конфиг =====================
struct Flags {
    bool enabled = false, toStudio = true, grass = false, shadows = false, postfx = false, d3d11 = true;
    int fps = 144, tex = 3, msaa = 2;  // msaa: индекс 0..3 => 0,1,2,4
    char extra[1024] = "";
};
struct Config {
    int accent = 0, target = 0, hotkey = 8, vstyle = 0, vcount = 60;
    bool anim = true, autoApply = true, minAfter = false, overlay = true, ring = true, gradient = true, onboarded = false, autoRotate = true, flipV = true;
    char nick[64] = "", game[64] = "", playerPath[512] = "", studioPath[512] = "", centerImg[512] = "";
    std::string skyKind, skyKey;
    char apiKey[2048] = "";
    Flags fl;
    std::map<std::string, std::array<float, 2>> layout;
};
static Config cfg;
static bool cfgDirty = false;
static const int MSAA_VAL[4] = {0, 1, 2, 4};

static std::map<std::string, std::array<float, 2>> defLayout() {
    return {{"skin", {.09f, .2f}}, {"sky", {.09f, .38f}}, {"opt", {.09f, .56f}}, {"vis", {.09f, .74f}}, {"shop", {.09f, .91f}},
            {"friends", {.9f, .52f}}, {"bar", {.5f, .87f}}};
}
static void loadCfg() {
    cfg.layout = defLayout();
    try {
        json j = json::parse(readFile(CFGF), nullptr, false);
        if (j.is_discarded()) return;
        auto I = [&](const char* k, int& v) { if (j.contains(k) && j[k].is_number()) v = j[k].get<int>(); };
        auto B = [&](const char* k, bool& v) { if (j.contains(k) && j[k].is_boolean()) v = j[k].get<bool>(); };
        auto St = [&](const char* k, char* d, size_t n) { if (j.contains(k) && j[k].is_string()) setStr(d, n, j[k].get<std::string>()); };
        I("accent", cfg.accent); I("target", cfg.target); I("hotkey", cfg.hotkey); I("vstyle", cfg.vstyle); I("vcount", cfg.vcount);
        B("anim", cfg.anim); B("autoApply", cfg.autoApply); B("minAfter", cfg.minAfter); B("overlay", cfg.overlay);
        B("ring", cfg.ring); B("gradient", cfg.gradient); B("onboarded", cfg.onboarded); B("autoRotate", cfg.autoRotate); B("flipV", cfg.flipV);
        St("nick", cfg.nick, 64); St("game", cfg.game, 64); St("playerPath", cfg.playerPath, 512);
        St("studioPath", cfg.studioPath, 512); St("apiKey", cfg.apiKey, 2048); St("centerImg", cfg.centerImg, 512);
        if (j.contains("skyKind")) cfg.skyKind = j["skyKind"].get<std::string>();
        if (j.contains("skyKey")) cfg.skyKey = j["skyKey"].get<std::string>();
        if (j.contains("fl")) {
            auto& f = j["fl"];
            auto fb = [&](const char* k, bool& v) { if (f.contains(k) && f[k].is_boolean()) v = f[k].get<bool>(); };
            auto fi = [&](const char* k, int& v) { if (f.contains(k) && f[k].is_number()) v = f[k].get<int>(); };
            fb("enabled", cfg.fl.enabled); fb("toStudio", cfg.fl.toStudio); fb("grass", cfg.fl.grass);
            fb("shadows", cfg.fl.shadows); fb("postfx", cfg.fl.postfx); fb("d3d11", cfg.fl.d3d11);
            fi("fps", cfg.fl.fps); fi("tex", cfg.fl.tex); fi("msaa", cfg.fl.msaa);
            if (f.contains("extra") && f["extra"].is_string()) setStr(cfg.fl.extra, 1024, f["extra"].get<std::string>());
        }
        if (j.contains("layout") && j.value("layout_v", 0) == 3)
            for (auto& [k, v] : j["layout"].items())
                if (v.is_array() && v.size() == 2) cfg.layout[k] = {v[0].get<float>(), v[1].get<float>()};
    } catch (...) {}
}
static void saveCfg() {
    json j;
    j["accent"] = cfg.accent; j["target"] = cfg.target; j["hotkey"] = cfg.hotkey; j["vstyle"] = cfg.vstyle; j["vcount"] = cfg.vcount;
    j["anim"] = cfg.anim; j["autoApply"] = cfg.autoApply; j["minAfter"] = cfg.minAfter; j["overlay"] = cfg.overlay;
    j["ring"] = cfg.ring; j["gradient"] = cfg.gradient; j["onboarded"] = cfg.onboarded; j["autoRotate"] = cfg.autoRotate; j["flipV"] = cfg.flipV; j["nick"] = cfg.nick; j["game"] = cfg.game;
    j["playerPath"] = cfg.playerPath; j["studioPath"] = cfg.studioPath; j["centerImg"] = cfg.centerImg;
    j["apiKey"] = cfg.apiKey; j["skyKind"] = cfg.skyKind; j["skyKey"] = cfg.skyKey; j["layout_v"] = 3;
    j["fl"] = {{"enabled", cfg.fl.enabled}, {"toStudio", cfg.fl.toStudio}, {"grass", cfg.fl.grass}, {"shadows", cfg.fl.shadows},
               {"postfx", cfg.fl.postfx}, {"d3d11", cfg.fl.d3d11}, {"fps", cfg.fl.fps}, {"tex", cfg.fl.tex},
               {"msaa", cfg.fl.msaa}, {"extra", cfg.fl.extra}};
    for (auto& [k, v] : cfg.layout) j["layout"][k] = {v[0], v[1]};
    std::error_code ec;
    fs::create_directories(BASE, ec);
    writeFile(CFGF, j.dump(1));
    cfgDirty = false;
}

// ===================== поиск Roblox / Studio =====================
static fs::path latestVer(const fs::path& root, const char* exe) {
    std::error_code ec;
    fs::path best;
    fs::file_time_type bt{};
    if (!fs::exists(root, ec)) return best;
    for (auto& d : fs::directory_iterator(root, ec)) {
        std::string n = S(d.path().filename());
        if (n.rfind("version-", 0) != 0 || !fs::exists(d.path() / exe, ec)) continue;
        auto t = fs::last_write_time(d.path(), ec);
        if (best.empty() || t > bt) { best = d.path(); bt = t; }
    }
    return best;
}
static void findVersions(fs::path& player, fs::path& studio) {
    player = cfg.playerPath[0] ? P(cfg.playerPath) : fs::path();
    studio = cfg.studioPath[0] ? P(cfg.studioPath) : fs::path();
    fs::path local = envPath(L"LOCALAPPDATA");
    fs::path roots[5] = {local / "Roblox" / "Versions", local / "Bloxstrap" / "Versions", local / "Fishstrap" / "Versions",
                         envPath(L"ProgramFiles(x86)", L"C:\\Program Files (x86)") / "Roblox" / "Versions",
                         envPath(L"ProgramFiles", L"C:\\Program Files") / "Roblox" / "Versions"};
    auto newest = [&](const char* exe) {
        fs::path best; fs::file_time_type bt{}; std::error_code ec;
        for (auto& r : roots) {
            fs::path p = latestVer(r, exe);
            if (p.empty()) continue;
            auto t = fs::last_write_time(p / exe, ec);
            if (best.empty() || t > bt) { best = p; bt = t; }
        }
        return best;
    };
    if (player.empty()) player = newest("RobloxPlayerBeta.exe");
    if (studio.empty()) studio = newest("RobloxStudioBeta.exe");
}

// ===================== небо =====================
static bool faceParse(const std::string& n, std::string& pre, std::string& face) {
    static const std::regex re(R"(^(.+)_(bk|dn|ft|lf|rt|up)\.(\w+)$)", std::regex::icase);
    std::smatch m;
    if (!std::regex_match(n, m, re)) return false;
    pre = m[1]; face = lower(m[2]);
    return true;
}
static int faceIdx(const std::string& f) { for (int i = 0; i < 6; i++) if (f == FACES[i]) return i; return -1; }

static std::vector<std::pair<fs::path, int>> skyTargets(const fs::path& ver) {
    std::vector<std::pair<fs::path, int>> out;
    if (ver.empty()) return out;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(ver, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::string p, f;
        if (it->is_regular_file(ec) && faceParse(S(it->path().filename()), p, f) && lower(p).rfind("sky", 0) == 0)
            out.push_back({it->path(), faceIdx(f)});
    }
    if (out.empty()) {  // Player кладёт небо сюда; если файлов нет, создаём сами
        fs::path d = ver / "PlatformContent" / "pc" / "textures" / "sky";
        for (int i = 0; i < 6; i++) out.push_back({d / (std::string("sky512_") + FACES[i] + ".tex"), i});
    }
    return out;
}
static std::map<std::string, FaceSet> scanSets(const fs::path& studio) {
    std::map<std::string, FaceSet> sets;
    std::error_code ec;
    fs::path root = studio;
    if (studio.empty() || !fs::exists(root, ec)) return sets;
    std::map<std::string, FaceSet> tmp;
    std::map<std::string, int> cnt;
    for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::string pre, face;
        if (!it->is_regular_file(ec) || !faceParse(S(it->path().filename()), pre, face)) continue;
        std::string rel = W2U(fs::relative(it->path().parent_path(), root, ec).generic_wstring());
        std::string key = rel + "|" + pre;
        int fi = faceIdx(face);
        if (fi < 0) continue;
        if (tmp[key][fi].empty()) cnt[key]++;
        tmp[key][fi] = it->path();
    }
    for (auto& [k, v] : tmp) if (cnt[k] == 6) sets[k] = v;
    return sets;
}
static int restoreTree(const fs::path& bdir, const fs::path& ver) {
    std::error_code ec;
    int n = 0;
    if (!fs::exists(bdir, ec)) return 0;
    for (auto it = fs::recursive_directory_iterator(bdir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        fs::path rel = fs::relative(it->path(), bdir, ec);
        if (rel.extension() == ".new") { fs::path r2 = rel; r2.replace_extension(""); fs::remove(ver / r2, ec); n++; }
        else if (writeFile(ver / rel, readFile(it->path()))) n++;
    }
    return n;
}
static std::string applySky(const fs::path& ver, const std::string& kind, const std::string& key,
                            const std::map<std::string, FaceSet>& sets) {
    if (ver.empty()) return "Roblox не найден";
    int n = 0;
    std::error_code ec;
    for (auto& [f, fi] : skyTargets(ver)) {
        if (fi < 0) continue;
        fs::path src;
        if (kind == "mine") src = SKIES / P(key) / (std::string(FACES[fi]) + ".png");
        else { auto it = sets.find(key); if (it != sets.end()) src = it->second[fi]; }
        if (src.empty() || !fs::exists(src, ec)) continue;
        std::string data = readFile(src);
        fs::path bk = BACKUP / ver.filename() / "sky" / fs::relative(f, ver, ec);
        fs::path mark = bk; mark += ".new";
        fs::create_directories(bk.parent_path(), ec);
        fs::create_directories(f.parent_path(), ec);
        if (!fs::exists(bk, ec) && !fs::exists(mark, ec)) {
            if (fs::exists(f, ec)) fs::copy_file(f, bk, ec); else writeFile(mark, "");
        }
        if (writeFile(f, data)) n++;
    }
    return n ? "Небо применено (" + std::to_string(n) + " файлов)" : "Не удалось записать небо (закрой Roblox и повтори)";
}
static std::string restoreSky(const fs::path& ver) {
    int n = ver.empty() ? 0 : restoreTree(BACKUP / ver.filename() / "sky", ver);
    return n ? "Оригинальное небо возвращено" : "Небо ещё не менялось";
}
static std::vector<std::string> mySkies() {
    std::vector<std::string> v;
    std::error_code ec;
    if (fs::exists(SKIES, ec))
        for (auto& d : fs::directory_iterator(SKIES, ec))
            if (fs::exists(d.path() / "bk.png", ec)) v.push_back(S(d.path().filename()));
    std::sort(v.begin(), v.end());
    return v;
}

// ===================== картинки (GDI+) =====================
struct Img { int w = 0, h = 0; std::vector<uint8_t> rgba; };
static ULONG_PTR gdipToken;
static bool getEncoder(const WCHAR* mime, CLSID* clsid) {
    UINT n = 0, sz = 0;
    Gdiplus::GetImageEncodersSize(&n, &sz);
    if (!sz) return false;
    std::vector<uint8_t> buf(sz);
    auto* ci = (Gdiplus::ImageCodecInfo*)buf.data();
    Gdiplus::GetImageEncoders(n, sz, ci);
    for (UINT i = 0; i < n; i++) if (wcscmp(ci[i].MimeType, mime) == 0) { *clsid = ci[i].Clsid; return true; }
    return false;
}
static std::unique_ptr<Gdiplus::Bitmap> scaled(Gdiplus::Bitmap& b, int maxSide) {
    int w = b.GetWidth(), h = b.GetHeight();
    float k = 1.f;
    if (maxSide > 0 && std::max(w, h) > maxSide) k = (float)maxSide / (float)std::max(w, h);
    int nw = std::max(1, (int)(w * k)), nh = std::max(1, (int)(h * k));
    auto nb = std::make_unique<Gdiplus::Bitmap>(nw, nh, PixelFormat32bppARGB);
    Gdiplus::Graphics g(nb.get());
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    g.DrawImage(&b, 0, 0, nw, nh);
    return nb;
}
static bool bmpToImg(Gdiplus::Bitmap& b, Img& o) {
    int w = b.GetWidth(), h = b.GetHeight();
    if (!w || !h) return false;
    Gdiplus::BitmapData d;
    Gdiplus::Rect r(0, 0, w, h);
    if (b.LockBits(&r, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &d) != Gdiplus::Ok) return false;
    o.w = w; o.h = h; o.rgba.resize((size_t)w * h * 4);
    for (int y = 0; y < h; y++) {
        const uint8_t* row = (const uint8_t*)d.Scan0 + (ptrdiff_t)y * d.Stride;
        uint8_t* out = &o.rgba[(size_t)y * w * 4];
        for (int x = 0; x < w; x++) { out[x * 4] = row[x * 4 + 2]; out[x * 4 + 1] = row[x * 4 + 1]; out[x * 4 + 2] = row[x * 4]; out[x * 4 + 3] = row[x * 4 + 3]; }
    }
    b.UnlockBits(&d);
    return true;
}
static bool loadImgFile(const fs::path& p, Img& o, int maxSide = 0) {
    Gdiplus::Bitmap b(p.wstring().c_str());
    if (b.GetLastStatus() != Gdiplus::Ok) return false;
    auto s = scaled(b, maxSide);
    return bmpToImg(*s, o);
}
static bool loadImgMem(const std::string& data, Img& o) {
    IStream* st = SHCreateMemStream((const BYTE*)data.data(), (UINT)data.size());
    if (!st) return false;
    bool ok = false;
    {
        Gdiplus::Bitmap b(st);
        ok = b.GetLastStatus() == Gdiplus::Ok && bmpToImg(b, o);
    }
    st->Release();
    return ok;
}
static bool savePng(const fs::path& src, const fs::path& dst, int maxSide) {
    Gdiplus::Bitmap b(src.wstring().c_str());
    if (b.GetLastStatus() != Gdiplus::Ok) return false;
    auto s = scaled(b, maxSide);
    CLSID c;
    if (!getEncoder(L"image/png", &c)) return false;
    return s->Save(dst.wstring().c_str(), &c, nullptr) == Gdiplus::Ok;
}
static bool detectFaces(const fs::path& folder, FaceSet& out) {
    static const std::vector<std::vector<std::string>> AL = {{"bk", "back"}, {"dn", "down", "bottom", "bot"}, {"ft", "front"},
                                                              {"lf", "left"}, {"rt", "right"}, {"up", "top"}};
    int found = 0;
    std::error_code ec;
    for (auto& f : fs::directory_iterator(folder, ec)) {
        std::string ext = lower(S(f.path().extension()));
        if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".bmp" && ext != ".gif") continue;
        std::string stem = lower(S(f.path().stem()));
        std::vector<std::string> toks;
        std::string cur;
        for (char c : stem) { if (isalpha((unsigned char)c)) cur += c; else { if (!cur.empty()) toks.push_back(cur); cur.clear(); } }
        if (!cur.empty()) toks.push_back(cur);
        for (int i = 0; i < 6; i++)
            for (auto& t : toks)
                if (std::find(AL[i].begin(), AL[i].end(), t) != AL[i].end()) { if (out[i].empty()) found++; out[i] = f.path(); }
    }
    return found == 6;
}
static std::string saveSky(std::string name, const FaceSet& faces) {
    for (auto& c : name) if (strchr("\\/:*?\"<>|", c)) c = '_';
    if (name.empty()) name = "sky";
    std::error_code ec;
    fs::path d = SKIES / P(name);
    fs::create_directories(d, ec);
    for (int i = 0; i < 6; i++) savePng(faces[i], d / (std::string(FACES[i]) + ".png"), 1024);
    return name;
}

// ===================== сеть (WinHTTP) =====================
static bool httpReq(const std::string& url, std::string& out, const std::string* body = nullptr, const std::string& apiKey = "", int* status = nullptr) {
    std::wstring wu = U2W(url);
    wchar_t host[256] = {}, path[2048] = {}, extra[2048] = {};
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 2048;
    uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = 2048;
    if (!WinHttpCrackUrl(wu.c_str(), 0, 0, &uc)) return false;
    HINTERNET s = WinHttpOpen(L"Mozilla/5.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!s) return false;
    WinHttpSetTimeouts(s, 10000, 10000, 10000, 10000);
    bool ok = false;
    HINTERNET c = WinHttpConnect(s, host, uc.nPort, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, body ? L"POST" : L"GET", (std::wstring(path) + extra).c_str(), nullptr, nullptr, nullptr,
                                         uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : nullptr;
    if (r) {
        std::wstring hdr = L"Content-Type: application/json\r\n";
        if (!apiKey.empty()) hdr += L"x-api-key: " + U2W(apiKey) + L"\r\n";
        DWORD dec = 3;  // распаковывать gzip/deflate (CDN Roblox сжимает файлы)
        WinHttpSetOption(r, 118, &dec, sizeof(dec));
        if (WinHttpSendRequest(r, hdr.c_str(), (DWORD)-1L, body ? (LPVOID)body->data() : nullptr, body ? (DWORD)body->size() : 0,
                               body ? (DWORD)body->size() : 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
            DWORD code = 0, sz = sizeof(code);
            WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &sz, nullptr);
            DWORD avail = 0;
            out.clear();
            while (WinHttpQueryDataAvailable(r, &avail) && avail) {
                std::string buf(avail, 0);
                DWORD got = 0;
                if (!WinHttpReadData(r, buf.data(), avail, &got) || !got) break;
                out.append(buf.data(), got);
            }
            ok = code >= 200 && code < 300;
            if (status) *status = (int)code;
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return ok;
}
static bool userId(const std::string& nick, long long& id) {
    json b = {{"usernames", json::array({nick})}, {"excludeBannedUsers", true}};
    std::string body = b.dump(), r;
    if (!httpReq("https://users.roblox.com/v1/usernames/users", r, &body)) return false;
    json j = json::parse(r, nullptr, false);
    if (j.is_discarded() || !j.contains("data") || j["data"].empty()) return false;
    id = j["data"][0]["id"].get<long long>();
    return true;
}

// ===================== оптимизация (FFlags) =====================
struct Preset { const char* name; int fps, tex, msaa; bool grass, shadows, postfx; };
static const Preset PRESETS[3] = {{"Макс FPS", 999, 0, 0, true, true, true}, {"Баланс", 144, 2, 2, false, false, false},
                                  {"Красота", 144, 3, 3, false, false, false}};
static json buildFlags(const Flags& f) {
    json d;
    d["DFIntTaskSchedulerTargetFps"] = f.fps;
    d["DFFlagTextureQualityOverrideEnabled"] = true;
    d["DFIntTextureQualityOverride"] = f.tex;
    d["FIntDebugForceMSAASamples"] = MSAA_VAL[std::clamp(f.msaa, 0, 3)];
    if (f.grass) { d["FIntFRMMinGrassDistance"] = 0; d["FIntFRMMaxGrassDistance"] = 0; d["FIntRenderGrassDetailStrips"] = 0; }
    if (f.shadows) { d["FIntRenderShadowIntensity"] = 0; d["DFFlagDebugRenderForceTechnologyVoxel"] = true; }
    if (f.postfx) d["FFlagDisablePostFx"] = true;
    if (f.d3d11) d["FFlagDebugGraphicsPreferD3D11"] = true;
    json ex = json::parse(std::string(f.extra), nullptr, false);
    if (ex.is_object()) for (auto& [k, v] : ex.items()) d[k] = v;
    return d;
}
static fs::path flagFile(const fs::path& v) { return v / "ClientSettings" / "ClientAppSettings.json"; }
static void writeFlags(const std::vector<fs::path>& vers) {
    for (auto& v : vers) {
        if (v.empty()) continue;
        std::error_code ec;
        fs::create_directories(v / "ClientSettings", ec);
        writeFile(flagFile(v), buildFlags(cfg.fl).dump(2));
    }
}
static void removeFlags(const std::vector<fs::path>& vers) {
    for (auto& v : vers) { std::error_code ec; if (!v.empty()) fs::remove(flagFile(v), ec); }
}

// ===================== DirectX / текстуры =====================
static ID3D11Device* g_dev = nullptr;
static ID3D11DeviceContext* g_ctx = nullptr;
static IDXGISwapChain* g_sc = nullptr;
static ID3D11RenderTargetView* g_rtv = nullptr;
static HWND g_hwnd = nullptr;
struct Tex { ID3D11ShaderResourceView* srv = nullptr; int w = 0, h = 0; };
static Tex makeTex(const Img& im) {
    Tex t;
    if (im.w <= 0 || !g_dev) return t;
    D3D11_TEXTURE2D_DESC d{};
    d.Width = im.w; d.Height = im.h; d.MipLevels = 1; d.ArraySize = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd{};
    sd.pSysMem = im.rgba.data(); sd.SysMemPitch = im.w * 4;
    ID3D11Texture2D* tx = nullptr;
    if (FAILED(g_dev->CreateTexture2D(&d, &sd, &tx))) return t;
    g_dev->CreateShaderResourceView(tx, nullptr, &t.srv);
    tx->Release();
    t.w = im.w; t.h = im.h;
    return t;
}
static void freeTex(Tex& t) { if (t.srv) t.srv->Release(); t = Tex(); }
static ImTextureID TID(const Tex& t) { return (ImTextureID)(intptr_t)t.srv; }

static bool createDevice(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2; sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1; sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    D3D_FEATURE_LEVEL fl;
    const D3D_FEATURE_LEVEL lv[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, lv, 2, D3D11_SDK_VERSION, &sd, &g_sc, &g_dev, &fl, &g_ctx);
    if (FAILED(hr)) hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, lv, 2, D3D11_SDK_VERSION, &sd, &g_sc, &g_dev, &fl, &g_ctx);
    return SUCCEEDED(hr);
}
static void createRTV() {
    ID3D11Texture2D* bb = nullptr;
    g_sc->GetBuffer(0, IID_PPV_ARGS(&bb));
    g_dev->CreateRenderTargetView(bb, nullptr, &g_rtv);
    bb->Release();
}
static void freeRTV() { if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; } }

// ===================== состояние приложения =====================
struct Accent { const char* name; unsigned a, a2; };
static const Accent ACC[5] = {{"Фиолетовый", 0x8b5cf6, 0x7c3aed}, {"Голубой", 0x38bdf8, 0x0ea5e9}, {"Розовый", 0xf472b6, 0xec4899},
                              {"Зелёный", 0x4ade80, 0x22c55e}, {"Оранжевый", 0xfb923c, 0xf97316}};
static const unsigned BG = 0x0b0d17, PANEL = 0x141829, PANEL2 = 0x1c2138, TXT = 0xe8eaf6, MUTED = 0x8c93b5;
static const float PI_F = 3.14159265f;

struct Vtx { float p[3], n[3], uv[2]; };
struct SubDef { int start = 0, count = 0, mat = -1; };
struct MatDef { std::string name; int tex = -1; float kd[3] = {1, 1, 1}; };
struct Model {
    std::vector<Vtx> v; std::vector<SubDef> subs; std::vector<MatDef> mats; std::vector<Img> texs;
    float mn[3] = {0, 0, 0}, mx[3] = {1, 1, 1}, cam[3] = {0, 0, 0}, fov = 30; bool hasCam = false, real = false;
};
struct GpuModel {
    ID3D11Buffer* vb = nullptr; std::vector<SubDef> subs; std::vector<MatDef> mats; std::vector<Tex> texs;
    float c[3] = {0, 0, 0}, sz[3] = {1, 1, 1}, phi0 = 0, fov = 30; bool ready = false, real = false;
};
struct FriendUI { std::string name; Tex tex; };
struct Async {
    std::mutex m;
    bool avReady = false, frReady = false, setsReady = false, modelReady = false, loginOk = false, loginFail = false;
    Img avImg; std::string avBytes;
    std::vector<std::pair<std::string, Img>> fr;
    std::map<std::string, FaceSet> sets;
    Model model;
    std::string msg, skinMsg;
};
static Async A;
static std::atomic<int> model3dState{0};  // 0 нет, 1 грузится, 2 готово, 3 ошибка
struct State {
    fs::path player, studio;
    std::string lastKey, status = "Готов";
    int page = 0;  // 0 главная 1 небо 2 оптимизация 3 визуалы в игре 4 настройки 5 библиотека
    float fade = 0;
    bool edit = false, overlayMode = false, overlayTab = false, askName = false;
    std::map<std::string, FaceSet> sets;
    int selKind = -1; std::string selKey;
    std::array<Tex, 6> thumbs;
    std::map<std::string, Tex> prev;
    Tex avatar, center, bg, icons[2]; std::string centerLoaded, bgKey;
    std::vector<FriendUI> friends;
    GpuModel gm;
    float frScroll = 0, yaw = 0, pitch = 0, zoom = 1.f;
    double lastDrag = -10;
    int loginState = 0; std::string skinMsg; std::string loginErr; char nickBuf[64] = "";
    FaceSet pending; char nameBuf[64] = "";
    RECT savedRect{};
    double lastWatch = -10, lastSave = 0;
} G;
static ImFont *fReg, *fSmall, *fBold, *fBig;
static float ga = 1.f;
static std::mt19937 rng{std::random_device{}()};
static float rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); }

static unsigned MIX(unsigned a, unsigned b, float t) {
    auto ch = [&](int s) { int x = (a >> s) & 255, y = (b >> s) & 255; return (unsigned)std::clamp((int)(x + (y - x) * t), 0, 255); };
    return (ch(16) << 16) | (ch(8) << 8) | ch(0);
}
static ImU32 C(unsigned hex, float a = 1.f) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(((hex >> 16) & 255) / 255.f, ((hex >> 8) & 255) / 255.f, (hex & 255) / 255.f, a * ga));
}
static ImVec4 CV(unsigned hex, float a = 1.f) { return ImVec4(((hex >> 16) & 255) / 255.f, ((hex >> 8) & 255) / 255.f, (hex & 255) / 255.f, a); }
static unsigned ACa() { return ACC[cfg.accent].a; }
static unsigned ACb() { return ACC[cfg.accent].a2; }
static void say(const std::string& s) { G.status = s; }
static void shellOpen(const std::string& what) { ShellExecuteW(nullptr, L"open", U2W(what).c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

// ===================== моды содержимого игры =====================
static fs::path MODS;
static std::string applyMods(const fs::path& ver) {
    std::error_code ec;
    if (ver.empty() || !fs::exists(MODS, ec)) return "";
    fs::path bdir = BACKUP / ver.filename() / "mods";
    int n = 0;
    for (auto it = fs::recursive_directory_iterator(MODS, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        fs::path rel = fs::relative(it->path(), MODS, ec), dst = ver / rel, bk = bdir / rel;
        fs::create_directories(bk.parent_path(), ec);
        fs::create_directories(dst.parent_path(), ec);
        if (!fs::exists(bk, ec) && !fs::exists(fs::path(bk).concat(".new"), ec)) {
            if (fs::exists(dst, ec)) fs::copy_file(dst, bk, ec);
            else writeFile(fs::path(bk).concat(".new"), "");
        }
        if (writeFile(dst, readFile(it->path()))) n++;
    }
    return n ? "Моды применены (" + std::to_string(n) + " файлов)" : "";
}
static std::string restoreMods(const fs::path& ver) {
    std::error_code ec;
    if (ver.empty()) return "Roblox не найден";
    fs::path bdir = BACKUP / ver.filename() / "mods";
    if (!fs::exists(bdir, ec)) return "Нечего откатывать";
    int n = 0;
    for (auto it = fs::recursive_directory_iterator(bdir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        fs::path rel = fs::relative(it->path(), bdir, ec);
        if (rel.extension() == ".new") { fs::path r2 = rel; r2.replace_extension(""); fs::remove(ver / r2, ec); n++; }
        else if (writeFile(ver / rel, readFile(it->path()))) n++;
    }
    return "Моды откачены (" + std::to_string(n) + ")";
}

// ===================== иконки exe =====================
static bool exeIcon(const fs::path& exe, Img& out) {
    if (exe.empty()) return false;
    HICON ic = nullptr;
    UINT id = 0;
    std::wstring w = exe.wstring();
    if (PrivateExtractIconsW(w.c_str(), 0, 256, 256, &ic, &id, 1, 0) < 1 || !ic) {
        HICON hSmall = nullptr;
        if (ExtractIconExW(w.c_str(), 0, &ic, &hSmall, 1) < 1 || !ic) return false;
        if (hSmall) DestroyIcon(hSmall);
    }
    Gdiplus::Bitmap* b = Gdiplus::Bitmap::FromHICON(ic);
    bool ok = b && bmpToImg(*b, out);
    delete b;
    DestroyIcon(ic);
    return ok;
}
static void loadIcons() {
    for (int i = 0; i < 2; i++) {
        freeTex(G.icons[i]);
        Img im;
        if (exeIcon((i == 0 ? G.player : G.studio) / (i == 0 ? "RobloxPlayerBeta.exe" : "RobloxStudioBeta.exe"), im)) G.icons[i] = makeTex(im);
    }
}

// ===================== 3D-аватар: загрузка и разбор =====================
static std::string hashUrl(const std::string& h) {
    int i = 31;
    for (size_t k = 0; k < h.size() && k < 32; k++) i ^= (unsigned char)h[k];
    return "https://t" + std::to_string(i % 8) + ".rbxcdn.com/" + h;
}
static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
static std::vector<std::string> splitWs(const std::string& s) {
    std::vector<std::string> v; std::istringstream is(s); std::string t;
    while (is >> t) v.push_back(t);
    return v;
}
static bool parseModel(const std::string& obj, const std::string& mtl, const std::vector<std::string>& hashes, Model& m) {
    std::map<std::string, int> matIdx;
    {
        std::istringstream ms(mtl);
        std::string line;
        int cur = -1;
        while (std::getline(ms, line)) {
            line = trim(line);
            if (line.rfind("newmtl ", 0) == 0) { MatDef d; d.name = trim(line.substr(7)); m.mats.push_back(d); cur = (int)m.mats.size() - 1; matIdx[d.name] = cur; }
            else if (cur >= 0 && line.rfind("Kd ", 0) == 0) sscanf(line.c_str() + 3, "%f %f %f", &m.mats[cur].kd[0], &m.mats[cur].kd[1], &m.mats[cur].kd[2]);
            else if (cur >= 0 && line.rfind("map_Kd", 0) == 0) {
                std::string ref = trim(line.substr(6));
                for (size_t k = 0; k < hashes.size(); k++) if (ref.find(hashes[k]) != std::string::npos) m.mats[cur].tex = (int)k;
            }
        }
        bool any = false;
        for (auto& d : m.mats) any |= d.tex >= 0;
        if (!any && m.mats.size() == hashes.size()) for (size_t k = 0; k < m.mats.size(); k++) m.mats[k].tex = (int)k;
    }
    std::vector<float> P, T, N;
    std::istringstream os(obj);
    std::string line;
    int curMat = -1;
    bool haveSub = false;
    auto idx = [](const std::string& tok, int out[3]) {
        out[0] = out[1] = out[2] = 0;
        size_t a = 0;
        for (int k = 0; k < 3 && a <= tok.size(); k++) {
            size_t b = tok.find('/', a);
            std::string part = tok.substr(a, b == std::string::npos ? std::string::npos : b - a);
            if (!part.empty()) out[k] = atoi(part.c_str());
            if (b == std::string::npos) break;
            a = b + 1;
        }
    };
    while (std::getline(os, line)) {
        if (line.size() < 2) continue;
        if (line[0] == 'v' && line[1] == ' ') { float x, y, z; if (sscanf(line.c_str() + 2, "%f %f %f", &x, &y, &z) == 3) { P.push_back(x); P.push_back(y); P.push_back(z); } }
        else if (line[0] == 'v' && line[1] == 't') { float u, v; if (sscanf(line.c_str() + 3, "%f %f", &u, &v) == 2) { T.push_back(u); T.push_back(v); } }
        else if (line[0] == 'v' && line[1] == 'n') { float x, y, z; if (sscanf(line.c_str() + 3, "%f %f %f", &x, &y, &z) == 3) { N.push_back(x); N.push_back(y); N.push_back(z); } }
        else if (line.rfind("usemtl ", 0) == 0) {
            std::string nm = trim(line.substr(7));
            curMat = matIdx.count(nm) ? matIdx[nm] : -1;
            SubDef s; s.start = (int)m.v.size(); s.mat = curMat; m.subs.push_back(s); haveSub = true;
        } else if (line[0] == 'f' && line[1] == ' ') {
            if (!haveSub) { SubDef s; s.start = (int)m.v.size(); s.mat = -1; m.subs.push_back(s); haveSub = true; }
            auto toks = splitWs(line.substr(2));
            std::vector<Vtx> fv;
            bool hasN = true;
            for (auto& t : toks) {
                int id[3]; idx(t, id);
                Vtx v{};
                int pi = id[0] < 0 ? (int)P.size() / 3 + id[0] : id[0] - 1;
                if (pi < 0 || pi * 3 + 2 >= (int)P.size()) continue;
                v.p[0] = P[pi * 3]; v.p[1] = P[pi * 3 + 1]; v.p[2] = P[pi * 3 + 2];
                int ti = id[1] < 0 ? (int)T.size() / 2 + id[1] : id[1] - 1;
                if (id[1] && ti >= 0 && ti * 2 + 1 < (int)T.size()) { v.uv[0] = T[ti * 2]; v.uv[1] = T[ti * 2 + 1]; }
                int ni = id[2] < 0 ? (int)N.size() / 3 + id[2] : id[2] - 1;
                if (id[2] && ni >= 0 && ni * 3 + 2 < (int)N.size()) { v.n[0] = N[ni * 3]; v.n[1] = N[ni * 3 + 1]; v.n[2] = N[ni * 3 + 2]; }
                else hasN = false;
                fv.push_back(v);
            }
            for (size_t i = 1; i + 1 < fv.size(); i++) {
                Vtx tri[3] = {fv[0], fv[i], fv[i + 1]};
                if (!hasN) {
                    float e1[3], e2[3], n[3];
                    for (int k = 0; k < 3; k++) { e1[k] = tri[1].p[k] - tri[0].p[k]; e2[k] = tri[2].p[k] - tri[0].p[k]; }
                    n[0] = e1[1] * e2[2] - e1[2] * e2[1]; n[1] = e1[2] * e2[0] - e1[0] * e2[2]; n[2] = e1[0] * e2[1] - e1[1] * e2[0];
                    float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-8f;
                    for (auto& t : tri) for (int k = 0; k < 3; k++) t.n[k] = n[k] / l;
                }
                for (auto& t : tri) m.v.push_back(t);
            }
            m.subs.back().count = (int)m.v.size() - m.subs.back().start;
        }
    }
    if (m.v.empty()) return false;
    for (int k = 0; k < 3; k++) { m.mn[k] = 1e9f; m.mx[k] = -1e9f; }
    for (auto& v : m.v) for (int k = 0; k < 3; k++) { m.mn[k] = std::min(m.mn[k], v.p[k]); m.mx[k] = std::max(m.mx[k], v.p[k]); }
    return true;
}
static void addTri(Model& m, const float a[3], const float b[3], const float c[3], const float na[3], const float nb[3], const float nc[3]) {
    const float* p[3] = {a, b, c}; const float* n[3] = {na, nb, nc};
    for (int i = 0; i < 3; i++) { Vtx v{}; for (int k = 0; k < 3; k++) { v.p[k] = p[i][k]; v.n[k] = n[i][k]; } m.v.push_back(v); }
}
static void beginPart(Model& m, unsigned col) {
    MatDef d; d.kd[0] = ((col >> 16) & 255) / 255.f; d.kd[1] = ((col >> 8) & 255) / 255.f; d.kd[2] = (col & 255) / 255.f;
    m.mats.push_back(d);
    SubDef s; s.start = (int)m.v.size(); s.mat = (int)m.mats.size() - 1; m.subs.push_back(s);
}
static void endPart(Model& m) { m.subs.back().count = (int)m.v.size() - m.subs.back().start; }
static void addBox(Model& m, float cx, float cy, float cz, float w, float h, float d, unsigned col) {
    beginPart(m, col);
    float hs[3] = {w / 2, h / 2, d / 2}, c[3] = {cx, cy, cz};
    for (int ax = 0; ax < 3; ax++)
        for (int sg = -1; sg <= 1; sg += 2) {
            int u = (ax + 1) % 3, v = (ax + 2) % 3;
            float q[4][3], n[3] = {0, 0, 0}; n[ax] = (float)sg;
            const int su[4] = {-1, 1, 1, -1}, sv[4] = {-1, -1, 1, 1};
            for (int i = 0; i < 4; i++) { q[i][ax] = c[ax] + sg * hs[ax]; q[i][u] = c[u] + su[i] * hs[u]; q[i][v] = c[v] + sv[i] * hs[v]; }
            addTri(m, q[0], q[1], q[2], n, n, n); addTri(m, q[0], q[2], q[3], n, n, n);
        }
    endPart(m);
}
static void addCyl(Model& m, float cy, float r, float h, unsigned col) {
    beginPart(m, col);
    const int N = 40;
    for (int i = 0; i < N; i++) {
        float a0 = i * 2 * PI_F / N, a1 = (i + 1) * 2 * PI_F / N;
        float p0[3] = {r * std::sin(a0), cy - h / 2, r * std::cos(a0)}, p1[3] = {r * std::sin(a1), cy - h / 2, r * std::cos(a1)};
        float p2[3] = {p1[0], cy + h / 2, p1[2]}, p3[3] = {p0[0], cy + h / 2, p0[2]};
        float n0[3] = {std::sin(a0), 0, std::cos(a0)}, n1[3] = {std::sin(a1), 0, std::cos(a1)};
        addTri(m, p0, p1, p2, n0, n1, n1); addTri(m, p0, p2, p3, n0, n1, n0);
        float up[3] = {0, 1, 0}, dn[3] = {0, -1, 0}, ct[3] = {0, cy + h / 2, 0}, cb[3] = {0, cy - h / 2, 0};
        addTri(m, ct, p3, p2, up, up, up); addTri(m, cb, p1, p0, dn, dn, dn);
    }
    endPart(m);
}
// порядок цветов: голова, торс, левая рука, правая рука, левая нога, правая нога
static Model blockyModel(std::array<unsigned, 6> c) {
    Model m;
    if (c[1] == c[0]) { c[1] = 0x7c3aed; c[4] = c[5] = 0x2b3350; }
    addBox(m, -.51f, 1, 0, .98f, 2, 1, c[4]); addBox(m, .51f, 1, 0, .98f, 2, 1, c[5]);
    addBox(m, 0, 3.01f, 0, 2, 2, 1.02f, c[1]);
    addBox(m, -1.52f, 3.01f, 0, .98f, 2, 1, c[2]); addBox(m, 1.52f, 3.01f, 0, .98f, 2, 1, c[3]);
    addCyl(m, 4.62f, .62f, 1.18f, c[0]);
    addBox(m, -.2f, 4.76f, .6f, .1f, .24f, .08f, 0x101010); addBox(m, .2f, 4.76f, .6f, .1f, .24f, .08f, 0x101010);
    addBox(m, 0, 4.36f, .61f, .4f, .07f, .06f, 0x101010);
    addBox(m, -.22f, 4.4f, .6f, .07f, .1f, .06f, 0x101010); addBox(m, .22f, 4.4f, .6f, .07f, .1f, .06f, 0x101010);
    m.mn[0] = -2.02f; m.mn[1] = 0; m.mn[2] = -.65f; m.mx[0] = 2.02f; m.mx[1] = 5.21f; m.mx[2] = .65f;
    return m;
}
static std::array<unsigned, 6> fetchBodyColors(long long id) {
    std::array<unsigned, 6> c = {0xf5cd30, 0x0d69ac, 0xf5cd30, 0xf5cd30, 0xa4bd47, 0xa4bd47};
    static const std::map<int, unsigned> BC = {{1,0xf2f3f3},{5,0xd7c59a},{9,0xe8bac8},{11,0x80bbdb},{18,0xcc8e69},{21,0xc4281c},{23,0x0d69ac},{24,0xf5cd30},
        {26,0x1b2a35},{28,0x287f47},{29,0xa1c48c},{36,0xf3cf9b},{37,0x4b974b},{38,0xa05f35},{101,0xda867a},{102,0x6e99ca},{104,0x6b327c},{105,0xe29b40},
        {106,0xda8541},{119,0xa4bd47},{125,0xeab892},{141,0x27462d},{192,0x694028},{194,0xa3a2a5},{199,0x635f62},{208,0xe5e4df},{217,0x7c5c46},{226,0xfdea8d},
        {1001,0xf8f8f8},{1002,0xcdcdcd},{1003,0x111111},{1004,0xff0000},{1007,0xa34b4b},{1010,0x0000ff},{1016,0xff66cc},{1019,0x00ffff},{1023,0x8c5b9f},{1025,0xffc9c9},{1030,0xffcc99}};
    std::string r;
    if (!httpReq("https://avatar.roblox.com/v1/users/" + std::to_string(id) + "/avatar", r)) return c;
    json j = json::parse(r, nullptr, false);
    if (!j.is_object() || !j.contains("bodyColors")) return c;
    const char* keys[6] = {"headColorId", "torsoColorId", "leftArmColorId", "rightArmColorId", "leftLegColorId", "rightLegColorId"};
    for (int i = 0; i < 6; i++) {
        auto it = BC.find(j["bodyColors"].value(keys[i], 0));
        if (it != BC.end()) c[i] = it->second;
    }
    return c;
}
static bool fetchModel(long long id, Model& m, const std::string& key, std::string& why) {
    std::string r;
    int code = 0;
    json j;
    for (int a = 0; a < 8; a++) {
        if (!httpReq("https://thumbnails.roblox.com/v1/users/avatar-3d?userId=" + std::to_string(id), r, nullptr, key, &code)) {
            why = code == 401 || code == 403 ? "Roblox не принял API-ключ (нужно право thumbnails: read)" : "Roblox не отдал 3D (код " + std::to_string(code) + ")";
            return false;
        }
        j = json::parse(r, nullptr, false);
        if (j.is_object() && j.value("state", std::string("")) == "Completed" && j.contains("imageUrl") && j["imageUrl"].is_string()) break;
        if (a == 7) { why = "Roblox ещё готовит 3D-модель, нажми «Обновить»"; return false; }
        Sleep(1500);
    }
    std::string meta;
    if (!httpReq(j["imageUrl"].get<std::string>(), meta)) return false;
    json md = json::parse(meta, nullptr, false);
    if (!md.is_object() || !md.contains("obj") || !md.contains("mtl")) return false;
    std::string objs, mtls;
    if (!httpReq(hashUrl(md["obj"].get<std::string>()), objs) || !httpReq(hashUrl(md["mtl"].get<std::string>()), mtls)) return false;
    std::vector<std::string> hashes;
    if (md.contains("textures"))
        for (auto& t : md["textures"]) {
            hashes.push_back(t.get<std::string>());
            std::string tb;
            Img im;
            if (httpReq(hashUrl(hashes.back()), tb)) loadImgMem(tb, im);
            m.texs.push_back(std::move(im));
        }
    if (!parseModel(objs, mtls, hashes, m)) { why = "Не удалось разобрать 3D-модель"; return false; }
    m.real = true;
    try {
        if (md.contains("aabb")) {
            auto& a = md["aabb"];
            m.mn[0] = a["min"]["x"]; m.mn[1] = a["min"]["y"]; m.mn[2] = a["min"]["z"];
            m.mx[0] = a["max"]["x"]; m.mx[1] = a["max"]["y"]; m.mx[2] = a["max"]["z"];
        }
        if (md.contains("camera")) {
            auto& c = md["camera"];
            m.cam[0] = c["position"]["x"]; m.cam[1] = c["position"]["y"]; m.cam[2] = c["position"]["z"];
            m.hasCam = true;
            if (c.contains("fov")) m.fov = c["fov"].get<float>();
        }
    } catch (...) {}
    return true;
}

// ===================== 3D-рендер в текстуру =====================
struct Mat { float m[16]; };
static Mat mI() { Mat r{}; r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1; return r; }
static Mat mmul(const Mat& a, const Mat& b) {
    Mat r{};
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float s = 0; for (int k = 0; k < 4; k++) s += a.m[i * 4 + k] * b.m[k * 4 + j]; r.m[i * 4 + j] = s; }
    return r;
}
static Mat mRotY(float a) { Mat r = mI(); float c = std::cos(a), s = std::sin(a); r.m[0] = c; r.m[2] = -s; r.m[8] = s; r.m[10] = c; return r; }
static Mat mRotX(float a) { Mat r = mI(); float c = std::cos(a), s = std::sin(a); r.m[5] = c; r.m[6] = s; r.m[9] = -s; r.m[10] = c; return r; }
static Mat mTrans(float x, float y, float z) { Mat r = mI(); r.m[12] = x; r.m[13] = y; r.m[14] = z; return r; }
static Mat mPersp(float fov, float asp, float zn, float zf) {
    Mat r{}; float f = 1.f / std::tan(fov / 2);
    r.m[0] = f / asp; r.m[5] = f; r.m[10] = zf / (zn - zf); r.m[11] = -1; r.m[14] = zn * zf / (zn - zf);
    return r;
}
static Mat mLookAt(const float e[3], const float at[3], const float up[3]) {
    float z[3] = {e[0] - at[0], e[1] - at[1], e[2] - at[2]};
    float zl = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]); for (auto& q : z) q /= zl;
    float x[3] = {up[1] * z[2] - up[2] * z[1], up[2] * z[0] - up[0] * z[2], up[0] * z[1] - up[1] * z[0]};
    float xl = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]); for (auto& q : x) q /= xl;
    float y[3] = {z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]};
    Mat r = mI();
    r.m[0] = x[0]; r.m[1] = y[0]; r.m[2] = z[0];
    r.m[4] = x[1]; r.m[5] = y[1]; r.m[6] = z[1];
    r.m[8] = x[2]; r.m[9] = y[2]; r.m[10] = z[2];
    r.m[12] = -(x[0] * e[0] + x[1] * e[1] + x[2] * e[2]);
    r.m[13] = -(y[0] * e[0] + y[1] * e[1] + y[2] * e[2]);
    r.m[14] = -(z[0] * e[0] + z[1] * e[1] + z[2] * e[2]);
    return r;
}
struct CB { float mvp[16], rot[16], ldir[4], tint[4], misc[4]; };
static const int RTW = 800, RTH = 1100;
static ID3D11VertexShader* vs3 = nullptr; static ID3D11PixelShader* ps3 = nullptr; static ID3D11InputLayout* il3 = nullptr;
static ID3D11Buffer* cb3 = nullptr; static ID3D11RasterizerState* rs3 = nullptr; static ID3D11DepthStencilState* ds3 = nullptr;
static ID3D11BlendState* bs3 = nullptr; static ID3D11SamplerState* ss3 = nullptr;
static ID3D11Texture2D *rtTex = nullptr, *dsTex = nullptr; static ID3D11RenderTargetView* rtvAv = nullptr;
static ID3D11DepthStencilView* dsvAv = nullptr; static Tex rtSrv, whiteTex;
static const char* HLSL = R"HLSL(
cbuffer CB : register(b0) { row_major float4x4 mvp; row_major float4x4 rot; float4 ldir; float4 tint; float4 misc; };
struct VI { float3 p : POSITION; float3 n : NORMAL; float2 uv : TEXCOORD; };
struct PI { float4 pos : SV_POSITION; float3 n : NORMAL; float2 uv : TEXCOORD; };
PI vs(VI i) { PI o; o.pos = mul(float4(i.p, 1), mvp); o.n = mul(float4(i.n, 0), rot).xyz; o.uv = i.uv; return o; }
Texture2D tx : register(t0); SamplerState sm : register(s0);
float4 ps(PI i) : SV_Target {
    float2 uv = i.uv; if (misc.y > 0.5) uv.y = 1.0 - uv.y;
    float4 c = misc.x > 0.5 ? tx.Sample(sm, uv) : tint;
    clip(c.a - 0.1);
    float l = saturate(dot(normalize(i.n), -ldir.xyz)) * 0.6 + 0.45;
    return float4(c.rgb * l, 1);
}
)HLSL";
static bool init3D() {
    ID3DBlob *vb = nullptr, *pb = nullptr, *er = nullptr;
    if (FAILED(D3DCompile(HLSL, strlen(HLSL), nullptr, nullptr, nullptr, "vs", "vs_4_0", 0, 0, &vb, &er))) return false;
    if (FAILED(D3DCompile(HLSL, strlen(HLSL), nullptr, nullptr, nullptr, "ps", "ps_4_0", 0, 0, &pb, &er))) return false;
    g_dev->CreateVertexShader(vb->GetBufferPointer(), vb->GetBufferSize(), nullptr, &vs3);
    g_dev->CreatePixelShader(pb->GetBufferPointer(), pb->GetBufferSize(), nullptr, &ps3);
    D3D11_INPUT_ELEMENT_DESC el[] = {{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                     {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                     {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    g_dev->CreateInputLayout(el, 3, vb->GetBufferPointer(), vb->GetBufferSize(), &il3);
    vb->Release(); pb->Release();
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = sizeof(CB); bd.Usage = D3D11_USAGE_DEFAULT; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    g_dev->CreateBuffer(&bd, nullptr, &cb3);
    D3D11_RASTERIZER_DESC rd{}; rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE;
    g_dev->CreateRasterizerState(&rd, &rs3);
    D3D11_DEPTH_STENCIL_DESC dd{}; dd.DepthEnable = TRUE; dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; dd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    g_dev->CreateDepthStencilState(&dd, &ds3);
    D3D11_BLEND_DESC bl{}; bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    g_dev->CreateBlendState(&bl, &bs3);
    D3D11_SAMPLER_DESC sd{}; sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    g_dev->CreateSamplerState(&sd, &ss3);
    D3D11_TEXTURE2D_DESC td{}; td.Width = RTW; td.Height = RTH; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    g_dev->CreateTexture2D(&td, nullptr, &rtTex);
    g_dev->CreateRenderTargetView(rtTex, nullptr, &rtvAv);
    g_dev->CreateShaderResourceView(rtTex, nullptr, &rtSrv.srv);
    rtSrv.w = RTW; rtSrv.h = RTH;
    td.Format = DXGI_FORMAT_D32_FLOAT; td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    g_dev->CreateTexture2D(&td, nullptr, &dsTex);
    g_dev->CreateDepthStencilView(dsTex, nullptr, &dsvAv);
    Img w; w.w = w.h = 1; w.rgba = {255, 255, 255, 255};
    whiteTex = makeTex(w);
    return vs3 && ps3 && il3 && cb3 && rtvAv && dsvAv;
}
static void freeGpuModel() {
    if (G.gm.vb) G.gm.vb->Release();
    for (auto& t : G.gm.texs) freeTex(t);
    G.gm = GpuModel();
}
static void buildGpuModel(const Model& m) {
    freeGpuModel();
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = (UINT)(m.v.size() * sizeof(Vtx)); bd.Usage = D3D11_USAGE_IMMUTABLE; bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA sd{}; sd.pSysMem = m.v.data();
    if (FAILED(g_dev->CreateBuffer(&bd, &sd, &G.gm.vb))) return;
    G.gm.subs = m.subs; G.gm.mats = m.mats;
    for (auto& im : m.texs) G.gm.texs.push_back(makeTex(im));
    for (int k = 0; k < 3; k++) { G.gm.c[k] = (m.mn[k] + m.mx[k]) / 2; G.gm.sz[k] = m.mx[k] - m.mn[k]; }
    G.gm.fov = m.fov > 5 ? m.fov : 30;
    if (m.hasCam) G.gm.phi0 = std::atan2(m.cam[0] - G.gm.c[0], m.cam[2] - G.gm.c[2]);
    G.gm.ready = true;
    G.gm.real = m.real;
}
static void render3D() {
    if (!G.gm.ready || !rtvAv || G.page != 0 || G.overlayMode || !cfg.onboarded) return;
    ID3D11ShaderResourceView* nul = nullptr;
    g_ctx->PSSetShaderResources(0, 1, &nul);
    const float clr[4] = {0, 0, 0, 0};
    g_ctx->OMSetRenderTargets(1, &rtvAv, dsvAv);
    g_ctx->ClearRenderTargetView(rtvAv, clr);
    g_ctx->ClearDepthStencilView(dsvAv, D3D11_CLEAR_DEPTH, 1.f, 0);
    D3D11_VIEWPORT vp{0, 0, (float)RTW, (float)RTH, 0, 1};
    g_ctx->RSSetViewports(1, &vp);
    float fov = G.gm.fov * PI_F / 180.f, asp = (float)RTW / RTH;
    float h = G.gm.sz[1], w = std::max(G.gm.sz[0], G.gm.sz[2]);
    float dist = std::max((h * .5f * 1.15f) / std::tan(fov / 2), (w * .5f * 1.4f) / (std::tan(fov / 2) * asp)) * G.zoom;
    float eye[3] = {0, 0, dist + G.gm.sz[2] * .5f}, at[3] = {0, 0, 0}, up[3] = {0, 1, 0};
    Mat rot = mmul(mRotY(-G.gm.phi0 + G.yaw), mRotX(G.pitch));
    Mat model = mmul(mTrans(-G.gm.c[0], -G.gm.c[1], -G.gm.c[2]), rot);
    Mat mvp = mmul(mmul(model, mLookAt(eye, at, up)), mPersp(fov, asp, std::max(.1f, dist * .05f), dist * 4 + 50));
    UINT stride = sizeof(Vtx), off = 0;
    g_ctx->IASetVertexBuffers(0, 1, &G.gm.vb, &stride, &off);
    g_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g_ctx->IASetInputLayout(il3);
    g_ctx->VSSetShader(vs3, nullptr, 0);
    g_ctx->PSSetShader(ps3, nullptr, 0);
    g_ctx->VSSetConstantBuffers(0, 1, &cb3);
    g_ctx->PSSetConstantBuffers(0, 1, &cb3);
    g_ctx->PSSetSamplers(0, 1, &ss3);
    g_ctx->RSSetState(rs3);
    g_ctx->OMSetDepthStencilState(ds3, 0);
    g_ctx->OMSetBlendState(bs3, nullptr, 0xffffffff);
    CB cb{};
    memcpy(cb.mvp, mvp.m, sizeof(cb.mvp));
    memcpy(cb.rot, rot.m, sizeof(cb.rot));
    float L[3] = {-.4f, -.35f, -.85f};
    float ll = std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
    for (int k = 0; k < 3; k++) cb.ldir[k] = L[k] / ll;
    cb.misc[1] = cfg.flipV ? 1.f : 0.f;
    for (auto& s : G.gm.subs) {
        if (s.count <= 0) continue;
        ID3D11ShaderResourceView* srv = whiteTex.srv;
        cb.misc[0] = 0;
        cb.tint[0] = cb.tint[1] = cb.tint[2] = cb.tint[3] = 1;
        if (s.mat >= 0 && s.mat < (int)G.gm.mats.size()) {
            auto& mt = G.gm.mats[s.mat];
            for (int k = 0; k < 3; k++) cb.tint[k] = mt.kd[k];
            if (mt.tex >= 0 && mt.tex < (int)G.gm.texs.size() && G.gm.texs[mt.tex].srv) { srv = G.gm.texs[mt.tex].srv; cb.misc[0] = 1; }
        }
        g_ctx->UpdateSubresource(cb3, 0, nullptr, &cb, 0, 0);
        g_ctx->PSSetShaderResources(0, 1, &srv);
        g_ctx->Draw((UINT)s.count, (UINT)s.start);
    }
    g_ctx->PSSetShaderResources(0, 1, &nul);
}

// ===================== действия =====================
static std::vector<fs::path> targets() {
    std::vector<fs::path> v{G.player};
    if (cfg.fl.toStudio) v.push_back(G.studio);
    return v;
}
static std::string skyUse(const std::string& kind, const std::string& key) {
    std::string m;
    if (G.player.empty()) m = "Roblox не найден";
    else { m = applySky(G.player, kind, key, G.sets) + ". Перезайди в игру"; cfg.skyKind = kind; cfg.skyKey = key; cfgDirty = true; }
    say(m);
    return m;
}
static std::string skyRestore() {
    std::string m = G.player.empty() ? "Roblox не найден" : restoreSky(G.player);
    cfg.skyKind.clear(); cfg.skyKey.clear(); cfgDirty = true;
    say(m);
    return m;
}
static std::string optWrite() {
    std::string m;
    try {
        if (cfg.fl.enabled) { writeFlags(targets()); m = "Оптимизация записана. Перезапусти Roblox"; }
        else m = "Сохранено (оптимизация выключена)";
    } catch (...) { m = "Ошибка записи флагов"; }
    cfgDirty = true;
    say(m);
    return m;
}
static std::string optQuick(int preset) {
    if (preset < 0) { cfg.fl.enabled = false; removeFlags({G.player, G.studio}); cfgDirty = true; say("Оптимизация выключена"); return "Оптимизация выключена"; }
    const Preset& p = PRESETS[preset];
    cfg.fl.fps = p.fps; cfg.fl.tex = p.tex; cfg.fl.msaa = p.msaa; cfg.fl.grass = p.grass; cfg.fl.shadows = p.shadows; cfg.fl.postfx = p.postfx;
    cfg.fl.d3d11 = true; cfg.fl.enabled = true;
    return optWrite();
}
static void applyAll() {
    std::string m;
    if (!G.player.empty() && !cfg.skyKind.empty()) m = applySky(G.player, cfg.skyKind, cfg.skyKey, G.sets);
    if (cfg.fl.enabled) { writeFlags(targets()); m += (m.empty() ? "" : " · ") + std::string("Флаги оптимизации записаны"); }
    std::string mm = applyMods(G.player);
    if (!mm.empty()) m += (m.empty() ? "" : " · ") + mm;
    if (!m.empty()) say(m);
}
static bool launchExe(const fs::path& exe, const std::wstring& args) {
    std::wstring cmd = L"\"" + exe.wstring() + L"\" " + args;
    STARTUPINFOW si{}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring dir = exe.parent_path().wstring();
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi)) return false;
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    return true;
}
static void doPlay() {
    if (G.player.empty()) { say("Roblox не найден. Установи его с roblox.com или укажи папку в настройках"); return; }
    applyAll();
    std::string g = cfg.game;
    bool digits = !g.empty() && std::all_of(g.begin(), g.end(), ::isdigit);
    if (digits) { shellOpen("roblox://experiences/start?placeId=" + g); say("Запускаю игру в Roblox..."); }
    else if (launchExe(G.player / "RobloxPlayerBeta.exe", L"--app")) say("Запускаю клиент Roblox...");
    else shellOpen("roblox://");
    if (cfg.minAfter) ShowWindow(g_hwnd, SW_MINIMIZE);
}
static void doStudio() {
    if (G.studio.empty()) { say("Roblox Studio не найден (укажи папку в настройках)"); return; }
    applyAll();
    if (!launchExe(G.studio / "RobloxStudioBeta.exe", L"")) say("Не удалось запустить Studio");
    else say("Studio запускается...");
    if (cfg.minAfter) ShowWindow(g_hwnd, SW_MINIMIZE);
}
static void doLaunch() { if (cfg.target == 1) doStudio(); else doPlay(); }

static std::string pickPath(bool folder, int kind = 1) {  // kind: 1 картинки, 2 звук ogg
    std::string res;
    IFileOpenDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&d)))) return res;
    DWORD o = 0;
    d->GetOptions(&o);
    d->SetOptions(o | FOS_FORCEFILESYSTEM | (folder ? FOS_PICKFOLDERS : 0));
    if (!folder) {
        COMDLG_FILTERSPEC f1[] = {{L"Картинки", L"*.png;*.jpg;*.jpeg;*.bmp;*.gif"}};
        COMDLG_FILTERSPEC f2[] = {{L"Звук OGG", L"*.ogg"}};
        if (kind == 2) d->SetFileTypes(1, f2); else d->SetFileTypes(1, f1);
    }
    if (SUCCEEDED(d->Show(g_hwnd))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(d->GetResult(&it))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) { res = W2U(p); CoTaskMemFree(p); }
            it->Release();
        }
    }
    d->Release();
    return res;
}

// ===================== фоновые задачи =====================
static std::vector<std::pair<std::string, Img>> fetchFriendsList(long long id) {
    std::vector<std::pair<std::string, Img>> out;
    std::string r;
    if (!httpReq("https://friends.roblox.com/v1/users/" + std::to_string(id) + "/friends", r)) return out;
    json fr = json::parse(r, nullptr, false);
    std::string ids;
    std::vector<std::pair<long long, std::string>> list;
    if (fr.is_object() && fr.contains("data"))
        for (auto& x : fr["data"]) {
            if (list.size() >= 20) break;
            std::string nm = x.value("displayName", x.value("name", std::string("?")));
            list.push_back({x["id"].get<long long>(), nm});
            ids += (ids.empty() ? "" : ",") + std::to_string(list.back().first);
        }
    std::map<long long, std::string> urls;
    if (!list.empty() && httpReq("https://thumbnails.roblox.com/v1/users/avatar-headshot?userIds=" + ids + "&size=60x60&format=Png&isCircular=true", r)) {
        json th = json::parse(r, nullptr, false);
        if (th.is_object() && th.contains("data"))
            for (auto& t : th["data"]) if (t.contains("imageUrl") && t["imageUrl"].is_string()) urls[t["targetId"].get<long long>()] = t["imageUrl"].get<std::string>();
    }
    for (auto& [uid, nm] : list) {
        Img im; std::string bytes;
        if (urls.count(uid) && httpReq(urls[uid], bytes)) loadImgMem(bytes, im);
        out.push_back({nm, std::move(im)});
    }
    return out;
}
static void startFriends() {
    std::string nick = cfg.nick;
    if (nick.empty()) return;
    std::thread([nick] {
        std::vector<std::pair<std::string, Img>> out;
        try { long long id; if (userId(nick, id)) out = fetchFriendsList(id); } catch (...) {}
        std::lock_guard<std::mutex> l(A.m);
        A.fr = std::move(out); A.frReady = true;
    }).detach();
}
static void startLogin() {
    std::string nick = cfg.nick, key = cfg.apiKey;
    if (nick.empty()) return;
    G.loginState = 1; G.loginErr.clear();
    model3dState = 1;
    std::thread([nick, key] {
        long long id = 0;
        try {
            if (!userId(nick, id)) { std::lock_guard<std::mutex> l(A.m); A.loginFail = true; model3dState = 0; return; }
            { std::lock_guard<std::mutex> l(A.m); A.loginOk = true; }
            std::string r;
            if (httpReq("https://thumbnails.roblox.com/v1/users/avatar?userIds=" + std::to_string(id) + "&size=420x420&format=Png&isCircular=false", r)) {
                json j = json::parse(r, nullptr, false);
                if (j.is_object() && j.contains("data") && !j["data"].empty() && j["data"][0].contains("imageUrl") && j["data"][0]["imageUrl"].is_string()) {
                    std::string bytes; Img im;
                    if (httpReq(j["data"][0]["imageUrl"].get<std::string>(), bytes) && loadImgMem(bytes, im)) {
                        std::lock_guard<std::mutex> l(A.m);
                        A.avImg = std::move(im); A.avBytes = bytes; A.avReady = true;
                    }
                }
            }
            auto fr = fetchFriendsList(id);
            { std::lock_guard<std::mutex> l(A.m); A.fr = std::move(fr); A.frReady = true; }
            { Model b = blockyModel(fetchBodyColors(id)); std::lock_guard<std::mutex> l(A.m); A.model = std::move(b); A.modelReady = true; }
            if (!key.empty()) {
                Model m; std::string why;
                bool ok = fetchModel(id, m, key, why);
                std::lock_guard<std::mutex> l(A.m);
                if (ok) { A.model = std::move(m); A.modelReady = true; A.skinMsg = "ok"; }
                else A.skinMsg = why.empty() ? "3D-модель не загрузилась" : why;
            }
            model3dState = 2;
        } catch (...) { model3dState = 3; }
    }).detach();
}
static void startScan() {
    fs::path st = G.studio;
    std::thread([st] {
        auto s = scanSets(st);
        std::lock_guard<std::mutex> l(A.m);
        A.sets = std::move(s); A.setsReady = true;
    }).detach();
}
static void reloadCenter() {
    std::string p = cfg.centerImg;
    if (p == G.centerLoaded) return;
    G.centerLoaded = p;
    freeTex(G.center);
    Img im;
    if (!p.empty() && loadImgFile(P(p), im, 1024)) G.center = makeTex(im);
}
static void updateBg() {
    std::string key = cfg.skyKind == "mine" ? cfg.skyKey : "";
    if (key == G.bgKey) return;
    G.bgKey = key;
    freeTex(G.bg);
    Img im;
    if (!key.empty() && loadImgFile(SKIES / P(key) / "ft.png", im, 1280)) G.bg = makeTex(im);
}
static void pollAsync() {
    std::lock_guard<std::mutex> l(A.m);
    if (A.avReady) {
        freeTex(G.avatar); G.avatar = makeTex(A.avImg); A.avReady = false;
        std::error_code ec; fs::create_directories(BASE, ec); writeFile(AVATARF, A.avBytes);
    }
    if (A.frReady) {
        for (auto& f : G.friends) freeTex(f.tex);
        G.friends.clear();
        for (auto& [n, im] : A.fr) G.friends.push_back({n, makeTex(im)});
        A.fr.clear(); A.frReady = false;
    }
    if (A.setsReady) { G.sets = A.sets; A.setsReady = false; }
    if (A.modelReady) { buildGpuModel(A.model); A.model = Model(); A.modelReady = false; }
    if (!A.skinMsg.empty()) { G.skinMsg = A.skinMsg == "ok" ? "" : A.skinMsg; A.skinMsg.clear(); }
    if (A.loginOk) { A.loginOk = false; cfg.onboarded = true; cfgDirty = true; G.loginState = 0; }
    if (A.loginFail) { A.loginFail = false; G.loginState = 2; G.loginErr = "Игрок не найден или нет интернета. Проверь ник."; }
}
static void watchVersions() {
    fs::path p, s;
    findVersions(p, s);
    std::string key = S(p) + "|" + S(s);
    if (key != G.lastKey) {
        G.lastKey = key; G.player = p; G.studio = s;
        startScan();
        loadIcons();
        if (cfg.autoApply) applyAll();
    }
}
static void registerHotkey() {
    UnregisterHotKey(g_hwnd, 1);
    if (cfg.overlay && cfg.hotkey >= 1 && cfg.hotkey <= 12) RegisterHotKey(g_hwnd, 1, MOD_NOREPEAT, VK_F1 + cfg.hotkey - 1);
}
static void toggleOverlay() {
    if (!G.overlayMode) {
        GetWindowRect(g_hwnd, &G.savedRect);
        if (IsIconic(g_hwnd) || IsZoomed(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
        SetWindowPos(g_hwnd, HWND_TOPMOST, 40, 70, 420, 660, SWP_SHOWWINDOW);
        SetForegroundWindow(g_hwnd);
        G.overlayMode = true;
    } else {
        SetWindowPos(g_hwnd, HWND_NOTOPMOST, G.savedRect.left, G.savedRect.top, G.savedRect.right - G.savedRect.left,
                     G.savedRect.bottom - G.savedRect.top, SWP_SHOWWINDOW);
        G.overlayMode = false;
    }
}
static void loadThumbs(const std::string& name) {
    for (auto& t : G.thumbs) freeTex(t);
    for (int i = 0; i < 6; i++) {
        Img im;
        if (loadImgFile(SKIES / P(name) / (std::string(FACES[i]) + ".png"), im, 256)) G.thumbs[i] = makeTex(im);
    }
}
static std::string setCursorMod(const std::string& path) {
    std::error_code ec;
    fs::path d = MODS / "content" / "textures" / "Cursors" / "KeyboardMouse";
    fs::create_directories(d, ec);
    bool a = savePng(P(path), d / "ArrowCursor.png", 64), b = savePng(P(path), d / "ArrowFarCursor.png", 64);
    return (a && b) ? "Курсор добавлен в Mods. Нажми «Применить моды»" : "Не удалось прочитать картинку";
}
static std::string setSoundMod(const std::string& path) {
    std::error_code ec;
    fs::path d = MODS / "content" / "sounds";
    fs::create_directories(d, ec);
    return writeFile(d / "ouch.ogg", readFile(P(path))) ? "Звук смерти добавлен в Mods. Нажми «Применить моды»" : "Не удалось скопировать звук";
}

// ===================== готовые небеса =====================
struct SkyP { const char* name; unsigned top, mid, hor, bot; int stars; unsigned disc; };
static const SkyP SKYP[5] = {{"Звёздная ночь", 0x02030c, 0x0b1440, 0x2a3f7a, 0x05060d, 900, 0xe8ecff},
                             {"Закат", 0x1b1b52, 0xc0487a, 0xffa04d, 0x2a1220, 60, 0xffe0a0},
                             {"Розовый рассвет", 0x6c8cff, 0xd9a0ff, 0xffc3d8, 0x6a4a6a, 0, 0xfff4e0},
                             {"Фиолетовый космос", 0x0a0020, 0x32106a, 0x8b3cf0, 0x0c0420, 1400, 0xc9a0ff},
                             {"Ясный день", 0x1e6fe0, 0x5fa8ff, 0xcfe8ff, 0x8aa0b8, 0, 0xffffff}};
static void makeSkies() {
    const int N = 512;
    CLSID png;
    if (!getEncoder(L"image/png", &png)) return;
    for (const SkyP& k : SKYP) {
        std::error_code ec;
        fs::path d = SKIES / P(k.name);
        if (fs::exists(d / "up.png", ec)) continue;
        fs::create_directories(d, ec);
        std::mt19937 r((unsigned)strlen(k.name) * 7919u);
        for (int face = 0; face < 6; face++) {
            std::vector<uint32_t> px((size_t)N * N);
            for (int y = 0; y < N; y++)
                for (int x = 0; x < N; x++) {
                    float u = (x + .5f) / N * 2 - 1, v = (y + .5f) / N * 2 - 1;
                    float len = std::sqrt(u * u + v * v + 1);
                    float e = face == 5 ? 1 / len : face == 1 ? -1 / len : -v / len;  // высота над горизонтом: стыки без швов
                    unsigned c = e >= 0 ? (e < .25f ? MIX(k.hor, k.mid, e / .25f) : MIX(k.mid, k.top, (e - .25f) / .75f))
                                        : MIX(k.hor, k.bot, std::min(1.f, -e * 3));
                    if (face == 2) {
                        float dx = u - .3f, dy = v + .45f, q = std::sqrt(dx * dx + dy * dy);
                        if (q < .09f) c = k.disc; else if (q < .4f) c = MIX(c, k.disc, (.4f - q) * (.4f - q) * 4);
                    }
                    px[(size_t)y * N + x] = 0xff000000u | c;
                }
            int stars = face == 1 ? 0 : k.stars / 5;
            for (int i = 0; i < stars; i++) {
                int x = 1 + (int)(r() % (N - 2)), y = 1 + (int)(r() % (face == 5 ? N - 2 : N / 2 - 2));
                unsigned b = 140 + r() % 115;
                uint32_t col = 0xff000000u | (b << 16) | (b << 8) | 255;
                px[(size_t)y * N + x] = col;
                if (r() % 8 == 0) { px[(size_t)y * N + x + 1] = col; px[(size_t)(y + 1) * N + x] = col; }
            }
            Gdiplus::Bitmap b(N, N, N * 4, PixelFormat32bppARGB, (BYTE*)px.data());
            b.Save((d / (std::string(FACES[face]) + ".png")).wstring().c_str(), &png, nullptr);
        }
    }
}

// ===================== сцена, частицы =====================
struct Part { float x, y, vx, vy, s, ph; };
static std::vector<Part> parts;
static int pStyle = -1, pCount = -1;
static ImVec2 pArea{0, 0};
static void ensureParts(ImVec2 a) {
    if (pStyle == cfg.vstyle && pCount == cfg.vcount && std::fabs(a.x - pArea.x) < 250) return;
    pStyle = cfg.vstyle; pCount = cfg.vcount; pArea = a; parts.clear();
    if (cfg.vstyle == 3) return;
    for (int i = 0; i < cfg.vcount; i++) {
        Part p{rnd(0, a.x), rnd(0, a.y), 0, 0, 0, rnd(0, 6.28f)};
        if (cfg.vstyle == 1) { p.s = rnd(1.5f, 3.5f); p.vx = rnd(-.3f, .3f); p.vy = rnd(.4f, 1.2f); }
        else if (cfg.vstyle == 2) { p.s = rnd(4, 10); p.vx = rnd(-.15f, .15f); p.vy = -rnd(.2f, .6f); }
        else { p.s = rnd(1.5f, 3.5f); p.vx = rnd(-.3f, .3f); p.vy = -rnd(.2f, .9f); }
        parts.push_back(p);
    }
}
static void drawParts(ImDrawList* dl, ImVec2 o, ImVec2 a, float dt) {
    ensureParts(a);
    for (auto& p : parts) {
        if (cfg.anim) {
            p.x += p.vx * 60 * dt; p.y += p.vy * 60 * dt; p.ph += dt * 2;
            if (p.y < -20) p.y = a.y + 20;
            if (p.y > a.y + 20) p.y = -20;
            if (p.x < -20) p.x = a.x + 20;
            if (p.x > a.x + 20) p.x = -20;
        }
        ImVec2 c{o.x + p.x, o.y + p.y};
        float tw = .5f + .5f * std::sin(p.ph);
        if (cfg.vstyle == 1) dl->AddCircleFilled(c, p.s, C(0xffffff, .35f + .4f * tw));
        else if (cfg.vstyle == 2) dl->AddCircle(c, p.s, C(ACa(), .25f + .4f * tw), 0, 1.2f);
        else { dl->AddCircleFilled(c, p.s * 3, C(ACa(), .05f + .05f * tw)); dl->AddCircleFilled(c, p.s, C(ACa(), .35f + .5f * tw)); }
    }
}
// Зимняя комната: окна с выбранным небом, гирлянда, ёлка, снег
static void drawWindow(ImDrawList* dl, ImVec2 a, ImVec2 b) {
    dl->AddRectFilled({a.x - 14, a.y - 14}, {b.x + 14, b.y + 14}, C(0x3a2a4a), 10);
    float w = b.x - a.x, h = b.y - a.y;
    if (G.bg.srv) {
        float uw = std::min(1.f, w / h), uh = std::min(1.f, h / w);
        dl->AddImage(TID(G.bg), a, b, {(1 - uw) / 2, (1 - uh) / 2}, {(1 + uw) / 2, (1 + uh) / 2}, C(0xffffff));
    } else {
        dl->AddRectFilledMultiColor(a, b, C(0x0b1440), C(0x0b1440), C(0x4c63b8), C(0x4c63b8));
        dl->AddCircleFilled({a.x + w * .68f, a.y + h * .24f}, w * .17f, C(0xe8ecff));
        dl->AddTriangleFilled({a.x, b.y}, {a.x + w * .32f, a.y + h * .55f}, {a.x + w * .66f, b.y}, C(0xaab8e8));
        dl->AddTriangleFilled({a.x + w * .3f, b.y}, {a.x + w * .72f, a.y + h * .65f}, {b.x, b.y}, C(0x8496d0));
    }
    dl->AddRectFilled({a.x + w / 2 - 5, a.y}, {a.x + w / 2 + 5, b.y}, C(0x3a2a4a));
    dl->AddRectFilled({a.x, a.y + h * .48f}, {b.x, a.y + h * .48f + 10}, C(0x3a2a4a));
    dl->AddRectFilled({a.x - 26, b.y + 8}, {b.x + 26, b.y + 24}, C(0x56406a), 6);
    dl->AddRectFilled({a.x - 26, b.y + 4}, {b.x + 26, b.y + 12}, C(0xf4f7ff), 6);
}
static void drawScene(ImDrawList* dl, ImVec2 o, ImVec2 a, float dt) {
    ImVec2 br{o.x + a.x, o.y + a.y};
    float fy = o.y + a.y * .7f, t = (float)ImGui::GetTime();
    dl->AddRectFilledMultiColor(o, {br.x, fy}, C(0x120f26), C(0x120f26), C(MIX(0x241c46, ACa(), .12f)), C(MIX(0x241c46, ACa(), .12f)));
    for (float x = o.x + 40; x < br.x; x += 80) dl->AddRectFilled({x, o.y}, {x + 34, fy}, C(0xffffff, .018f));
    drawWindow(dl, {o.x + a.x * .2f, o.y + a.y * .15f}, {o.x + a.x * .34f, o.y + a.y * .55f});
    drawWindow(dl, {o.x + a.x * .66f, o.y + a.y * .15f}, {o.x + a.x * .8f, o.y + a.y * .55f});
    dl->AddRectFilledMultiColor({o.x, fy}, br, C(0x3a2538), C(0x3a2538), C(0x120b18), C(0x120b18));
    dl->AddRectFilled({o.x, fy - 8}, {br.x, fy}, C(0x56406a));
    for (int i = -12; i <= 12; i++) dl->AddLine({o.x + a.x / 2 + i * a.x * .045f, fy}, {o.x + a.x / 2 + i * a.x * .11f, br.y}, C(0x000000, .25f), 2);
    // свет на персонажа
    dl->AddQuadFilled({o.x + a.x * .46f, o.y}, {o.x + a.x * .54f, o.y}, {o.x + a.x * .63f, fy + 40}, {o.x + a.x * .37f, fy + 40}, C(0xfff2d0, .045f));
    // ёлка и подарки
    float tx = o.x + a.x * .27f, ty = fy + a.y * .06f, k = a.y / 900.f;
    dl->AddRectFilled({tx - 9 * k, ty - 20 * k}, {tx + 9 * k, ty + 10 * k}, C(0x5a3820));
    for (int i = 0; i < 3; i++) {
        float w = (90 - i * 22) * k, y = ty - (16 + i * 52) * k;
        dl->AddTriangleFilled({tx - w, y}, {tx + w, y}, {tx, y - 90 * k}, C(MIX(0x14532d, 0x22c55e, i * .2f)));
        for (int l = 0; l < 4; l++) {
            unsigned lc[4] = {0xfacc15, 0xef4444, 0x38bdf8, 0xf472b6};
            dl->AddCircleFilled({tx - w * .6f + l * w * .4f, y - 14 * k - (l % 2) * 10 * k}, 4.5f * k, C(lc[(l + i) % 4], .55f + .45f * std::sin(t * 3 + l + i)));
        }
    }
    dl->AddRectFilled({tx + 50 * k, ty - 28 * k}, {tx + 100 * k, ty + 16 * k}, C(0xdc2626), 4);
    dl->AddRectFilled({tx + 71 * k, ty - 28 * k}, {tx + 79 * k, ty + 16 * k}, C(0xfacc15));
    dl->AddRectFilled({tx + 108 * k, ty - 8 * k}, {tx + 142 * k, ty + 18 * k}, C(0x2563eb), 4);
    // гирлянда
    ImVec2 prev{o.x, o.y + 4};
    for (int i = 1; i <= 60; i++) {
        float f = i / 60.f, sag = std::fabs(std::sin(f * PI_F * 5)) * 26;
        ImVec2 p{o.x + f * a.x, o.y + 4 + sag};
        dl->AddLine(prev, p, C(0x2a2440), 2);
        unsigned lc[4] = {0xfacc15, 0xef4444, 0x22c55e, 0x38bdf8};
        float gl = cfg.anim ? .6f + .4f * std::sin(t * 3 + i) : 1.f;
        dl->AddCircleFilled({p.x, p.y + 8}, 13, C(lc[i % 4], .10f * gl));
        dl->AddCircleFilled({p.x, p.y + 8}, 5, C(lc[i % 4], gl));
        prev = p;
    }
    drawParts(dl, o, a, dt);
}

// ===================== виджеты =====================
static bool AccBtn(const char* l, ImVec2 sz = ImVec2(0, 0));
static std::map<ImGuiID, float> hovMap;
struct Hit { bool clicked; float hv; };
static Hit hit(const char* id, ImVec2 p, ImVec2 s) {
    ImGui::SetCursorScreenPos(p);
    bool c = ImGui::InvisibleButton(id, s);
    float& h = hovMap[ImGui::GetItemID()];
    h += ((ImGui::IsItemHovered() ? 1.f : 0.f) - h) * std::min(1.f, ImGui::GetIO().DeltaTime * 14.f);
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return {c, h};
}
static void textAt(ImDrawList* dl, ImFont* f, float size, ImVec2 p, ImU32 col, const char* t) { dl->AddText(f, size, p, col, t); }
static ImVec2 textSize(ImFont* f, float size, const char* t) { return f->CalcTextSizeA(size, FLT_MAX, 0, t); }
static void textCenter(ImDrawList* dl, ImFont* f, float size, ImVec2 c, ImU32 col, const char* t) {
    ImVec2 s = textSize(f, size, t);
    dl->AddText(f, size, ImVec2(c.x - s.x / 2, c.y - s.y / 2), col, t);
}
static void icon(ImDrawList* dl, int k, ImVec2 c, float s, ImU32 col, ImU32 hole) {
    switch (k) {
        case 0:
            dl->AddRectFilled({c.x - s * .55f, c.y - s * .2f}, {c.x + s * .55f, c.y + s * .6f}, col, s * .15f);
            dl->PathArcTo({c.x, c.y - s * .2f}, s * .3f, PI_F, PI_F * 2); dl->PathStroke(col, 0, s * .12f); break;
        case 1:
            dl->AddCircleFilled({c.x, c.y - s * .3f}, s * .3f, col);
            dl->AddRectFilled({c.x - s * .5f, c.y + s * .1f}, {c.x + s * .5f, c.y + s * .65f}, col, s * .3f); break;
        case 2:
            dl->AddCircleFilled(c, s * .55f, col); dl->AddCircleFilled({c.x + s * .3f, c.y - s * .15f}, s * .48f, hole); break;
        case 3:
            dl->AddTriangleFilled({c.x + s * .15f, c.y - s * .65f}, {c.x - s * .45f, c.y + s * .1f}, {c.x + s * .05f, c.y + s * .1f}, col);
            dl->AddTriangleFilled({c.x - s * .15f, c.y + s * .65f}, {c.x + s * .45f, c.y - s * .1f}, {c.x - s * .05f, c.y - s * .1f}, col); break;
        case 4:
            dl->AddQuadFilled({c.x, c.y - s * .65f}, {c.x + s * .15f, c.y}, {c.x, c.y + s * .65f}, {c.x - s * .15f, c.y}, col);
            dl->AddQuadFilled({c.x - s * .65f, c.y}, {c.x, c.y - s * .15f}, {c.x + s * .65f, c.y}, {c.x, c.y + s * .15f}, col); break;
        case 5:
            dl->AddRectFilled({c.x - s * .6f, c.y - s * .4f}, {c.x - s * .1f, c.y - s * .15f}, col, 3);
            dl->AddRectFilled({c.x - s * .6f, c.y - s * .25f}, {c.x + s * .6f, c.y + s * .45f}, col, 4); break;
        case 6:
            for (int i = 0; i < 8; i++) { float a = i * PI_F / 4; dl->AddLine({c.x + std::cos(a) * s * .35f, c.y + std::sin(a) * s * .35f}, {c.x + std::cos(a) * s * .62f, c.y + std::sin(a) * s * .62f}, col, s * .2f); }
            dl->AddCircleFilled(c, s * .45f, col); dl->AddCircleFilled(c, s * .2f, hole); break;
        case 7:
            dl->AddTriangleFilled({c.x - s * .35f, c.y - s * .5f}, {c.x - s * .35f, c.y + s * .5f}, {c.x + s * .5f, c.y}, col); break;
    }
}
static const char* TNAME[2] = {"Roblox Player", "Roblox Studio"};
static const unsigned TCOL[2] = {0x2563eb, 0x0ea5e9};

static void dragHandle(const char* key, ImVec2 tl, ImVec2 sz, ImVec2 o, ImVec2 area) {
    static ImVec2 grab;
    ImGui::SetCursorScreenPos(tl);
    ImGui::InvisibleButton((std::string("drag_") + key).c_str(), sz);
    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    if (ImGui::IsItemActivated()) grab = ImVec2(io.MousePos.x - (tl.x + sz.x / 2), io.MousePos.y - (tl.y + sz.y / 2));
    if (ImGui::IsItemActive()) {
        float cx = (io.MousePos.x - grab.x - o.x) / area.x, cy = (io.MousePos.y - grab.y - o.y) / area.y;
        float mx = sz.x / 2 / area.x + .005f, my = sz.y / 2 / area.y + .005f;
        cx = std::clamp(std::round(cx * 50) / 50, mx, 1 - mx);
        cy = std::clamp(std::round(cy * 50) / 50, my, 1 - my);
        cfg.layout[key] = {cx, cy};
        cfgDirty = true;
    }
    ImGui::GetWindowDrawList()->AddRect(tl, {tl.x + sz.x, tl.y + sz.y}, C(0xffffff, .85f), 14, 0, 2);
}
static ImVec2 itemTL(const char* key, ImVec2 o, ImVec2 area, ImVec2 sz) {
    auto& l = cfg.layout[key];
    return ImVec2(o.x + l[0] * area.x - sz.x / 2, o.y + l[1] * area.y - sz.y / 2);
}
static void goPage(int p) { G.page = p; G.fade = 0; G.edit = false; }

// ===================== главная =====================
struct Btn3D { bool clicked; float off; };
static Btn3D btn3d(ImDrawList* dl, const char* id, ImVec2 p, ImVec2 s, unsigned col, bool live = true) {
    Hit h{false, 0};
    bool held = false;
    if (live) { h = hit(id, p, s); held = ImGui::IsItemActive(); }
    float off = held ? 5.f : -3.f * h.hv;
    dl->AddRectFilled({p.x + 4, p.y + 12}, {p.x + s.x + 4, p.y + s.y + 10}, C(0x000000, .35f), 10);
    dl->AddRectFilled({p.x, p.y + 7}, {p.x + s.x, p.y + s.y + 7}, C(MIX(col, 0x000000, .45f)), 10);
    ImVec2 a{p.x, p.y + off}, b{p.x + s.x, p.y + s.y + off};
    dl->AddRectFilled(a, b, C(MIX(col, 0xffffff, .14f * h.hv)), 10);
    dl->AddRect({a.x + 3, a.y + 3}, {b.x - 3, b.y - 3}, C(0xffffff, .18f), 8, 0, 2);
    return {h.clicked, off};
}
struct CardDef { const char* key; const char* title; const char* sub; unsigned col; int page; };
static const CardDef CARDS[5] = {{"skin", "Мой скин", "3D и образ", 0x2563eb, -1}, {"sky", "Небо", "в любой игре", 0x7c3aed, 1},
                                 {"opt", "Оптимизация", "больше FPS", 0x16a34a, 2}, {"vis", "Визуалы", "курсор, звуки, моды", 0xea580c, 3},
                                 {"shop", "Магазин", "каталог Roblox", 0xdc2657, -2}};
static void cardArt(ImDrawList* dl, int i, ImVec2 a, ImVec2 b, float k) {
    ImVec2 c{b.x - 52 * k, a.y + 48 * k};
    float t = (float)ImGui::GetTime();
    switch (i) {
        case 0:
            dl->AddRectFilled({c.x - 16 * k, c.y - 36 * k}, {c.x + 16 * k, c.y - 8 * k}, C(0xf5cd30), 7 * k);
            dl->AddRectFilled({c.x - 24 * k, c.y - 6 * k}, {c.x + 24 * k, c.y + 40 * k}, C(0x0b1f55), 4);
            dl->AddRectFilled({c.x - 40 * k, c.y - 6 * k}, {c.x - 26 * k, c.y + 34 * k}, C(0xf5cd30), 4);
            dl->AddRectFilled({c.x + 26 * k, c.y - 6 * k}, {c.x + 40 * k, c.y + 34 * k}, C(0xf5cd30), 4);
            break;
        case 1:
            if (G.bg.srv) dl->AddImageRounded(TID(G.bg), {c.x - 40 * k, c.y - 36 * k}, {c.x + 40 * k, c.y + 36 * k}, {0, 0}, {1, 1}, C(0xffffff), 10);
            else {
                dl->AddCircleFilled({c.x + 8 * k, c.y - 6 * k}, 24 * k, C(0xfff6c8));
                for (int n = 0; n < 3; n++) dl->AddCircleFilled({c.x - (26 - n * 20) * k, c.y + 18 * k}, (16 + (n == 1) * 6) * k, C(0xffffff, .95f));
            }
            break;
        case 2:
            for (int n = 0; n <= 10; n++) { float an = PI_F * (1 + n / 10.f); dl->AddLine({c.x + std::cos(an) * 30 * k, c.y + 14 * k + std::sin(an) * 30 * k}, {c.x + std::cos(an) * 42 * k, c.y + 14 * k + std::sin(an) * 42 * k}, C(0xffffff, .5f + .05f * n), 4 * k); }
            { float an = PI_F * (1.75f + .06f * std::sin(t * 5)); dl->AddLine({c.x, c.y + 14 * k}, {c.x + std::cos(an) * 34 * k, c.y + 14 * k + std::sin(an) * 34 * k}, C(0xfacc15), 5 * k); }
            dl->AddCircleFilled({c.x, c.y + 14 * k}, 7 * k, C(0xffffff));
            break;
        case 3:
            for (int n = 0; n < 3; n++) {
                ImVec2 q{c.x + (n - 1) * 26 * k, c.y + (n == 1 ? -14 : 14) * k};
                float r = (14 + 6 * std::sin(t * 3 + n * 2)) * k;
                dl->AddQuadFilled({q.x, q.y - r}, {q.x + r * .25f, q.y}, {q.x, q.y + r}, {q.x - r * .25f, q.y}, C(0xffffff));
                dl->AddQuadFilled({q.x - r, q.y}, {q.x, q.y - r * .25f}, {q.x + r, q.y}, {q.x, q.y + r * .25f}, C(0xffffff));
            }
            break;
        default: icon(dl, 0, c, 46 * k, C(0xffffff, .95f), C(0));
    }
}
static void drawHome(ImVec2 o, ImVec2 area, float dt) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGuiIO& io = ImGui::GetIO();
    drawScene(dl, o, area, dt);
    float t = (float)ImGui::GetTime();
    float k = std::clamp(std::min(area.x / 1650.f, area.y / 900.f), .6f, 1.35f);

    // персонаж на подиуме
    float ah = area.y * .66f, aw = ah * RTW / RTH;
    ImVec2 atl{o.x + area.x / 2 - aw / 2, o.y + area.y * .09f}, abr{atl.x + aw, atl.y + ah};
    ImVec2 ped{o.x + area.x / 2, atl.y + ah * .925f};
    float pulse = .5f + .5f * std::sin(t * 2);
    dl->AddEllipseFilled({ped.x, ped.y + 22 * k}, {aw * .5f, 36 * k}, C(0x1a1230), 0, 64);
    dl->AddRectFilled({ped.x - aw * .5f, ped.y}, {ped.x + aw * .5f, ped.y + 22 * k}, C(0x1a1230));
    dl->AddEllipseFilled(ped, {aw * .5f, 36 * k}, C(0x4a3a72), 0, 64);
    if (cfg.ring) {
        dl->AddEllipse(ped, {aw * .44f, 30 * k}, C(ACa(), .45f + .5f * pulse), 0, 64, 3);
        dl->AddEllipse(ped, {aw * .32f, 21 * k}, C(ACa(), .25f + .4f * pulse), 0, 64, 2);
    }
    if (G.center.srv) {
        float q = std::min(aw / G.center.w, ah / G.center.h);
        ImVec2 h{G.center.w * q / 2, G.center.h * q / 2}, c{(atl.x + abr.x) / 2, (atl.y + abr.y) / 2};
        dl->AddImage(TID(G.center), {c.x - h.x, c.y - h.y}, {c.x + h.x, c.y + h.y}, {0, 0}, {1, 1}, C(0xffffff));
    } else if (G.gm.ready) {
        dl->AddImage(TID(rtSrv), atl, abr, {0, 0}, {1, 1}, C(0xffffff));
        if (!G.edit) {
            ImGui::SetCursorScreenPos(atl);
            ImGui::InvisibleButton("avatar3d", {aw, ah * .9f});
            if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            if (ImGui::IsItemActive()) { G.yaw += io.MouseDelta.x * .012f; G.pitch = std::clamp(G.pitch + io.MouseDelta.y * .006f, -.5f, .5f); G.lastDrag = ImGui::GetTime(); }
            else if (cfg.autoRotate && ImGui::GetTime() - G.lastDrag > 2.5) G.yaw += dt * .5f;
            if (ImGui::IsItemHovered() && io.MouseWheel != 0) G.zoom = std::clamp(G.zoom - io.MouseWheel * .06f, .6f, 1.6f);
        }
    }
    // подпись под подиумом
    {
        std::string cap = model3dState == 1 ? "Загружаю твой скин..." : "Тяни мышью, чтобы покрутить";
        if (model3dState != 1 && !G.gm.real && !G.center.srv) cap = !G.skinMsg.empty() ? G.skinMsg : "Упрощённая фигурка. Нажми сюда, чтобы включить точный скин";
        ImVec2 sz = textSize(fSmall, 15, cap.c_str()), p{ped.x - sz.x / 2 - 14, ped.y + 46 * k};
        Hit h{false, 0};
        if (!G.gm.real && !G.edit) h = hit("skinhint", p, {sz.x + 28, 26});
        dl->AddRectFilled(p, {p.x + sz.x + 28, p.y + 26}, C(0x000000, .45f + .2f * h.hv), 13);
        textAt(dl, fSmall, 15, {p.x + 14, p.y + 4}, C(TXT), cap.c_str());
        if (h.clicked) goPage(4);
    }

    // шапка
    dl->AddRectFilledMultiColor(o, {o.x + area.x, o.y + 110}, C(0x000000, .55f), C(0x000000, .55f), C(0x000000, 0), C(0x000000, 0));
    dl->AddRectFilled({o.x + 24, o.y + 40}, {o.x + 66, o.y + 82}, C(ACb()), 10);
    dl->AddRectFilled({o.x + 39, o.y + 55}, {o.x + 51, o.y + 67}, C(0xffffff), 2);
    textAt(dl, fBig, 34, {o.x + 78, o.y + 40}, C(0xffffff), "RBX LAUNCHER");
    {
        float x = o.x + area.x - 24;
        const char* ids[2] = {"gear", "folder"};
        for (int i = 0; i < 2; i++) {
            x -= 58;
            Btn3D b = btn3d(dl, ids[i], {x, o.y + 36}, {52, 52}, PANEL2);
            icon(dl, i == 0 ? 6 : 5, {x + 26, o.y + 62 + b.off}, 24, C(TXT), C(PANEL2));
            if (b.clicked) { if (i == 0) goPage(4); else if (!G.player.empty()) shellOpen(S(G.player)); else say("Roblox не найден"); }
            x -= 6;
        }
        x -= 270;
        dl->AddRectFilled({x, o.y + 36}, {x + 262, o.y + 88}, C(PANEL, .92f), 12);
        if (G.avatar.srv) dl->AddImageRounded(TID(G.avatar), {x + 6, o.y + 40}, {x + 50, o.y + 84}, {.22f, .02f}, {.78f, .42f}, C(0xffffff), 10);
        else dl->AddRectFilled({x + 6, o.y + 40}, {x + 50, o.y + 84}, C(MIX(PANEL2, ACa(), .5f)), 10);
        textAt(dl, fBold, 20, {x + 60, o.y + 40}, C(TXT), cfg.nick[0] ? cfg.nick : "Гость");
        textAt(dl, fSmall, 14, {x + 60, o.y + 66}, C(G.player.empty() ? 0xf87171 : 0x4ade80), G.player.empty() ? "Roblox не найден" : "Roblox найден");
        x -= 150;
        Btn3D e = btn3d(dl, "editbtn", {x, o.y + 40}, {138, 42}, G.edit ? 0x16a34a : PANEL2);
        textCenter(dl, fBold, 17, {x + 69, o.y + 61 + e.off}, C(0xffffff), G.edit ? "Готово" : "Раскладка");
        if (e.clicked) { G.edit = !G.edit; if (!G.edit) { cfgDirty = true; say("Раскладка сохранена"); } }
        if (G.edit) {
            x -= 114;
            Btn3D r = btn3d(dl, "resetbtn", {x, o.y + 40}, {102, 42}, PANEL2);
            textCenter(dl, fBold, 17, {x + 51, o.y + 61 + r.off}, C(0xffffff), "Сброс");
            if (r.clicked) { cfg.layout = defLayout(); cfgDirty = true; }
        }
    }

    // крупные карточки слева
    for (int i = 0; i < 5; i++) {
        const CardDef& d = CARDS[i];
        ImVec2 sz{260 * k, 122 * k}, tl = itemTL(d.key, o, area, sz);
        Btn3D b = btn3d(dl, d.key, tl, sz, d.col, !G.edit);
        ImVec2 a{tl.x, tl.y + b.off}, br{tl.x + sz.x, tl.y + sz.y + b.off};
        dl->PushClipRect(a, br, true);
        for (int n = 0; n < 6; n++) dl->AddTriangleFilled({br.x - 52 * k, a.y + 48 * k},
                {br.x - 52 * k + std::cos(n * 1.047f + t * .2f) * 260, a.y + 48 * k + std::sin(n * 1.047f + t * .2f) * 260},
                {br.x - 52 * k + std::cos(n * 1.047f + .4f + t * .2f) * 260, a.y + 48 * k + std::sin(n * 1.047f + .4f + t * .2f) * 260}, C(0xffffff, .07f));
        cardArt(dl, i, a, br, k);
        dl->AddRectFilled({a.x, br.y - 46 * k}, br, C(0x000000, .42f), 10, ImDrawFlags_RoundCornersBottom);
        textAt(dl, fBold, 22 * k, {a.x + 14, br.y - 45 * k}, C(0xffffff), d.title);
        textAt(dl, fSmall, 14 * k, {a.x + 14, br.y - 21 * k}, C(0xffffff, .75f), d.sub);
        dl->PopClipRect();
        if (b.clicked) {
            if (d.page >= 0) goPage(d.page);
            else shellOpen(d.page == -1 ? "https://www.roblox.com/my/avatar" : "https://www.roblox.com/catalog");
        }
        if (G.edit) dragHandle(d.key, tl, sz, o, area);
    }

    // нижняя панель: выбор и запуск
    {
        ImVec2 sz{760 * k, 108 * k}, tl = itemTL("bar", o, area, sz);
        dl->AddRectFilled({tl.x - 12, tl.y - 12}, {tl.x + sz.x + 12, tl.y + sz.y + 18}, C(0x0b0d17, .85f), 16);
        ImVec2 ts{480 * k, sz.y};
        Btn3D c = btn3d(dl, "targetcard", tl, ts, TCOL[cfg.target], !G.edit);
        float y = tl.y + c.off;
        dl->AddRectFilled({tl.x + 10, y + 10}, {tl.x + 98 * k, y + ts.y - 10}, C(0x000000, .25f), 10);
        const Tex& ic = G.icons[cfg.target];
        if (ic.srv) dl->AddImage(TID(ic), {tl.x + 18, y + 18}, {tl.x + 90 * k, y + ts.y - 18}, {0, 0}, {1, 1}, C(0xffffff));
        textAt(dl, fSmall, 14 * k, {tl.x + 114 * k, y + 14 * k}, C(0xffffff, .75f), "СЕГОДНЯ ИГРАЕМ");
        textAt(dl, fBig, 32 * k, {tl.x + 114 * k, y + 32 * k}, C(0xffffff), TNAME[cfg.target]);
        textAt(dl, fBold, 16 * k, {tl.x + 114 * k, y + 76 * k}, C(0xffffff, .9f), "Сменить  >");
        ImVec2 pp{tl.x + ts.x + 12, tl.y}, ps{sz.x - ts.x - 12, sz.y};
        Btn3D p = btn3d(dl, "playbtn", pp, ps, 0xdc2f3c, !G.edit);
        icon(dl, 7, {pp.x + 48 * k, pp.y + ps.y / 2 + p.off}, 30 * k, C(0xffffff), 0);
        textCenter(dl, fBig, 36 * k, {pp.x + ps.x / 2 + 22 * k, pp.y + ps.y / 2 + p.off}, C(0xffffff), "Играть");
        if (c.clicked) goPage(5);
        if (p.clicked) doLaunch();
        if (G.edit) dragHandle("bar", tl, sz, o, area);
    }

    // друзья справа
    {
        ImVec2 sz{280 * k, 500 * k}, tl = itemTL("friends", o, area, sz);
        dl->AddRectFilled(tl, {tl.x + sz.x, tl.y + sz.y}, C(PANEL, .93f), 14);
        dl->AddRectFilled(tl, {tl.x + sz.x, tl.y + 48}, C(ACb()), 14, ImDrawFlags_RoundCornersTop);
        std::string title = "Друзья мои  " + std::to_string(G.friends.size());
        textAt(dl, fBold, 19, {tl.x + 16, tl.y + 11}, C(0xffffff), title.c_str());
        ImVec2 ca{tl.x + 8, tl.y + 56}, cb{tl.x + sz.x - 8, tl.y + sz.y - 54};
        if (ImGui::IsMouseHoveringRect(ca, cb) && !G.edit) G.frScroll -= io.MouseWheel * 48;
        G.frScroll = std::clamp(G.frScroll, 0.f, std::max(0.f, G.friends.size() * 50.f - (cb.y - ca.y)));
        dl->PushClipRect(ca, cb, true);
        if (G.friends.empty()) {
            textAt(dl, fSmall, 15, {ca.x + 8, ca.y + 10}, C(MUTED), "Пока пусто: список скрыт");
            textAt(dl, fSmall, 15, {ca.x + 8, ca.y + 32}, C(MUTED), "или ещё загружается.");
        }
        float y = ca.y - G.frScroll;
        for (auto& f : G.friends) {
            dl->AddRectFilled({ca.x, y}, {cb.x, y + 44}, C(PANEL2), 10);
            if (f.tex.srv) dl->AddImageRounded(TID(f.tex), {ca.x + 6, y + 5}, {ca.x + 40, y + 39}, {0, 0}, {1, 1}, C(0xffffff), 17);
            else dl->AddCircleFilled({ca.x + 23, y + 22}, 17, C(MIX(PANEL2, ACa(), .5f)));
            textAt(dl, fReg, 18, {ca.x + 50, y + 11}, C(TXT), f.name.c_str());
            y += 50;
        }
        dl->PopClipRect();
        Btn3D r = btn3d(dl, "frrefresh", {tl.x + 12, tl.y + sz.y - 46}, {sz.x - 24, 32}, PANEL2, !G.edit);
        textCenter(dl, fBold, 16, {tl.x + sz.x / 2, tl.y + sz.y - 30 + r.off}, C(TXT), "Обновить");
        if (r.clicked) startLogin();
        if (G.edit) dragHandle("friends", tl, sz, o, area);
    }
    if (G.edit) textCenter(dl, fBold, 20, {o.x + area.x / 2, o.y + 100}, C(0xfacc15), "Перетаскивай блоки мышью, потом нажми «Готово»");
}

// ===================== библиотека (выбор игры) =====================
static void drawLibrary(ImVec2 o, ImVec2 area, float dt) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    drawScene(dl, o, area, dt);
    dl->AddRectFilled(o, {o.x + area.x, o.y + area.y}, C(0x000000, .35f));
    Hit b = hit("libback", {o.x + 24, o.y + 20}, {130, 44});
    dl->AddRectFilled({o.x + 24, o.y + 20}, {o.x + 154, o.y + 64}, C(MIX(ACb(), ACa(), b.hv)), 14);
    textCenter(dl, fBold, 17, {o.x + 89, o.y + 42}, C(0xffffff), "<  Лобби");
    if (b.clicked) goPage(0);
    textAt(dl, fBig, 40, {o.x + 40, o.y + 90}, C(TXT), "Библиотека");
    textAt(dl, fReg, 17, {o.x + 42, o.y + 140}, C(MUTED), "Выбери, что запускать. Лаунчер использует установленные Roblox и Studio.");
    for (int i = 0; i < 2; i++) {
        ImVec2 sz{360, 230}, tl{o.x + 40 + i * (sz.x + 28), o.y + 190};
        Hit h = hit(i ? "libstudio" : "libroblox", tl, sz);
        tl.y -= 4 * h.hv;
        bool ok = !(i == 0 ? G.player : G.studio).empty();
        unsigned col = TCOL[i];
        dl->AddRectFilled({tl.x, tl.y + 6}, {tl.x + sz.x, tl.y + sz.y + 6}, C(0x000000, .4f), 20);
        dl->AddRectFilled(tl, {tl.x + sz.x, tl.y + sz.y}, C(MIX(col, 0xffffff, .12f * h.hv)), 20);
        dl->AddRectFilled({tl.x, tl.y + sz.y * .5f}, {tl.x + sz.x, tl.y + sz.y}, C(0x000000, .22f), 20, ImDrawFlags_RoundCornersBottom);
        const Tex& ic = G.icons[i];
        if (ic.srv) dl->AddImage(TID(ic), {tl.x + 24, tl.y + 24}, {tl.x + 120, tl.y + 120}, {0, 0}, {1, 1}, C(0xffffff));
        else dl->AddRectFilled({tl.x + 24, tl.y + 24}, {tl.x + 120, tl.y + 120}, C(0xffffff, .15f), 18);
        textAt(dl, fBig, 32, {tl.x + 24, tl.y + 134}, C(0xffffff), TNAME[i]);
        fs::path v = i == 0 ? G.player : G.studio;
        std::string vs = v.empty() ? "не найдено" : S(v.filename());
        textAt(dl, fReg, 16, {tl.x + 24, tl.y + 178}, C(0xffffff, .85f), vs.c_str());
        textAt(dl, fSmall, 14, {tl.x + 24, tl.y + 200}, C(0xffffff, .7f), ok ? "готово к запуску" : "установи с roblox.com или укажи путь в настройках");
        if (cfg.target == i) {
            dl->AddRectFilled({tl.x + sz.x - 118, tl.y + 16}, {tl.x + sz.x - 16, tl.y + 44}, C(0xffffff, .95f), 14);
            textCenter(dl, fBold, 14, {tl.x + sz.x - 67, tl.y + 30}, C(col), "ВЫБРАНО");
        }
        if (h.clicked) { cfg.target = i; cfgDirty = true; goPage(0); }
    }
    ImVec2 q{o.x + 40, o.y + 450};
    Hit d = hit("libdl", q, {260, 40});
    dl->AddRectFilled(q, {q.x + 260, q.y + 40}, C(MIX(PANEL2, ACa(), .4f * d.hv)), 12);
    textCenter(dl, fBold, 15, {q.x + 130, q.y + 20}, C(TXT), "Скачать Roblox (roblox.com)");
    if (d.clicked) shellOpen("https://www.roblox.com/download");
}

// ===================== вход (первый запуск) =====================
static void drawOnboarding(ImVec2 ds, float dt) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ga = 1;
    drawScene(dl, {0, 0}, ds, dt);
    dl->AddRectFilled({0, 0}, ds, C(0x000000, .3f));
    ImVec2 sz{560, 380}, tl{(ds.x - sz.x) / 2, (ds.y - sz.y) / 2};
    float glow = .5f + .5f * std::sin((float)ImGui::GetTime() * 2);
    dl->AddRectFilled({tl.x - 4, tl.y - 4}, {tl.x + sz.x + 4, tl.y + sz.y + 4}, C(ACa(), .08f + .08f * glow), 28);
    dl->AddRectFilled(tl, {tl.x + sz.x, tl.y + sz.y}, C(PANEL, .96f), 24);
    textCenter(dl, fBig, 34, {tl.x + sz.x / 2, tl.y + 52}, C(TXT), "RBX LAUNCHER");
    textCenter(dl, fReg, 17, {tl.x + sz.x / 2, tl.y + 96}, C(MUTED), "Введи свой ник в Roblox: загрузим твоего 3D-персонажа и друзей");
    ImGui::SetCursorScreenPos({tl.x + 50, tl.y + 140});
    ImGui::SetNextItemWidth(sz.x - 100);
    bool enter = ImGui::InputTextWithHint("##nick", "Ник в Roblox", G.nickBuf, sizeof(G.nickBuf), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SetCursorScreenPos({tl.x + 50, tl.y + 200});
    bool go = AccBtn("Войти", {sz.x - 100, 52}) || enter;
    if (go && G.nickBuf[0] && G.loginState != 1) { setStr(cfg.nick, 64, G.nickBuf); cfgDirty = true; startLogin(); }
    if (G.loginState == 1) textCenter(dl, fReg, 16, {tl.x + sz.x / 2, tl.y + 280}, C(ACa()), "Ищу игрока и загружаю скин...");
    if (G.loginState == 2) textCenter(dl, fReg, 16, {tl.x + sz.x / 2, tl.y + 280}, C(0xf87171), G.loginErr.c_str());
    Hit sk = hit("skip", {tl.x + sz.x / 2 - 90, tl.y + 320}, {180, 34});
    textCenter(dl, fReg, 15, {tl.x + sz.x / 2, tl.y + 337}, C(MIX(MUTED, TXT, sk.hv)), "Пропустить, войти позже");
    if (sk.clicked) { cfg.onboarded = true; cfgDirty = true; }
}

// ===================== стиль и общие виджеты =====================
static void applyStyle() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 0; s.ChildRounding = 14; s.FrameRounding = 10; s.GrabRounding = 10; s.PopupRounding = 14;
    s.ScrollbarRounding = 10; s.FramePadding = {12, 8}; s.ItemSpacing = {10, 10}; s.WindowPadding = {16, 14};
    s.FrameBorderSize = 0; s.WindowBorderSize = 0; s.PopupBorderSize = 0;
    auto* c = s.Colors;
    unsigned a = ACa(), b = ACb();
    c[ImGuiCol_Text] = CV(TXT); c[ImGuiCol_TextDisabled] = CV(MUTED);
    c[ImGuiCol_WindowBg] = CV(BG); c[ImGuiCol_ChildBg] = CV(PANEL); c[ImGuiCol_PopupBg] = CV(PANEL);
    c[ImGuiCol_FrameBg] = CV(PANEL2); c[ImGuiCol_FrameBgHovered] = CV(MIX(PANEL2, a, .25f)); c[ImGuiCol_FrameBgActive] = CV(MIX(PANEL2, a, .4f));
    c[ImGuiCol_Button] = CV(PANEL2); c[ImGuiCol_ButtonHovered] = CV(MIX(PANEL2, a, .4f)); c[ImGuiCol_ButtonActive] = CV(b);
    c[ImGuiCol_Header] = CV(b, .6f); c[ImGuiCol_HeaderHovered] = CV(a, .5f); c[ImGuiCol_HeaderActive] = CV(b);
    c[ImGuiCol_CheckMark] = CV(a); c[ImGuiCol_SliderGrab] = CV(a); c[ImGuiCol_SliderGrabActive] = CV(b);
    c[ImGuiCol_ScrollbarBg] = CV(PANEL); c[ImGuiCol_ScrollbarGrab] = CV(PANEL2);
    c[ImGuiCol_ModalWindowDimBg] = CV(0x000000, .6f);
}
static bool AccBtn(const char* l, ImVec2 sz) {
    ImGui::PushStyleColor(ImGuiCol_Button, CV(ACb())); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, CV(ACa()));
    bool r = ImGui::Button(l, sz);
    ImGui::PopStyleColor(2);
    return r;
}
static void pathRow(const char* label, char* buf, size_t n, bool folder) {
    ImGui::PushID(label);
    ImGui::SetNextItemWidth(520);
    if (ImGui::InputTextWithHint("##p", label, buf, n)) cfgDirty = true;
    ImGui::SameLine();
    if (AccBtn("Выбрать...", {0, 0})) { std::string p = pickPath(folder); if (!p.empty()) { setStr(buf, n, p); cfgDirty = true; } }
    ImGui::PopID();
}
static void childBegin(const char* id, ImVec2 o, ImVec2 area) {
    ImGui::SetCursorScreenPos({o.x + 20, o.y + 16});
    ImGui::BeginChild(id, {area.x - 40, area.y - 32}, false);
}

// ===================== страницы =====================
static Tex skyPrev(const std::string& n) {
    auto it = G.prev.find(n);
    if (it != G.prev.end()) return it->second;
    Img im; Tex t;
    if (loadImgFile(SKIES / P(n) / "ft.png", im, 360)) { t = makeTex(im); G.prev[n] = t; }  // нет файла — попробуем позже
    return t;
}
static bool skyTile(const std::string& title, const Tex& tx, bool active, unsigned fallback) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos(), s{248, 176};
    bool c = ImGui::InvisibleButton(title.c_str(), s);
    bool hv = ImGui::IsItemHovered();
    float o = hv ? -4.f : 0.f;
    ImVec2 a{p.x, p.y + o}, b{p.x + s.x, p.y + s.y + o};
    if (tx.srv) dl->AddImageRounded(TID(tx), a, b, {0, .15f}, {1, .85f}, C(0xffffff), 14);
    else dl->AddRectFilledMultiColor(a, b, C(fallback), C(fallback), C(MIX(fallback, 0x000000, .6f)), C(MIX(fallback, 0x000000, .6f)));
    dl->AddRectFilled({a.x, b.y - 40}, b, C(0x000000, .6f), 14, ImDrawFlags_RoundCornersBottom);
    dl->PushClipRect(a, b, true);
    textAt(dl, fBold, 18, {a.x + 12, b.y - 31}, C(0xffffff), title.c_str());
    dl->PopClipRect();
    if (active) {
        dl->AddRect(a, b, C(0x4ade80), 14, 0, 4);
        dl->AddRectFilled({a.x + 10, a.y + 10}, {a.x + 90, a.y + 36}, C(0x16a34a), 13);
        textCenter(dl, fBold, 15, {a.x + 50, a.y + 23}, C(0xffffff), "Стоит");
    } else if (hv) dl->AddRect(a, b, C(ACa()), 14, 0, 3);
    return c;
}
static void pageSky(ImVec2 o, ImVec2 area) {
    childBegin("sky", o, area);
    ImGui::TextColored(CV(MUTED), "Нажми на небо, и оно сразу встанет в игру. Видно в играх без своего неба, после смены перезайди в игру.");
    if (AccBtn("+ Одна картинка", {200, 42})) {
        std::string f = pickPath(false);
        if (!f.empty()) { for (auto& p : G.pending) p = P(f); G.askName = true; G.nameBuf[0] = 0; }
    }
    ImGui::SameLine();
    if (AccBtn("+ Папка из 6 граней", {240, 42})) {
        std::string d = pickPath(true);
        if (!d.empty()) {
            FaceSet f;
            if (detectFaces(P(d), f)) { G.pending = f; G.askName = true; G.nameBuf[0] = 0; }
            else say("Нужно 6 картинок: bk/dn/ft/lf/rt/up в названии");
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Вернуть оригинал", {200, 42})) skyRestore();
    ImGui::SameLine();
    if (ImGui::Button("Удалить выбранное", {210, 42}) && G.selKind == 0) {
        std::error_code ec; fs::remove_all(SKIES / P(G.selKey), ec);
        auto it = G.prev.find(G.selKey); if (it != G.prev.end()) { freeTex(it->second); G.prev.erase(it); }
        G.selKind = -1;
    }
    ImGui::Spacing();
    int cols = std::max(1, (int)(ImGui::GetContentRegionAvail().x / 264)), i = 0;
    auto next = [&] { if (++i % cols) ImGui::SameLine(0, 16); };
    for (auto& n : mySkies()) {
        ImGui::PushID(i);
        if (skyTile(n, skyPrev(n), cfg.skyKind == "mine" && cfg.skyKey == n, 0x312e81)) { G.selKind = 0; G.selKey = n; skyUse("mine", n); }
        ImGui::PopID(); next();
    }
    for (auto& [key, v] : G.sets) {
        std::string l = "Studio: " + key.substr(key.find('|') + 1);
        ImGui::PushID(key.c_str());
        if (skyTile(l, Tex(), cfg.skyKind == "studio" && cfg.skyKey == key, 0x1d4ed8)) { G.selKind = 1; G.selKey = key; skyUse("studio", key); }
        ImGui::PopID(); next();
    }
    ImGui::EndChild();
}
static void pageOpt(ImVec2 o, ImVec2 area) {
    childBegin("opt", o, area);
    Flags& f = cfg.fl;
    ImGui::PushFont(fBig); ImGui::Text("Оптимизация игры"); ImGui::PopFont();
    ImGui::TextDisabled("Настройки самого Roblox (FPS, текстуры, тени), а не лаунчера.");
    for (int i = 0; i < 3; i++) {
        if (i) ImGui::SameLine();
        if (ImGui::Button(PRESETS[i].name, {160, 40})) {
            f.fps = PRESETS[i].fps; f.tex = PRESETS[i].tex; f.msaa = PRESETS[i].msaa; f.grass = PRESETS[i].grass;
            f.shadows = PRESETS[i].shadows; f.postfx = PRESETS[i].postfx; f.d3d11 = true; f.enabled = true; cfgDirty = true;
        }
    }
    bool ch = false;
    ch |= ImGui::Checkbox("Включить оптимизацию (писать флаги при запуске)", &f.enabled);
    ch |= ImGui::Checkbox("Применять и к Roblox Studio", &f.toStudio);
    ch |= ImGui::Checkbox("Убрать траву", &f.grass);
    ch |= ImGui::Checkbox("Упрощённые тени (Voxel)", &f.shadows);
    ch |= ImGui::Checkbox("Отключить пост-эффекты", &f.postfx);
    ch |= ImGui::Checkbox("Предпочитать DirectX 11", &f.d3d11);
    ImGui::SetNextItemWidth(420);
    ch |= ImGui::SliderInt("Лимит FPS", &f.fps, 30, 999);
    ImGui::SetNextItemWidth(420);
    ch |= ImGui::SliderInt("Качество текстур (0 мин, 3 макс)", &f.tex, 0, 3);
    ImGui::SetNextItemWidth(120);
    ch |= ImGui::Combo("Сглаживание MSAA", &f.msaa, "0\0" "1\0" "2\0" "4\0");
    ImGui::TextDisabled("Свои флаги (JSON), для опытных:");
    ch |= ImGui::InputTextMultiline("##extra", f.extra, sizeof(f.extra), {620, 90});
    if (ch) cfgDirty = true;
    if (AccBtn("Сохранить и применить", {240, 44})) optWrite();
    ImGui::SameLine();
    if (ImGui::Button("Удалить все флаги", {190, 44})) { removeFlags({G.player, G.studio}); say("Флаги удалены"); }
    ImGui::PushStyleColor(ImGuiCol_Text, CV(MUTED));
    ImGui::TextWrapped("Roblox сам решает, какие флаги принимать: неизвестные или запрещённые он игнорирует. Используй на свой риск.");
    ImGui::PopStyleColor();
    ImGui::EndChild();
}
static void pageMods(ImVec2 o, ImVec2 area) {
    childBegin("mods", o, area);
    ImGui::PushFont(fBig); ImGui::Text("Визуалы в игре"); ImGui::PopFont();
    ImGui::PushStyleColor(ImGuiCol_Text, CV(MUTED));
    ImGui::TextWrapped("Подмена файлов самого клиента Roblox: курсор, звук смерти и любые файлы из папки content. Всё кладётся в папку Mods лаунчера "
                       "и копируется в установленный Roblox при запуске (оригиналы сохраняются, можно откатить). Небо настраивается на вкладке «Небо».");
    ImGui::PopStyleColor();
    ImGui::TextColored(CV(ACa()), "Быстрые подмены");
    if (AccBtn("Свой курсор (картинка)...", {260, 42})) { std::string p = pickPath(false, 1); if (!p.empty()) say(setCursorMod(p)); }
    ImGui::SameLine();
    if (AccBtn("Свой звук смерти (.ogg)...", {260, 42})) { std::string p = pickPath(false, 2); if (!p.empty()) say(setSoundMod(p)); }
    ImGui::TextColored(CV(ACa()), "Любые файлы");
    ImGui::TextWrapped("Положи файлы в папку Mods с той же структурой, как в папке версии Roblox (например Mods\\content\\textures\\...). Они заменят оригиналы.");
    if (ImGui::Button("Открыть папку Mods", {220, 42})) { std::error_code ec; fs::create_directories(MODS, ec); shellOpen(S(MODS)); }
    ImGui::SameLine();
    if (AccBtn("Применить моды сейчас", {240, 42})) { std::string m = applyMods(G.player); say(m.empty() ? "В папке Mods пусто или Roblox не найден" : m); }
    ImGui::SameLine();
    if (ImGui::Button("Откатить моды", {190, 42})) say(restoreMods(G.player));
    ImGui::TextDisabled("Файлы в Mods:");
    std::error_code ec;
    int n = 0;
    if (fs::exists(MODS, ec))
        for (auto it = fs::recursive_directory_iterator(MODS, ec); !ec && it != fs::recursive_directory_iterator() && n < 40; it.increment(ec))
            if (it->is_regular_file(ec)) { ImGui::BulletText("%s", S(fs::relative(it->path(), MODS, ec)).c_str()); n++; }
    if (!n) ImGui::TextDisabled("пока пусто");
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, CV(MUTED));
    ImGui::TextWrapped("Следы за персонажем, круги при прыжке и анимации убийств лаунчер сделать не может: такие эффекты рисуются кодом внутри игры, "
                       "а вмешательство в код клиента Roblox запрещено правилами и ведёт к бану.");
    ImGui::PopStyleColor();
    ImGui::EndChild();
}
static void pageSettings(ImVec2 o, ImVec2 area) {
    childBegin("set", o, area);
    bool ch = false;
    ImGui::PushFont(fBig); ImGui::Text("Настройки"); ImGui::PopFont();
    ImGui::TextColored(CV(ACa()), "Профиль");
    ImGui::Text("Игрок: %s", cfg.nick[0] ? cfg.nick : "не указан");
    ImGui::SameLine();
    if (AccBtn("Сменить игрока", {0, 0})) { setStr(G.nickBuf, 64, cfg.nick); G.loginState = 0; cfg.onboarded = false; cfgDirty = true; }
    ImGui::SameLine();
    if (ImGui::Button("Обновить скин и друзей")) startLogin();
    ImGui::TextColored(CV(ACa()), "Точный 3D-скин");
    ImGui::PushStyleColor(ImGuiCol_Text, CV(MUTED));
    ImGui::TextWrapped("С марта 2026 Roblox отдаёт 3D-модель только по API-ключу. Нажми «Получить ключ», создай API Key, в Access Permissions добавь "
                       "thumbnails с правом read, скопируй ключ и вставь сюда. Ключ хранится только на этом компьютере, никому его не показывай.");
    ImGui::PopStyleColor();
    if (!G.skinMsg.empty()) ImGui::TextColored(CV(0xf87171), "%s", G.skinMsg.c_str());
    ImGui::SetNextItemWidth(520);
    ch |= ImGui::InputTextWithHint("##key", "API-ключ Roblox (необязательно)", cfg.apiKey, sizeof(cfg.apiKey), ImGuiInputTextFlags_Password);
    ImGui::SameLine();
    if (ImGui::Button("Получить ключ")) shellOpen("https://create.roblox.com/dashboard/credentials");
    ImGui::SameLine();
    if (AccBtn("Загрузить мой скин", {0, 0})) startLogin();
    pathRow("Своя картинка по центру вместо 3D (необязательно)", cfg.centerImg, sizeof(cfg.centerImg), false);
    ImGui::SetNextItemWidth(520);
    ch |= ImGui::InputTextWithHint("##game", "ID игры (place id). Пусто: запустится клиент Roblox", cfg.game, sizeof(cfg.game));
    ImGui::TextColored(CV(ACa()), "Внешний вид лаунчера");
    ImGui::SetNextItemWidth(200);
    if (ImGui::Combo("Цвет акцента", &cfg.accent, "Фиолетовый\0Голубой\0Розовый\0Зелёный\0Оранжевый\0")) { applyStyle(); ch = true; }
    ImGui::SetNextItemWidth(200);
    ch |= ImGui::Combo("Частицы", &cfg.vstyle, "Искры\0Снег\0Пузыри\0Нет\0");
    ImGui::SetNextItemWidth(300);
    ch |= ImGui::SliderInt("Количество частиц", &cfg.vcount, 10, 150);
    ch |= ImGui::Checkbox("Кольца под персонажем", &cfg.ring);
    ch |= ImGui::Checkbox("Анимации", &cfg.anim);
    ch |= ImGui::Checkbox("Персонаж медленно вращается сам", &cfg.autoRotate);
    ch |= ImGui::Checkbox("Перевернуть текстуры скина (если выглядит неправильно)", &cfg.flipV);
    if (ImGui::Button("Сбросить раскладку блоков", {260, 38})) { cfg.layout = defLayout(); ch = true; }
    ImGui::TextColored(CV(ACa()), "Оверлей поверх игры");
    bool hk = false;
    hk |= ImGui::Checkbox("Включить оверлей (небо и оптимизация по горячей клавише, лаунчер должен быть запущен)", &cfg.overlay);
    int idx = cfg.hotkey - 1;
    ImGui::SetNextItemWidth(120);
    if (ImGui::Combo("Горячая клавиша", &idx, "F1\0F2\0F3\0F4\0F5\0F6\0F7\0F8\0F9\0F10\0F11\0F12\0")) { cfg.hotkey = idx + 1; hk = true; }
    if (hk) { registerHotkey(); ch = true; }
    ImGui::TextColored(CV(ACa()), "Запуск");
    ch |= ImGui::Checkbox("Автоприменять небо, моды и оптимизацию (в том числе после обновления Roblox)", &cfg.autoApply);
    ch |= ImGui::Checkbox("Сворачивать лаунчер после запуска игры (оверлей работает, пока он открыт)", &cfg.minAfter);
    ImGui::TextColored(CV(ACa()), "Пути (оставь пустыми для автопоиска; нужна папка version-xxxx)");
    pathRow("Папка Roblox Player", cfg.playerPath, sizeof(cfg.playerPath), true);
    pathRow("Папка Roblox Studio", cfg.studioPath, sizeof(cfg.studioPath), true);
    if (ch) cfgDirty = true;
    ImGui::EndChild();
}
static void drawOverlay(ImVec2 ds) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled({0, 0}, {ds.x, 50}, C(PANEL));
    textAt(dl, fBold, 18, {16, 14}, C(ACa()), "RBX · Небо и оптимизация");
    Hit hc = hit("ovclose", {ds.x - 46, 10}, {32, 30});
    dl->AddRectFilled({ds.x - 46, 10}, {ds.x - 14, 40}, C(MIX(PANEL2, ACa(), .4f * hc.hv)), 8);
    textCenter(dl, fBold, 16, {ds.x - 30, 25}, C(TXT), "X");
    if (hc.clicked) toggleOverlay();
    for (int i = 0; i < 2; i++) {
        ImVec2 p{16.f + i * ((ds.x - 40) / 2 + 8), 62}, s{(ds.x - 40) / 2, 36};
        bool on = (G.overlayTab ? 1 : 0) == i;
        Hit h = hit(i ? "ovt1" : "ovt0", p, s);
        dl->AddRectFilled(p, {p.x + s.x, p.y + s.y}, C(on ? ACb() : MIX(PANEL2, ACa(), .3f * h.hv)), 12);
        textCenter(dl, fBold, 15, {p.x + s.x / 2, p.y + s.y / 2}, C(0xffffff), i ? "Оптимизация" : "Небо");
        if (h.clicked) G.overlayTab = i == 1;
    }
    ImGui::SetCursorScreenPos({12, 108});
    ImGui::BeginChild("ovl", {ds.x - 24, ds.y - 108 - 70}, false);
    if (!G.overlayTab) {
        for (auto& n : mySkies()) if (ImGui::Button(("Моё: " + n).c_str(), {ImGui::GetContentRegionAvail().x, 36})) skyUse("mine", n);
        for (auto& [k, v] : G.sets) {
            std::string l = "Studio: " + k; std::replace(l.begin(), l.end(), '|', '/');
            if (ImGui::Button(l.c_str(), {ImGui::GetContentRegionAvail().x, 36})) skyUse("studio", k);
        }
        if (ImGui::Button("Оригинальное небо", {ImGui::GetContentRegionAvail().x, 36})) skyRestore();
    } else {
        for (int i = 0; i < 3; i++) if (ImGui::Button(PRESETS[i].name, {ImGui::GetContentRegionAvail().x, 36})) optQuick(i);
        if (ImGui::Button("Выключить оптимизацию", {ImGui::GetContentRegionAvail().x, 36})) optQuick(-1);
    }
    ImGui::EndChild();
    ImGui::SetCursorScreenPos({16, ds.y - 60});
    ImGui::PushStyleColor(ImGuiCol_Text, CV(MUTED));
    ImGui::PushTextWrapPos(ds.x - 16);
    ImGui::TextWrapped("%s", G.status.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

static void frame(float dt) {
    pollAsync();
    reloadCenter();
    updateBg();
    double now = ImGui::GetTime();
    if (now - G.lastWatch > 4) { G.lastWatch = now; watchVersions(); }
    if (cfgDirty && now - G.lastSave > 1 && !ImGui::IsAnyItemActive()) { G.lastSave = now; saveCfg(); }
    G.fade = std::min(1.f, G.fade + dt * 5);
    ga = G.fade;
    ImGuiIO& io = ImGui::GetIO();
    ImVec2 ds = io.DisplaySize;
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(ds);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::Begin("root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                      ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (!cfg.onboarded) drawOnboarding(ds, dt);
    else if (G.overlayMode) { ga = 1; drawOverlay(ds); }
    else {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ga = G.fade;
        if (G.page == 0) drawHome({0, 0}, ds, dt);
        else if (G.page == 5) drawLibrary({0, 0}, ds, dt);
        else {
            ga = 1;
            drawScene(dl, {0, 0}, ds, dt);
            dl->AddRectFilled({0, 0}, ds, C(0x05060d, .72f));
            const char* names[5] = {"", "Небо", "Оптимизация игры", "Визуалы в игре", "Настройки"};
            Btn3D back = btn3d(dl, "back", {24, 22}, {150, 46}, 0xdc2f3c);
            textCenter(dl, fBold, 20, {99, 45 + back.off}, C(0xffffff), "<  Лобби");
            textCenter(dl, fBig, 36, {ds.x / 2, 45}, C(0xffffff), names[std::clamp(G.page, 0, 4)]);
            if (back.clicked) goPage(0);
            ga = G.fade;
            float w = std::min(1140.f, ds.x - 40);
            ImVec2 o{(ds.x - w) / 2, 80}, area{w, ds.y - 80 - 28};
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::max(.02f, ga));
            switch (G.page) {
                case 1: pageSky(o, area); break;
                case 2: pageOpt(o, area); break;
                case 3: pageMods(o, area); break;
                default: pageSettings(o, area); break;
            }
            ImGui::PopStyleVar();
        }
        ga = 1;
        textAt(dl, fSmall, 14, {12, ds.y - 20}, C(MUTED), G.status.c_str());
    }
    if (G.askName) { ImGui::OpenPopup("Название неба"); G.askName = false; }
    ImGui::SetNextWindowPos({ds.x / 2, ds.y / 2}, ImGuiCond_Always, {.5f, .5f});
    if (ImGui::BeginPopupModal("Название неба", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::SetNextItemWidth(320);
        ImGui::InputText("##nm", G.nameBuf, sizeof(G.nameBuf));
        if (AccBtn("Сохранить", {150, 38}) && G.nameBuf[0]) {
            std::string n = saveSky(G.nameBuf, G.pending);
            G.selKind = 0; G.selKey = n; loadThumbs(n); say("Небо добавлено");
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Отмена", {150, 38})) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::End();
}

// ===================== окно =====================
static LRESULT WINAPI WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (ImGui_ImplWin32_WndProcHandler(h, m, w, l)) return true;
    switch (m) {
        case WM_SIZE:
            if (g_dev && w != SIZE_MINIMIZED) {
                freeRTV();
                g_sc->ResizeBuffers(0, LOWORD(l), HIWORD(l), DXGI_FORMAT_UNKNOWN, 0);
                createRTV();
            }
            return 0;
        case WM_HOTKEY: if (w == 1) toggleOverlay(); return 0;
        case WM_SYSCOMMAND: if ((w & 0xfff0) == SC_KEYMENU) return 0; break;
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int) {
    ImGui_ImplWin32_EnableDpiAwareness();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput gi;
    Gdiplus::GdiplusStartup(&gdipToken, &gi, nullptr);
    BASE = envPath(L"APPDATA") / "RbxLauncher";
    CFGF = BASE / "config.json"; BACKUP = BASE / "backup"; SKIES = BASE / "skies"; AVATARF = BASE / "avatar.png"; MODS = BASE / "Mods";
    std::error_code ec;
    fs::create_directories(SKIES, ec);
    fs::create_directories(MODS, ec);
    loadCfg();
    setStr(G.nickBuf, 64, cfg.nick);

    WNDCLASSEXW wc{sizeof(wc), CS_CLASSDC, WndProc, 0, 0, inst, LoadIconW(nullptr, MAKEINTRESOURCEW(32512)), LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)), nullptr, nullptr, L"RbxLauncherWnd", nullptr};
    RegisterClassExW(&wc);
    g_hwnd = CreateWindowW(wc.lpszClassName, L"RBX Launcher", WS_OVERLAPPEDWINDOW, 80, 40, 1280, 800, nullptr, nullptr, inst, nullptr);
    BOOL dark = TRUE;
    DwmSetWindowAttribute(g_hwnd, 20, &dark, sizeof(dark));
    if (!createDevice(g_hwnd)) { MessageBoxW(nullptr, L"Не удалось запустить DirectX 11", L"RBX Launcher", MB_ICONERROR); return 1; }
    createRTV();
    ShowWindow(g_hwnd, SW_SHOWMAXIMIZED);
    UpdateWindow(g_hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    const ImWchar* rg = io.Fonts->GetGlyphRangesCyrillic();
    auto font = [&](const char* f, float sz) -> ImFont* {
        std::string p = std::string("C:\\Windows\\Fonts\\") + f;
        return fs::exists(p) ? io.Fonts->AddFontFromFileTTF(p.c_str(), sz, nullptr, rg) : nullptr;
    };
    fReg = font("segoeui.ttf", 19); fSmall = font("segoeui.ttf", 15); fBold = font("segoeuib.ttf", 22); fBig = font("seguibl.ttf", 40);
    if (!fBig) fBig = font("segoeuib.ttf", 40);
    if (!fReg) { fReg = io.Fonts->AddFontDefault(); fSmall = fBold = fBig = fReg; }
    if (!fSmall) fSmall = fReg;
    if (!fBold) fBold = fReg;
    if (!fBig) fBig = fBold;
    io.FontDefault = fReg;
    applyStyle();
    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_dev, g_ctx);
    init3D();
    buildGpuModel(blockyModel({0xf5cd30, 0x0d69ac, 0xf5cd30, 0xf5cd30, 0xa4bd47, 0xa4bd47}));
    G.yaw = .35f;
    std::thread(makeSkies).detach();

    { Img im; if (loadImgFile(AVATARF, im)) G.avatar = makeTex(im); }
    registerHotkey();
    if (cfg.onboarded && cfg.nick[0]) startLogin();

    bool done = false;
    while (!done) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;
        if (IsIconic(g_hwnd)) { Sleep(60); continue; }
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        frame(io.DeltaTime);
        ImGui::Render();
        render3D();
        const float clear[4] = {11 / 255.f, 13 / 255.f, 23 / 255.f, 1};
        g_ctx->OMSetRenderTargets(1, &g_rtv, nullptr);
        g_ctx->ClearRenderTargetView(g_rtv, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_sc->Present(1, 0);
    }
    if (cfgDirty) saveCfg();
    UnregisterHotKey(g_hwnd, 1);
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    freeRTV();
    if (g_sc) g_sc->Release();
    if (g_ctx) g_ctx->Release();
    if (g_dev) g_dev->Release();
    DestroyWindow(g_hwnd);
    UnregisterClassW(wc.lpszClassName, inst);
    Gdiplus::GdiplusShutdown(gdipToken);
    return 0;
}
