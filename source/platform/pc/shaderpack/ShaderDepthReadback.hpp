#ifndef PLATFORM_PC_SHADERPACK_SHADERDEPTHREADBACK_HPP
#define PLATFORM_PC_SHADERPACK_SHADERDEPTHREADBACK_HPP

#include "platform/pc/GlApi.hpp"

class ShaderDepthReadback
{
public:
    // Queue a pixel from the currently bound read framebuffer. A busy ring skips
    // the new sample instead of reusing a transfer still owned by the GPU.
    void Queue(int x, int y);
    bool Read(float& depth);
    void Release();

private:
    struct Slot
    {
        GLuint buffer = 0;
        GLsync fence = nullptr;
    };

    static constexpr unsigned int kSlotCount = 3;
    Slot mSlots[kSlotCount];
    unsigned int mHead = 0;
    unsigned int mCount = 0;
};

#endif
