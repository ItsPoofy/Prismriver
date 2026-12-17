#pragma once
#include <3ds.h>
#include <citro3d.h>
#include <touhou_ctr/LogFile.hpp>
#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <optional>

extern "C"
{
    // citro3d's context begins with its GX queue.
    extern gxCmdQueue_s __C3D_Context;
}

// Frame profiler written to <game folder>/performance.log every two seconds.
// It reports CPU time per frame stage and per chain callback, and splits each
// frame's GPU time by the draw callback that recorded the work. The pass
// table puts each draw callback's CPU time, GPU time, draws, vertices and
// texture binds on one line. Times are hardware ticks: an emulator does not
// time the GPU.
namespace TouhouCtr::Profiler
{
enum class Metric
{
    Frame,
    Interval,
    Update,
    Draw,
    Present,
    Compose,
    GpuWait,
    Readback,
    Audio,
    Count
};
enum class Phase
{
    Update,
    Draw
};
enum class Counter
{
    DrawCalls,
    Vertices,
    TextureBinds,
    SubmittedFrames,
    UpdateSteps,
    Kicks,
    Count
};
// Chain callbacks by priority, then composition and draws outside the chain.
constexpr unsigned MaxCallbacks = 24, ComposePass = MaxCallbacks, OtherPass = MaxCallbacks + 1;
// Game-named CPU sections inside the frame stages and callbacks. The last
// ids are Prismriver's own frame sections.
constexpr unsigned MaxSections = 48;
enum class FrameSection : unsigned
{
    Geometry = MaxSections - 7,
    Submit,
    TargetClear, // Split and fill of a screen target.
    Kick,                          // Split and GPU start of recorded draws.
    FlushHeap,                     // Whole linear heap data cache flush.
    FrameEnd,                      // C3D_FrameEnd: last list and screen transfers.
    FrameSync,                     // Waiting for a pending screen swap.
};
inline constexpr const char *FrameSectionNames[] = {"geometry", "submit", "target_clear", "kick", "flush_heap", "frame_end", "frame_sync"};
constexpr unsigned FirstFrameSection = unsigned(FrameSection::Geometry);
static_assert(std::size(FrameSectionNames) + FirstFrameSection == MaxSections);

struct ReportText
{
    char bytes[8192];
    size_t size = 0;
    __attribute__((format(printf, 2, 3))) void Append(const char *format, ...)
    {
        va_list arguments;
        va_start(arguments, format);
        const int length = vsnprintf(bytes + size, sizeof(bytes) - size, format, arguments);
        va_end(arguments);
        if (length > 0)
            size += std::min(size_t(length), sizeof(bytes) - size - 1);
    }
};

struct Config
{
    const char *title;                  // Written in the log header.
    const char *directory;              // The game folder on the SD card.
    const char *const *updateNames;     // Update callbacks by priority.
    unsigned updateCount;
    const char *const *drawNames;       // Draw callbacks by priority.
    unsigned drawCount;
    void (*describe)(ReportText &text); // Appends game state to each window line.
    void (*passChanged)();              // Called while profiling when a draw callback starts or ends.
    const char *const *sectionNames;    // SectionScope ids.
    unsigned sectionCount;
};

namespace Detail
{
constexpr u64 ReportTicks = 2ULL * SYSCLOCK_ARM11;
constexpr unsigned PassCount = OtherPass + 1, FillBucket = PassCount, TransferBucket = PassCount + 1;
constexpr unsigned MaxEntries = 32;
struct Cost
{
    u64 total = 0, maximum = 0;
    unsigned calls = 0;
    void Add(u64 ticks)
    {
        total += ticks;
        maximum = std::max(maximum, ticks);
        calls++;
    }
};
struct PassCounts
{
    unsigned draws = 0, vertices = 0, binds = 0;
};
struct GpuEntry
{
    u64 submitted;
    volatile u64 completed;
    volatile u8 event;
    u8 pass;
};
inline Config config{};
inline char path[96], previousPath[96];
inline std::optional<LogFile> file;
inline bool requested = false;
inline std::array<Cost, size_t(Metric::Count)> costs;
inline std::array<std::array<Cost, MaxCallbacks>, 2> callbacks;
inline std::array<Cost, MaxSections> sections;
inline std::array<unsigned, size_t(Counter::Count)> counters{};
inline std::array<PassCounts, PassCount> passCounts{};
inline u64 windowStart = 0, lastFrame = 0;
inline double gpuTotal = 0, gpuMaximum = 0;
inline unsigned gpuSamples = 0;
// GPU span: from a frame's first submission to its last screen transfer.
inline u64 gpuStart = 0;
inline volatile u64 lastTransfer = 0;
inline bool eventsHooked = false;
inline double spanTotal = 0, spanMaximum = 0;
inline unsigned spanSamples = 0;
// Per-pass GPU time. Each GX queue entry runs from its submission or its
// predecessor's completion, whichever is later, to its own completion.
inline std::array<GpuEntry, MaxEntries> entries{};
inline unsigned noted = 0;
inline std::array<u64, PassCount + 2> passTicks{};
// The running draw callback, and the pass of the latest recorded draw.
inline unsigned drawPass = OtherPass, recordedPass = OtherPass;

inline double Milliseconds(u64 ticks)
{
    return double(ticks) * 1000 / SYSCLOCK_ARM11;
}
inline const char *PassName(unsigned pass)
{
    if (pass < config.drawCount && config.drawNames[pass])
        return config.drawNames[pass];
    switch (pass)
    {
    case ComposePass:
        return "compose";
    case OtherPass:
        return "other";
    case FillBucket:
        return "fills";
    case TransferBucket:
        return "transfers";
    }
    return "unnamed";
}
inline void OnGpuEvent(void *data)
{
    const u64 now = svcGetSystemTick();
    const auto event = u8(reinterpret_cast<uintptr_t>(data));
    if (event == GSPGPU_EVENT_PPF)
        lastTransfer = now;
    // libctru counts the completed entry before calling user callbacks.
    const unsigned done = __C3D_Context.lastEntry;
    if (done && done <= MaxEntries)
    {
        entries[done - 1].completed = now;
        entries[done - 1].event = event;
    }
}
inline void CollectGpuPasses()
{
    u64 previous = 0;
    for (unsigned i = 0; i < noted; i++)
    {
        auto &entry = entries[i];
        const u64 completed = entry.completed;
        if (completed)
        {
            const u64 begin = std::max(previous, entry.submitted);
            const unsigned bucket = entry.event == GSPGPU_EVENT_P3D   ? entry.pass
                                    : entry.event == GSPGPU_EVENT_PPF ? TransferBucket
                                                                      : FillBucket;
            if (completed > begin)
                passTicks[bucket] += completed - begin;
            previous = completed;
        }
        entry = {};
    }
    noted = 0;
}
inline void ResetWindow(u64 now)
{
    costs = {};
    callbacks = {};
    sections = {};
    counters = {};
    passCounts = {};
    gpuTotal = gpuMaximum = 0;
    gpuSamples = 0;
    spanTotal = spanMaximum = 0;
    spanSamples = 0;
    passTicks = {};
    windowStart = now;
}
inline void Report(u64 now)
{
    static constexpr const char *MetricNames[] = {"frame",   "interval", "update",   "draw", "present",
                                                  "compose", "gpu_wait", "readback", "audio"};
    const auto frames = costs[size_t(Metric::Frame)].calls;
    if (!frames)
        return;
    const double seconds = double(now - windowStart) / SYSCLOCK_ARM11;
    const unsigned presented = counters[size_t(Counter::SubmittedFrames)];
    ReportText text;
    text.Append("window seconds=%.3f frames=%u presented=%u updates=%u fps=%.2f linear_free_kib=%lu "
                "vram_free_kib=%lu dropped=%u",
                seconds, frames, presented, counters[size_t(Counter::UpdateSteps)], seconds > 0 ? presented / seconds : 0,
                static_cast<unsigned long>(linearSpaceFree() / 1024), static_cast<unsigned long>(vramSpaceFree() / 1024),
                file->Dropped());
    if (config.describe)
        config.describe(text);
    text.Append("\ncpu avg_ms_per_frame/max_call_ms");
    for (size_t index = 0; index < costs.size(); index++)
    {
        const auto &cost = costs[index];
        const unsigned divisor = index == size_t(Metric::Interval) ? cost.calls : frames;
        text.Append(" %s=%.3f/%.3f", MetricNames[index], divisor ? Milliseconds(cost.total) / divisor : 0,
                    Milliseconds(cost.maximum));
    }
    text.Append("\nupdate_callbacks avg_ms_per_frame/max_call_ms");
    for (unsigned index = 0; index < MaxCallbacks; index++)
    {
        const auto &cost = callbacks[size_t(Phase::Update)][index];
        if (cost.calls)
            text.Append(" %s=%.3f/%.3f",
                        index < config.updateCount && config.updateNames[index] ? config.updateNames[index] : "unnamed",
                        Milliseconds(cost.total) / frames, Milliseconds(cost.maximum));
    }
    text.Append("\nsections avg_ms_per_frame/max_call_ms/calls_per_frame");
    for (unsigned index = 0; index < MaxSections; index++)
    {
        const auto &cost = sections[index];
        const char *name = index >= FirstFrameSection ? FrameSectionNames[index - FirstFrameSection]
                           : index < config.sectionCount ? config.sectionNames[index]
                                                         : "unnamed";
        if (cost.calls)
            text.Append(" %s=%.3f/%.3f/%.1f", name, Milliseconds(cost.total) / frames, Milliseconds(cost.maximum),
                        double(cost.calls) / frames);
    }
    text.Append("\ngpu span_avg_ms=%.3f span_max_ms=%.3f tail_avg_ms=%.3f tail_max_ms=%.3f samples=%u "
                "kicks_per_frame=%.1f\n",
                spanSamples ? spanTotal / spanSamples : 0, spanMaximum, gpuSamples ? gpuTotal / gpuSamples : 0,
                gpuMaximum, gpuSamples, double(counters[size_t(Counter::Kicks)]) / frames);
    text.Append("pass per frame:         cpu_ms  cpu_max   gpu_ms   draws  vertices  binds\n");
    for (unsigned pass = 0; pass < passTicks.size(); pass++)
    {
        const Cost cpu = pass < MaxCallbacks ? callbacks[size_t(Phase::Draw)][pass] : Cost{};
        const PassCounts counts = pass < PassCount ? passCounts[pass] : PassCounts{};
        if (!cpu.calls && !passTicks[pass] && !counts.draws)
            continue;
        text.Append("  %-20s %7.3f %8.3f %8.3f %7.1f %9.1f %6.1f\n", PassName(pass), Milliseconds(cpu.total) / frames,
                    Milliseconds(cpu.maximum), Milliseconds(passTicks[pass]) / frames, double(counts.draws) / frames,
                    double(counts.vertices) / frames, double(counts.binds) / frames);
    }
    text.Append("  %-20s %7s %8s %8s %7.1f %9.1f %6.1f\n\n", "total", "", "", "",
                double(counters[size_t(Counter::DrawCalls)]) / frames,
                double(counters[size_t(Counter::Vertices)]) / frames,
                double(counters[size_t(Counter::TextureBinds)]) / frames);
    file->Write(text.bytes, text.size);
    ResetWindow(now);
}
} // namespace Detail

inline bool Enabled()
{
    return Detail::requested && Detail::file->Accepting();
}
inline bool Failed()
{
    return Detail::file && Detail::file->Failed();
}

// Call once at startup, before SetEnabled.
inline void Configure(const Config &config)
{
    Detail::config = config;
    std::snprintf(Detail::path, sizeof(Detail::path), "%s/performance.log", config.directory);
    std::snprintf(Detail::previousPath, sizeof(Detail::previousPath), "%s/performance.previous.log", config.directory);
    Detail::file.emplace(Detail::path, Detail::previousPath);
}

inline bool SetEnabled(bool value)
{
    using namespace Detail;
    if (!file || (value == requested && !Failed()))
        return true;
    if (!value && Enabled())
        Report(svcGetSystemTick());
    requested = false;
    lastFrame = 0;
    if (!file->SetEnabled(value))
        return false;
    requested = value;
    if (value)
    {
        ResetWindow(svcGetSystemTick());
        ReportText text;
        text.Append("=== %s performance " __DATE__ " " __TIME__ " ===\n"
                    "Times are milliseconds. CPU scopes overlap: do not add parent and child times. GPU span runs "
                    "from a frame's first GPU submission to its last screen transfer; tail runs from its final "
                    "submission. The pass table splits each frame by the draw callback that recorded the work; "
                    "fills and transfers are GPU memory fills and display transfers. GPU wait includes frame "
                    "pacing. Draw counters include screen composition.\n\n",
                    config.title);
        file->Write(text.bytes, text.size);
    }
    return true;
}

inline void Shutdown()
{
    if (!Detail::file)
        return;
    SetEnabled(false);
    Detail::file->Shutdown();
}

class Scope
{
  public:
    explicit Scope(Metric metric) : metric(metric), started(Enabled() ? svcGetSystemTick() : 0)
    {
        using namespace Detail;
        if (started && metric == Metric::Frame)
        {
            if (lastFrame)
                costs[size_t(Metric::Interval)].Add(started - lastFrame);
            lastFrame = started;
        }
    }
    ~Scope()
    {
        using namespace Detail;
        if (!started || !Enabled())
            return;
        const u64 now = svcGetSystemTick();
        costs[size_t(metric)].Add(now - started);
        if (metric == Metric::Frame && now - windowStart >= ReportTicks)
            Report(now);
    }
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

  private:
    Metric metric;
    u64 started;
};

// Times one game-named section: Profiler::SectionScope scope(Section::Lasers).
class SectionScope
{
  public:
    template <typename Id>
    explicit SectionScope(Id id) : index(unsigned(id)), started(Enabled() ? svcGetSystemTick() : 0)
    {
    }
    ~SectionScope()
    {
        Stop();
    }
    // Ends the section before the end of the block.
    void Stop()
    {
        if (started && Enabled() && index < MaxSections)
            Detail::sections[index].Add(svcGetSystemTick() - started);
        started = 0;
    }
    SectionScope(const SectionScope &) = delete;
    SectionScope &operator=(const SectionScope &) = delete;

  private:
    unsigned index;
    u64 started;
};

// Times one chain callback. Draw callbacks also name the GPU pass of the work
// they record.
class CallbackScope
{
  public:
    CallbackScope(Phase phase, int priority)
        : phase(phase), priority(priority), started(Enabled() ? svcGetSystemTick() : 0)
    {
        if (phase == Phase::Draw && priority >= 0 && priority < int(MaxCallbacks))
            SetPass(unsigned(priority));
    }
    ~CallbackScope()
    {
        if (phase == Phase::Draw)
            SetPass(OtherPass);
        if (started && Enabled() && priority >= 0 && priority < int(MaxCallbacks))
            Detail::callbacks[size_t(phase)][priority].Add(svcGetSystemTick() - started);
    }
    CallbackScope(const CallbackScope &) = delete;
    CallbackScope &operator=(const CallbackScope &) = delete;

  private:
    Phase phase;
    int priority;
    u64 started;
    static void SetPass(unsigned pass)
    {
        // Let the renderer start the previous pass's draws as their own list.
        if (Enabled() && Detail::config.passChanged)
            Detail::config.passChanged();
        Detail::drawPass = pass;
    }
};

// The pass of the running draw callback.
inline unsigned DrawPass()
{
    return Detail::drawPass;
}

// Counts a recorded draw, its vertices and whether it bound a texture.
inline void CountDraw(unsigned vertices, bool bound)
{
    using namespace Detail;
    recordedPass = drawPass;
    if (!Enabled())
        return;
    auto &pass = passCounts[drawPass];
    pass.draws++;
    pass.vertices += vertices;
    pass.binds += bound;
    counters[size_t(Counter::DrawCalls)]++;
    counters[size_t(Counter::Vertices)] += vertices;
    counters[size_t(Counter::TextureBinds)] += bound;
}
inline void Count(Counter counter, unsigned amount = 1)
{
    if (Enabled())
        Detail::counters[size_t(counter)] += amount;
}

// Assigns GX queue entries added since the last call to pass. Call right after
// adding them. Without a pass, they go to the pass of the latest draw.
inline void NoteGpuEntries(unsigned pass)
{
    using namespace Detail;
    if (!Enabled())
        return;
    const unsigned count = std::min<unsigned>(__C3D_Context.numEntries, MaxEntries);
    const u64 now = svcGetSystemTick();
    for (; noted < count; noted++)
    {
        entries[noted].submitted = now;
        entries[noted].pass = u8(pass);
    }
}
inline void NoteGpuEntries()
{
    NoteGpuEntries(Detail::recordedPass);
}

// Call before submitting GPU work. The first call in a frame starts its GPU span.
inline void MarkGpuStart()
{
    using namespace Detail;
    if (!Enabled())
        return;
    if (!eventsHooked)
    {
        for (const auto event : {GSPGPU_EVENT_PSC0, GSPGPU_EVENT_P3D, GSPGPU_EVENT_PPF})
            gspSetEventCallback(event, OnGpuEvent, reinterpret_cast<void *>(uintptr_t(event)), false);
        eventsHooked = true;
    }
    if (!gpuStart)
        gpuStart = svcGetSystemTick();
}

// C3D_FrameBegin, which waits for the previous frame's GPU work, timed as GPU wait.
inline bool BeginGpuFrame(u8 flags)
{
    using namespace Detail;
    Scope wait(Metric::GpuWait);
    NoteGpuEntries(ComposePass);
    const bool begun = C3D_FrameBegin(flags);
    if (begun && Enabled())
    {
        const double milliseconds = C3D_GetDrawingTime();
        gpuTotal += milliseconds;
        gpuMaximum = std::max(gpuMaximum, milliseconds);
        gpuSamples++;
        // Mid-frame submissions finish without a screen transfer.
        const u64 finished = lastTransfer;
        if (gpuStart && finished > gpuStart)
        {
            const double span = Milliseconds(finished - gpuStart);
            spanTotal += span;
            spanMaximum = std::max(spanMaximum, span);
            spanSamples++;
            gpuStart = 0;
        }
        CollectGpuPasses();
    }
    else if (begun)
        noted = 0;
    return begun;
}
} // namespace TouhouCtr::Profiler
