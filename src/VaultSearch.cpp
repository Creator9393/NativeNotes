#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "VaultSearch.h"
#include "VaultSearchInternal.h"
#include "AppState.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

static std::mutex workerMutex;
static std::condition_variable workerWake;
static std::thread workerThread;
static std::atomic<unsigned long long> generation{0};
static bool stopping=false,pending=false;
static VaultRequest pendingRequest;
static std::unique_ptr<VaultPacket> readyPacket;
static size_t progressFiles=0;
static std::wstring progressFolder;

bool canceled(unsigned long long token) { return generation.load()!=token; }

void publishProgress(unsigned long long token,size_t files,const std::filesystem::path& folder,
                            const std::filesystem::path& root) {
    if(canceled(token)) return;
    auto label=folder.filename().wstring();
    if(label.empty()) label=root.filename().wstring();
    { std::lock_guard lock(workerMutex); progressFiles=files; progressFolder=std::move(label); }
    PostMessageW(mainWindow,WM_APP+6,static_cast<WPARAM>(token),0);
}
static void workerLoop() {
    for(;;) {
        VaultRequest request;
        {
            std::unique_lock lock(workerMutex);
            workerWake.wait(lock,[]{return stopping || pending;});
            if(stopping) return;
            request=std::move(pendingRequest); pending=false;
        }
        auto packet=searchFiles(request);
        if(canceled(request.generation)) continue;
        {
            std::lock_guard lock(workerMutex);
            if(canceled(request.generation)) continue;
            readyPacket=std::make_unique<VaultPacket>(std::move(packet));
        }
        PostMessageW(mainWindow,WM_APP+7,static_cast<WPARAM>(request.generation),0);
    }
}

unsigned long long nextVaultSearchGeneration() { return ++generation; }
void queueVaultSearch(VaultRequest request) {
    if(!workerThread.joinable()) workerThread=std::thread(workerLoop);
    std::lock_guard lock(workerMutex);
    pendingRequest=std::move(request); pending=true;
}

void cancelVaultSearchWork() {
    ++generation;
    std::lock_guard lock(workerMutex);
    pending=false; readyPacket.reset();
}

void readVaultSearchProgress(size_t& files,std::wstring& folder) {
    std::lock_guard lock(workerMutex);
    files=progressFiles; folder=progressFolder;
}

std::unique_ptr<VaultPacket> takeVaultSearchPacket() {
    std::lock_guard lock(workerMutex);
    return std::move(readyPacket);
}

void stopVaultSearchWorker() {
    ++generation;
    { std::lock_guard lock(workerMutex); stopping=true; pending=false; }
    workerWake.notify_one();
    if(workerThread.joinable()) workerThread.join();
}

void wakeVaultSearchWorker() { workerWake.notify_one(); }
