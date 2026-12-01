#include "game/core/BufferedImage.hpp"
#include "game/core/DLCPack.hpp"
#include "game/ui/UILiveAvatar.hpp"
#include "platform/pc/PcPlayerProfiles.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <png.h>
#include <vector>

static int RunPackAvatarRegression()
{
#define CHECK_AVATAR(condition) do { if (!(condition)) { std::printf("FAIL: %s\n", #condition); return 1; } } while (false)
    const auto folder = std::filesystem::current_path() / "avatar-session";
    _putenv_s("LCE_LIVE_DIR", folder.string().c_str());
    PcPlayerProfile profile;
    profile.uuid = "22222222222222222222222222222222";
    profile.accountId = "42";
    profile.live = true;
    const auto account = folder / "accounts" / profile.uuid;
    std::filesystem::create_directories(account);
    PcAssignProfile(0, &profile);

    // Load an original-format skin through the DLC registry. Give the front overlay
    // a distinct colour so the test exercises compositing as well as the base face.
    constexpr unsigned int skinId = 0x800000f2u;
    const auto path = CMinecraftApp::getSkinPathFromId(skinId);
    auto* pack = new DLCPack(L"Avatar regression");
    auto* skin = pack->addFile(DLCManager::eDLCType_Skin, path);
    gApp.mDLCManager.addPack(pack);
    const auto pngPath = folder / "test-skin.png";
    png_image image = {};
    image.version = PNG_IMAGE_VERSION;
    image.width = 64;
    image.height = 64;
    image.format = PNG_FORMAT_RGBA;
    std::vector<unsigned char> pixels(64 * 64 * 4, 0);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 32; ++x)
        {
            pixels[(y * 64 + x) * 4] = 230;
            pixels[(y * 64 + x) * 4 + 3] = 255;
        }
    // Mark the top and visible side independently of the front.
    for (int i = 0; i < 8 * 8; ++i)
    {
        const int top = ((i / 8) * 64 + 8 + i % 8) * 4;
        const int side = ((8 + i / 8) * 64 + i % 8) * 4;
        pixels[top] = pixels[side] = 0;
        pixels[top + 2] = 255;
        pixels[side + 1] = pixels[side + 2] = 255;
    }
    for (int y = 8; y < 16; ++y)
        for (int x = 41; x < 48; ++x)
        {
            pixels[(y * 64 + x) * 4 + 1] = 255;
            pixels[(y * 64 + x) * 4 + 3] = 255;
        }
    FILE* output = _wfopen(pngPath.c_str(), L"wb");
    CHECK_AVATAR(output);
    const bool encoded = png_image_write_to_stdio(&image, output, 0, pixels.data(), 0, NULL, NULL, NULL) != 0;
    std::fclose(output);
    CHECK_AVATAR(encoded);
    std::ifstream input(pngPath, std::ios::binary);
    const std::vector<unsigned char> skinBytes((std::istreambuf_iterator<char>(input)), {});
    auto* data = new unsigned char[skinBytes.size()];
    std::copy(skinBytes.begin(), skinBytes.end(), data);
    skin->addData(data, static_cast<unsigned int>(skinBytes.size()));

    GameSettings::SetPlayerSkin(0, skinId, true);
    const auto avatarPath = account / "local-avatar.png";
    BufferedImage face(32, 32, 1);
    {
        std::ifstream avatar(avatarPath, std::ios::binary);
        const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(avatar)), {});
        CHECK_AVATAR(!bytes.empty());
        CHECK_AVATAR(DecodeLiveFace(bytes.data(), bytes.size(), "p1", face));
        CHECK_AVATAR(!DecodeLiveFace(bytes.data(), 16, "p1", face));
    }
    const auto isFrontOnly = [](BufferedImage& image)
    {
        int front = 0, overlay = 0, top = 0, side = 0;
        for (int i = 0; i < 32 * 32; ++i)
        {
            const unsigned int pixel = static_cast<unsigned int>(image.getData()[i]);
            if ((pixel >> 24) < 200) continue;
            const unsigned int r = (pixel >> 16) & 255, g = (pixel >> 8) & 255, b = pixel & 255;
            if (r > 100 && g < 50 && b < 50) ++front;
            if (r < 50 && g > 100 && b < 50) ++overlay;
            if (r < 50 && g < 50 && b > 100) ++top;
            if (r < 50 && g > 100 && b > 100) ++side;
        }
        return front > 5 && overlay > 5 && top == 0 && side == 0;
    };
    CHECK_AVATAR(isFrontOnly(face));
    CHECK_AVATAR(DecodeLiveFace(skinBytes.data(), skinBytes.size(), "1", face));
    CHECK_AVATAR(isFrontOnly(face));
    CHECK_AVATAR(!DecodeLiveFace(skinBytes.data(), 16, "1", face));
    GameSettings::SetPlayerSkin(0, 0, true);
    CHECK_AVATAR(std::filesystem::file_size(avatarPath) == 0);
    PcAssignProfile(0, NULL);
    std::puts("PASS: PCK and Live skins show the front face only");
#undef CHECK_AVATAR
    return 0;
}
