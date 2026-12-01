#pragma once
class Options;
class LevelRenderer;
class Minecraft
{
public:
    static Minecraft* GetInstance() { return nullptr; }
    Options* mOptions;
    LevelRenderer* mLevelRenderer;
    void* mLevel;
};
