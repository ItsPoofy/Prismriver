#pragma once

namespace TouhouCtr
{
// Waiting and stopped particles still advance motion and interpolation.
// Each adapter supplies its own timer operations and instruction decoder.
template <int Stop, int Hide, class Instruction, class Decode, class Hold, class Advance>
inline int TickAnimation(const Instruction *instruction, int frame, bool interrupted, bool paused,
                         Decode decode, Hold hold, Advance advance)
{
    if (!instruction)
        return 1;
    if (paused)
        return 0;
    if (interrupted)
        return decode();
    if (instruction->time <= frame)
    {
        if (instruction->opcode != Stop && instruction->opcode != Hide)
            return decode();
        hold(instruction->opcode == Hide);
    }
    advance();
    return 0;
}
} // namespace TouhouCtr
