// CT.ENGINE - updates from the GitHub releases
// Reads the newest release (pre-releases included: /releases/latest skips those and answers 404).
#include "updater.h"

#include "winutil.h"
#include <bcrypt.h>
#include <winhttp.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

void Log(const char* fmt, ...);

int CompareVersions(const std::string& a, const std::string& b) {
    auto parts = [](std::string s) {
        std::vector<long> v;
        if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.erase(0, 1);
        size_t i = 0;
        while (i < s.size()) {
            v.push_back(strtol(s.c_str() + i, nullptr, 10));
            size_t d = s.find('.', i);
            if (d == std::string::npos) break;
            i = d + 1;
        }
        return v;
    };
    auto x = parts(a), y = parts(b);
    for (size_t i = 0; i < x.size() || i < y.size(); i++) {
        long p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
        if (p != q) return p > q ? 1 : -1;
    }
    return 0;
}

// ---- tiny JSON helpers (the GitHub answer is plain and well formed) -------------------------
static size_t SkipWs(const std::string& j, size_t p) {
    while (p < j.size() && (j[p] == ' ' || j[p] == '\n' || j[p] == '\r' || j[p] == '\t')) p++;
    return p;
}

// value of "key" searched from `from`; strings are unescaped, numbers returned as text
static std::string JsonValue(const std::string& j, const std::string& key, size_t from = 0, size_t* at = nullptr) {
    size_t k = j.find("\"" + key + "\"", from);
    if (k == std::string::npos) return "";
    size_t p = SkipWs(j, k + key.size() + 2);
    if (p >= j.size() || j[p] != ':') return "";
    p = SkipWs(j, p + 1);
    if (at) *at = k;
    std::string out;
    if (p < j.size() && j[p] == '"') {
        for (size_t i = p + 1; i < j.size() && j[i] != '"'; i++) {
            char c = j[i];
            if (c == '\\' && i + 1 < j.size()) {
                char e = j[++i];
                if (e == 'n') out += '\n';
                else if (e == 'r') {}
                else if (e == 't') out += ' ';
                else if (e == 'u' && i + 4 < j.size()) {
                    unsigned cp = (unsigned)strtoul(j.substr(i + 1, 4).c_str(), nullptr, 16);
                    i += 4;
                    if (cp < 0x80) out += (char)cp;
                    else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
                    else { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
                } else out += e;
            } else out += c;
        }
        return out;
    }
    while (p < j.size() && j[p] != ',' && j[p] != '}' && j[p] != ']') out += j[p++];
    return out;
}

static bool HttpGet(const std::wstring& url, std::string* body, HANDLE file, long long expect, std::atomic<float>* progress, std::string& err, bool useToken = true) {
    URL_COMPONENTSW uc = {sizeof(uc)};
    wchar_t host[256] = {0}, path[2048] = {0};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) { err = "bad url"; return false; }
    bool ok = false;
    HINTERNET s = WinHttpOpen(L"CT.ENGINE/" CT_VERSION, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) { err = "WinHttpOpen failed"; return false; }
    WinHttpSetTimeouts(s, 8000, 8000, 15000, 30000);
    HINTERNET c = WinHttpConnect(s, host, uc.nPort, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                    : nullptr;
    if (r) {
        std::wstring headers = L"Accept: application/vnd.github+json, application/octet-stream\r\n";
        // only the automated tests set this, to stay under the anonymous API limit (tokens can be long)
        DWORD need = useToken && wcsstr(host, L"api.github.com") ? GetEnvironmentVariableW(L"CT_GITHUB_TOKEN", nullptr, 0) : 0;
        if (need > 1) {
            std::wstring tok(need, L'\0');
            DWORD n = GetEnvironmentVariableW(L"CT_GITHUB_TOKEN", &tok[0], need);
            tok.resize(n);
            if (n > 0 && n < need) headers += L"Authorization: Bearer " + tok + L"\r\n";
        }
        if (WinHttpSendRequest(r, headers.c_str(), (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {  // follows redirects
            DWORD status = 0, len = sizeof(status);
            WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX);
            if (status != 200) {
                char b[64];
                snprintf(b, sizeof(b), "HTTP %lu", status);
                err = b;
            } else {
                long long total = expect, got = 0;
                std::vector<char> buf(64 * 1024);
                ok = true;
                for (;;) {
                    DWORD avail = 0, read = 0;
                    if (!WinHttpQueryDataAvailable(r, &avail)) { ok = false; err = "connection lost"; break; }
                    if (avail == 0) break;
                    if (avail > buf.size()) avail = (DWORD)buf.size();
                    if (!WinHttpReadData(r, buf.data(), avail, &read) || read == 0) { ok = false; err = "read failed"; break; }
                    if (body) {
                        body->append(buf.data(), read);
                        if (body->size() > (4u << 20)) { ok = false; err = "answer too big"; break; }
                    }
                    if (file) {
                        DWORD wr = 0;
                        if (!WriteFile(file, buf.data(), read, &wr, nullptr) || wr != read) { ok = false; err = "cannot write the file"; break; }
                    }
                    got += read;
                    if (progress && total > 0) *progress = (float)((double)got / (double)total);
                }
            }
        } else {
            char b[64];
            snprintf(b, sizeof(b), "no connection (error %lu)", GetLastError());
            err = b;
        }
        WinHttpCloseHandle(r);
    } else if (err.empty()) {
        err = "cannot connect";
    }
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return ok;
}

static std::string Sha256File(const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return "";
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    std::string hex;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 && BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0) {
        std::vector<unsigned char> buf(64 * 1024);
        DWORD rd = 0;
        while (ReadFile(f, buf.data(), (DWORD)buf.size(), &rd, nullptr) && rd > 0) BCryptHashData(h, buf.data(), rd, 0);
        unsigned char out[32];
        if (BCryptFinishHash(h, out, 32, 0) == 0) {
            char b[3];
            for (unsigned char x : out) { snprintf(b, sizeof(b), "%02x", x); hex += b; }
        }
    }
    if (h) BCryptDestroyHash(h);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    CloseHandle(f);
    return hex;
}

// Reads VS_FIXEDFILEINFO straight from the file bytes. GetFileVersionInfo goes through the loader,
// which answers with the running program's own resources when asked about its (renamed) path.
std::string Updater::FileVersion(const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return "";
    std::vector<unsigned char> data;
    LARGE_INTEGER sz = {};
    if (GetFileSizeEx(f, &sz) && sz.QuadPart > 64 && sz.QuadPart < (64ll << 20)) {
        data.resize((size_t)sz.QuadPart);
        DWORD rd = 0;
        if (!ReadFile(f, data.data(), (DWORD)data.size(), &rd, nullptr)) data.clear();
        data.resize(rd);
    }
    CloseHandle(f);
    // the resource sits near the end of the file: search backwards for the signature 0xFEEF04BD
    for (size_t i = data.size() >= 16 ? data.size() - 16 : 0; i-- > 0;) {
        if (data[i] == 0xBD && data[i + 1] == 0x04 && data[i + 2] == 0xEF && data[i + 3] == 0xFE) {
            auto u32 = [&](size_t o) { return (unsigned)data[o] | (unsigned)data[o + 1] << 8 | (unsigned)data[o + 2] << 16 | (unsigned)data[o + 3] << 24; };
            unsigned ms = u32(i + 8), ls = u32(i + 12);  // after dwSignature, dwStrucVersion
            char b[48];
            snprintf(b, sizeof(b), "%u.%u.%u", ms >> 16, ms & 0xFFFF, ls >> 16);
            return b;
        }
    }
    return "";
}

static std::wstring ExePath() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    return std::wstring(buf, n);
}
static std::wstring SiblingPath(const wchar_t* name) { return ExeDir() + L"\\" + name; }

// ---- check ---------------------------------------------------------------------------------------
Updater::~Updater() {
    if (t_.joinable()) t_.join();
}

void Updater::Check() {
    State s = state_;
    if (s == Checking || s == Downloading) return;
    if (t_.joinable()) t_.join();
    state_ = Checking;
    t_ = std::thread(&Updater::RunCheck, this);
}

std::string Updater::Latest() {
    std::lock_guard<std::mutex> l(mu_);
    return latest_;
}

std::string Updater::PageUrl() {
    std::lock_guard<std::mutex> l(mu_);
    return url_.empty() ? std::string(CT_PROJECT_URL) + "/releases/latest" : url_;
}

std::string Updater::Notes() {
    std::lock_guard<std::mutex> l(mu_);
    return notes_;
}

std::string Updater::Error() {
    std::lock_guard<std::mutex> l(mu_);
    return error_;
}

void Updater::RunCheck() {
    std::string body, err;
    // the newest few releases: one whose CT.ENGINE.exe is not attached yet (still building) is skipped
    const wchar_t* api = L"https://api.github.com/repos/" CT_REPO_OWNER L"/" CT_REPO_NAME L"/releases?per_page=6";
    bool ok = HttpGet(api, &body, nullptr, 0, nullptr, err);
    if (!ok && err == "HTTP 401") {  // a token that GitHub refuses: ask like every user does, without one
        Log("update check: token refused, asking without it");
        body.clear(); err.clear();
        ok = HttpGet(api, &body, nullptr, 0, nullptr, err, false);
    }
    // each release object starts with "url" then "assets_url" (assets themselves have no assets_url)
    std::vector<size_t> starts;
    for (size_t q = 0; ok && (q = body.find("\"assets_url\"", q)) != std::string::npos; q += 12) starts.push_back(q);
    std::string tag, assetUrl, digest, release;
    long long size = 0;
    for (size_t r = 0; r < starts.size(); r++) {
        size_t end = r + 1 < starts.size() ? starts[r + 1] : body.size();
        std::string rel = body.substr(starts[r], end - starts[r]);
        std::string t = JsonValue(rel, "tag_name");
        if (t.empty() || JsonValue(rel, "draft") == "true") continue;
        size_t p = 0;
        for (;;) {
            size_t at = 0;
            std::string u = JsonValue(rel, "browser_download_url", p, &at);
            if (u.empty()) break;
            p = at + 10;
            if (u.size() >= 14 && u.compare(u.size() - 14, 14, "/CT.ENGINE.exe") == 0) {
                assetUrl = u;
                size_t start = at > 0 ? rel.rfind("\"browser_download_url\"", at - 1) : std::string::npos;  // previous asset's end
                if (start == std::string::npos) start = rel.find("\"assets\"");
                if (start == std::string::npos) start = 0;
                size_t sat = 0;
                std::string sz = JsonValue(rel, "size", start, &sat);
                if (sat < at) size = atoll(sz.c_str());
                size_t dat = 0;
                std::string dg = JsonValue(rel, "digest", start, &dat);
                if (dat < at && dg.rfind("sha256:", 0) == 0) digest = dg.substr(7);
                break;
            }
        }
        if (assetUrl.empty()) { Log("update check: %s has no CT.ENGINE.exe yet, skipped", t.c_str()); continue; }
        tag = t;
        release = rel;
        break;
    }
    if (tag.empty()) {
        std::lock_guard<std::mutex> l(mu_);
        error_ = err.empty() ? "no release with CT.ENGINE.exe" : err;
        Log("update check failed: %s", error_.c_str());
        state_ = Failed;
        return;
    }
    body = release;  // notes and page of the chosen release
    std::string notes = JsonValue(body, "body");
    std::string plain;  // markdown -> plain lines
    for (size_t i = 0; i < notes.size() && plain.size() < 900; i++) {
        char c = notes[i];
        if (c == '#' || c == '*' || c == '`') continue;
        plain += c;
    }
    {
        std::lock_guard<std::mutex> l(mu_);
        latest_ = tag;
        url_ = JsonValue(body, "html_url");
        notes_ = plain;
        assetUrl_ = assetUrl;
        assetDigest_ = digest;
        assetSize_ = size;
        error_.clear();
    }
    Log("update check: newest %s (ours %s), exe %s, %lld bytes, sha256 %s", tag.c_str(), CT_VERSION, assetUrl.empty() ? "missing" : "found", size,
        digest.empty() ? "-" : digest.c_str());
    state_ = CompareVersions(tag, CT_VERSION) > 0 ? NewVersion : UpToDate;
}

// ---- download + verify ------------------------------------------------------------------------
void Updater::Download() {
    State s = state_;
    if (s == Downloading || s == Checking) return;
    if (t_.joinable()) t_.join();
    progress_ = 0;
    state_ = Downloading;
    t_ = std::thread(&Updater::RunDownload, this);
}

void Updater::RunDownload() {
    std::string url, digest, tag, err;
    long long size;
    {
        std::lock_guard<std::mutex> l(mu_);
        url = assetUrl_;
        digest = assetDigest_;
        size = assetSize_;
        tag = latest_;
    }
    auto fail = [&](const std::string& why) {
        std::lock_guard<std::mutex> l(mu_);
        error_ = why;
        Log("update download failed: %s", why.c_str());
        DeleteFileW(SiblingPath(L"CT.ENGINE.new.exe").c_str());
        state_ = DownloadFailed;
    };
    if (url.empty()) { fail("the release has no CT.ENGINE.exe"); return; }
    std::wstring tmp = SiblingPath(L"CT.ENGINE.new.exe");
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) { fail("cannot write next to CT.ENGINE.exe"); return; }
    bool ok = HttpGet(ToWide(url), nullptr, f, size, &progress_, err);
    CloseHandle(f);
    if (!ok) { fail(err); return; }
    // checks before anything is replaced
    HANDLE r = CreateFileW(tmp.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    LARGE_INTEGER got = {};
    char mz[2] = {0};
    DWORD rd = 0;
    if (r != INVALID_HANDLE_VALUE) {
        GetFileSizeEx(r, &got);
        ReadFile(r, mz, 2, &rd, nullptr);
        CloseHandle(r);
    }
    if (rd != 2 || mz[0] != 'M' || mz[1] != 'Z') { fail("the download is not a Windows program"); return; }
    if (size > 0 && got.QuadPart != size) { fail("the download is incomplete"); return; }
    if (!digest.empty() && Sha256File(tmp) != digest) { fail("the download does not match its checksum"); return; }
    std::string ver = FileVersion(tmp);
    if (ver.empty() || CompareVersions(ver, tag) != 0) { fail("the downloaded file is version " + ver + ", expected " + tag); return; }
    Log("update %s downloaded and verified (%lld bytes%s)", tag.c_str(), (long long)got.QuadPart, digest.empty() ? "" : ", sha256 ok");
    progress_ = 1;
    state_ = Ready;
}

// ---- swap, restart, roll back --------------------------------------------------------------------
static bool StartExe(const std::wstring& exe, const wchar_t* args) {
    std::wstring cmd = L"\"" + exe + L"\" " + args;
    STARTUPINFOW si = {sizeof(si)};
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, ExeDir().c_str(), &si, &pi)) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool Updater::Install(std::string& err, bool relaunch) {
    if (state_ != Ready) { err = "nothing downloaded"; return false; }
    std::wstring exe = ExePath(), old = SiblingPath(L"CT.ENGINE.old.exe"), fresh = SiblingPath(L"CT.ENGINE.new.exe");
    DeleteFileW(old.c_str());
    // a running exe cannot be overwritten, but it can be renamed
    if (!MoveFileExW(exe.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        char b[96];
        snprintf(b, sizeof(b), "cannot rename the running program (error %lu)", GetLastError());
        err = b;
        return false;
    }
    if (!MoveFileExW(fresh.c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        char b[96];
        snprintf(b, sizeof(b), "cannot put the new version in place (error %lu)", GetLastError());
        err = b;
        MoveFileExW(old.c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING);  // undo
        return false;
    }
    Log("update installed: %s -> %s", CT_VERSION, FileVersion(exe).c_str());
    if (relaunch && !StartExe(exe, L"--updated " CT_VERSION)) {
        err = "updated, but could not start it: open CT.ENGINE again";
        return false;
    }
    return true;
}

bool Updater::CanRollback() { return GetFileAttributesW(SiblingPath(L"CT.ENGINE.old.exe").c_str()) != INVALID_FILE_ATTRIBUTES; }

bool Updater::Rollback(std::string& err, bool relaunch) {
    std::wstring exe = ExePath(), old = SiblingPath(L"CT.ENGINE.old.exe"), parked = SiblingPath(L"CT.ENGINE.rollback.exe");
    if (!CanRollback()) { err = "no previous version"; return false; }
    DeleteFileW(parked.c_str());
    if (!MoveFileExW(exe.c_str(), parked.c_str(), MOVEFILE_REPLACE_EXISTING)) { err = "cannot rename the running program"; return false; }
    if (!MoveFileExW(old.c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExW(parked.c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING);
        err = "cannot restore the previous version";
        return false;
    }
    Log("rolled back to %s", FileVersion(exe).c_str());
    if (relaunch && !StartExe(exe, L"--rolledback")) { err = "restored, but could not start it: open CT.ENGINE again"; return false; }
    return true;
}

void Updater::CleanupAfterUpdate() {
    DeleteFileW(SiblingPath(L"CT.ENGINE.new.exe").c_str());       // an unfinished download
    DeleteFileW(SiblingPath(L"CT.ENGINE.rollback.exe").c_str());  // the version we rolled back from
}
