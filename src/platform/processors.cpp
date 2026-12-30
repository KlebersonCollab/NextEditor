#include "platform/processors.h"
#include <windows.h>

namespace next {
namespace {

template <int Count, int Threads, auto Rule = LeftForThePerson>
consteval uint64_t LeftOf(int slowFirst = 0) {
    Core cores[Count];
    for (int i = 0; i < Count; ++i) cores[i] = {((1ull << Threads) - 1) << (i * Threads), i < slowFirst ? 0 : 1};
    return Rule(cores);
}

template <int Count, int Threads>
consteval uint64_t HalfOf(int slowFirst = 0) { return LeftOf<Count, Threads, HalfForThePerson>(slowFirst); }

// 16 and 8 cores of two processors, 6 of one, then the small ones.
static_assert(LeftOf<16, 2>() == 0b1111 && LeftOf<8, 2>() == 0b1111 && LeftOf<6, 1>() == 0b11 && LeftOf<4, 2>() == 0b1111);
static_assert(LeftOf<3, 2>() == 0b11 && LeftOf<4, 1>() == 0b1 && LeftOf<2, 2>() == 0b1 && LeftOf<2, 1>() == 0 && LeftOf<1, 2>() == 0);
// The slow cores come first in the list, and the person keeps two of the fast ones.
static_assert(LeftOf<12, 1>(4) == 0b110000);

// While the person is there: the first 16 of 32 processors, whole cores of an odd number, and with few what is left at all times.
static_assert(HalfOf<16, 2>() == 0xFFFF && HalfOf<8, 2>() == 0xFF && HalfOf<6, 1>() == 0b111 && HalfOf<3, 2>() == 0b11);
static_assert(HalfOf<2, 2>() == 0b1 && HalfOf<4, 1>() == 0b1 && HalfOf<2, 1>() == 0 && HalfOf<1, 2>() == 0);
// The fast ones first, and slow ones only when the fast ones are less than a half.
static_assert(HalfOf<12, 1>(4) == 0b1111110000 && HalfOf<12, 1>(8) == 0b111100000011);

} // namespace

std::vector<Core> CoresOfComputer() {
    std::vector<Core> cores;
    DWORD size = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &size);
    std::vector<unsigned char> bytes(size);
    if (GetActiveProcessorGroupCount() > 1 || !GetLogicalProcessorInformationEx(RelationProcessorCore, reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(bytes.data()), &size)) return cores;
    for (DWORD at = 0; at < size;) {
        const auto& each = *reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(bytes.data() + at);
        cores.push_back({each.Processor.GroupMask[0].Mask, each.Processor.EfficiencyClass});
        at += each.Size;
    }
    std::ranges::sort(cores, {}, &Core::processors);
    return cores;
}

} // namespace next
