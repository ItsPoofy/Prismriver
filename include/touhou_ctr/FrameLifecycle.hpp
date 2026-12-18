#pragma once
#include <3ds.h>
#include <citro3d.h>
#include <touhou_ctr/Log.hpp>
#include <touhou_ctr/Profiler.hpp>
#include <touhou_ctr/StateCache.hpp>
#include <utility>
#include <vector>

extern "C"
{
    // citro3d's context begins with its GX queue.
    extern gxCmdQueue_s __C3D_Context;
    extern u32 __ctru_linear_heap, __ctru_linear_heap_size;
}

namespace TouhouCtr
{
// Flush the command list before issuing a fill on a running GX queue.
inline void ClearTarget(C3D_RenderTarget *target, u32 rgba)
{
    Profiler::SectionScope timing(Profiler::FrameSection::TargetClear);
    C3D_FrameSplit(GX_CMDLIST_FLUSH);
    // A target without a depth buffer clears color only.
    C3D_RenderTargetClear(target, target->frameBuf.depthBuf ? C3D_CLEAR_ALL : C3D_CLEAR_COLOR, __builtin_bswap32(rgba),
                          0);
}

// Owns the citro3d frame and APT hook on the thread that polls aptMainLoop.
class FrameLifecycle
{
  public:
    using BeginFrame = bool (*)(u8);

    FrameLifecycle() = default;
    FrameLifecycle(const FrameLifecycle &) = delete;
    FrameLifecycle &operator=(const FrameLifecycle &) = delete;
    ~FrameLifecycle() { PrepareForExit(); }

    // Register after C3D_Init so our hook submits work before citro3d suspends.
    // The cache must remain alive until PrepareForExit, before C3D_Fini.
    void Attach(StateCache &cache, BeginFrame begin = Profiler::BeginGpuFrame)
    {
        state = &cache;
        beginFrame = begin;
        aptHook(&hook, OnLifecycle, this);
        ResetPacing();
    }

    bool IsOpen() const { return open; }
    bool CanRender() const { return Active() && !aptShouldClose(); }

    bool Begin()
    {
        if (open || !CanRender())
            return false;
        open = beginFrame(0);
        if (open && deferredStarts)
            --deferredStarts;
        kicked = flushed = false;
        kicks = queued = drawsSinceKick = 0;
        if (open)
            DeleteRetired();
        else
            Log::Error("C3D_FrameBegin failed");
        return open;
    }

    // citro3d holds its GX queue until FrameEnd, so the GPU idles while the CPU
    // records a frame. Kick starts the command lists recorded so far. The caller
    // flushes the vertex data they read; GSP flushes the command list. Once the
    // queue runs, every later split or fill starts as soon as it is added.
    // A slow queue start can cost more than overlapping the two processors.
    // Only defer optional starts. Explicit segment boundaries must still run.
    bool CanStartEarly() const { return !deferredStarts; }

    template <class Pipeline> void StartRecorded(Pipeline &pipeline, bool required = false)
    {
        if (!open || (!required && deferredStarts))
            return;
        // The sprite arena is the only per-frame linear allocation used by
        // the shared renderer. Keep the precise range flush alive through the
        // kick so a frame with no later draws does not repeat a heap flush.
        if (pipeline.FlushArena())
            flushed = true;
        else
        {
            FlushLinearHeap();
            // Recording continues after this split.
            flushed = false;
        }
        const u64 start = svcGetSystemTick();
        Kick();
        if (svcGetSystemTick() - start > SYSCLOCK_ARM11 / 500)
            deferredStarts = 30;
    }

    void Kick() { Kick(Profiler::Detail::recordedPass); }
    bool Kicked() const { return kicked; }
    // The GPU has finished every command submitted this frame.
    bool GpuIdle() const { return !kicked || __C3D_Context.lastEntry == __C3D_Context.numEntries; }

    // libctru keeps each GX entry (split, fill or kick) until FrameBegin. Count
    // them, and the draws recorded since the GPU last started.
    void NoteDraw()
    {
        ++drawsSinceKick;
        // A draw may have written vertices after the last precise flush.
        flushed = false;
    }
    void NoteEntry()
    {
        ++queued;
        Profiler::NoteGpuEntries();
    }
    // A split ends the current command list.
    void NoteSplit()
    {
        ++queued;
        drawsSinceKick = 0;
        Profiler::NoteGpuEntries();
    }
    unsigned Queued() const { return queued; }
    bool HasUnstartedDraws() const { return drawsSinceKick != 0; }
    // Feeds an idle GPU while the CPU records the rest of the frame: after every
    // two draws, while GX entries remain for later splits and fills.
    bool ShouldKick() const
    {
        constexpr unsigned MaxKicks = 6;
        return open && !deferredStarts && drawsSinceKick >= 2 && kicks < MaxKicks && queued < 10 && GpuIdle();
    }
    // The GPU renders the rest of the scene while the CPU composes the screens.
    bool ShouldKickBeforeComposition() const { return open && drawsSinceKick && queued < 16; }

    // Frees a texture once the GPU can no longer read it, after the next Begin
    // waits for the submitted commands. Takes the texture.
    void Retire(C3D_Tex &texture)
    {
        C3D_Tex taken = std::exchange(texture, {});
        if (!taken.data)
            return;
        if (Log::Texture.Enabled())
            Log::Texture("retire %ux%u format %d, %lu bytes", taken.width, taken.height,
                       int(taken.fmt), static_cast<unsigned long>(taken.size));
        if (state)
            retired.push_back(taken);
        else
            C3D_TexDelete(&taken);
    }
    bool HasRetired() const { return !retired.empty(); }

    void Submit()
    {
        if (!open)
            return;
        Profiler::MarkGpuStart();
        Profiler::NoteGpuEntries();
        if (Log::Gpu.Enabled())
            Log::Gpu("submit: %u entries, %u starts, %u draws not started", queued, kicks,
                       drawsSinceKick);
        if (kicked)
        {
            // FrameEnd adds its last list before it flushes linear memory, and a
            // running queue starts that list at once. Flush first instead.
            if (!flushed)
                FlushLinearHeap();
            Profiler::SectionScope timing(Profiler::FrameSection::FrameEnd);
            // citro3d marks the screens for swapping after queueing their transfers.
            // Keep the GSP event thread from finishing the queue in between.
            s32 priority = 0x30;
            svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
            svcSetThreadPriority(CUR_THREAD_HANDLE, 0x18);
            C3D_FrameEnd(GX_CMDLIST_FLUSH);
            svcSetThreadPriority(CUR_THREAD_HANDLE, priority);
        }
        else
        {
            Profiler::SectionScope timing(Profiler::FrameSection::FrameEnd);
            C3D_FrameEnd(0);
        }
        open = kicked = flushed = false;
    }

    // Only final screen transfers reuse the display buffers. A late GPU swap
    // may still be pending even after the CPU crossed a refresh boundary.
    template <class Pipeline> bool SubmitDisplay(Pipeline &pipeline)
    {
        if (!open || !CanRender())
            return false;
        // Texture uploads and immutable indices are flushed where written.
        // Flush the shared vertex arena before a running queue can consume the final list.
        // Submit falls back to the full heap if either range cannot be verified.
        if (kicked)
        {
            Profiler::SectionScope timing(Profiler::FrameSection::FlushHeap);
            flushed = pipeline.FlushArena();
        }
        // Everything recorded since the scene is composition.
        Profiler::NoteGpuEntries(Profiler::ComposePass);
        if (gspIsPresentPending(GSP_SCREEN_TOP) || gspIsPresentPending(GSP_SCREEN_BOTTOM))
        {
            // Only the screen transfers must wait for the swap. Start the GPU on
            // the remaining lists (composition included) during the wait.
            if (!flushed)
                FlushLinearHeap();
            Kick(Profiler::ComposePass);
            Log::Gpu("present: previous swap still pending");
            Profiler::SectionScope timing(Profiler::FrameSection::FrameSync);
            C3D_FrameSync();
            if (!CanRender())
            {
                // The caller may still record into this frame.
                flushed = false;
                return false;
            }
        }
        if (Log::Frame.Enabled())
            Log::Frame("present: %u entries, %u starts, %lu KiB linear free", queued, kicks,
                       static_cast<unsigned long>(linearSpaceFree() / 1024));
        Submit();
        Profiler::Count(Profiler::Counter::SubmittedFrames);
        Log::NextFrame();
        return true;
    }

    // Pace once per displayed frame. Count refreshes from the previous pacing
    // point so work that crossed VBlank never incurs a second full wait.
    bool Pace()
    {
        while (CanRender())
        {
            const u32 top = C3D_FrameCounter(GSP_SCREEN_TOP);
            const u32 bottom = C3D_FrameCounter(GSP_SCREEN_BOTTOM);
            if (top != lastTop && bottom != lastBottom)
            {
                // Consume all elapsed refreshes. Only the simulation catches up.
                lastTop = top;
                lastBottom = bottom;
                return true;
            }
            gspWaitForAnyEvent();
        }
        return false;
    }

    bool PrepareForApplet()
    {
        if (!CanRender())
            return false;
        Submit();
        C3D_FrameSync();
        return CanRender();
    }

    void Finish()
    {
        if (!Active())
            return;
        Submit();
        // Closing can disable VBlank. A zero-flag begin waits for GPU reads directly.
        if (beginFrame(0))
        {
            C3D_FrameEnd(0);
            DeleteRetired();
        }
    }

    void PrepareForExit()
    {
        if (!state)
            return;
        Finish();
        aptUnhook(&hook);
        state = nullptr;
        DeleteRetired();
    }

    // Consume after aptMainLoop, once all SDK restore hooks have run.
    bool TakeResume()
    {
        if (!resumePending || !CanRender())
            return false;
        resumePending = false;
        return true;
    }

  private:
    aptHookCookie hook{};
    StateCache *state = nullptr;
    BeginFrame beginFrame = nullptr;
    bool open = false;
    bool kicked = false;
    unsigned kicks = 0, queued = 0, drawsSinceKick = 0;
    std::vector<C3D_Tex> retired;
    void DeleteRetired()
    {
        if (!retired.empty() && Log::Texture.Enabled())
            Log::Texture("free %u retired textures", unsigned(retired.size()));
        for (auto &texture : retired)
            C3D_TexDelete(&texture);
        retired.clear();
    }
    void Kick(unsigned pass)
    {
        if (!open)
            return;
        Profiler::MarkGpuStart();
        Profiler::SectionScope timing(Profiler::FrameSection::Kick);
        C3D_FrameSplit(GX_CMDLIST_FLUSH);
        gxCmdQueueRun(&__C3D_Context);
        Profiler::NoteGpuEntries(pass);
        Profiler::Count(Profiler::Counter::Kicks);
        if (Log::Gpu.Enabled())
            Log::Gpu("start GPU: %u draws, entry %u", drawsSinceKick, queued + 1);
        kicked = true;
        ++kicks;
        ++queued;
        drawsSinceKick = 0;
    }
    // Linear memory is in RAM, and nothing was recorded since.
    unsigned deferredStarts = 0;
    bool flushed = false;

    void FlushLinearHeap()
    {
        Profiler::SectionScope timing(Profiler::FrameSection::FlushHeap);
        GSPGPU_FlushDataCache(reinterpret_cast<void *>(__ctru_linear_heap), __ctru_linear_heap_size);
        flushed = true;
    }
    bool suspended = false;
    bool sleeping = false;
    bool resumePending = false;
    u32 lastTop = 0, lastBottom = 0;

    void ResetPacing()
    {
        lastTop = C3D_FrameCounter(GSP_SCREEN_TOP);
        lastBottom = C3D_FrameCounter(GSP_SCREEN_BOTTOM);
    }

    bool Active() const { return state && !suspended && !sleeping; }

    static void OnLifecycle(APT_HookType event, void *context)
    {
        auto &frames = *static_cast<FrameLifecycle *>(context);
        static constexpr const char *Names[] = {"suspend", "restore", "sleep", "wakeup", "exit"};
        if (event < sizeof(Names) / sizeof(*Names))
            Log::Lifecycle("APT %s", Names[event]);
        switch (event)
        {
        case APTHOOK_ONSUSPEND:
            frames.Submit();
            frames.suspended = true;
            return;
        case APTHOOK_ONSLEEP:
            frames.Submit();
            frames.sleeping = true;
            return;
        case APTHOOK_ONRESTORE:
            frames.suspended = false;
            break;
        case APTHOOK_ONWAKEUP:
            // Waking the lid while HOME is active leaves graphics suspended.
            frames.sleeping = false;
            break;
        default:
            return;
        }
        frames.ResetPacing();
        frames.state->Invalidate();
        frames.resumePending = true;
    }
};
} // namespace TouhouCtr
