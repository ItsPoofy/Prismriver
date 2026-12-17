#pragma once
#include <3ds.h>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>

namespace TouhouCtr
{
// An SD card log written by a worker thread, so the frame never waits for the
// card. The first enable of a run renames the previous file to previousPath.
// Other text that arrives while the buffer is full or locked is dropped and
// counted. Text written with keep waits for the lock and for room.
class LogFile
{
  public:
    LogFile(const char *path, const char *previousPath) : path(path), previousPath(previousPath) {}
    LogFile(const LogFile &) = delete;
    LogFile &operator=(const LogFile &) = delete;
    ~LogFile() { Shutdown(); }

    bool SetEnabled(bool value)
    {
        if (value && !worker)
        {
            stopping = false;
            LightLock_Init(&lock);
            LightEvent_Init(&wake, RESET_ONESHOT);
            s32 priority = 0x30;
            svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
            worker = threadCreate(Run, this, 32768, std::min(int(priority) + 1, 0x3f), -2, false);
            if (!worker)
            {
                failed = true;
                return false;
            }
        }
        failed = false;
        enabled = value;
        if (worker)
            LightEvent_Signal(&wake);
        return true;
    }
    bool Accepting() const
    {
        return enabled.load(std::memory_order_relaxed) && !failed.load(std::memory_order_relaxed);
    }
    bool Failed() const { return failed.load(std::memory_order_relaxed); }
    unsigned Dropped() const { return dropped.load(std::memory_order_relaxed); }

    // Waits up to timeout for the text written so far to reach the card.
    void WaitWritten(u64 timeoutNs = 250000000)
    {
        const u64 target = queued.load(std::memory_order_acquire);
        // The worker runs at a lower priority, so sleeping lets it write.
        for (u64 waited = 0; worker && !failed && written.load(std::memory_order_acquire) < target &&
                             waited < timeoutNs;
             waited += 1000000)
            svcSleepThread(1000000);
    }

    void Write(const char *text, size_t length, bool keep = false)
    {
        if (!Accepting())
            return;
        if (keep)
            LightLock_Lock(&lock);
        else if (LightLock_TryLock(&lock) != 0)
        {
            dropped++;
            return;
        }
        for (unsigned waited = 0; keep && worker && length > Capacity - pendingSize && waited < 250; ++waited)
        {
            LightLock_Unlock(&lock);
            LightEvent_Signal(&wake);
            svcSleepThread(1000000);
            LightLock_Lock(&lock);
        }
        if (length <= Capacity - pendingSize)
        {
            std::memcpy(pending + pendingSize, text, length);
            pendingSize += length;
            queued.fetch_add(length, std::memory_order_release);
        }
        else
            dropped++;
        LightLock_Unlock(&lock);
        LightEvent_Signal(&wake);
    }

    // Writes the remaining text and stops the worker.
    void Shutdown()
    {
        if (!worker)
            return;
        enabled = false;
        stopping = true;
        LightEvent_Signal(&wake);
        threadJoin(worker, U64_MAX);
        threadFree(worker);
        worker = nullptr;
    }

  private:
    static constexpr size_t Capacity = 16384;
    const char *path, *previousPath;
    char pending[Capacity], draining[Capacity];
    size_t pendingSize = 0;
    LightLock lock;
    LightEvent wake;
    Thread worker = nullptr;
    std::atomic_bool enabled{false}, stopping{false}, failed{false};
    std::atomic_uint dropped{0};
    // Bytes accepted by Write, and bytes the worker has written and flushed.
    std::atomic<u64> queued{0}, written{0};

    void Fail(const char *operation)
    {
        failed = true;
        enabled = false;
        char message[160];
        const int length = std::snprintf(message, sizeof(message), "%s: %s failed (errno %d)", path, operation, errno);
        svcOutputDebugString(message, std::min(size_t(std::max(0, length)), sizeof(message) - 1));
    }
    bool PreservePrevious()
    {
        struct stat status{};
        if (stat(path, &status) != 0)
            return errno == ENOENT;
        if (std::remove(previousPath) != 0 && errno != ENOENT)
            return false;
        return std::rename(path, previousPath) == 0;
    }
    static void Run(void *context)
    {
        auto &log = *static_cast<LogFile *>(context);
        FILE *output = nullptr;
        bool created = false;
        for (;;)
        {
            LightEvent_Wait(&log.wake);
            LightLock_Lock(&log.lock);
            const size_t length = log.pendingSize;
            std::memcpy(log.draining, log.pending, length);
            log.pendingSize = 0;
            LightLock_Unlock(&log.lock);
            if (!log.failed && (log.enabled || length))
            {
                if (!created)
                {
                    if (!log.PreservePrevious())
                        log.Fail("preserve previous log");
                    else
                        created = true;
                }
                if (!log.failed && !output)
                {
                    output = std::fopen(log.path, "ab");
                    if (!output)
                        log.Fail("open");
                }
                if (!log.failed && length && std::fwrite(log.draining, 1, length, output) != length)
                    log.Fail("write");
                if (!log.failed && output && std::fflush(output) != 0)
                    log.Fail("flush");
                if (!log.failed)
                    log.written.fetch_add(length, std::memory_order_release);
            }
            if ((!log.enabled || log.failed || log.stopping) && output)
            {
                if (std::fclose(output) != 0)
                    log.Fail("close");
                output = nullptr;
            }
            if (log.stopping)
            {
                LightLock_Lock(&log.lock);
                const bool drained = log.pendingSize == 0;
                LightLock_Unlock(&log.lock);
                if (drained)
                    break;
                LightEvent_Signal(&log.wake);
            }
        }
    }
};
} // namespace TouhouCtr
