#pragma once

#include <cstdio>
#include <filesystem>
#include <fstream>

#include "platform/pc/GlApi.hpp"
#include "platform/pc/shaderpack/GlslTranslator.hpp"
#include "platform/pc/shaderpack/ShaderPack.hpp"
#include "platform/pc/shaderpack/ShaderPackOptions.hpp"
#include "platform/pc/shaderpack/ShaderPreprocessor.hpp"

inline int RunShaderContinuationsRegression()
{
    const std::string condition = "#if defined A \\\n    && defined B\nselected_then\n#else\nselected_else\n#endif\n";
    const ShaderMacros aOnly{{"A", "1"}};
    const ShaderMacros aAndZeroB{{"A", "1"}, {"B", "0"}};
    if (ShaderPreprocessConditionals(condition, aOnly) != "\n\n\n\nselected_else\n\n")
    {
        std::printf("FAIL: B absent produced [%s]\n", ShaderPreprocessConditionals(condition, aOnly).c_str());
        return 70;
    }
    if (ShaderPreprocessConditionals(condition, aAndZeroB) != "\n\nselected_then\n\n\n\n") return 71;
    if (ShaderPreprocessConditionals("#if defined A && defined B\nyes\n#else\nno\n#endif\n", aOnly)
        != "\n\n\nno\n\n") return 72;

    const std::string nested = "#define VAL (2 + \\\r\n 3)\r\n#if 0\r\nwrong1\r\n"
        "#elif defined A \\\r\n && VAL == 5 \\\r\n && !defined C\r\n"
        "#if VAL > 4\r\nselected\r\n#else\r\nwrong2\r\n#endif\r\n#endif\r\n";
    const auto nestedOutput = ShaderPreprocessConditionals(nested, aOnly, true);
    if (nestedOutput.find(nested.substr(0, nested.find("#if 0"))) == std::string::npos
        || nestedOutput.find("selected") == std::string::npos || nestedOutput.find("wrong") != std::string::npos
        || std::count(nestedOutput.begin(), nestedOutput.end(), '\n') != 13) return 73;

    const std::filesystem::path root = "shader-continuations-fixture";
    std::filesystem::create_directories(root / "shaders");
    std::ofstream(root / "shaders/final.fsh", std::ios::binary)
        << "#version 330\n#include \"body.glsl\"\nvoid main() { gl_FragColor = vec4(VAL); }\n";
    std::ofstream(root / "shaders/body.glsl", std::ios::binary)
        << "#define VAL (0.3 + \\\r\n 0.4)\r\n#if defined A \\\r\n && defined B\r\n#error continued_source_line\r\n#endif\r\n";
    std::string error;
    auto pack = ShaderPack::Open(root, error);
    ShaderPack::Source source;
    if (!pack || !pack->LoadSource("final.fsh", source, true, error))
    {
        std::printf("FAIL: shader fixture %s\n", error.c_str());
        return 74;
    }
    if (source.files != std::vector<std::string>{"final.fsh", "body.glsl"}) return 75;
    ShaderPackOptions options;
    std::vector<std::string> errors;
    options.Discover(*pack, errors);
    if (!errors.empty()) return 76;
    for (const auto* macros : {&aOnly, &aAndZeroB})
    {
        GlslTranslator translator;
        const auto text = ShaderPreprocessConditionals(options.ApplyToSource(source.text), *macros, true);
        if (!translator.Parse(ShaderStage_Fragment, text, error)) return 77;
        const auto translated = translator.Emit(330, "", "", translator.Usage());
        const auto shader = Gl::CreateShader(Gl::FRAGMENT_SHADER);
        const auto* ptr = translated.c_str();
        Gl::ShaderSource(shader, 1, &ptr, nullptr);
        Gl::CompileShader(shader);
        GLint status = 0, length = 0;
        Gl::GetShaderiv(shader, Gl::COMPILE_STATUS, &status);
        Gl::GetShaderiv(shader, Gl::INFO_LOG_LENGTH, &length);
        std::string log(static_cast<size_t>(std::max(1, length)), '\0');
        Gl::GetShaderInfoLog(shader, length, nullptr, log.data());
        Gl::DeleteShader(shader);
        if (macros == &aOnly && !status)
        {
            std::printf("FAIL: shader compilation %s\n", log.c_str());
            return 78;
        }
        if (macros == &aAndZeroB)
        {
            std::printf("body.glsl:5 diagnostic: %s\n", log.c_str());
            if (status || log.find("continued_source_line") == std::string::npos
                || (log.find("1:5") == std::string::npos && log.find("1(5)") == std::string::npos)) return 79;
        }
    }
    std::puts("PASS: shader continuations, CRLF, nested elif, macro definitions, GLSL compile and include diagnostic");
    return 0;
}
