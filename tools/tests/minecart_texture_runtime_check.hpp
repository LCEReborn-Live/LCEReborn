#pragma once

#include "game/client/render/DefaultTexturePack.hpp"
#include "game/client/render/TexturePackRepository.hpp"
#include "game/client/render/TextureUtil.hpp"
#include "game/core/BufferedImage.hpp"
#include "platform/pc/PcPaths.hpp"

class VehicleFallbackTestPack : public DefaultTexturePack
{
public:
    VehicleFallbackTestPack() : DefaultTexturePack(0x00fffffd) {}
    bool hasFile(const std::wstring&) override { return false; }
};

inline int RunMinecartTextureRegression()
{
    auto* minecraft = Minecraft::GetInstance();
    auto* repository = minecraft->mTexturePackRepository;
    auto* textures = minecraft->getTextureManager();
    const auto matches = [textures](_TEXTURE_NAME texture, const wchar_t* name, const char* asset,
                                    int expectedWidth, int expectedHeight) {
        std::unique_ptr<BufferedImage> image(textures->readImage(texture, name));
        int width = 0, height = 0;
        int* pixels = nullptr;
        const std::string file = PcResourceRoot() + "/textures/" + asset;
        const bool identical = TextureUtil::LoadTextureData(file.c_str(), &width, &height, &pixels) == 0
            && width == expectedWidth && height == expectedHeight && image->getWidth() == width
            && image->getHeight() == height && std::memcmp(image->getData(), pixels, width * height * sizeof(int)) == 0;
        std::free(pixels);
        return identical;
    };
    if (!matches(TN_ITEM_CART, L"item/cart", "minecart.png", 64, 32))
        return 1;

    const struct {
        _TEXTURE_NAME type;
        const wchar_t* name;
        const char* asset;
    } boats[] = {
        {TN_ITEM_BOAT_BOAT_OAK, L"item/boat/boat_oak", "boats/boat_oak.png"},
        {TN_ITEM_BOAT_BOAT_SPRUCE, L"item/boat/boat_spruce", "boats/boat_spruce.png"},
        {TN_ITEM_BOAT_BOAT_BIRCH, L"item/boat/boat_birch", "boats/boat_birch.png"},
        {TN_ITEM_BOAT_BOAT_JUNGLE, L"item/boat/boat_jungle", "boats/boat_jungle.png"},
        {TN_ITEM_BOAT_BOAT_ACACIA, L"item/boat/boat_acacia", "boats/boat_acacia.png"},
        {TN_ITEM_BOAT_BOAT_DARKOAK, L"item/boat/boat_darkoak", "boats/boat_darkoak.png"},
    };
    for (const auto& boat : boats)
        if (!matches(boat.type, boat.name, boat.asset, 128, 64))
            return 4;

    VehicleFallbackTestPack fallback;
    repository->selectSkin(&fallback);
    const bool fallbackMatches = matches(TN_ITEM_CART, L"item/cart", "minecart.png", 64, 32)
        && matches(TN_ITEM_BOAT_BOAT_OAK, L"item/boat/boat_oak", "boats/boat_oak.png", 128, 64);
    repository->selectSkin(TexturePackRepository::defaultTexturePack);
    if (!fallbackMatches)
        return 5;

    BufferedImage updatedSaddle(L"/mob/saddle.png", true, true, L"");
    std::unique_ptr<BufferedImage> saddle(textures->readImage(TN_MOB_SADDLE, L"mob/saddle"));
    if (saddle->getWidth() != updatedSaddle.getWidth() || saddle->getHeight() != updatedSaddle.getHeight()
        || std::memcmp(saddle->getData(), updatedSaddle.getData(),
                       saddle->getWidth() * saddle->getHeight() * sizeof(int)) != 0)
        return 2;

    DefaultTexturePack legacy(0x00fffffe);
    repository->selectSkin(&legacy);
    std::unique_ptr<BufferedImage> legacyCart(textures->readImage(TN_ITEM_CART, L"item/cart"));
    BufferedImage oldCart(L"/1_2_2/item/cart.png", true, false, L"");
    if (legacyCart->getWidth() != oldCart.getWidth() || legacyCart->getHeight() != oldCart.getHeight()
        || std::memcmp(legacyCart->getData(), oldCart.getData(), oldCart.getWidth() * oldCart.getHeight() * sizeof(int)) != 0)
        return 3;

    repository->selectSkin(TexturePackRepository::defaultTexturePack);
    std::puts("PASS: modern boats and cart, pack fallback, default saddle, legacy cart");
    return 0;
}
