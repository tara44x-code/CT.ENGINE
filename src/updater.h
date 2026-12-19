// CT.ENGINE - checks GitHub releases for a newer version (runs in the background)
#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#define CT_VERSION "1.4.0"
#define CT_REPO_OWNER "tara44x-code"
#define CT_REPO_NAME "CT.ENGINE"
#define CT_PROJECT_URL "https://github.com/tara44x-code/CT.ENGINE"
#define CT_DEVELOPER "مهند سات لنك"

class Updater {
public:
    enum State { Idle, Checking, UpToDate, NewVersion, Failed };
    ~Updater() { if (t_.joinable()) t_.join(); }
    void Check();
    State GetState() const { return state_; }
    std::string Latest();
    std::string PageUrl();

private:
    void Run();
    std::atomic<State> state_{Idle};
    std::mutex mu_;
    std::string latest_, url_;
    std::thread t_;
};

// "1.2.10" vs "1.2.9" -> 1 ; equal -> 0 ; older -> -1   (a leading 'v' is ignored)
int CompareVersions(const std::string& a, const std::string& b);
