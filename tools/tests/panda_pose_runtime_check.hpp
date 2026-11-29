#pragma once
// Run with run_texture_pack_regression.py --check-function RunPandaPoseRegression.
#include "game/core/GlStateManager.hpp"
#include "game/entity/mob/SynchedEntityData.hpp"
#include "raid_ui_runtime_check.hpp"
#include "game/entity/mob/Animal.hpp"
#define private public
#include "game/core/Panda.hpp"
#undef private
#include "game/client/render/PandaRenderer.hpp"
#include "game/client/render/QuadrupedModel.hpp"
#include "game/client/render/EntityRenderDispatcher.hpp"
#include "game/core/Lighting.hpp"
#include "platform/pc/GlApi.hpp"
#include <png.h>
#include "game/core/Mth.hpp"
// Java 1.14.4 sitting/eating endpoints and transition regressions.
inline int CheckPandaAnimation(QuadrupedModel* model, const boost::shared_ptr<Panda>& panda,
                              EntityDataAccessor<int>& poseAccessor)
{
    auto near = [](float a, float b) { return std::abs(a - b) < .0001f; };
    auto pose = [&](Panda::Pose p, float sit, float lie, float age) {
        panda->getEntityData()->set(&poseAccessor, static_cast<int>(p), true);
        panda->mSittingProgress = panda->mOldSittingProgress = sit;
        panda->mLyingProgress = panda->mOldLyingProgress = lie;
        panda->mTickCount = static_cast<int>(age);
        panda->mPoseAge = static_cast<int>(age) % Panda::RollTicks;
        model->setupAnim(1.3f, p == Panda::Walking ? .6f : 0, age, 13, 10, .0625f, panda, _SkinAdjustments());
    };
    for (int state = 0; state <= Panda::Scared; ++state)
    for (int frame = 0; frame < 120; ++frame)
    {
        const auto p = static_cast<Panda::Pose>(state);
        const bool sitting = p == Panda::Sitting || p == Panda::Eating || p == Panda::Scared;
        const float progress = frame < 60 ? frame / 59.f : (119 - frame) / 59.f;
        const float age = frame + .5f;
        pose(p, sitting ? progress : 0, p == Panda::Lying ? progress : 0, age);
        for (auto* part : {model->mHead, model->mBody, model->mLeg0, model->mLeg1, model->mLeg2, model->mLeg3})
        {
            if (!std::isfinite(part->mXRot) || !std::isfinite(part->mYRot) || !std::isfinite(part->mZRot)) return 20;
            if (p != Panda::Rolling && (!near(part->mX, part->mWorldX) || !near(part->mY, part->mWorldY)
                || !near(part->mZ, part->mWorldZ))) return 21;
        }
        if (!near(model->mLeg2->mZRot, sitting ? -.27079642f * progress : 0)) return 22;
    }
    for (const auto p : {Panda::Sitting, Panda::Eating, Panda::Scared})
    for (float age : {0.f, 2.5f, 7.5f, 20.5f})
    {
        pose(p, 1, 0, age);
        const float head = p == Panda::Scared ? 2.1707964f : 1.5707964f + (p == Panda::Eating ? .2f * std::sin(age * .6f) : 0);
        const float arm = p == Panda::Scared ? -.9f : (p == Panda::Eating ? -.4f - .2f * std::sin(age * .6f) : 0);
        if (!near(model->mBody->mXRot, 1.7407963f) || !near(model->mHead->mXRot, head)
            || !near(model->mLeg2->mXRot, arm) || !near(model->mLeg3->mXRot, arm)
            || !near(model->mLeg0->mZRot, .5707964f) || !near(model->mLeg1->mZRot, -.5707964f)) return 23;
    }
    // Walking after every special state must restore the same gait and origins.
    for (int state = 1; state <= Panda::Scared; ++state)
    {
        pose(static_cast<Panda::Pose>(state), 1, 1, 20.5f);
        pose(Panda::Walking, 0, 0, 21.5f);
        if (!near(model->mBody->mXRot, Mth::PI / 2) || !near(model->mHead->mXRot, 10 * Mth::DEG_TO_RAD)
            || !near(model->mLeg0->mXRot, Mth::cos(1.3f * .6662f) * 1.4f * .6f)
            || !near(model->mHead->mZ, model->mHead->mWorldZ)) return 24;
    }
    // Sub-tick sitting interpolation must not wrap when the animation age is integral.
    pose(Panda::Sitting, 1, 0, 20);
    panda->mOldSittingProgress = 0;
    model->setupAnim(0, 0, 20.5f, 0, 0, .0625f, panda, _SkinAdjustments());
    if (!near(model->mLeg0->mZRot, .5707964f * .5f)) return 25;
    puts("PASS: Java sitting/eating/scared endpoints, 840 transition frames, gait reset and partial ticks");
    return 0;
}


#include "game/client/render/ModelDefinition.hpp"
inline int RunPandaPoseRegression() {
 setvbuf(stdout,nullptr,_IONBF,0);
 auto* mc=Minecraft::GetInstance();
 auto* world=new MultiPlayerLevel(nullptr,new LevelSettings(1,GameType::SURVIVAL,false,false,false,LevelType::DEFAULT,54,3,128,false,0,0,0),0,Difficulty::NORMAL,63);
 User user(L"PandaTest",L"");
 mc->mPlayer=boost::shared_ptr<MultiplayerLocalPlayer>(new MultiplayerLocalPlayer(mc,world,&user,nullptr));
 mc->getEntityRenderDispatcher()->prepare(world,nullptr,mc->mPlayer,mc->mPlayer,mc->mOptions,0);
 auto panda=boost::shared_ptr<Panda>(new Panda(world)); panda->setAge(0);
 auto* entries=panda->getEntityData()->getAll(); int poseId=0; for(auto* e:*entries) poseId=std::max(poseId,e->getAccessorId());
 EntityDataAccessor<int> poseAccessor(poseId,nullptr);
 PandaRenderer renderer(mc->getEntityRenderDispatcher());
 auto* model=static_cast<QuadrupedModel*>(renderer.getModel());
 if (int result=CheckPandaAnimation(model,panda,poseAccessor)) return result;
 auto* fallback=static_cast<QuadrupedModel*>(renderer.createModel(ModelDefinition()));
 if (int result=CheckPandaAnimation(fallback,panda,poseAccessor)) return result;
 delete fallback;
 for (int state=0;state<=Panda::Scared;++state) {
 gRenderer->StartFrame(); gRenderer->SetLayout(Renderer::ELayout_Interface); gRenderer->StateSetEnableViewportClipPlanes(false); gRenderer->StateSetTextureScaleUI(1,1,0,0); GlStateManager::viewport(0,0,mc->mWidth,mc->mHeight);
 GlStateManager::enableTexture(); GlStateManager::enableDepthTest(); GlStateManager::depthMask(true);
 GlStateManager::enableAlphaTest(); GlStateManager::alphaFunc(4,.1f);
 Gl::ClearColor(.35f,.45f,.55f,1); Gl::Clear(Gl::COLOR_BUFFER_BIT|Gl::DEPTH_BUFFER_BIT);
 GlStateManager::matrixMode(2); GlStateManager::loadIdentity(); GlStateManager::matrixMode(GL_PROJECTION_MATRIX); GlStateManager::loadIdentity(); GlStateManager::ortho(-3.0,3.0,-.4,2.975,-10,10);
 GlStateManager::matrixMode(GL_MODELVIEW); GlStateManager::loadIdentity(); GlStateManager::rotatef(8,1,0,0); Lighting::turnOn();
 const auto poseToRender=static_cast<Panda::Pose>(state);
 for(auto pose:{poseToRender}) {
  panda->getEntityData()->set(&poseAccessor,static_cast<int>(pose),true);
  panda->mSittingProgress=panda->mOldSittingProgress=(pose==Panda::Sitting||pose==Panda::Eating||pose==Panda::Scared)?1.f:0.f;
  panda->mLyingProgress=panda->mOldLyingProgress=pose==Panda::Lying?1.f:0.f;
  panda->mTickCount=20; panda->mPoseAge=20;
  panda->mYBodyRot=panda->mYBodyRotO=25; panda->mYHeadRot=panda->mYHeadRotO=25;
  boost::shared_ptr<Entity> e=panda; Gl::Clear(Gl::COLOR_BUFFER_BIT|Gl::DEPTH_BUFFER_BIT); renderer.render(e,0,0,0,0,.5f); gRenderer->StartFrame();
 }
 gRenderer->StartFrame();
 std::vector<unsigned char> pixels(mc->mWidth*mc->mHeight*4); Gl::ReadPixels(0,0,mc->mWidth,mc->mHeight,Gl::RGBA,Gl::UNSIGNED_BYTE,pixels.data());
 png_image image={};image.version=PNG_IMAGE_VERSION;image.width=mc->mWidth;image.height=mc->mHeight;image.format=PNG_FORMAT_RGBA;
 size_t drawn=0;
 for(size_t i=0;i<pixels.size();i+=4) if(pixels[i]!=pixels[0]||pixels[i+1]!=pixels[1]||pixels[i+2]!=pixels[2]) ++drawn;
 if(drawn<1000) {printf("FAIL: blank panda pose %d\n",state);return 26;}
 const std::string name="panda-pose-"+std::to_string(state)+".png";
 if(!png_image_write_to_file(&image,name.c_str(),0,pixels.data(),mc->mWidth*4,nullptr))return 27;
 printf("PASS: rendered pose %d (%zu pixels)\n",state,drawn);
 }
 puts("PASS: panda pose render");return 0;
}
