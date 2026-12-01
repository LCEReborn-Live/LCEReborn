#pragma once

#include "worldgen_runtime_check.hpp"
#include "game/world/block/ButtonBlock.hpp"
#include "game/world/block/PistonBaseBlock.hpp"

inline int RunButtonRedstoneRegression()
{
    CGameNetworkManager::sInstance.Initialise();
    auto* server = new MinecraftServer();
    gMinecraftServer = server;
    server->mSettings = new Settings();
    server->mLevels = arrayWithLength<ServerLevel*>(3, true);
    server->setPlayers(new PlayerList(server, nullptr));
    auto* level = WorldgenCheck::createWorld(server, 123, 0);
    static_cast<ServerChunkCache*>(level->getChunkSource())->create(0, 0);
    const BlockPos buttonPos(8, 100, 8), pistonPos = buttonPos.west();
    auto* button = static_cast<ButtonBlock*>(Blocks::stone_button);
    const auto* idle = button->defaultBlockState()->setValue(ButtonBlock::FACING, Direction::DOWN);
    auto* lamp = Blocks::redstone_lamp;
    const auto put = [&](const BlockPos& pos, const BlockState* state) {
        return level->setBlock(pos, state, Block::UPDATE_ALL, false);
    };
    for (const auto& pos : {pistonPos.above(), buttonPos.above(), buttonPos.east().above(), pistonPos.below()})
        put(pos, lamp->defaultBlockState());
    put(pistonPos, Blocks::sticky_piston->defaultBlockState()->setValue(PistonBaseBlock::FACING, Direction::EAST));
    put(buttonPos, idle);
    const auto press = [&] {
        return button->use(level, buttonPos, level->getBlockState(buttonPos), {}, InteractionHand::eInteractionHand_MainHand,
                           Direction::DOWN, 0.5f, 0.5f, 0.5f, false);
    };
    const auto advance = [&](int count) {
        for (int i = 0; i < count; ++i)
        {
            level->getLevelData()->setGameTime(level->getGameTime() + 1);
            level->tickPendingTicks(false);
            level->runBlockEvents();
            level->tickEntities();
        }
    };
    if (!press() || level->getBlock(buttonPos.above()) != Blocks::lit_redstone_lamp)
        return 1;
    std::printf("Press: next tick=%d, support lit=%d, adjacent lit=%d, piston signal=%d\n",
                level->hasTickNextTick(buttonPos, button), level->getBlock(buttonPos.above()) == Blocks::lit_redstone_lamp,
                level->getBlock(buttonPos.east().above()) == Blocks::lit_redstone_lamp,
                Blocks::sticky_piston->getNeighborSignal(level, pistonPos, Direction::EAST));
    advance(60);
    const bool stillPowered = level->getBlock(buttonPos) == button
        && level->getBlockState(buttonPos)->getValue(ButtonBlock::POWERED);
    const bool moved = level->getBlock(buttonPos.east()) == button;
    std::printf("After 60 ticks: button=%d, powered=%d, moved button=%d, moved tick=%d, support lit=%d, adjacent lit=%d\n",
                level->getBlock(buttonPos) == button, stillPowered, moved, level->hasTickNextTick(buttonPos.east(), button),
                level->getBlock(buttonPos.above()) == Blocks::lit_redstone_lamp,
                level->getBlock(buttonPos.east().above()) == Blocks::lit_redstone_lamp);
    if (stillPowered || moved || level->getBlock(buttonPos.above()) != lamp || level->getBlock(buttonPos.east().above()) != lamp)
        return 2;
    const BlockPos oldButton(12, 100, 8);
    put(oldButton.above(), Blocks::stone->defaultBlockState());
    put(oldButton, idle->setValue(ButtonBlock::POWERED, true));
    if (level->hasTickNextTick(oldButton, button) ||
        !button->use(level, oldButton, level->getBlockState(oldButton), {},
                     InteractionHand::eInteractionHand_MainHand, Direction::DOWN, 0.5f, 0.5f, 0.5f, false) ||
        !level->hasTickNextTick(oldButton, button))
        return 3;
    advance(20);
    if (level->getBlock(oldButton) != button || level->getBlockState(oldButton)->getValue(ButtonBlock::POWERED))
        return 4;
    std::puts("PASS: redstone button releases");
    return 0;
}
