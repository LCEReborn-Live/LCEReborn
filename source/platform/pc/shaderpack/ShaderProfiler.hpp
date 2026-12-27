#ifndef PLATFORM_PC_SHADERPACK_SHADERPROFILER_HPP
#define PLATFORM_PC_SHADERPACK_SHADERPROFILER_HPP

#include <string>
#include <vector>

#include "platform/pc/GlApi.hpp"

// Optional per-stage GPU/CPU timing for the shader pipeline, enabled with LCE_SHADER_PROFILE=1.
// GPU time comes from GL timer queries (ARB_timer_query / GL 3.3) read with a few frames of latency,
// so measuring never stalls the pipeline. Results are averaged and logged every 120 frames.
class ShaderProfiler
{
public:
    static ShaderProfiler& Get();

    bool Enabled() const { return mEnabled; }
    // LCE_SHADER_PROFILE=2 additionally times every shader pass separately.
    bool Detail() const { return mEnabled && mLevel >= 2; }
    static int ParseLevel(const char* value);
    void BeginFrame();
    void Mark(const char* stage);  // ends the running segment, starts a new one named 'stage'
    void EndFrame();
    void CountTerrainDraw(unsigned int ranges);
    void Release();

private:
    struct Segment
    {
        std::string name;
        GLuint query = 0;
        double cpuStart = 0.0;
        double cpuMs = 0.0;
    };
    struct Frame
    {
        std::vector<Segment> segments;
        unsigned int terrainCalls = 0;
        unsigned int terrainRanges = 0;
        bool pending = false;
    };
    struct Total
    {
        std::string name;
        double gpuMs = 0.0;
        double cpuMs = 0.0;
    };

    ShaderProfiler();
    void CloseSegment();
    void FinishFrame(bool keep, double elapsed);
    void Collect();
    void Retire(Frame& frame, bool read);
    GLuint AcquireQuery();
    void Accumulate(const std::string& name, double gpuMs, double cpuMs);
    void Report();
    void ReportFrameStats();

    bool mEnabled = false;
    int mLevel = 0;
    bool mSupported = false;
    bool mInFrame = false;
    bool mSegmentOpen = false;
    double mFrameStart = 0.0;
    Frame mFrames[4];
    int mCurrent = 0;
    std::vector<GLuint> mFreeQueries;
    std::vector<Total> mTotals;
    std::vector<double> mFrameTimes;
    unsigned int mTerrainCalls = 0;
    unsigned int mTerrainRanges = 0;
    int mFramesAccumulated = 0;
};

#endif
