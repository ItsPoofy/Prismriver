#pragma once
#include <3ds.h>
#include <touhou_ctr/LogFile.hpp>
#include <atomic>
#include <malloc.h>
#include <optional>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

// A debug log for bug testing: <game folder>/debug.log, with the previous run
// kept as debug.previous.log. Each line carries the time since startup, the
// number of presented frames and its category:
//   [12.345 f=678 texture] stage sheet 512x512 rgba8 -> vram
// The game's settings choose the categories with SetCategories. Listing names
// in <game folder>/logging.cfg, separated by spaces or new lines, or "all",
// adds them to that choice; "perf" there also starts the profiler. The file is
// created at the first written line, so with no category on nothing is written.
// A worker thread writes the card, so a line costs the frame only its
// formatting. Error lines wait until they are on the card, so a crash keeps them.
namespace TouhouCtr::Log
{
enum class Category : u8
{
    Error,     // Failures.
    Startup,   // Initialization and shutdown.
    Lifecycle, // HOME Menu, sleep and resume.
    Scene,     // Scene and stage changes.
    Frame,     // One summary line per presented frame.
    Gpu,       // GPU starts, splits, fills and submissions.
    Texture,   // Texture creation, upload, VRAM moves and release.
    Memory,    // Heap, linear and VRAM space at loading points.
    Audio,     // DSP, music streams and sound effects.
    Input,     // Input and touch events.
    Replay,    // Replay loading and playback.
    Timing,    // Ad hoc CPU timings of single operations.
    Count
};
inline constexpr const char *CategoryNames[] = {"error",  "startup", "lifecycle", "scene",  "frame",  "gpu",
                                                "texture", "memory", "audio",     "input",  "replay", "timing"};
static_assert(sizeof(CategoryNames) / sizeof(*CategoryNames) == unsigned(Category::Count));

inline constexpr u32 Bit(Category category)
{
    return 1u << unsigned(category);
}
// The categories on by default, and before the game's settings are read.
inline constexpr u32 DefaultCategories = Bit(Category::Error) | Bit(Category::Startup);

namespace Detail
{
inline LightLock lock;
inline std::optional<LogFile> file;
inline std::atomic_bool opened{false};
inline unsigned reportedDrops = 0;
inline char path[96], previousPath[96];
// Categories from the settings and from logging.cfg.
inline u32 chosen = DefaultCategories, configured = 0, mask = DefaultCategories;
inline bool profilerRequested = false;
inline u64 start = 0;
inline volatile u32 frame = 0;
} // namespace Detail

inline bool Enabled(Category category)
{
    return Detail::mask & Bit(category);
}
// The categories chosen in the game's settings.
inline void SetCategories(u32 categories)
{
    Detail::chosen = categories;
    Detail::mask = categories | Detail::configured;
}
// "perf" was listed in logging.cfg.
inline bool ProfilerRequested()
{
    return Detail::profilerRequested;
}
inline u32 PresentedFrames()
{
    return Detail::frame;
}
// Call once per presented frame.
inline void NextFrame()
{
    Detail::frame = Detail::frame + 1;
}

inline void WriteV(Category category, const char *format, va_list arguments)
{
    if (!Enabled(category))
        return;
    char line[320];
    const double seconds = Detail::start ? double(svcGetSystemTick() - Detail::start) / SYSCLOCK_ARM11 : 0;
    int length = std::snprintf(line, sizeof(line), "[%.3f f=%lu %s] ", seconds, static_cast<unsigned long>(Detail::frame),
                               CategoryNames[unsigned(category)]);
    length += std::vsnprintf(line + length, sizeof(line) - length - 1, format, arguments);
    length = std::min<int>(length, sizeof(line) - 2);
    line[length++] = '\n';
    line[length] = 0;
    svcOutputDebugString(line, length - 1);
    if (!Detail::start)
        return;
    if (!Detail::opened.load(std::memory_order_acquire))
    {
        // The worker keeps the previous run's log until this run's first line.
        LightLock_Lock(&Detail::lock);
        if (!Detail::opened.load(std::memory_order_relaxed))
        {
            Detail::file.emplace(Detail::path, Detail::previousPath);
            Detail::file->SetEnabled(true);
            Detail::opened.store(true, std::memory_order_release);
        }
        LightLock_Unlock(&Detail::lock);
    }
    auto &file = *Detail::file;
    if (const unsigned dropped = file.Dropped(); dropped != Detail::reportedDrops)
    {
        char note[64];
        const int noteLength = std::snprintf(note, sizeof(note), "[log] %u lines dropped while the buffer was full\n",
                                             dropped - Detail::reportedDrops);
        Detail::reportedDrops = dropped;
        file.Write(note, std::min<size_t>(std::max(noteLength, 0), sizeof(note) - 1));
    }
    file.Write(line, length, category == Category::Error);
    if (category == Category::Error)
        file.WaitWritten();
}
__attribute__((format(printf, 2, 3))) inline void Write(Category category, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    WriteV(category, format, arguments);
    va_end(arguments);
}

// One category's lines: Log::Audio("DSP ready"), or Log::Texture.Enabled()
// before building an expensive message.
template <Category category> struct Channel
{
    bool Enabled() const { return Log::Enabled(category); }
    __attribute__((format(printf, 2, 3))) void operator()(const char *format, ...) const
    {
        va_list arguments;
        va_start(arguments, format);
        WriteV(category, format, arguments);
        va_end(arguments);
    }
};
inline constexpr Channel<Category::Error> Error;
inline constexpr Channel<Category::Startup> Startup;
inline constexpr Channel<Category::Lifecycle> Lifecycle;
inline constexpr Channel<Category::Scene> Scene;
inline constexpr Channel<Category::Frame> Frame;
inline constexpr Channel<Category::Gpu> Gpu;
inline constexpr Channel<Category::Texture> Texture;
inline constexpr Channel<Category::Audio> Audio;
inline constexpr Channel<Category::Input> Input;
inline constexpr Channel<Category::Replay> Replay;
inline constexpr Channel<Category::Timing> Timing;

// A memory line: the message, then heap in use and free linear memory and VRAM.
__attribute__((format(printf, 1, 2))) inline void Memory(const char *format, ...)
{
    if (!Enabled(Category::Memory))
        return;
    char label[160];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(label, sizeof(label), format, arguments);
    va_end(arguments);
    const auto heap = mallinfo();
    Write(Category::Memory, "%s: heap used %d KiB, linear free %lu KiB, vram free %lu KiB", label,
          heap.uordblks / 1024, static_cast<unsigned long>(linearSpaceFree() / 1024),
          static_cast<unsigned long>(vramSpaceFree() / 1024));
}

// Opens the log in directory, which must exist, and reads logging.cfg there.
inline void Initialize(const char *directory)
{
    if (Detail::start)
        return;
    LightLock_Init(&Detail::lock);
    char path[96];
    std::snprintf(path, sizeof(path), "%s/logging.cfg", directory);
    if (FILE *config = std::fopen(path, "r"))
    {
        char word[32];
        while (std::fscanf(config, "%31s", word) == 1)
        {
            if (!std::strcmp(word, "all"))
                Detail::configured = ~0u;
            else if (!std::strcmp(word, "perf"))
                Detail::profilerRequested = true;
            for (unsigned i = 0; i < unsigned(Category::Count); i++)
                if (!std::strcmp(word, CategoryNames[i]))
                    Detail::configured |= 1u << i;
        }
        std::fclose(config);
    }
    SetCategories(Detail::chosen);
    std::snprintf(Detail::path, sizeof(Detail::path), "%s/debug.log", directory);
    std::snprintf(Detail::previousPath, sizeof(Detail::previousPath), "%s/debug.previous.log", directory);
    Detail::start = svcGetSystemTick();
    char enabled[160] = "";
    for (unsigned i = 0; i < unsigned(Category::Count); i++)
        if (Enabled(Category(i)))
        {
            std::strncat(enabled, " ", sizeof(enabled) - std::strlen(enabled) - 1);
            std::strncat(enabled, CategoryNames[i], sizeof(enabled) - std::strlen(enabled) - 1);
        }
    Write(Category::Startup, "log categories:%s%s", enabled, Detail::profilerRequested ? " (profiler requested)" : "");
}

inline void Shutdown()
{
    if (!Detail::start)
        return;
    LightLock_Lock(&Detail::lock);
    if (Detail::file)
        Detail::file->Shutdown();
    LightLock_Unlock(&Detail::lock);
}
} // namespace TouhouCtr::Log
