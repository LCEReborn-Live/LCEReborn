#ifndef PLATFORM_PC_RANGEALLOCATOR_HPP
#define PLATFORM_PC_RANGEALLOCATOR_HPP

#include <cstddef>
#include <iterator>
#include <map>

// Best-fit allocator over a fixed range [0, capacity). It only does bookkeeping (no GL, no memory):
// the chunk arenas use it to hand out byte ranges of one big GPU buffer. Free ranges are kept in an
// offset-ordered map and merged with their neighbours on Free(), so a fully freed arena is one block again.
class RangeAllocator
{
public:
    explicit RangeAllocator(size_t capacity) : mCapacity(capacity), mUsed(0)
    {
        if (capacity != 0)
            mFree[0] = capacity;
    }

    // Returns false when no free block can hold 'size' bytes at the requested alignment (a power of two).
    bool Allocate(size_t size, size_t alignment, size_t& offset)
    {
        if (size == 0 || alignment == 0)
            return false;

        std::map<size_t, size_t>::iterator best = mFree.end();
        size_t bestWaste = 0;
        size_t bestStart = 0;
        for (std::map<size_t, size_t>::iterator it = mFree.begin(); it != mFree.end(); ++it)
        {
            size_t start = (it->first + alignment - 1) & ~(alignment - 1);
            size_t end = it->first + it->second;
            if (start >= end || end - start < size)
                continue;
            size_t waste = it->second - size;
            if (best == mFree.end() || waste < bestWaste)
            {
                best = it;
                bestWaste = waste;
                bestStart = start;
                if (waste == 0)
                    break;
            }
        }
        if (best == mFree.end())
            return false;

        size_t blockStart = best->first;
        size_t blockEnd = best->first + best->second;
        mFree.erase(best);
        if (bestStart > blockStart)
            mFree[blockStart] = bestStart - blockStart;
        if (bestStart + size < blockEnd)
            mFree[bestStart + size] = blockEnd - (bestStart + size);
        mUsed += size;
        offset = bestStart;
        return true;
    }

    void Free(size_t offset, size_t size)
    {
        if (size == 0)
            return;
        mUsed -= size;
        std::map<size_t, size_t>::iterator next = mFree.lower_bound(offset);
        if (next != mFree.begin())
        {
            std::map<size_t, size_t>::iterator previous = std::prev(next);
            if (previous->first + previous->second == offset)
            {
                offset = previous->first;
                size += previous->second;
                mFree.erase(previous);
            }
        }
        if (next != mFree.end() && offset + size == next->first)
        {
            size += next->second;
            mFree.erase(next);
        }
        mFree[offset] = size;
    }

    size_t Capacity() const { return mCapacity; }
    size_t Used() const { return mUsed; }
    bool Empty() const { return mUsed == 0; }
    size_t FreeBlocks() const { return mFree.size(); }
    size_t LargestFree() const
    {
        size_t largest = 0;
        for (std::map<size_t, size_t>::const_iterator it = mFree.begin(); it != mFree.end(); ++it)
            largest = it->second > largest ? it->second : largest;
        return largest;
    }

private:
    size_t mCapacity;
    size_t mUsed;
    std::map<size_t, size_t> mFree;
};


// Chunks are freed in bursts as the player moves, which empties whole arenas. Destroying and recreating
// a 32 MiB GL buffer costs a visible hitch, so a couple of empty arenas are kept as spares.
inline bool ShouldDestroyEmptyArena(size_t emptyArenas, size_t totalArenas, size_t spareArenas)
{
    return totalArenas > 1 && emptyArenas > spareArenas;
}

#endif
