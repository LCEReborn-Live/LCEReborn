// Randomised test for RangeAllocator against a per-unit occupancy model. No GL needed.
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "platform/pc/RangeAllocator.hpp"

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            std::printf("FAIL line %d: %s\n", __LINE__, #condition);                                                   \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

int main()
{
    const size_t kUnit = 64;
    const size_t kUnits = 4096;  // 256 KiB arena, 64-byte units like terrain quads
    RangeAllocator allocator(kUnit * kUnits);
    std::vector<int> owner(kUnits, 0);  // 0 = free, otherwise allocation id
    struct Live { size_t offset, size; int id; };
    std::vector<Live> live;
    unsigned int seed = 12345;
    auto next = [&]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
    int nextId = 1;
    size_t failures = 0, successes = 0;

    for (int step = 0; step < 200000; ++step)
    {
        bool doAlloc = live.empty() || (next() % 100) < 55;
        if (doAlloc)
        {
            size_t units = 1 + next() % 40;
            size_t offset = 0;
            if (allocator.Allocate(units * kUnit, kUnit, offset))
            {
                CHECK(offset % kUnit == 0);
                CHECK(offset + units * kUnit <= kUnit * kUnits);
                for (size_t u = 0; u < units; ++u)
                {
                    CHECK(owner[offset / kUnit + u] == 0);  // never hands out an occupied unit
                    owner[offset / kUnit + u] = nextId;
                }
                live.push_back({offset, units * kUnit, nextId++});
                ++successes;
            }
            else
            {
                ++failures;
                // a failure is only legal if the model has no free run that large
                size_t run = 0, best = 0;
                for (size_t u = 0; u < kUnits; ++u)
                {
                    run = owner[u] == 0 ? run + 1 : 0;
                    best = run > best ? run : best;
                }
                CHECK(best < units);
            }
        }
        else
        {
            size_t index = next() % live.size();
            Live victim = live[index];
            live[index] = live.back();
            live.pop_back();
            for (size_t u = 0; u < victim.size / kUnit; ++u)
            {
                CHECK(owner[victim.offset / kUnit + u] == victim.id);
                owner[victim.offset / kUnit + u] = 0;
            }
            allocator.Free(victim.offset, victim.size);
        }
        if (step % 5000 == 0)
        {
            size_t used = 0;
            for (int o : owner)
                used += o != 0 ? kUnit : 0;
            CHECK(used == allocator.Used());
        }
    }

    // free everything: must coalesce back to one block spanning the whole arena
    for (const Live& item : live)
        allocator.Free(item.offset, item.size);
    CHECK(allocator.Empty());
    CHECK(allocator.FreeBlocks() == 1);
    CHECK(allocator.LargestFree() == kUnit * kUnits);
    size_t offset = 7;
    CHECK(allocator.Allocate(kUnit * kUnits, kUnit, offset) && offset == 0);
    CHECK(!allocator.Allocate(kUnit, kUnit, offset));  // full
    allocator.Free(0, kUnit * kUnits);

    // alignment: odd free start must be rounded up and the skipped bytes stay allocatable
    RangeAllocator aligned(1000);
    size_t a = 0, b = 0, c = 0;
    CHECK(aligned.Allocate(10, 1, a) && a == 0);
    CHECK(aligned.Allocate(64, 64, b) && b == 64);
    CHECK(aligned.Allocate(54, 1, c) && c == 10);  // the 54-byte gap before the aligned block is reused
    CHECK(!RangeAllocator(0).Allocate(1, 1, a));
    CHECK(!aligned.Allocate(0, 1, a));

    // spare-arena policy: keep up to `spare` empty arenas, never destroy the only arena
    CHECK(!ShouldDestroyEmptyArena(1, 1, 2));
    CHECK(!ShouldDestroyEmptyArena(1, 5, 2));
    CHECK(!ShouldDestroyEmptyArena(2, 5, 2));
    CHECK(ShouldDestroyEmptyArena(3, 5, 2));
    CHECK(ShouldDestroyEmptyArena(2, 4, 1));
    CHECK(!ShouldDestroyEmptyArena(5, 1, 0));

    std::printf("Range allocator test passed (%zu allocations, %zu refused while fragmented)\n", successes, failures);
    return 0;
}
