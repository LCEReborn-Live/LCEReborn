#pragma once
#include <string>
class UIScene;
std::wstring RegisterLiveFaceIcon(UIScene& scene, unsigned int id, const std::string& revision);
#if LCE_PLATFORM_PC && !LCE_PLATFORM_SWITCH
#include <cstddef>
class BufferedImage;
bool DecodeLivePackFace(const unsigned char* bytes, std::size_t length, BufferedImage& face);
#endif
