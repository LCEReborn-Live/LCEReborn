#include "platform/Platform.hpp"
#if LCE_PLATFORM_WIIU || LCE_PLATFORM_SWITCH
#include "game/ui/UILiveAvatar.hpp"
#include "game/ui/UIScene.hpp"
#include "game/core/BufferedImage.hpp"
#include "platform/pc/PcLiveBridge.hpp"
#if LCE_PLATFORM_PC && !LCE_PLATFORM_SWITCH
#include <memory>
#endif
#if LCE_PLATFORM_WIIU || LCE_PLATFORM_SWITCH
#include "platform/wiiu/WiiULiveCosmetics.hpp"
#endif
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <vector>
#include <png.h>
namespace {
struct FacePng
{
#if LCE_PLATFORM_PC && !LCE_PLATFORM_SWITCH
    unsigned char bytes[8192];
#else
    unsigned char bytes[512];
#endif
    size_t size;
};

void WriteFacePng(png_structp png, png_bytep bytes, png_size_t size)
{
    FacePng& output = *static_cast<FacePng*>(png_get_io_ptr(png));
    if (size > sizeof(output.bytes) - output.size)
        png_error(png, "Face PNG is too large");
    std::memcpy(output.bytes + output.size, bytes, size);
    output.size += size;
}

bool EncodeFace(unsigned char* rgba, int size, FacePng& output)
{
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (png == NULL) return false;
    png_infop info = png_create_info_struct(png);
    if (info == NULL || setjmp(png_jmpbuf(png)))
    {
        png_destroy_write_struct(&png, &info);
        return false;
    }
    png_set_write_fn(png, &output, WriteFacePng, NULL);
    png_set_IHDR(png, info, size, size, 8, PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    for (int row = 0; row < size; ++row)
        png_write_row(png, rgba + row * size * 4);
    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    return true;
}
#if !LCE_PLATFORM_WIIU && !LCE_PLATFORM_SWITCH
bool ReadSkin(const std::wstring& name, std::vector<unsigned char>& data)
{
    FILE* file = PcLiveBridge::Open(name.c_str(), L"rb");
    if (file == NULL) return false;
    if (std::fseek(file, 0, SEEK_END) != 0)
    {
        std::fclose(file);
        return false;
    }
    const long length = std::ftell(file);
    if (length <= 0 || length > 512 * 1024 || std::fseek(file, 0, SEEK_SET) != 0)
    {
        std::fclose(file);
        return false;
    }
    data.resize(static_cast<size_t>(length));
    const bool ok = std::fread(&data[0], 1, data.size(), file) == data.size();
    std::fclose(file);
    return ok;
}
#endif
}
#if LCE_PLATFORM_PC && !LCE_PLATFORM_SWITCH
namespace
{
std::unique_ptr<BufferedImage> DecodeLiveAvatarPng(const unsigned char* bytes, std::size_t length, bool thumbnail)
{
    if (!bytes || length == 0 || length > (thumbnail ? 8192 : 512 * 1024))
        return nullptr;
    png_image image = {};
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&image, bytes, length))
        return nullptr;
    const unsigned int width = image.width, height = image.height;
    if (thumbnail ? width != 32 || height != 32 : width != 64 || (height != 32 && height != 64))
    {
        png_image_free(&image);
        return nullptr;
    }
    image.format = PNG_FORMAT_RGBA;
    unsigned char rgba[64 * 64 * 4];
    if (!png_image_finish_read(&image, nullptr, rgba, 0, nullptr))
    {
        png_image_free(&image);
        return nullptr;
    }
    png_image_free(&image);
    auto decoded = std::make_unique<BufferedImage>(width, height, 1);
    int* pixels = decoded->getData();
    for (unsigned int i = 0; i < width * height; ++i)
    {
        pixels[i] = static_cast<int>((static_cast<unsigned int>(rgba[i * 4 + 3]) << 24) |
            (static_cast<unsigned int>(rgba[i * 4]) << 16) |
            (static_cast<unsigned int>(rgba[i * 4 + 1]) << 8) | rgba[i * 4 + 2]);
    }
    return decoded;
}
}

bool DecodeLiveFace(const unsigned char* bytes, std::size_t length, const std::string& revision, BufferedImage& face)
{
    if (face.getWidth() != 32 || face.getHeight() != 32)
        return false;
    const bool thumbnail = !revision.empty() && revision[0] == 'p';
    auto image = DecodeLiveAvatarPng(bytes, length, thumbnail);
    if (!image)
        return false;
    if (thumbnail)
    {
        std::memcpy(face.getData(), image->getData(), 32 * 32 * sizeof(int));
        return true;
    }
    const int* skin = image->getData();
    int* pixels = face.getData();
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x)
        {
            const int row = 64 * (8 + y / 4);
            const unsigned int base = skin[row + 8 + x / 4];
            const unsigned int hat = skin[row + 40 + x / 4];
            const unsigned int alpha = hat >> 24;
            const unsigned int baseWeight = ((base >> 24) * (255 - alpha) + 127) / 255;
            const unsigned int combined = alpha + baseWeight;
            unsigned int pixel = combined << 24;
            if (combined)
            {
                for (int shift = 0; shift <= 16; shift += 8)
                {
                    const unsigned int channel =
                        (((hat >> shift) & 255) * alpha + ((base >> shift) & 255) * baseWeight + combined / 2) / combined;
                    pixel |= channel << shift;
                }
            }
            pixels[y * 32 + x] = static_cast<int>(pixel);
        }
    return true;
}
#endif

std::wstring RegisterLiveFaceIcon(UIScene& scene, unsigned int id, const std::string& revision)
{
    std::vector<unsigned char> bytes;
#if LCE_PLATFORM_WIIU || LCE_PLATFORM_SWITCH
    (void)revision;
    std::string skinRevision;
    const std::string* png = WiiULiveCosmetics::AvatarSkin(id, skinRevision);
    if (png == NULL) return std::wstring();
#else
    const std::string& skinRevision = revision;
#endif
    wchar_t textureName[96];
    std::swprintf(textureName, 96, L"LiveFace_%llx_%u_%ls",
        static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(&scene)), id,
        std::wstring(skinRevision.begin(), skinRevision.end()).c_str());
    if (scene.hasRegisteredSubstitutionTexture(textureName)) return textureName;

#if LCE_PLATFORM_WIIU || LCE_PLATFORM_SWITCH
    bytes.assign(png->begin(), png->end());
#else
    wchar_t fileName[64];
    std::swprintf(fileName, 64, L"friend-%u.skin.png", id);
    if (!ReadSkin(fileName, bytes)) return std::wstring();
#endif
#if LCE_PLATFORM_PC && !LCE_PLATFORM_SWITCH
    BufferedImage face(32, 32, 1);
    if (!DecodeLiveFace(bytes.data(), bytes.size(), revision, face)) return std::wstring();
    if (!revision.empty() && revision[0] == 'p')
    {
        unsigned char* textureBytes = new unsigned char[bytes.size()];
        std::memcpy(textureBytes, bytes.data(), bytes.size());
        scene.registerSubstitutionTexture(textureName, textureBytes, static_cast<unsigned int>(bytes.size()), true);
        return textureName;
    }
    std::vector<unsigned char> rgba(32 * 32 * 4);
    for (int pixel = 0; pixel < 32 * 32; ++pixel)
    {
        const unsigned int argb = static_cast<unsigned int>(face.getData()[pixel]);
        rgba[pixel * 4 + 0] = static_cast<unsigned char>(argb >> 16);
        rgba[pixel * 4 + 1] = static_cast<unsigned char>(argb >> 8);
        rgba[pixel * 4 + 2] = static_cast<unsigned char>(argb);
        rgba[pixel * 4 + 3] = static_cast<unsigned char>(argb >> 24);
    }
    constexpr int size = 32;
#else
    BufferedImage skin(&bytes[0], static_cast<unsigned int>(bytes.size()));
    if (skin.getData() == NULL || skin.getWidth() < 64 || skin.getHeight() < 16) return std::wstring();
    arrayWithLength<int> base(64, false), hat(64, false);
    skin.getRGB(8, 8, 8, 8, base, 0, 8, 0);
    skin.getRGB(40, 8, 8, 8, hat, 0, 8, 0);
    std::vector<unsigned char> rgba(8 * 8 * 4);
    for (int pixel = 0; pixel < 64; ++pixel)
    {
        const unsigned int under = static_cast<unsigned int>(base[pixel]);
        const unsigned int over = static_cast<unsigned int>(hat[pixel]);
        const unsigned int alpha = over >> 24;
        const unsigned int underAlpha = under >> 24;
        const unsigned int outAlpha = alpha + (underAlpha * (255 - alpha) + 127) / 255;
        unsigned int channels[3] = {(under >> 16) & 255, (under >> 8) & 255, under & 255};
        const unsigned int top[3] = {(over >> 16) & 255, (over >> 8) & 255, over & 255};
        if (outAlpha != 0)
            for (int channel = 0; channel < 3; ++channel)
                channels[channel] = (top[channel] * alpha + channels[channel] * underAlpha * (255 - alpha) / 255
                                     + outAlpha / 2) / outAlpha;
        rgba[pixel * 4 + 0] = static_cast<unsigned char>(channels[0]);
        rgba[pixel * 4 + 1] = static_cast<unsigned char>(channels[1]);
        rgba[pixel * 4 + 2] = static_cast<unsigned char>(channels[2]);
        rgba[pixel * 4 + 3] = static_cast<unsigned char>(outAlpha);
    }

    constexpr int size = 8;
#endif
    FacePng output = {};
    if (!EncodeFace(rgba.data(), size, output)) return std::wstring();
    unsigned char* textureBytes = new unsigned char[output.size];
    std::memcpy(textureBytes, output.bytes, output.size);
    scene.registerSubstitutionTexture(textureName, textureBytes, static_cast<unsigned int>(output.size), true);
    return textureName;
}
#endif
