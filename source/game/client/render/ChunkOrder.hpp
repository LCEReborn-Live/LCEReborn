#ifndef GAME_CLIENT_RENDER_CHUNKORDER_HPP
#define GAME_CLIENT_RENDER_CHUNKORDER_HPP

#include <cmath>
#include <cstddef>
#include <vector>

// Coarse front-to-back ordering for opaque chunk draws.
//
// Chunks are normally drawn in grid order, so a far chunk is often shaded before the nearer one that later
// hides it. With expensive shader-pack fragment shaders that is a lot of wasted work. Sorting by distance
// lets the depth test reject hidden fragments before they are shaded (this is what Sodium does too).
//
// A full sort would also scatter chunks across the shared vertex arenas and add buffer switches, so the sort
// is by distance *band* and stable: chunks inside one band keep their original relative order.

inline int ChunkDistanceBand(double distanceSq, double bandSize, int bandCount)
{
    if (!(distanceSq > 0.0) || bandCount <= 1 || bandSize <= 0.0)
        return 0;
    double band = std::sqrt(distanceSq) / bandSize;
    if (band >= static_cast<double>(bandCount - 1))
        return bandCount - 1;
    return static_cast<int>(band);
}

// Stable counting sort: reorders 'items' so lower bands come first; 'bands' is parallel to 'items'.
inline void StableSortByBand(std::vector<int>& items, const std::vector<unsigned char>& bands, int bandCount)
{
    const size_t count = items.size();
    if (count < 2 || bands.size() != count || bandCount < 2)
        return;
    std::vector<size_t> start(static_cast<size_t>(bandCount) + 1, 0);
    for (size_t index = 0; index < count; ++index)
        ++start[static_cast<size_t>(bands[index]) + 1];
    for (int band = 0; band < bandCount; ++band)
        start[static_cast<size_t>(band) + 1] += start[static_cast<size_t>(band)];
    std::vector<int> sorted(count);
    for (size_t index = 0; index < count; ++index)
        sorted[start[bands[index]]++] = items[index];
    items.swap(sorted);
}

#endif
