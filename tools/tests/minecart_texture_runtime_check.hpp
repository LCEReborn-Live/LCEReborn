#pragma once

#include "game/client/render/DefaultTexturePack.hpp"
#include "game/client/render/TexturePackRepository.hpp"
#include "game/client/render/TextureUtil.hpp"
#include "game/core/BufferedImage.hpp"
#include "platform/pc/PcPaths.hpp"

inline int RunMinecartTextureRegression()
{
    auto* minecraft = Minecraft::GetInstance();
    auto* repository = minecraft->mTexturePackRepository;
    auto* textures = minecraft->getTextureManager();
    std::unique_ptr<BufferedImage> cart(textures->readImage(TN_ITEM_CART, L"item/cart"));
    int width = 0, height = 0;
    int* pixels = nullptr;
    const std::string file = PcResourceRoot() + "/textures/minecart.png";
    const bool cartMatches = TextureUtil::LoadTextureData(file.c_str(), &width, &height, &pixels) == 0
        && width == 64 && height == 32 && cart->getWidth() == 64 && cart->getHeight() == 32
        && std::memcmp(cart->getData(), pixels, width * height * sizeof(int)) == 0;
    std::free(pixels);
    if (!cartMatches)
        return 1;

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
    std::puts("PASS: default cart and saddle, legacy cart");
    return 0;
}
