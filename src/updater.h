// CT.ENGINE - updates from the GitHub releases: check, download, verify, swap the exe, restart, roll back
#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#define CT_VERSION "1.12.3"
#define CT_REPO_OWNER "tara44x-code"
#define CT_REPO_NAME "CT.ENGINE"
#define CT_PROJECT_URL "https://github.com/tara44x-code/CT.ENGINE"
#define CT_DEVELOPER "مهند سات لنك"

class Updater {
public:
    enum State { Idle, Checking, UpToDate, NewVersion, Failed, Downloading, Ready, DownloadFailed };
    ~Updater();
    void Check();                // newest release (pre-releases included)
    void Download();             // the new CT.ENGINE.exe next to ours as CT.ENGINE.new.exe, then verify it
    State GetState() const { return state_; }
    float Progress() const { return progress_; }
    std::string Latest();        // tag, e.g. "v1.9.0"
    std::string PageUrl();
    std::string Notes();         // release notes (plain text, shortened)
    std::string Error();

    // Swaps the verified download in (ours becomes CT.ENGINE.old.exe) and starts the new one.
    // relaunch=false is for the self test.
    bool Install(std::string& err, bool relaunch = true);
    static bool CanRollback();   // CT.ENGINE.old.exe is there
    static bool Rollback(std::string& err, bool relaunch = true);
    static std::string FileVersion(const std::wstring& path);  // "1.9.0" from the exe's version resource
    static void CleanupAfterUpdate();                          // removes leftovers from a finished swap

private:
    void RunCheck();
    void RunDownload();
    std::atomic<State> state_{Idle};
    std::atomic<float> progress_{0};
    std::mutex mu_;
    std::string latest_, url_, notes_, assetUrl_, assetDigest_, error_;
    long long assetSize_ = 0;
    std::thread t_;
};

// "1.2.10" vs "1.2.9" -> 1 ; equal -> 0 ; older -> -1   (a leading 'v' is ignored)
int CompareVersions(const std::string& a, const std::string& b);
