#pragma once
#include <cstddef>
#include <cstring>
#include <type_traits>
namespace TouhouCtr {
template<class T>
inline void ClearObjectBytes(T &object) noexcept {
    static_assert(std::is_trivially_copyable_v<T>, "The caller must already permit zeroing the complete object representation");
#if defined(__3DS__) && defined(__arm__) && !defined(__thumb__)
    if constexpr(alignof(T)>=4 && sizeof(T)>=128){
        auto* dst=reinterpret_cast<unsigned char*>(&object);
        unsigned count=sizeof(T)/128;
        asm volatile(
            "mov r2, #0\n\t" "mov r3, #0\n\t" "mov r4, #0\n\t" "mov r5, #0\n\t"
            "mov r6, #0\n\t" "mov r7, #0\n\t" "mov r8, #0\n\t" "mov r9, #0\n\t"
            "1: stmia %[dst]!, {r2-r9}\n\t"
            "stmia %[dst]!, {r2-r9}\n\t"
            "stmia %[dst]!, {r2-r9}\n\t"
            "stmia %[dst]!, {r2-r9}\n\t" "subs %[count], %[count], #1\n\t" "bne 1b"
            : [dst] "+&r"(dst), [count] "+&r"(count)
            :
            : "r2","r3","r4","r5","r6","r7","r8","r9","cc","memory");
        if constexpr(sizeof(T)%128)std::memset(dst,0,sizeof(T)%128);
        return;
    }
#endif
    std::memset(&object,0,sizeof(T));
}
}
