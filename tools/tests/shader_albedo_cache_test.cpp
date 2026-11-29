#include "platform/pc/shaderpack/ShaderAlbedoBaker.hpp"
#include "platform/pc/Log.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <type_traits>
#include <unordered_set>
#include <vector>

// This runs the real cache and bake control flow with GL calls replaced. It does
// not validate shader output or measure GPU rendering time.
namespace
{
unsigned int sCalls = 0;
unsigned int sDraws = 0;
unsigned int sMipmaps = 0;
GLuint sNextName = 100;
bool sComplete = true;
bool sCompile = true;
std::unordered_set<GLuint> sTextures;

void Check(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::abort();
    }
}

template <typename Function>
struct DefaultGl;

template <typename Result, typename... Args>
struct DefaultGl<Result(LCE_GL_APIENTRY*)(Args...)>
{
    static Result LCE_GL_APIENTRY Call(Args...)
    {
        ++sCalls;
        if constexpr (!std::is_void<Result>::value)
            return Result();
    }
};

GLuint LCE_GL_APIENTRY CreateShader(GLenum)
{
    ++sCalls;
    return sNextName++;
}

GLuint LCE_GL_APIENTRY CreateProgram()
{
    ++sCalls;
    return sNextName++;
}

void LCE_GL_APIENTRY ShaderStatus(GLuint, GLenum, GLint* status)
{
    ++sCalls;
    *status = sCompile ? 1 : 0;
}

void LCE_GL_APIENTRY Generate(GLsizei count, GLuint* names)
{
    ++sCalls;
    for (GLsizei i = 0; i < count; ++i)
        names[i] = sNextName++;
}

void LCE_GL_APIENTRY GenerateTextures(GLsizei count, GLuint* names)
{
    Generate(count, names);
    for (GLsizei i = 0; i < count; ++i)
        sTextures.insert(names[i]);
}

void LCE_GL_APIENTRY DeleteTextures(GLsizei count, const GLuint* names)
{
    ++sCalls;
    for (GLsizei i = 0; i < count; ++i)
        Check(sTextures.erase(names[i]) == 1, "texture deleted twice or not allocated");
}

GLenum LCE_GL_APIENTRY FramebufferStatus(GLenum)
{
    ++sCalls;
    return sComplete ? Gl::FRAMEBUFFER_COMPLETE : 0;
}

void LCE_GL_APIENTRY Draw(GLenum mode, GLint first, GLsizei count)
{
    ++sCalls;
    Check(mode == Gl::TRIANGLE_STRIP && first == 0 && count == 4, "bake draws the expected quad");
    ++sDraws;
}

void LCE_GL_APIENTRY Mipmap(GLenum)
{
    ++sCalls;
    ++sMipmaps;
}

ShaderAlbedoRequest Material(unsigned int variant = 0)
{
    ShaderAlbedoRequest request;
    request.layers = 2;
    request.textures[0] = 1;
    request.textures[1] = 2 + variant;
    request.versions[0] = request.versions[1] = 1;
    request.sizes[0][0] = request.sizes[0][1] = 16;
    request.sizes[1][0] = request.sizes[1][1] = 16;
    for (int i = 0; i < 4; ++i)
        request.colours[0][i] = request.colours[1][i] = request.diffuse[i] = 1.0f;
    return request;
}

GLuint Bake(ShaderAlbedoBaker& baker, const ShaderAlbedoRequest& request, unsigned long long frame)
{
    bool changed = false;
    const unsigned int beforeDraws = sDraws;
    const unsigned int beforeMipmaps = sMipmaps;
    const GLuint texture = baker.Resolve(request, frame, changed);
    Check(texture != 0 && changed, "cache miss returns a baked texture and invalidates state");
    Check(sDraws == beforeDraws + 1 && sMipmaps == beforeMipmaps + 1, "cache miss bakes exactly once");
    return texture;
}

void Hit(ShaderAlbedoBaker& baker, const ShaderAlbedoRequest& request, unsigned long long frame, GLuint expected)
{
    bool changed = true;
    const unsigned int calls = sCalls;
    Check(baker.Resolve(request, frame, changed) == expected, "cache hit returns the matching texture");
    Check(!changed && sCalls == calls, "cache hit makes no GL calls and preserves state");
}

void TestVersionsAndKeys()
{
    ShaderAlbedoBaker baker;
    const ShaderAlbedoRequest material = Material();
    const GLuint original = Bake(baker, material, 1);
    Hit(baker, material, 2, original);

    ShaderAlbedoRequest updated = material;
    for (int i = 0; i < 4; ++i)
    {
        ++updated.versions[i];
        Check(Bake(baker, updated, 3) == original, "version-only change reuses its texture");
        Hit(baker, updated, 3, original);
    }
    Check(Bake(baker, material, 4) == original, "returning to an older version rebakes rather than returning stale data");

    std::vector<ShaderAlbedoRequest> variants(7, material);
    variants[0].mode = ShaderAlbedoMode_ChangeColour;
    variants[1].layers = 3;
    variants[2].textures[3] = 9;
    variants[3].sizes[3][1] = 32;
    variants[4].colours[3][3] = 0.25f;
    variants[5].diffuse[3] = 0.75f;
    variants[6].mask[7][3] = 0.5f;
    std::vector<GLuint> names;
    for (const ShaderAlbedoRequest& request : variants)
    {
        const GLuint texture = Bake(baker, request, 5);
        Check(texture != original, "each material key field distinguishes a cache entry");
        names.push_back(texture);
    }
    for (std::size_t i = 0; i < variants.size(); ++i)
        Hit(baker, variants[i], 6, names[i]);
    Hit(baker, material, 6, original);
    baker.Release();
    Check(sTextures.empty(), "release destroys all cached textures");
}

void TestFloatBits()
{
    ShaderAlbedoBaker baker;
    ShaderAlbedoRequest request = Material();
    request.diffuse[0] = 0.0f;
    const GLuint positive = Bake(baker, request, 1);
    request.diffuse[0] = -0.0f;
    Check(Bake(baker, request, 1) != positive, "signed zero retains distinct float bits");
    const unsigned int nanBits = 0x7fc00001u;
    static_assert(sizeof(nanBits) == sizeof(request.diffuse[0]), "32-bit float test");
    std::memcpy(&request.diffuse[0], &nanBits, sizeof(nanBits));
    const GLuint nanTexture = Bake(baker, request, 1);
    Hit(baker, request, 2, nanTexture);
    const unsigned int otherNanBits = 0x7fc00002u;
    std::memcpy(&request.diffuse[0], &otherNanBits, sizeof(otherNanBits));
    Check(Bake(baker, request, 2) != nanTexture, "distinct NaN payloads do not alias");
    baker.Release();
}

void TestTrimAndCapacity()
{
    ShaderAlbedoBaker baker;
    const GLuint old = Bake(baker, Material(0), 1);
    const GLuint kept = Bake(baker, Material(1), 2);
    Hit(baker, Material(1), 500, kept);
    baker.Trim(601);
    Check(sTextures.count(old) == 1, "trim keeps the exact unused-frame boundary");
    baker.Trim(602);
    Check(sTextures.count(old) == 0 && sTextures.count(kept) == 1, "trim removes only expired entries");
    Hit(baker, Material(1), 602, kept);
    Check(Bake(baker, Material(0), 602) != old, "evicted request is baked again");
    baker.Release();

    std::vector<GLuint> names;
    for (unsigned int i = 0; i < 512; ++i)
        names.push_back(Bake(baker, Material(i), 1));
    for (unsigned int i = 0; i < 512; ++i)
        Hit(baker, Material(i), 1, names[i]);
    Hit(baker, Material(0), 2, names[0]);
    Bake(baker, Material(512), 2);
    Check(sTextures.size() == 2, "capacity trim retains entries used in the current frame");
    Hit(baker, Material(0), 2, names[0]);
    baker.Release();
    Check(sTextures.empty(), "capacity trim and release leave no textures behind");
}

void TestFailures()
{
    ShaderAlbedoBaker baker;
    bool changed = true;
    ShaderAlbedoRequest invalid;
    const unsigned int calls = sCalls;
    Check(baker.Resolve(invalid, 1, changed) == 0 && !changed && sCalls == calls,
          "missing base texture returns without changing GL state");

    ShaderAlbedoRequest request = Material();
    const GLuint original = Bake(baker, request, 1);
    ++request.versions[0];
    sComplete = false;
    Check(baker.Resolve(request, 2, changed) == 0 && changed, "failed rebake reports failure and invalidates state");
    Check(sTextures.count(original) == 0, "failed rebake deletes its unusable texture");
    Check(baker.Resolve(Material(1), 2, changed) == 0, "failure on a new material also reports failure");
    Check(sTextures.empty(), "failed new bakes do not leak textures");
    sComplete = true;
    const GLuint recovered = Bake(baker, request, 3);
    Hit(baker, request, 4, recovered);
    baker.Release();

    sCompile = false;
    Check(baker.Resolve(request, 5, changed) == 0 && changed, "shader compilation failure is reported");
    const unsigned int failedCalls = sCalls;
    Check(baker.Resolve(request, 6, changed) == 0 && sCalls == failedCalls, "failed program is not repeatedly compiled");
    sCompile = true;
    baker.Release();
    Bake(baker, request, 7);
    baker.Release();
    Check(sTextures.empty(), "release resets failure state and cleans recovered resources");
}

void TestIndexedCompaction()
{
    ShaderAlbedoBaker baker;
    std::vector<GLuint> names;
    for (unsigned int i = 0; i < 128; ++i)
        names.push_back(Bake(baker, Material(i), 1));
    for (unsigned int i = 1; i < 128; i += 2)
        Hit(baker, Material(i), 500, names[i]);
    baker.Trim(602);
    Check(sTextures.size() == 64, "compaction retains a large cache with relocated entries");
    for (unsigned int i = 1; i < 128; i += 2)
        Hit(baker, Material(i), 602, names[i]);

    ShaderAlbedoRequest updated = Material(63);
    ++updated.versions[2];
    Check(Bake(baker, updated, 602) == names[63], "indexed version change reuses the relocated texture");
    bool changed = false;
    ++updated.versions[2];
    sComplete = false;
    Check(baker.Resolve(updated, 603, changed) == 0 && changed, "indexed rebake failure invalidates the entry");
    sComplete = true;
    const GLuint recovered = Bake(baker, updated, 603);
    Check(recovered != names[63], "failed indexed texture is replaced");
    baker.Trim(603);
    Hit(baker, updated, 604, recovered);
    for (unsigned int i = 1; i < 128; i += 2)
    {
        if (i != 63)
            Hit(baker, Material(i), 604, names[i]);
    }
    baker.Release();
    Check(sTextures.empty(), "indexed compaction and failure recovery leave no textures behind");
}

void Benchmark(unsigned int materialCount)
{
    ShaderAlbedoBaker baker;
    std::vector<ShaderAlbedoRequest> requests;
    for (unsigned int i = 0; i < materialCount; ++i)
    {
        requests.push_back(Material(i));
        Bake(baker, requests.back(), 1);
    }
    const unsigned int before = sCalls;
    const unsigned int iterations = 2000000;
    unsigned int checksum = 0;
    const auto start = std::chrono::steady_clock::now();
    for (unsigned int i = 0; i < iterations; ++i)
    {
        bool changed = true;
        checksum += baker.Resolve(requests[(i * 73u) % requests.size()], 2, changed);
    }
    const auto stop = std::chrono::steady_clock::now();
    const double ns = std::chrono::duration<double, std::nano>(stop - start).count() / iterations;
    Check(sCalls == before, "benchmark contains cache hits only");
    std::printf("%u-material cache hits: %.1f ns/resolve; %u iterations; checksum %u (GL mocked).\n",
                materialCount, ns, iterations, checksum);
    baker.Release();
}
}

namespace Gl
{
#define DEFINE_MOCK(returnType, name, parameters) name##Function name = &DefaultGl<name##Function>::Call;
LCE_GL_FUNCTIONS(DEFINE_MOCK)
LCE_GL_OPTIONAL_FUNCTIONS(DEFINE_MOCK)
#undef DEFINE_MOCK
}

void Logger::Write(LogLevel, const char*, ...) const {}

int main(int argc, char** argv)
{
    Gl::CreateShader = CreateShader;
    Gl::CreateProgram = CreateProgram;
    Gl::GetShaderiv = ShaderStatus;
    Gl::GetProgramiv = ShaderStatus;
    Gl::GenFramebuffers = Generate;
    Gl::GenVertexArrays = Generate;
    Gl::GenSamplers = Generate;
    Gl::GenTextures = GenerateTextures;
    Gl::DeleteTextures = DeleteTextures;
    Gl::CheckFramebufferStatus = FramebufferStatus;
    Gl::DrawArrays = Draw;
    Gl::GenerateMipmap = Mipmap;

    TestVersionsAndKeys();
    TestFloatBits();
    TestTrimAndCapacity();
    TestFailures();
    TestIndexedCompaction();
    std::puts("Albedo cache tests passed: hits, key fields, float bits, version rebakes, indexed compaction and failures.");
    if (argc > 1 && std::strcmp(argv[1], "--benchmark") == 0)
    {
        for (unsigned int count : {1u, 8u, 64u, 512u})
            Benchmark(count);
    }
    return 0;
}
