#include "GammaLogWindow.h"

static GammaLog::History gammaHistory;
static bool gammaWriteLog(size_t keep,GammaLog::Digest& full){
    GammaLog::File sink{logFName};
    return gammaHistory.save(*LogFile,keep,[](const shared_str& line){return *line;},sink,full);
}

// Called at the end of disconnect only, never from a worker's AddOne.
// Ordinary flush and the console's explicit clear keep their original meaning.
XRCORE_API void GammaLogDisconnect(bool audit){
    if(!LogFile||no_log)return;
    std::unique_lock<xrCriticalSection> lock(logCS);
    const size_t before=LogFile->size();
    const size_t oldBytes=LogFile->capacity()*sizeof(shared_str);
    GammaLog::Digest full;
    if(!gammaWriteLog(4096,full)){
        lock.unlock();
        Msg("! Gamma history: log write failed, keeping console entries");
        return;
    }
    const size_t kept=LogFile->size();
    const size_t bytes=LogFile->capacity()*sizeof(shared_str);
    const auto retired=gammaHistory.retired;
    lock.unlock();
    if(audit)Msg("* Gamma history: rows %zu kept %zu retired %llu before %zu after %zu disk %llu hash %u",
        before,kept,retired,oldBytes,bytes,full.bytes,full.hash);
}
