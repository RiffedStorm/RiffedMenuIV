#include "features.h"
#include <windows.h>
#include <deque>

Toggles g_toggles;

namespace {
SRWLOCK g_queueLock = SRWLOCK_INIT;
std::deque<std::function<void()>> g_queue;
SRWLOCK g_liveLock = SRWLOCK_INIT;
LiveState g_live;
}

namespace Features {

void Queue(std::function<void()> fn)
{
    AcquireSRWLockExclusive(&g_queueLock);
    g_queue.push_back(std::move(fn));
    ReleaseSRWLockExclusive(&g_queueLock);
}

void RunQueued()
{
    std::deque<std::function<void()>> run;
    AcquireSRWLockExclusive(&g_queueLock);
    run.swap(g_queue);
    ReleaseSRWLockExclusive(&g_queueLock);
    for (auto& fn : run) fn();
}

LiveState Live()
{
    AcquireSRWLockShared(&g_liveLock);
    LiveState s = g_live;
    ReleaseSRWLockShared(&g_liveLock);
    return s;
}

void SetLive(const LiveState& s)
{
    AcquireSRWLockExclusive(&g_liveLock);
    g_live = s;
    ReleaseSRWLockExclusive(&g_liveLock);
}

}
