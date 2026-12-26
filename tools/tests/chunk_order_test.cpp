// Tests for the coarse front-to-back chunk ordering helpers. No GL needed.
#include <algorithm>
#include <cstdio>
#include <vector>

#include "game/client/render/ChunkOrder.hpp"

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
    // distance bands
    CHECK(ChunkDistanceBand(0.0, 24.0, 16) == 0);
    CHECK(ChunkDistanceBand(-5.0, 24.0, 16) == 0);
    CHECK(ChunkDistanceBand(23.0 * 23.0, 24.0, 16) == 0);
    CHECK(ChunkDistanceBand(25.0 * 25.0, 24.0, 16) == 1);
    CHECK(ChunkDistanceBand(48.1 * 48.1, 24.0, 16) == 2);
    CHECK(ChunkDistanceBand(1.0e12, 24.0, 16) == 15);     // far chunks clamp to the last band
    CHECK(ChunkDistanceBand(100.0, 24.0, 1) == 0);
    CHECK(ChunkDistanceBand(100.0, 0.0, 16) == 0);

    // stable sort: bands ascending, order inside a band untouched, nothing lost or duplicated
    unsigned int seed = 7;
    auto next = [&]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
    for (int round = 0; round < 500; ++round)
    {
        size_t count = next() % 400;
        std::vector<int> items(count);
        std::vector<unsigned char> bands(count);
        for (size_t index = 0; index < count; ++index)
        {
            items[index] = static_cast<int>(index) | static_cast<int>((next() % 64) << 24);  // arbitrary payload
            bands[index] = static_cast<unsigned char>(next() % 16);
        }
        std::vector<int> original = items;
        std::vector<unsigned char> originalBands = bands;
        StableSortByBand(items, bands, 16);
        CHECK(items.size() == count);

        // reference: std::stable_sort on (band, original position)
        std::vector<size_t> order(count);
        for (size_t index = 0; index < count; ++index)
            order[index] = index;
        std::stable_sort(order.begin(), order.end(),
                         [&](size_t a, size_t b) { return originalBands[a] < originalBands[b]; });
        for (size_t index = 0; index < count; ++index)
            CHECK(items[index] == original[order[index]]);
    }

    // degenerate inputs are left alone
    std::vector<int> one = {5};
    StableSortByBand(one, {3}, 16);
    CHECK(one.size() == 1 && one[0] == 5);
    std::vector<int> mismatched = {3, 2, 1};
    StableSortByBand(mismatched, {0, 1}, 16);  // size mismatch: no reordering, no crash
    CHECK(mismatched[0] == 3 && mismatched[2] == 1);

    // near chunks really come first
    std::vector<int> chunks = {10, 11, 12, 13};
    std::vector<unsigned char> chunkBands = {5, 0, 3, 0};
    StableSortByBand(chunks, chunkBands, 16);
    CHECK(chunks[0] == 11 && chunks[1] == 13 && chunks[2] == 12 && chunks[3] == 10);

    std::printf("Chunk order test passed\n");
    return 0;
}
