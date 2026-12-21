#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace cards {

// Built-in NXtify pairing (Spotify Connect Zeroconf / mDNS on port 7864) and
// optional one-click background service installer so users can set up and sign
// in to NXtify directly from CardsNX without installing NXtify.nro.
// (Built into HOME only: NxtifyAuth.cpp compiles empty in the standalone .nro.)
class NxtifyAuth {
public:
    enum class State { Idle, Pairing, Saving, Installing, Done, Installed, Failed };

    ~NxtifyAuth() { cancel(); }

    bool serviceInstalled() const;
    bool signedIn() const;
    std::string username() const;
    void refreshStatus();
    void signOut();

    bool beginPairing(std::string& error);
    bool beginInstallService(std::string& error);
    void cancel();

    State state() const;
    std::string statusText() const;
    std::string error() const;

private:
    void setStatus(State s, std::string text = {}, std::string err = {});
    void runPairing();
    void runInstallService();
    void closeSockets();

    mutable std::mutex m_mu;
    std::thread m_thread;
    std::atomic<bool> m_stop{false};
    std::atomic<int> m_httpFd{-1};
    std::atomic<int> m_mdnsFd{-1};

    State m_state = State::Idle;
    std::string m_statusText;
    std::string m_error;

    mutable bool m_metaLoaded = false;
    mutable bool m_signedIn = false;
    mutable std::string m_username;
};

} // namespace cards
