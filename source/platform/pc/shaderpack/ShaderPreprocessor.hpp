#ifndef PLATFORM_PC_SHADERPACK_SHADERPREPROCESSOR_HPP
#define PLATFORM_PC_SHADERPACK_SHADERPREPROCESSOR_HPP

#include <map>
#include <string>

typedef std::map<std::string, std::string> ShaderMacros;

// Join escaped newlines in directives and retain physical line numbering.
std::string ShaderSpliceDirectiveLines(const std::string& text);
std::string ShaderPreprocessConditionals(const std::string& text, ShaderMacros macros, bool keepDefines = false);
double ShaderEvaluateExpression(const std::string& expression, const ShaderMacros& macros);

#endif
