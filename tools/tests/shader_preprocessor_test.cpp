#include "platform/pc/shaderpack/ShaderPreprocessor.hpp"

#include <iostream>
#include <string>

namespace
{
int checks = 0;
int failures = 0;

void Check(const char* name, const std::string& source, const ShaderMacros& macros, bool keepDefines,
           const std::string& expected)
{
    ++checks;
    const std::string actual = ShaderPreprocessConditionals(source, macros, keepDefines);
    if (actual != expected)
    {
        ++failures;
        std::cerr << "FAIL: " << name << "\nExpected:\n" << expected << "Actual:\n" << actual << '\n';
    }
}
}

int main()
{
    ShaderMacros macros;
    macros["A"] = "1";

    const std::string conditional = "#if defined(A) \\\n    && defined(B)\nTHEN\n#else\nELSE\n#endif\n";
    Check("continued condition rejects missing second macro", conditional, macros, true,
          "\n\n\n\nELSE\n\n");
    macros["B"] = "1";
    Check("continued condition accepts both macros", conditional, macros, true, "\n\nTHEN\n\n\n\n");
    macros.erase("B");

    Check("continued elif condition", "#if 0\nFIRST\n#elif defined(A) \\\n && defined(B)\nSECOND\n#else\nLAST\n#endif\n",
          macros, true, "\n\n\n\n\n\nLAST\n\n");
    Check("continued elif after taken branch", "#if 1\nFIRST\n#elif defined(A) \\\n && 1\nSECOND\n#endif\n",
          macros, true, "\nFIRST\n\n\n\n\n");
    Check("nested inactive continued condition", "#if 0\n#if 1 \\\n || 1\nHIDDEN\n#endif\n#else\nVISIBLE\n#endif\n",
          macros, true, "\n\n\n\n\n\nVISIBLE\n\n");

    const std::string definition = "#define COUNT (1 + \\\n 2 + \\\n 3)\n";
    const std::string useDefinition = "#if COUNT == 6\nMATCH\n#else\nWRONG\n#endif\n";
    Check("continued object macro is evaluated", definition + useDefinition, macros, false,
          "\n\n\n\nMATCH\n\n\n\n");
    Check("continued object macro is retained for GLSL", definition + useDefinition, macros, true,
          definition + "\nMATCH\n\n\n\n");
    Check("continued function macro is retained for GLSL", "#define MUL(x) ((x) * \\\n 2)\nfloat value = MUL(3.0);\n",
          macros, true, "#define MUL(x) ((x) * \\\n 2)\nfloat value = MUL(3.0);\n");
    Check("tokens splice without added whitespace", "#de\\\nfine EN\\\nABLED 1\n#if defined(EN\\\nABLED)\nMATCH\n#endif\n",
          macros, false, "\n\n\n\n\nMATCH\n\n");
    Check("continued undef", "#undef \\\n A\n#if defined(A)\nWRONG\n#else\nMATCH\n#endif\n", macros, false,
          "\n\n\n\n\nMATCH\n\n");

    Check("line comment applies after splicing", "#define X 1 // comment \\\n#define Y 1\n#if defined(Y)\nWRONG\n#else\nMATCH\n#endif\n",
          macros, false, "\n\n\n\n\nMATCH\n\n");
    Check("continued comment cannot start a conditional", "// comment \\\n#if 0\nVISIBLE\n", macros, true,
          "// comment \\\n#if 0\nVISIBLE\n");
    Check("continued comment inside expression", "#if 0 // comment \\\n || 1\nWRONG\n#else\nMATCH\n#endif\n", macros, true,
          "\n\n\n\nMATCH\n\n");
    Check("inactive source blanks all physical lines", "#if 0\nHIDDEN \\\n STILL_HIDDEN\n#else\nVISIBLE\n#endif\n", macros, true,
          "\n\n\n\nVISIBLE\n\n");

    Check("CRLF continuation", "#if defined(A) \\\r\n && defined(B)\r\nTHEN\r\n#else\r\nELSE\r\n#endif\r\n", macros, true,
          "\n\n\n\nELSE\r\n\n");
    Check("CRLF define retains original source", "#define X (1 + \\\r\n 2)\r\n#if X == 3\r\nMATCH\r\n#endif\r\n", macros, true,
          "#define X (1 + \\\r\n 2)\r\n\nMATCH\r\n\n");
    Check("continued directive at EOF", "#if defined(A) \\\n && 0", macros, true, "\n\n");
    Check("ordinary final line gains newline", "float value = 1.0;", macros, true, "float value = 1.0;\n");
    Check("backslash at EOF is not a continuation", "float value = 1.0;\\", macros, true, "float value = 1.0;\\\n");
    Check("empty source", "", macros, true, "");

    Check("multiline macro redefinition restores source position",
          "#line 10 7\n#define VALUE 1\n#define VALUE \\\n 2\nfloat diagnostic;\n", macros, true,
          "#line 10 7\n#define VALUE 1\n#undef VALUE\n#line 11 7\n#define VALUE \\\n 2\nfloat diagnostic;\n");
    Check("line count after removed continuation reaches later redefine",
          "#line 10 7\n#define VALUE 1\n#if 0 \\\n && 1\nHIDDEN\n#endif\n#define VALUE 2\n", macros, true,
          "#line 10 7\n#define VALUE 1\n\n\n\n\n#undef VALUE\n#line 15 7\n#define VALUE 2\n");
    Check("include source markers survive inactive branches",
          "#version 330\n#line 1 2\n#if 0 \\\n && 1\n#line 40 0\nHIDDEN\n#endif\nVISIBLE\n", macros, true,
          "#version 330\n#line 1 2\n\n\n#line 40 0\n\n\nVISIBLE\n");
    Check("property continuation is retained",
          "#if defined(A)\nprofile.QUALITY=shadowMapResolution:1024 \\\n waterQuality:1\n#endif\n", macros, false,
          "\nprofile.QUALITY=shadowMapResolution:1024 \\\n waterQuality:1\n\n");

    if (failures != 0)
    {
        std::cerr << failures << " of " << checks << " shader preprocessor checks failed\n";
        return 1;
    }
    std::cout << checks << " shader preprocessor checks passed\n";
    return 0;
}
