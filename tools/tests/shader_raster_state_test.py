#!/usr/bin/env python3
"""Compare the real renderer raster block with caching enabled/disabled, without a GPU.

Extracts the production cache key, raster block and state setters; extraction fails
if their source anchors change. A GL recorder supplies the external API only. This
tests state equivalence and redundant-call removal, not FPS or rendered images.
Requires Python 3 and a C++17 compiler (CXX, default c++); no third-party libraries.
"""

import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]
SOURCE = (ROOT / "source/platform/pc/Renderer.cpp").read_text()
PIPELINE = (ROOT / "source/platform/pc/shaderpack/ShaderPipeline.hpp").read_text()


def braced(source, anchor, semicolon=False):
    if source.count(anchor) != 1:
        raise AssertionError(f"Expected one source anchor: {anchor!r}")
    begin = source.index(anchor)
    opening = source.index("{", begin)
    # Preserve positions while excluding braces in comments/string literals.
    masked = re.sub(r'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"',
                    lambda match: " " * len(match[0]), source)
    depth = 0
    for index in range(opening, len(source)):
        depth += (masked[index] == "{") - (masked[index] == "}")
        if depth == 0:
            end = index + 1
            if semicolon:
                if source[end] != ";":
                    raise AssertionError(f"Expected semicolon after {anchor!r}")
                end += 1
            return source[begin:end]
    raise AssertionError(f"Unclosed source anchor: {anchor!r}")


prepare = braced(SOURCE, "bool Renderer::Device::PrepareDraw(")
start_anchor = "    bool bAlphaTarget = !mPackDraw && mTarget == RenderTarget_OrderIndependentAlpha;"
end_anchor = "\n    if (mPackDraw)\n    {\n        UseProgram(packProgram->name);"
assert prepare.count(start_anchor) == prepare.count(end_anchor) == 1
raster = prepare[prepare.index(start_anchor):prepare.index(end_anchor)]

# The standalone fixture does not execute clear or CBuff dispatch. Check their
# actual invalidation/eligibility hooks, so deleting one cannot silently pass.
clear = braced(SOURCE, "void Renderer::Clear(int flags)")
clear_reset = "mDevice->mTerrainRasterReady = false;"
assert clear.count(clear_reset) == 1
assert clear.rindex("mDevice->FlushPending(*this);") < clear.index(clear_reset) < clear.index("Gl::Scissor(")
cbuff = braced(SOURCE, "bool Renderer::CBuffCall(int id,")
assert "if (bApplyMatrix && IsGlThread())\n        mDevice->mTerrainRasterReady = false;" in cbuff
iggy = braced(SOURCE, "void Renderer::TEMP_PatchStateFromIggy()")
assert "mDevice->Invalidate();" in iggy
render = braced(SOURCE, "void Renderer::CommandBuffer::Render(")
assert "device->PrepareDraw(*renderer, context, !mRecordState)" in render

definitions = "\n".join([
    braced(SOURCE, "struct RenderSamplerState", True),
    braced(SOURCE, "struct Renderer::GpuState", True).replace("Renderer::GpuState", "GpuState", 1),
    braced(PIPELINE, "struct ShaderDrawTarget", True),
    braced(SOURCE, "enum RenderTarget", True),
    braced(SOURCE, "enum Capability", True),
    braced(SOURCE, "enum ColourMaskMode", True),
    braced(SOURCE, "GLenum CompareFunction("),
    braced(SOURCE, "GLenum BlendFunction("),
])
cache = braced(SOURCE, "    struct TerrainRasterState", True)
program = braced(SOURCE, "    struct Program\n", True)
methods = "\n".join(
    braced(SOURCE, anchor).replace("Renderer::Device::", "Device::", 1)
    for anchor in [
        "void Renderer::Device::Invalidate()",
        "void Renderer::Device::BindFramebuffer(",
        "void Renderer::Device::SetCapability(",
        "void Renderer::Device::SetColourMaskMode(",
        "void Renderer::Device::DrawScreenQuad(",
    ]
)

HARNESS = r'''
#include "platform/pc/GlApi.hpp"
#include "platform/pc/RenderShaders.hpp"
#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
using std::memcmp;
const int TEXTURE_STAGE_COUNT = 4;
const unsigned char CHANNEL_MASK_RGBA = 15;
@DEFINITIONS@

// Store effective GL state, including per-draw-buffer enable/write masks.
struct RecordedGl {
    std::map<std::string, std::vector<double>> state;
    unsigned calls = 0;
    unsigned viewports = 0;
    void Put(const std::string& name, std::initializer_list<double> values) {
        state[name] = values;
        ++calls;
    }
};
RecordedGl* activeGl;
void Capability(GLenum capability, bool enabled) {
    if (capability == Gl::BLEND) {
        for (int i = 0; i < 8; ++i)
            activeGl->state["blend" + std::to_string(i)] = {double(enabled)};
        ++activeGl->calls;
    } else activeGl->Put("cap" + std::to_string(capability), {double(enabled)});
}
namespace Gl {
#define DEFINE_GL(type, name, args) name##Function name = nullptr;
LCE_GL_FUNCTIONS(DEFINE_GL)
LCE_GL_OPTIONAL_FUNCTIONS(DEFINE_GL)
#undef DEFINE_GL
}
void InstallRecorder() {
    Gl::BindFramebuffer = [](GLenum, GLuint f) { activeGl->Put("framebuffer", {double(f)}); };
    Gl::Viewport = [](GLint x, GLint y, GLsizei w, GLsizei h) {
        activeGl->Put("viewport", {double(x), double(y), double(w), double(h)});
        ++activeGl->viewports;
    };
    Gl::Scissor = [](GLint x, GLint y, GLsizei w, GLsizei h) {
        activeGl->Put("scissor", {double(x), double(y), double(w), double(h)});
    };
    Gl::Enable = [](GLenum c) { Capability(c, true); };
    Gl::Disable = [](GLenum c) { Capability(c, false); };
    Gl::Disablei = [](GLenum c, GLuint i) {
        if (c != Gl::BLEND || i >= 8) throw std::runtime_error("Unexpected indexed capability");
        activeGl->Put("blend" + std::to_string(i), {0});
    };
    Gl::DepthFunc = [](GLenum f) { activeGl->Put("depthFunc", {double(f)}); };
    Gl::DepthMask = [](GLboolean m) { activeGl->Put("depthMask", {double(m)}); };
    Gl::StencilFunc = [](GLenum f, GLint r, GLuint m) {
        activeGl->Put("stencilFunc", {double(f), double(r), double(m)});
    };
    Gl::StencilOp = [](GLenum a, GLenum b, GLenum c) {
        activeGl->Put("stencilOp", {double(a), double(b), double(c)});
    };
    Gl::StencilMask = [](GLuint m) { activeGl->Put("stencilMask", {double(m)}); };
    Gl::CullFace = [](GLenum f) { activeGl->Put("cullFace", {double(f)}); };
    Gl::FrontFace = [](GLenum f) { activeGl->Put("frontFace", {double(f)}); };
    Gl::PolygonOffset = [](GLfloat a, GLfloat b) { activeGl->Put("offset", {a, b}); };
    Gl::BlendFuncSeparate = [](GLenum a, GLenum b, GLenum c, GLenum d) {
        activeGl->Put("blendFunc", {double(a), double(b), double(c), double(d)});
    };
    Gl::BlendFunc = [](GLenum a, GLenum b) { Gl::BlendFuncSeparate(a, b, a, b); };
    Gl::BlendColor = [](GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
        activeGl->Put("blendColor", {r, g, b, a});
    };
    Gl::ColorMaski = [](GLuint i, GLboolean r, GLboolean g, GLboolean b, GLboolean a) {
        activeGl->Put("colorMask" + std::to_string(i), {double(r), double(g), double(b), double(a)});
    };
    Gl::ColorMask = [](GLboolean r, GLboolean g, GLboolean b, GLboolean a) {
        for (int i = 0; i < 8; ++i)
            activeGl->state["colorMask" + std::to_string(i)] = {double(r), double(g), double(b), double(a)};
        ++activeGl->calls;
    };
    Gl::Uniform4f = [](GLint, GLfloat, GLfloat, GLfloat, GLfloat) {};
    Gl::Uniform1f = [](GLint, GLfloat) {};
    Gl::DrawArrays = [](GLenum, GLint, GLsizei) {};
}

struct Input {
    GpuState gpu = {};
    ShaderDrawTarget target;
    GLuint program = 31;
    int width = 1280, height = 720;
    bool pack = false, shadow = false, alpha = false, cacheAllowed = true;
};
struct Device {
@PROGRAM@
@CACHE@
    int mTarget, mWidth, mHeight;
    GLuint mMainFramebuffer = 11, mAlphaFramebuffer = 12;
    bool mPackDraw, mTerrainRasterReady, mCacheValid;
    TerrainRasterState mTerrainRasterState;
    GLuint mCurrentFramebuffer, mCurrentProgram, mCurrentVertexArray;
    GLuint mCurrentTexture[RENDER_LIGHT_TEXTURE_UNIT + 1];
    GLuint mCurrentSampler[RENDER_LIGHT_TEXTURE_UNIT + 1];
    int mCapabilities[6], mColourMaskMode, mBoundVertexConstantCount;
    unsigned char mColourMask;
    bool mPixelConstantsBound;
    void* mBoundConstantContext;
    GLuint mEmptyVertexArray = 0;
    Device() { Invalidate(); }
    void Invalidate();
    void BindFramebuffer(GLuint);
    void SetCapability(int, GLenum, bool);
    void SetColourMaskMode(int, unsigned char);
    void DrawScreenQuad(int, int, const float*, float, float);
    const Program& GetProgram(int, int) { static Program p = {1, -1, -1, -1}; return p; }
    void UseProgram(GLuint p) { mCurrentProgram = p; }
    void BindVertexArray(GLuint v) { mCurrentVertexArray = v; }
    void Apply(Input input, bool enabled) {
        GpuState& gpu = input.gpu;
        ShaderDrawTarget packTarget = input.target;
        struct Linked { GLuint name; } linked{input.program};
        const Linked* packProgram = &linked;
        mPackDraw = input.pack;
        mWidth = input.width;
        mHeight = input.height;
        mTarget = input.alpha ? RenderTarget_OrderIndependentAlpha : RenderTarget_Main;
        bool bShadowDraw = mPackDraw && input.shadow;
        bool cacheTerrainRaster = enabled && input.cacheAllowed;
        // Model only the external FBO bind performed by PrepareTargets, which
        // still runs before the extracted block on every shaderpack draw.
        if (mPackDraw) Gl::BindFramebuffer(Gl::FRAMEBUFFER, packTarget.framebuffer);
@RASTER@
    }
};
@METHODS@

unsigned steps = 0;
struct Pair {
    Device baseline, cached;
    RecordedGl reference, optimized;
    void Draw(const Input& input, bool expectReuse, const std::string& label) {
        activeGl = &reference;
        baseline.Apply(input, false);
        const unsigned before = optimized.viewports;
        activeGl = &optimized;
        cached.Apply(input, true);
        if (reference.state != optimized.state)
            throw std::runtime_error("GL state mismatch: " + label);
        if ((optimized.viewports == before) != expectReuse)
            throw std::runtime_error("Unexpected raster reuse: " + label);
        ++steps;
    }
    template<typename Mutation> void External(Mutation mutate) {
        activeGl = &reference; mutate(baseline);
        activeGl = &optimized; mutate(cached);
    }
};

Input Base(int mode) {
    Input input;
    input.pack = mode == 1 || mode == 2;
    input.shadow = mode == 2;
    input.alpha = mode == 3;
    input.gpu.mVertexShader = RenderVertexShader_Terrain;
    input.gpu.mPixelShader = RenderPixelShader_Terrain;
    input.gpu.mDepthTest = true;
    input.gpu.mDepthWrite = true;
    input.gpu.mDepthFunc = 3;
    input.gpu.mStencilFunc = 7;
    input.gpu.mStencilCompareMask = 255;
    input.gpu.mStencilWriteMask = 255;
    input.gpu.mCullBack = true;
    input.gpu.mFrontFaceCCW = true;
    input.gpu.mBlendEnable = true;
    input.gpu.mBlendSource = 4;
    input.gpu.mBlendDestination = 5;
    input.gpu.mColourMask = 15;
    input.gpu.mViewport[2] = 1280;
    input.gpu.mViewport[3] = 720;
    input.gpu.mScissor[2] = 1280;
    input.gpu.mScissor[3] = 720;
    input.target.framebuffer = mode == 2 ? 19 : 17;
    input.target.width = mode == 2 ? 1024 : 1920;
    input.target.height = mode == 2 ? 1024 : 1080;
    input.target.blendOverride = true;
    input.target.blendEnable = true;
    input.target.blend[0] = Gl::SRC_ALPHA;
    input.target.blend[1] = Gl::ONE_MINUS_SRC_ALPHA;
    input.target.blend[2] = Gl::ONE;
    input.target.blend[3] = Gl::ZERO;
    input.target.bufferBlendOff = 2;
    return input;
}
template<typename Mutation> void Change(int mode, const char* label, Mutation mutate, bool repeatHit = true) {
    Pair pair;
    Input input = Base(mode);
    pair.Draw(input, false, "prime");
    pair.Draw(input, true, "repeat");
    mutate(input);
    pair.Draw(input, false, label);
    pair.Draw(input, repeatHit, label);
}

int main() {
    InstallRecorder();
    for (int mode = 0; mode < 4; ++mode) {
#define CHANGE(field, value) Change(mode, #field, [](Input& n) { n.field = value; })
        CHANGE(gpu.mDepthTest, false); CHANGE(gpu.mDepthWrite, false); CHANGE(gpu.mDepthFunc, 6);
        CHANGE(gpu.mStencilFunc, 1); CHANGE(gpu.mStencilReference, 19);
        CHANGE(gpu.mStencilCompareMask, 127); CHANGE(gpu.mStencilWriteMask, 0);
        CHANGE(gpu.mCullBack, false); CHANGE(gpu.mFrontFaceCCW, false);
        CHANGE(gpu.mPolygonOffsetScale, 0.5f); CHANGE(gpu.mPolygonOffsetBias, 1.0f);
        CHANGE(gpu.mBlendEnable, false); CHANGE(gpu.mBlendSource, 1); CHANGE(gpu.mBlendDestination, 0);
        CHANGE(gpu.mColourMask, 8); CHANGE(gpu.mPixelShader, RenderPixelShader_TerrainForceLod);
        CHANGE(width, 1024); CHANGE(height, 768);
        for (int component = 0; component < 4; ++component) {
            Change(mode, "blend color", [=](Input& n) { n.gpu.mBlendColour[component] = 0.25f; });
            Change(mode, "viewport", [=](Input& n) { n.gpu.mViewport[component] += 7; });
            Change(mode, "scissor", [=](Input& n) { n.gpu.mScissor[component] += 9; });
        }
        Change(mode, "non-terrain", [](Input& n) { n.gpu.mVertexShader = RenderVertexShader_Entity; }, false);
        Change(mode, "recorded-state buffer", [](Input& n) { n.cacheAllowed = false; }, false);
        if (mode == 1 || mode == 2) {
            CHANGE(program, 55); CHANGE(target.framebuffer, 29);
            CHANGE(target.width, 512); CHANGE(target.height, 512);
            CHANGE(target.blendOverride, false); CHANGE(target.blendEnable, false);
            CHANGE(target.bufferBlendOff, 4);
            Change(mode, "shadow transition", [](Input& n) { n.shadow = !n.shadow; });
            for (int factor = 0; factor < 4; ++factor)
                Change(mode, "pack blend factor", [=](Input& n) { n.target.blend[factor] = Gl::DST_COLOR; });
        } else {
            Change(mode, "OIT transition", [](Input& n) { n.alpha = !n.alpha; });
            CHANGE(pack, true);
        }
#undef CHANGE
        Pair pair;
        Input input = Base(mode);
        pair.Draw(input, false, "prime invalidation sequence");
        pair.Draw(input, true, "unchanged raster");
        // Shader-only inputs must not accidentally become raster cache gates.
        input.gpu.mAlphaTestOn = true; input.gpu.mAlphaReference = 0.25f;
        input.gpu.mPixelTexture[0] = 99; input.gpu.mVertexTexture = 101;
        input.gpu.mPixelSampler[0].mMagLinear = 1;
        pair.Draw(input, true, "per-draw shader/texture changes");
        pair.External([](Device& d) { d.Invalidate(); });
        pair.Draw(input, false, "pipeline invalidation");
        pair.Draw(input, true, "reuse after invalidation");
        pair.External([](Device& d) { d.BindFramebuffer(999); });
        pair.Draw(input, false, "external framebuffer");
        pair.External([](Device& d) { d.SetCapability(Capability_DepthTest, Gl::DEPTH_TEST, false); });
        pair.Draw(input, false, "external capability");
        pair.External([](Device& d) { d.SetColourMaskMode(ColourMaskMode_Main, 0); });
        pair.Draw(input, false, "external write mask");
        pair.External([](Device& d) {
            const float quad[4] = {};
            d.DrawScreenQuad(RenderVertexShader_ScreenQuad, RenderPixelShader_Copy, quad, 1, 1);
        });
        pair.Draw(input, false, "screen pass");
        Input other = input;
        other.gpu.mVertexShader = RenderVertexShader_Entity;
        pair.Draw(other, false, "intervening entity");
        pair.Draw(input, false, "terrain after entity");
        pair.Draw(input, true, "terrain reuse restored");
        const unsigned originalCalls = pair.reference.calls;
        const unsigned cachedCalls = pair.optimized.calls;
        for (int i = 0; i < 64; ++i) pair.Draw(input, true, "terrain run");
        const unsigned referenceRun = pair.reference.calls - originalCalls;
        const unsigned cachedRun = pair.optimized.calls - cachedCalls;
        if (cachedRun >= referenceRun) throw std::runtime_error("No raster-call reduction");
        std::cout << "mode " << mode << ": 64 terrain draws, raster/FBO calls "
                  << referenceRun << " -> " << cachedRun << '\n';
    }
    std::cout << "PASS: " << steps << " raster-state comparisons; no GPU/FPS benchmark\n";
}
'''

for name, value in {
    "DEFINITIONS": definitions, "PROGRAM": program, "CACHE": cache,
    "RASTER": raster, "METHODS": methods,
}.items():
    token = f"@{name}@"
    assert HARNESS.count(token) == 1
    HARNESS = HARNESS.replace(token, value)

with tempfile.TemporaryDirectory(prefix="shader-raster-test-") as directory:
    source = Path(directory) / "raster.cpp"
    binary = Path(directory) / ("raster-test.exe" if os.name == "nt" else "raster-test")
    source.write_text(HARNESS)
    compiler = shlex.split(os.environ.get("CXX", "c++"))
    subprocess.run(compiler + ["-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
                              "-I", str(ROOT / "source"), str(source), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True, timeout=30)
