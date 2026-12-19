// CT.ENGINE - update check via the GitHub releases API
// Reads the newest release, pre-releases included (/releases/latest skips those and answers 404).
#include "updater.h"

#include "winutil.h"
#include <winhttp.h>

#include <cstdlib>
#include <vector>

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

static std::string JsonString(const std::string& json, const std::string& key) {
    size_t k = json.find("\"" + key + "\"");
    if (k == std::string::npos) return "";
    size_t c = json.find(':', k);
    size_t q = json.find('"', c);
    if (c == std::string::npos || q == std::string::npos) return "";
    std::string out;
    for (size_t i = q + 1; i < json.size() && json[i] != '"'; i++) {
        if (json[i] == '\\' && i + 1 < json.size()) i++;
        out += json[i];
    }
    return out;
}

void Updater::Check() {
    if (state_ == Checking) return;
    if (t_.joinable()) t_.join();
    state_ = Checking;
    t_ = std::thread(&Updater::Run, this);
}

std::string Updater::Latest() {
    std::lock_guard<std::mutex> l(mu_);
    return latest_;
}

std::string Updater::PageUrl() {
    std::lock_guard<std::mutex> l(mu_);
    return url_.empty() ? std::string(CT_PROJECT_URL) + "/releases/latest" : url_;
}

void Updater::Run() {
    std::string body;
    bool ok = false;
    HINTERNET s = WinHttpOpen(L"CT.ENGINE/" CT_VERSION, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (s) {
        WinHttpSetTimeouts(s, 5000, 5000, 8000, 8000);
        HINTERNET c = WinHttpConnect(s, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (c) {
            HINTERNET r = WinHttpOpenRequest(c, L"GET", L"/repos/" CT_REPO_OWNER L"/" CT_REPO_NAME L"/releases?per_page=1", nullptr,
                                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
            if (r) {
                if (WinHttpSendRequest(r, L"Accept: application/vnd.github+json\r\n", (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                    WinHttpReceiveResponse(r, nullptr)) {
                    DWORD status = 0, len = sizeof(status);
                    WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &len,
                                        WINHTTP_NO_HEADER_INDEX);
                    DWORD avail = 0;
                    while (WinHttpQueryDataAvailable(r, &avail) && avail > 0 && body.size() < (1u << 20)) {
                        std::string chunk(avail, '\0');
                        DWORD read = 0;
                        if (!WinHttpReadData(r, &chunk[0], avail, &read) || read == 0) break;
                        body.append(chunk.data(), read);
                    }
                    ok = status == 200;
                }
                WinHttpCloseHandle(r);
            }
            WinHttpCloseHandle(c);
        }
        WinHttpCloseHandle(s);
    }
    std::string tag = ok ? JsonString(body, "tag_name") : "";
    if (tag.empty()) { state_ = Failed; return; }
    {
        std::lock_guard<std::mutex> l(mu_);
        latest_ = tag;
        url_ = JsonString(body, "html_url");
    }
    state_ = CompareVersions(tag, CT_VERSION) > 0 ? NewVersion : UpToDate;
}
