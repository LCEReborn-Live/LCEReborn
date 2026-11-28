#include "villager_home_runtime_check.hpp"
#include "game/item/DyeItem.hpp"
#include "game/world/block/BambooBlock.hpp"
#include "game/world/block/FlowerBlock.hpp"
#include "game/client/render/VillagerModel.hpp"
#include "game/client/render/VillagerRenderer.hpp"
#include "game/client/render/Renderer.hpp"
#include "game/client/render/ModelPart.hpp"
#include "game/core/Input.hpp"
#include "game/core/GlStateManager.hpp"
#include "game/core/User.hpp"
#include "game/network/ClientPacketListener.hpp"
#include "game/world/generation/MultiplayerLocalPlayer.hpp"
#include "game/world/generation/MultiPlayerLevel.hpp"
#include "game/world/generation/MultiPlayerGameMode.hpp"
#include "game/core/EquipmentSlot.hpp"
#include "game/entity/mob/EntityEvent.hpp"
#include "platform/CInput.hpp"
#include "platform/pc/PcInputEvents.hpp"
#include <SDL3/SDL.h>
#include <cmath>

namespace YagzieCheck
{
class ClaimEventLevel : public ServerLevel
{
public:
    using ServerLevel::ServerLevel;
    int happyEvents = 0;
    void broadcastEntityEvent(boost::shared_ptr<Entity> entity, unsigned char event, int data) override
    {
        if (event == EntityEvent::VILLAGER_HAPPY) ++happyEvents;
        ServerLevel::broadcastEntityEvent(entity, event, data);
    }
};

int claims(ClaimEventLevel& level)
{
    const BlockPos head(8, 100, 8), foot = head.north(), work(10, 100, 8);
    const auto* bed = Blocks::bed->defaultBlockState()->setValue<const Direction*>(BedBlock::FACING, Direction::SOUTH);
    level.setBlock(foot, bed->setValue<const BedBlock::Part*>(BedBlock::PART, &gBedFoot), 0, false);
    level.setBlock(head, bed->setValue<const BedBlock::Part*>(BedBlock::PART, &gBedHead), 0, false);
    level.setBlock(work, Blocks::lectern->defaultBlockState(), 0, false);
    level.getLevelData()->setDayTime(6000);
    auto resident = boost::shared_ptr<Villager>(new Villager(&level));
    resident->setProfession(Villager::UNEMPLOYED);
    resident->setPos(8.5, 100, 9.5);
    resident->customServerAiStep();
    if (level.happyEvents != 2 || !level.getVillages()->getHome(resident->getUUID())
        || !level.getVillages()->getJobSite(resident->getUUID())) return 60;
    for (int i = 0; i < 240; ++i) resident->customServerAiStep();
    if (level.happyEvents != 2) return 61;
    auto other = boost::shared_ptr<Villager>(new Villager(&level));
    other->setPos(8.5, 100, 9.5);
    other->customServerAiStep();
    if (level.happyEvents != 2) return 62;
    level.setBlock(work, Blocks::stonecutter->defaultBlockState(), 0, false);
    for (int i = 0; i < 240; ++i) resident->customServerAiStep();
    if (level.happyEvents != 3 || resident->getProfession() != Villager::MASON) return 63;
    level.getVillages()->releaseHome(resident->getUUID());
    for (int i = 0; i < 240; ++i) resident->customServerAiStep();
    if (level.happyEvents != 4) return 64;
    level.setBlock(head, Blocks::air->defaultBlockState(), 0, false);
    level.setBlock(foot, Blocks::air->defaultBlockState(), 0, false);
    level.setBlock(work, Blocks::air->defaultBlockState(), 0, false);
    for (int i = 0; i < 240; ++i) resident->customServerAiStep();
    if (level.happyEvents != 4) return 65;
    std::puts("PASS: new bed/workstation claims emit happy events once; existing, failed and lost claims do not");
    return 0;
}

// Install a scripted input in the integration fixture without exposing a new
// production API. Explicit member-pointer instantiation grants test-only access.
struct InputMember
{
    using Type = Input* LocalPlayer::*;
    friend Type inputMember(InputMember);
};
template <InputMember::Type Member> struct InputAccess
{
    friend InputMember::Type inputMember(InputMember) { return Member; }
};
template struct InputAccess<&LocalPlayer::mInput>;

class JumpInput : public Input
{
public:
    bool nextJump = false;
    void tick(LocalPlayer*) override { mJumping = nextJump; }
};

class FlightPlayer : public MultiplayerLocalPlayer
{
public:
    using MultiplayerLocalPlayer::MultiplayerLocalPlayer;
    bool isCreative() override { return mAbilities.mMayfly; }
    bool isSpectator() override { return false; }
    void awardStat(Stat*, arrayWithLength<unsigned char> params) override { delete[] params.data; }
};

int flight()
{
    auto* mc = Minecraft::GetInstance();
    auto* socket = new Socket(true);
    socket->close(true);
    socket->close(false);
    auto* listener = new ClientPacketListener(mc, socket, 0);
    listener->getAndSetClosed(); // Exercise input without opening a network session.
    auto* level = new MultiPlayerLevel(nullptr, new LevelSettings(1, GameType::SURVIVAL, false, false, false,
        LevelType::DEFAULT, 54, 3, 128, false, 0, 0, 0), 0, Difficulty::NORMAL, 63);
    mc->mLevel = level;
    User user(L"FlightCheck", L"");
    auto player = boost::shared_ptr<FlightPlayer>(new FlightPlayer(mc, level, &user, listener));
    mc->mPlayer = player;
    mc->mLocalPlayers[0] = player;
    player->mUserIndex = 0;
    mc->mGameModes[0] = mc->mGameMode = new MultiPlayerGameMode(0, listener, 0, false, false);
    auto* input = new JumpInput();
    auto* movementInput = new Input();
    player.get()->*inputMember(InputMember{}) = movementInput;
    player->setPos(8.5, 90, 8.5);
    player->mAbilities.mMayfly = true;
    auto step = [&](bool pressed) { input->nextJump = pressed; player->aiStep(); };
    // Measure movement from rest on the very first physics step after a real
    // keyboard event, independent of flight and of any server response.
    player->mAbilities.mMayfly = false;
    player->mOnGround = true;
    player->mYRot = 0;
    g_pInput->LockPad(4, 0); // Physical keyboard -> signed-in local player.
    for (int i = 0; i < 4; ++i) g_pInput->SetMenuDisplayed(i, false);
    g_pInput->Tick();
    movementInput->tick(player.get()); // Arm movement after a neutral input sample.
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = SDL_SCANCODE_W;
    PcInputHandleEvent(event);
    g_pInput->Tick();
    if (g_pInput->GetJoypadStick_LY(0, true) != 1.0f) return 50;
    const double startZ = player->mZ;
    step(false);
    const double firstStep = player->mZ - startZ;
    std::printf("WASD diagnostic: first physics step moves %.6f blocks, input=%.2f\n", firstStep, movementInput->mMoveForward);
    if (firstStep <= 0 || movementInput->mMoveForward != 1.0f) return 51;
    event.type = SDL_EVENT_KEY_UP;
    PcInputHandleEvent(event);
    g_pInput->Tick();
    step(false);
    if (movementInput->mMoveForward != 0.0f || player->mZza != 0.0f) return 52;
    player.get()->*inputMember(InputMember{}) = input;
    delete movementInput;
    player->setPos(8.5, 90, 8.5);
    player->mXd = player->mYd = player->mZd = 0;
    player->mAbilities.mMayfly = true;
    step(true);
    if (player->mAbilities.mFlying) return 40;
    step(false);
    step(true);
    if (!player->mAbilities.mFlying || !input->mJumping) return 41;
    for (int i = 0; i < 10; ++i) step(true);
    if (!player->mAbilities.mFlying) return 42;
    step(false);
    step(true);
    step(false);
    step(true);
    if (player->mAbilities.mFlying) return 43;
    step(false);
    step(true);
    for (int i = 0; i < 9; ++i) step(false);
    step(true);
    if (player->mAbilities.mFlying) return 44;
    step(false);
    player->mAbilities.mMayfly = false;
    player->setItemSlot(EquipmentSlot::CHEST, not_null_ptr<ItemInstance>(new ItemInstance(Items::elytra)));
    player->mOnGround = false;
    player->mYd = 0.25;
    step(true);
    if (!player->isFallFlying()) return 45;
    std::puts("PASS: creative flight toggles on second press, ignores holding/late presses, and elytra deploys while rising");
    return 0;
}

int plants(ServerLevel& level)
{
    const BlockPos pos(8, 70, 8);
    const auto* sapling = Blocks::sapling->defaultBlockState();
    level.setBlock(pos.below(), Blocks::grass->defaultBlockState(), 0, false);
    level.setBlock(pos, sapling, 0, false);
    auto meal = not_null_ptr<ItemInstance>(new ItemInstance(Items::dye, 64, DyeColor::WHITE->getItemData()));
    auto* dye = static_cast<DyeItem*>(Items::dye);
    level.mRandom->setSeed(123);
    const auto rng = level.mRandom->getUniformSeed();
    for (int i = 0; i < 100; ++i)
        if (!dye->growCrop(meal, &level, pos, true)) return 1;
    if (meal->getCount() != 64 || level.mRandom->getUniformSeed() != rng || level.getBlockState(pos) != sapling) return 2;
    level.mIsClientSide = true;
    for (int i = 0; i < 100; ++i)
        if (!dye->growCrop(meal, &level, pos, false)) return 3;
    level.mIsClientSide = false;
    if (meal->getCount() != 64 || level.mRandom->getUniformSeed() != rng || level.getBlockState(pos) != sapling) return 4;
    int failures = 0, successes = 0;
    for (int i = 0; i < 32; ++i)
    {
        level.setBlock(pos, sapling, 0, false);
        if (!dye->growCrop(meal, &level, pos, false) || meal->getCount() != 63 - i) return 5;
        if (level.getBlockState(pos) == sapling) ++failures; else ++successes;
    }
    if (!failures || !successes) return 6;
    level.setBlock(pos, Blocks::stone->defaultBlockState(), 0, false);
    if (dye->growCrop(meal, &level, pos, false) || meal->getCount() != 32) return 7;
    std::puts("PASS: survival bonemeal consumes once on server, including random misses; client and probes do not mutate items or RNG");

    for (auto* flower : FlowerBlock::Flower::FLOWERS)
    {
        for (int x = 1; x < 15; ++x)
            for (int z = 1; z < 15; ++z)
            {
                level.setBlock(BlockPos(x, 69, z), Blocks::grass->defaultBlockState(), 0, false);
                level.setBlock(BlockPos(x, 70, z), Blocks::air->defaultBlockState(), 0, false);
            }
        auto* block = static_cast<FlowerBlock*>(flower->getCategory()->getBlock());
        const auto* state = block->getBlockState(flower->getData());
        level.setBlock(pos, state, 0, false);
        level.mRandom->setSeed(123);
        block->performBonemeal(&level, level.mRandom, pos, state);
        int copies = 0;
        for (int x = 1; x < 15; ++x)
            for (int z = 1; z < 15; ++z)
            {
                const auto* grown = level.getBlockState(BlockPos(x, 70, z));
                if (grown->getBlock() == Blocks::air) continue;
                if (grown != state) return 8;
                ++copies;
            }
        if (copies < 2) return 9;
    }
    std::puts("PASS: all 12 flower variants reproduce their own block state");

    auto* bamboo = static_cast<BambooBlock*>(Blocks::bamboo);
    const BlockPos base(3, 75, 3);
    level.setBlock(base.below(), Blocks::grass->defaultBlockState(), 0, false);
    level.setBlock(base, bamboo->defaultBlockState(), 0, false);
    for (int i = 0; i < 16; ++i)
        bamboo->performBonemeal(&level, level.mRandom, base, level.getBlockState(base));
    for (int y = 0; y < 16; ++y)
    {
        const auto* state = level.getBlockState(base.above(y));
        if (state->getBlock() != bamboo || bamboo->convertBlockStateToLegacyData(state) % 2 != 0)
        {
            std::printf("bamboo segment %d: block %d data %d\n", y, Block::getId(state->getBlock()),
                        state->getBlock()->convertBlockStateToLegacyData(state));
            return 10;
        }
    }
    if (bamboo->isValidBonemealTarget(&level, base, level.getBlockState(base), false)) return 11;
    const BlockPos legacy(6, 75, 3);
    level.setBlock(legacy.below(), Blocks::grass->defaultBlockState(), 0, false);
    level.setBlock(legacy, bamboo->getBlockState(1), 0, false);
    level.setBlock(legacy.above(), bamboo->getBlockState(6), 0, false);
    bamboo->performBonemeal(&level, level.mRandom, legacy, level.getBlockState(legacy));
    if (bamboo->convertBlockStateToLegacyData(level.getBlockState(legacy)) != 2) return 12;
    const auto* placed = bamboo->getStateForPlacement(&level, base.above(16), Direction::UP, 0, 0, 0, 0, {});
    if (bamboo->convertBlockStateToLegacyData(placed) % 2 != 0) return 13;
    std::puts("PASS: bamboo grows with matching stem widths, repairs legacy thin bases and keeps placement width");
    return 0;
}

int sleeping(ServerLevel& level)
{
    const BlockPos head(7, 70, 12), foot = head.north();
    const auto* bed = Blocks::bed->defaultBlockState()->setValue<const Direction*>(BedBlock::FACING, Direction::SOUTH);
    auto placeBed = [&] {
        level.setBlock(foot, bed->setValue<const BedBlock::Part*>(BedBlock::PART, &gBedFoot), 0, false);
        level.setBlock(head, bed->setValue<const BedBlock::Part*>(BedBlock::PART, &gBedHead), 0, false);
    };
    placeBed();
    auto resident = boost::shared_ptr<Villager>(new Villager(&level));
    resident->setPos(7.5, 70, 13.5);
    level.getLevelData()->setDayTime(13500);
    resident->customServerAiStep();
    resident->customServerAiStep();
    if (!resident->isSleepingAt(head)) return 20;
    if (std::fabs(resident->mBbHeight - 0.2f) > .001f) return 29;
    VillagerRenderer renderer(Minecraft::GetInstance()->mEntityRenderDispatcher);
    boost::shared_ptr<LivingEntity> living = resident;
    for (const auto* facing : {Direction::NORTH, Direction::EAST, Direction::WEST, Direction::SOUTH})
    {
        resident->wakeUp();
        const auto* facingBed = bed->setValue<const Direction*>(BedBlock::FACING, facing);
        level.setBlock(head.relative(facing->getOpposite()),
                       facingBed->setValue<const BedBlock::Part*>(BedBlock::PART, &gBedFoot), 0, false);
        level.setBlock(head, facingBed->setValue<const BedBlock::Part*>(BedBlock::PART, &gBedHead), 0, false);
        resident->setPos(head.x + 0.5, head.y + .56, head.z + .5);
        resident->customServerAiStep();
        if (!resident->isSleeping()) return 31;
        for (int age : {0, -1000})
        {
            resident->setAge(age);
            GlStateManager::matrixMode(0);
            GlStateManager::pushMatrix();
            GlStateManager::loadIdentity();
            renderer.setupRotations(living, 0, 0, 0);
            renderer.setupScale(living, 0);
            const float* matrix = gRenderer->MatrixGet(0);
            // Model's head top (-10) and feet (24), measured along the bed.
            for (float modelY : {-10.0f / 16, 24.0f / 16})
            {
                const float x = matrix[4] * modelY + matrix[12];
                const float z = matrix[6] * modelY + matrix[14];
                const float alongBed = x * facing->getStepX() + z * facing->getStepZ();
                if (alongBed < -1.51f || alongBed > .51f) return 32;
            }
            GlStateManager::popMatrix();
        }
        resident->setAge(0);
    }
    std::puts("PASS: adult and baby sleeping models fit the bed in all four directions");
    VillagerModel model(0.0f);
    model.setupAnim(1, 1, 0, 75, 40, 1, resident, {});
    if (model.mHead->mXRot != 0 || model.mHead->mYRot != 0 || model.mLeg0->mXRot != 0) return 21;
    resident->setPos(2.5, 80, 2.5);
    resident->customServerAiStep();
    if (resident->isSleeping() || resident->distanceToSqr(2.5, 80, 2.5) > .001) return 22;
    if (std::fabs(resident->mBbHeight - 1.95f) > .001f) return 30;
    level.getLevelData()->setDayTime(6000);
    resident->customServerAiStep();
    if (resident->distanceToSqr(2.5, 80, 2.5) > .001) return 23;
    model.setupAnim(1, 1, 0, 75, 40, 1, resident, {});
    if (model.mHead->mXRot == 0 || model.mHead->mYRot == 0) return 24;

    resident->setPos(7.5, 70, 13.5);
    level.getLevelData()->setDayTime(13500);
    resident->customServerAiStep();
    if (!resident->isSleeping()) return 25;
    level.setBlock(foot, Blocks::air->defaultBlockState(), 0, false);
    resident->customServerAiStep();
    if (resident->isSleeping()) return 26;

    // A bed reached from its foot must work even when solid walls fill the
    // surrounding floor positions previously required by the destination goal.
    placeBed();
    for (int x = 6; x <= 8; ++x)
        for (int z = 11; z <= 13; ++z)
            if (BlockPos(x, 70, z) != head && BlockPos(x, 70, z) != foot)
                level.setBlock(BlockPos(x, 70, z), Blocks::stone->defaultBlockState(), 0, false);
    resident->setPos(7.5, 70, 8.5);
    resident->mOnGround = true;
    for (int tick = 0; tick < 200 && !resident->isSleeping(); ++tick)
    {
        level.setGameTime(level.getGameTime() + 1);
        resident->tick();
    }
    if (!resident->isSleepingAt(head)) return 27;
    level.getLevelData()->setDayTime(6000);
    resident->customServerAiStep();
    if (resident->isSleeping()) return 28;
    std::puts("PASS: sleeping heads stay aligned; displaced villagers wake in place; broken beds, packed beds and dawn work");
    return 0;
}
}

static int RunYagzieGameplayRegression()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    CGameNetworkManager::sInstance.Initialise();
    auto storage = boost::shared_ptr<MockedLevelStorage>(new MockedLevelStorage());
    auto* server = new MinecraftServer();
    gMinecraftServer = server;
    server->mSettings = new Settings();
    server->mLevels = arrayWithLength<ServerLevel*>(3, true);
    server->setPlayers(new PlayerList(server, nullptr));
    LevelSettings settings(1, GameType::SURVIVAL, false, false, false, LevelType::FLAT, 54, 3, 128, false, 0, 0, 0);
    auto* data = new LevelData(&settings, L"Yagzie regression");
    data->setDifficulty(Difficulty::NORMAL);
    data->setSpawn(BlockPos(0, 4, 0));
    auto* world = new YagzieCheck::ClaimEventLevel(server, storage, data, 0);
    world->postConstruct();
    world->mListeners.clear();
    static_cast<ServerChunkCache*>(world->getChunkSource())->create(0, 0);
    int result = YagzieCheck::claims(*world);
    if (!result) result = YagzieCheck::plants(*world);
    if (!result) result = YagzieCheck::sleeping(*world);
    if (!result) result = YagzieCheck::flight();
    if (result) std::printf("FAIL: Yagzie regression %d\n", result);
    else std::puts("PASS: Yagzie gameplay regression");
    return result;
}
