#pragma once

namespace TouhouCtr
{
// One budget per presentation. Replay repeats do not consume extra clock ticks.
class FrameSteps
{
  public:
    template <typename ConsumeTick>
    bool Next(bool catchUp, unsigned playbackSpeed, ConsumeTick consumeTick)
    {
        if (steps == 8)
            return false;
        if (repeats && playbackSpeed > 1)
            --repeats;
        else
        {
            if (steps && !catchUp)
                return false;
            if (!consumeTick(steps == 0))
                return false;
            repeats = playbackSpeed > 1 ? playbackSpeed - 1 : 0;
        }
        ++steps;
        return true;
    }

  private:
    unsigned steps = 0;
    unsigned repeats = 0;
};
} // namespace TouhouCtr
