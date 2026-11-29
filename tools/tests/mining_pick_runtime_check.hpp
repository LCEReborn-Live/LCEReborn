#include "clear_inventory_runtime_check.hpp"
#include "game/client/render/GameRenderer.hpp"
#include "game/core/Options.hpp"
#include "game/network/CGameNetworkManager.hpp"
#include "game/entity/mob/ItemEntity.hpp"
#include "game/world/generation/Villager.hpp"
#include "game/core/HitResult.hpp"
#include "game/world/block/BlockState.hpp"
#include "game/world/block/Blocks.hpp"

static int RunMiningPickRegression()
{
    const int setup = RunClearInventoryRegression();
    if (setup) return setup;
    CGameNetworkManager::sInstance.Initialise();
    auto* mc = Minecraft::GetInstance();
    auto* level = static_cast<MultiPlayerLevel*>(mc->mLevel);
    level->setChunkVisible(0, 0, true, false);
    level->mIsClientSide = false;
    const BlockPos target(8, 65, 11);
    level->setBlock(target, Blocks::stone->defaultBlockState(), 0, false);
    level->mIsClientSide = true;
    mc->mPlayer->moveTo(8.5, 64, 8.5, 0, 0);
    mc->mCameraEntity = mc->mPlayer;
    mc->mGameRenderer->pick(1);
    if (!mc->mHitResult || mc->mHitResult->mType != HitResult::BLOCK
        || mc->mHitResult->getBlockPos() != target) return 20;

    auto drop = boost::shared_ptr<ItemEntity>(new ItemEntity(level, 8.5, 65.55, 9.5,
        not_null_ptr<ItemInstance>(new ItemInstance(Items::apple))));
    if (!level->addEntity(drop)) return 21;
    for (double x : {8.0, 8.3, 8.5, 8.7, 9.0})
    {
        drop->setPos(x, 65.55, 9.5);
        mc->mGameRenderer->pick(1);
        if (!mc->mHitResult || mc->mHitResult->mType != HitResult::BLOCK
            || mc->mHitResult->getBlockPos() != target) return 22;
    }
    auto mob = boost::shared_ptr<Villager>(new Villager(level));
    mob->moveTo(8.5, 64, 9.5, 0, 0);
    if (!level->addEntity(mob)) return 23;
    mc->mGameRenderer->pick(1);
    if (!mc->mHitResult || mc->mHitResult->mType != HitResult::ENTITY
        || mc->mHitResult->mEntity != mob) return 24;
    std::puts("PASS: drops crossing the crosshair preserve block selection; mobs remain targetable");
    return 0;
}
