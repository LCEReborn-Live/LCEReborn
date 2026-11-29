#pragma once

#include <cstdio>
#include <filesystem>
#include <fstream>

#include "platform/pc/Renderer.hpp"
#include "platform/pc/shaderpack/ShaderPackManager.hpp"
#include "platform/pc/shaderpack/ShaderPipeline.hpp"

inline ShaderWorldState ShaderTestWorld()
{
    ShaderWorldState state;
    for (int i = 0; i < 16; i += 5)
        state.view[i] = state.projection[i] = 1;
    state.cameraY = state.eyeY = 80;
    state.fogColor[0] = .3f;
    state.fogColor[1] = .5f;
    state.fogColor[2] = .7f;
    return state;
}

inline int RunShaderTextureFixture(bool compute)
{
    auto& manager = ShaderPackManager::Get();
    manager.Initialise();
    const std::string name = compute ? "compute-fixture" : "sampler-fixture";
    const auto folder = manager.PacksFolder() / name / "shaders";
    std::filesystem::create_directories(folder);
    std::ofstream(folder / "shaders.properties")
        << "customTexture.colortex4=/wrong.raw TEXTURE_3D RGBA8 1 1 1 RGBA UNSIGNED_BYTE\n"
        << "texture.composite.colortex4=/right.raw TEXTURE_2D RGBA8 1 1 RGBA UNSIGNED_BYTE\n"
        << "customTexture.one=/wrong.raw TEXTURE_1D R8 1 RED UNSIGNED_BYTE\n"
        << "texture.composite.one=/signed.raw TEXTURE_1D R8I 1 RED_INTEGER BYTE\n"
        << "customTexture.three=/unsigned.raw TEXTURE_3D R8UI 1 1 1 RED_INTEGER UNSIGNED_BYTE\n"
        << (compute ? "image.result=rendered RGBA RGBA8 UNSIGNED_BYTE true false 1 1\n" : "");
    const unsigned char red[] = {255, 0, 0, 255}, green[] = {0, 255, 0, 255};
    std::ofstream(folder / "wrong.raw", std::ios::binary).write(reinterpret_cast<const char*>(red), 4);
    std::ofstream(folder / "right.raw", std::ios::binary).write(reinterpret_cast<const char*>(green), 4);
    std::ofstream(folder / "signed.raw", std::ios::binary).put(17);
    std::ofstream(folder / "unsigned.raw", std::ios::binary).put(41);
    std::ofstream(folder / "final.vsh") << "#version 130\nvoid main(){ gl_Position=ftransform(); }\n";
    if (compute)
        std::ofstream(folder / "composite.csh")
            << "#version 430\nlayout(local_size_x=1) in;\n"
            "const ivec3 workGroups=ivec3(1,1,1);\n"
            "layout(rgba8) uniform writeonly image2D result;\n"
            "uniform sampler2D colortex4;\n"
            "void main(){ imageStore(result,ivec2(0),texture2D(colortex4,vec2(0.5))*gl_Fog.color); }\n";
    std::ofstream(folder / "final.fsh") << "#version 130\nuniform sampler2D colortex4;\n"
        "uniform isampler1D one; uniform usampler3D three;\n"
        << (compute ? "uniform sampler2D rendered;\n" : "")
        << "void main(){ bool ok = texelFetch(one,0,0).r==17 && texelFetch(three,ivec3(0),0).r==41u; "
        << "gl_FragColor=ok ? texelFetch(" << (compute ? "rendered" : "colortex4")
        << ",ivec2(0),0) : vec4(1,0,0,1); }\n";

    if (!manager.SelectPack(name)) return 90;
    manager.EditSettings().enableShaders = true;
    auto& pipe = ShaderPipeline::Get();
    pipe.RequestReload();
    auto state = ShaderTestWorld();

    GLuint fbo = 0, texture = 0;
    Gl::GenFramebuffers(1, &fbo);
    Gl::GenTextures(1, &texture);
    Gl::BindTexture(Gl::TEXTURE_2D, texture);
    Gl::TexImage2D(Gl::TEXTURE_2D, 0, Gl::RGBA8, 64, 64, 0, Gl::RGBA, Gl::UNSIGNED_BYTE, nullptr);
    Gl::BindFramebuffer(Gl::FRAMEBUFFER, fbo);
    Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0, Gl::TEXTURE_2D, texture, 0);
    Gl::BindFramebuffer(Gl::FRAMEBUFFER, 0);
    if (!pipe.BeginWorld(state, 64, 64)) return 91;
    pipe.EndWorld(fbo, 64, 64);
    Gl::BindFramebuffer(Gl::FRAMEBUFFER, fbo);
    unsigned char pixel[4] = {};
    Gl::ReadPixels(32, 32, 1, 1, Gl::RGBA, Gl::UNSIGNED_BYTE, pixel);
    Gl::BindFramebuffer(Gl::FRAMEBUFFER, 0);
    Gl::DeleteFramebuffers(1, &fbo);
    Gl::DeleteTextures(1, &texture);
    for (const auto& error : pipe.Errors()) std::puts(error.c_str());
    const bool succeeded = pipe.Errors().empty();
    pipe.Shutdown();
    std::printf("Texture fixture result: %d %d %d %d\n", pixel[0], pixel[1], pixel[2], pixel[3]);
    const int greenValue = compute ? 128 : 255;
    if (!succeeded || pixel[0] > 2 || std::abs(pixel[1] - greenValue) > 2 || pixel[2] > 2) return 92;
    if (compute)
        std::puts("PASS: compute legacy texture sampling and fog flow into final pass");
    std::puts("PASS: GLSL sampler uses the matching texture target and numeric format");
    return 0;
}

inline int RunShaderSamplerRegression() { return RunShaderTextureFixture(false); }
inline int RunShaderComputeRegression() { return RunShaderTextureFixture(true); }

inline int RunRepresentativeShaderPack()
{
    const char* source = std::getenv("LCE_TEST_SHADERPACK");
    if (!source) return 93;
    auto& manager = ShaderPackManager::Get();
    manager.Initialise();
    const auto path = std::filesystem::u8path(source);
    std::string error;
    std::string name = path.filename().u8string();
    if (!std::filesystem::exists(manager.PacksFolder() / name) && !manager.InstallPack(path, name, error))
    {
        std::printf("Failed to install test pack: %s\n", error.c_str());
        return 94;
    }
    if (!manager.SelectPack(name)) return 95;
    manager.EditSettings().enableShaders = true;
    auto& pipe = ShaderPipeline::Get();
    auto state = ShaderTestWorld();
    for (int frame = 0; frame < 4; ++frame)
    {
        state.dimension = frame >= 2 ? -1 : 0;
        state.worldTime = frame == 0 ? 6000 : 18000;
        state.rainStrength = frame == 1 ? .8f : 0;
        state.screenBrightness = frame == 1 ? .8f : .25f;
        state.nightVision = frame == 1 ? 1.f : 0.f;
        if (frame != 1) pipe.RequestReload();
        const int width = frame == 0 ? 320 : 480;
        if (!pipe.BeginWorld(state, width, 240))
        {
            for (const auto& message : pipe.Errors()) std::puts(message.c_str());
            return 96;
        }
        pipe.EndWorld(0, width, 240);
        std::printf("Pack %s: dimension %d frame %d size %dx240, %zu diagnostics\n",
                    name.c_str(), state.dimension, frame, width, pipe.Errors().size());
        for (const auto& message : pipe.Errors()) std::puts(message.c_str());
        if (!pipe.Errors().empty()) return 97;
    }
    gRenderer->StartFrame();
    gRenderer->SetLayout(Renderer::ELayout_Screen);
    gRenderer->StateSetViewport(C4JRender::eViewportType_TopHalf);
    if (gRenderer->ShaderBeginWorld(state)) return 98;
    gRenderer->StateSetViewport(C4JRender::eViewportType_FullScreen);
    if (!gRenderer->ShaderBeginWorld(state)) return 99;
    gRenderer->ShaderEndWorld();

    if (manager.SelectPack("missing-test-shader-pack")) return 100;
    pipe.RequestReload();
    if (pipe.BeginWorld(state, 320, 240)) return 101;
    if (!manager.SelectPack(name)) return 102;
    pipe.RequestReload();
    if (!pipe.BeginWorld(state, 320, 240)) return 103;
    pipe.EndWorld(0, 320, 240);

    manager.SelectPack(ShaderSettings::kPackOff);
    pipe.RequestReload();
    if (pipe.BeginWorld(state, 320, 240)) return 104;
    pipe.Shutdown();
    std::puts("PASS: shader pack loads, resizes, reloads and recovers; split viewport rejects shaders");
    return 0;
}
