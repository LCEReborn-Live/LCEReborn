#include "platform/pc/shaderpack/ShaderDepthReadback.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

void ShaderDepthReadback::Queue(int x, int y)
{
    if (mCount == kSlotCount)
        return;

    Slot& slot = mSlots[(mHead + mCount) % kSlotCount];
    if (slot.buffer == 0)
    {
        Gl::GenBuffers(1, &slot.buffer);
        if (slot.buffer == 0)
            return;
        Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, slot.buffer);
        Gl::BufferData(Gl::PIXEL_PACK_BUFFER, sizeof(float), nullptr, Gl::STREAM_READ);
    }
    else
        Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, slot.buffer);

    Gl::ReadPixels(x, y, 1, 1, Gl::DEPTH_COMPONENT, Gl::FLOAT, nullptr);
    slot.fence = Gl::FenceSync(Gl::SYNC_GPU_COMMANDS_COMPLETE, 0);
    Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, 0);
    if (slot.fence == nullptr)
    {
        // Never map or reuse a transfer whose completion cannot be checked.
        Gl::DeleteBuffers(1, &slot.buffer);
        slot.buffer = 0;
        return;
    }
    ++mCount;
}

bool ShaderDepthReadback::Read(float& depth)
{
    bool updated = false;
    while (mCount != 0)
    {
        Slot& slot = mSlots[mHead];
        GLenum status = Gl::ClientWaitSync(slot.fence, 0, 0);
        if (status == Gl::TIMEOUT_EXPIRED)
            break;

        if (status == Gl::ALREADY_SIGNALED || status == Gl::CONDITION_SATISFIED)
        {
            Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, slot.buffer);
            void* mapped = Gl::MapBufferRange(Gl::PIXEL_PACK_BUFFER, 0, sizeof(float), Gl::MAP_READ_BIT);
            if (mapped != nullptr)
            {
                float sample;
                std::memcpy(&sample, mapped, sizeof(sample));
                if (Gl::UnmapBuffer(Gl::PIXEL_PACK_BUFFER) && std::isfinite(sample))
                {
                    depth = std::max(0.0f, std::min(sample, 1.0f));
                    updated = true;
                }
            }
            Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, 0);
        }
        else
        {
            Gl::DeleteBuffers(1, &slot.buffer);
            slot.buffer = 0;
        }

        Gl::DeleteSync(slot.fence);
        slot.fence = nullptr;
        mHead = (mHead + 1) % kSlotCount;
        --mCount;
    }
    return updated;
}

void ShaderDepthReadback::Release()
{
    for (Slot& slot : mSlots)
    {
        if (slot.fence != nullptr)
            Gl::DeleteSync(slot.fence);
        if (slot.buffer != 0)
            Gl::DeleteBuffers(1, &slot.buffer);
        slot = Slot();
    }
    mHead = 0;
    mCount = 0;
}
