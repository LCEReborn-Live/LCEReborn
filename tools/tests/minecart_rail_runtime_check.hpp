#pragma once

#include <cmath>
#include "worldgen_runtime_check.hpp"
#include "game/core/Minecart.hpp"
#include "game/entity/mob/EntityTracker.hpp"
#include "game/world/block/RailBlock.hpp"

inline int RunMinecartRailRegression()
{
    CGameNetworkManager::sInstance.Initialise();
    auto* server = new MinecraftServer();
    gMinecraftServer = server;
    server->mSettings = new Settings();
    server->mLevels = arrayWithLength<ServerLevel*>(3, true);
    server->setPlayers(new PlayerList(server, nullptr));
    auto* host = WorldgenCheck::createWorld(server, 123, 0);
    auto* client = WorldgenCheck::createWorld(server, 123, 0);
    client->mIsClientSide = true;
    constexpr int x = 8, y = 100, z = 8;
    constexpr int railShapes[3][3] = {{6, 1, 7}, {0, -1, 0}, {9, 1, 8}};
    for (auto* world : {host, client})
    {
        static_cast<ServerChunkCache*>(world->getChunkSource())->create(x >> 4, z >> 4);
        world->setBlock(BlockPos(x + 1, y, z + 1), Blocks::redstone_block->defaultBlockState(),
                        Block::UPDATE_CLIENTS, false);
        for (int dz = 0; dz < 3; ++dz)
        {
            for (int dx = 0; dx < 3; ++dx)
            {
                const int shape = railShapes[dz][dx];
                if (shape < 0) continue;
                const BlockPos pos(x + dx, y, z + dz);
                world->setBlock(pos.below(), Blocks::stone->defaultBlockState(), Block::UPDATE_CLIENTS, false);
                const bool powered = shape <= 1;
                const BlockState* rail = powered ? Blocks::golden_rail->getBlockState(shape | 8)
                                                 : Blocks::rail->getBlockState(shape);
                world->setBlock(pos, rail, Block::UPDATE_CLIENTS, false);
            }
        }
    }

    const auto authoritative = Minecart::createMinecart(host, x + 1.5, y + 0.0625, z + 0.5, Minecart::Type::RIDEABLE);
    const auto replica = Minecart::createMinecart(client, x + 1.5, y + 0.0625, z + 0.5, Minecart::Type::RIDEABLE);
    authoritative->mXd = 0.4;
    int hostWithoutRail = 0, clientWithoutRail = 0, framesWithoutRail = 0;
    bool visited[2][2] = {};
    double maxSeparation = 0.0;
    for (int tick = 0; tick < 120; ++tick)
    {
        authoritative->tick();
        if (tick % 3 == 0)
        {
            const auto encode = [](double coord) { return static_cast<int>(EntityTracker::truncate(coord)) / 32.0; };
            replica->lerpTo(encode(authoritative->mX), encode(authoritative->mY) + 0.015625, encode(authoritative->mZ),
                            authoritative->mYRot, authoritative->mXRot, 3, false);
        }
        const double oldX = replica->mX, oldY = replica->mY, oldZ = replica->mZ;
        replica->mXOld = oldX;
        replica->mYOld = oldY;
        replica->mZOld = oldZ;
        replica->tick();
        if (!authoritative->getPos(authoritative->mX, authoritative->mY, authoritative->mZ)) ++hostWithoutRail;
        if (!replica->getPos(replica->mX, replica->mY, replica->mZ)) ++clientWithoutRail;
        for (double partial : {0.25, 0.5, 0.75})
        {
            const Vec3* rail = replica->getRenderRailPosition(partial);
            if (!rail && !replica->getPos(oldX + (replica->mX - oldX) * partial, oldY + (replica->mY - oldY) * partial,
                                          oldZ + (replica->mZ - oldZ) * partial))
                ++framesWithoutRail;
        }
        visited[replica->mX > x + 1.5][replica->mZ > z + 1.5] = true;
        maxSeparation = std::max(maxSeparation, std::hypot(replica->mX - authoritative->mX,
                                                           replica->mZ - authoritative->mZ));
    }
    std::printf("Powered 3x3 loop: host ticks without rail=%d, client ticks without rail=%d, "
                "client frames without rail=%d, peak separation=%.3f blocks\n",
                hostWithoutRail, clientWithoutRail, framesWithoutRail, maxSeparation);
    if (hostWithoutRail || clientWithoutRail || framesWithoutRail ||
        !visited[0][0] || !visited[0][1] || !visited[1][0] || !visited[1][1])
        return 1;

    const BlockPos slope(4, y, 4);
    client->setBlock(slope.below(), Blocks::stone->defaultBlockState(), Block::UPDATE_CLIENTS, false);
    client->setBlock(slope.east(), Blocks::stone->defaultBlockState(), Block::UPDATE_CLIENTS, false);
    client->setBlock(slope, Blocks::rail->getBlockState(2), Block::UPDATE_CLIENTS, false);
    client->setBlock(slope.east().above(), Blocks::rail->getBlockState(1), Block::UPDATE_CLIENTS, false);
    replica->setPos(4.25, y + 0.3125, 4.5);
    replica->lerpTo(5.25, y + 1.078125, 4.5, 0.0f, 0.0f, 3, false);
    for (int step = 0; step < 3; ++step)
    {
        const double previousY = replica->mY;
        replica->tick();
        if (replica->mY < previousY || !replica->getPos(replica->mX, replica->mY, replica->mZ))
            return 2;
    }
    if (std::abs(replica->mX - 5.25) > 1e-6 || std::abs(replica->mY - (y + 1.0625)) > 1e-6)
        return 3;

    // An unrelated update in open space must still use the usual position interpolation.
    replica->setPos(1.5, y + 0.0625, 1.5);
    replica->lerpTo(3.5, y + 1.078125, 1.5, 0.0f, 0.0f, 3, false);
    replica->tick();
    if (std::abs(replica->mX - 1.9) > 1e-6)
        return 4;
    std::puts("PASS: minecart replica follows the powered rail loop");
    return 0;
}
