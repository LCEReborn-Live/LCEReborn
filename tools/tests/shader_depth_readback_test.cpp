#include "platform/pc/shaderpack/ShaderDepthReadback.hpp"

#include <cassert>
#include <cstdio>
#include <limits>
#include <map>
#include <vector>

struct __GLsync
{
    GLuint buffer;
    GLenum status = Gl::TIMEOUT_EXPIRED;
};

namespace Gl
{
#define DEFINE_GL(returnType, name, parameters) name##Function name = nullptr;
LCE_GL_FUNCTIONS(DEFINE_GL)
LCE_GL_OPTIONAL_FUNCTIONS(DEFINE_GL)
#undef DEFINE_GL
}

namespace
{
GLuint nextBuffer = 1;
GLuint boundBuffer = 0;
std::map<GLuint, float> buffers;
std::vector<GLsync> fences;
float nextDepth = 0.0f;
unsigned int reads = 0;
unsigned int maps = 0;
bool fenceFails = false;
bool mapFails = false;
bool unmapFails = false;

void LCE_GL_APIENTRY GenBuffers(GLsizei count, GLuint* names)
{
    for (int i = 0; i < count; ++i)
    {
        names[i] = nextBuffer++;
        buffers[names[i]] = 0.0f;
    }
}

void LCE_GL_APIENTRY DeleteBuffers(GLsizei count, const GLuint* names)
{
    for (int i = 0; i < count; ++i)
        assert(buffers.erase(names[i]) == 1);
}

void LCE_GL_APIENTRY BindBuffer(GLenum target, GLuint name)
{
    assert(target == Gl::PIXEL_PACK_BUFFER);
    boundBuffer = name;
}

void LCE_GL_APIENTRY BufferData(GLenum target, GLsizeiptr size, const void*, GLenum usage)
{
    assert(target == Gl::PIXEL_PACK_BUFFER && size == sizeof(float) && usage == Gl::STREAM_READ);
    assert(buffers.count(boundBuffer) == 1);
}

void LCE_GL_APIENTRY ReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void* data)
{
    assert(x == 4 && y == 5 && width == 1 && height == 1);
    assert(format == Gl::DEPTH_COMPONENT && type == Gl::FLOAT && data == nullptr);
    buffers.at(boundBuffer) = nextDepth;
    ++reads;
}

GLsync LCE_GL_APIENTRY FenceSync(GLenum condition, GLbitfield flags)
{
    assert(condition == Gl::SYNC_GPU_COMMANDS_COMPLETE && flags == 0);
    if (fenceFails)
        return nullptr;
    GLsync fence = new __GLsync{boundBuffer};
    fences.push_back(fence);
    return fence;
}

GLenum LCE_GL_APIENTRY ClientWaitSync(GLsync fence, GLbitfield flags, GLuint64 timeout)
{
    assert(flags == 0 && timeout == 0);
    return fence->status;
}

void LCE_GL_APIENTRY DeleteSync(GLsync fence)
{
    for (auto& pending : fences)
    {
        if (pending == fence)
        {
            pending = nullptr;
            delete fence;
            return;
        }
    }
    assert(false);
}

void* LCE_GL_APIENTRY MapBufferRange(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access)
{
    assert(target == Gl::PIXEL_PACK_BUFFER && offset == 0 && length == sizeof(float) && access == Gl::MAP_READ_BIT);
    for (GLsync fence : fences)
    {
        if (fence != nullptr && fence->buffer == boundBuffer)
            assert(fence->status == Gl::ALREADY_SIGNALED || fence->status == Gl::CONDITION_SATISFIED);
    }
    ++maps;
    return mapFails ? nullptr : &buffers.at(boundBuffer);
}

GLboolean LCE_GL_APIENTRY UnmapBuffer(GLenum target)
{
    assert(target == Gl::PIXEL_PACK_BUFFER);
    return !unmapFails;
}

void SignalAll(GLenum status = Gl::CONDITION_SATISFIED)
{
    for (GLsync fence : fences)
        if (fence != nullptr)
            fence->status = status;
}

void CheckReleased()
{
    assert(buffers.empty());
    for (GLsync fence : fences)
        assert(fence == nullptr);
}
}

int main()
{
    Gl::GenBuffers = GenBuffers;
    Gl::DeleteBuffers = DeleteBuffers;
    Gl::BindBuffer = BindBuffer;
    Gl::BufferData = BufferData;
    Gl::ReadPixels = ReadPixels;
    Gl::FenceSync = FenceSync;
    Gl::ClientWaitSync = ClientWaitSync;
    Gl::DeleteSync = DeleteSync;
    Gl::MapBufferRange = MapBufferRange;
    Gl::UnmapBuffer = UnmapBuffer;

    ShaderDepthReadback readback;
    float depth = 1.0f;
    assert(!readback.Read(depth));
    for (int i = 0; i < 3; ++i)
    {
        nextDepth = 0.25f * (i + 1);
        readback.Queue(4, 5);
    }
    assert(reads == 3 && buffers.size() == 3);
    readback.Queue(4, 5);
    assert(reads == 3);
    assert(!readback.Read(depth) && depth == 1.0f && maps == 0);

    fences[0]->status = Gl::ALREADY_SIGNALED;
    assert(readback.Read(depth) && depth == 0.25f && maps == 1);
    nextDepth = 0.125f;
    readback.Queue(4, 5);
    assert(reads == 4 && buffers.size() == 3);
    SignalAll();
    assert(readback.Read(depth) && depth == 0.125f && maps == 4);
    assert(boundBuffer == 0);

    for (float sample : {-1.0f, 2.0f})
    {
        nextDepth = sample;
        readback.Queue(4, 5);
        SignalAll();
        assert(readback.Read(depth) && depth == (sample < 0.0f ? 0.0f : 1.0f));
    }
    nextDepth = std::numeric_limits<float>::quiet_NaN();
    readback.Queue(4, 5);
    SignalAll();
    assert(!readback.Read(depth) && depth == 1.0f);

    nextDepth = 0.5f;
    readback.Queue(4, 5);
    SignalAll();
    mapFails = true;
    assert(!readback.Read(depth) && depth == 1.0f);
    mapFails = false;
    readback.Queue(4, 5);
    SignalAll();
    unmapFails = true;
    assert(!readback.Read(depth) && depth == 1.0f);
    unmapFails = false;

    readback.Queue(4, 5);
    SignalAll(Gl::WAIT_FAILED);
    unsigned int beforeMaps = maps;
    assert(!readback.Read(depth) && maps == beforeMaps);
    fenceFails = true;
    readback.Queue(4, 5);
    assert(!readback.Read(depth));
    fenceFails = false;

    // Unload/resize also release incomplete transfers; a new world starts clean.
    readback.Queue(4, 5);
    readback.Release();
    CheckReleased();
    assert(!readback.Read(depth));
    readback.Release();
    nextDepth = 0.375f;
    readback.Queue(4, 5);
    SignalAll();
    assert(readback.Read(depth) && depth == 0.375f);
    readback.Release();
    CheckReleased();
    std::puts("Shader depth readback: ready/busy ring, ordering, failures and lifecycle passed");
}
