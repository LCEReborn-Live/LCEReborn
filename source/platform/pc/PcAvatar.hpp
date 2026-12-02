#ifndef PLATFORM_PC_PCAVATAR_HPP
#define PLATFORM_PC_PCAVATAR_HPP

class BufferedImage;

enum class HeadView { Perspective, Front, Right, Top };
BufferedImage* PcRenderAvatarHead(int quadrant, int size, HeadView angle = HeadView::Perspective);
BufferedImage* PcRenderSkinHead(unsigned int skinId, int defaultIndex, int size);
#if LCE_PLATFORM_PC && !LCE_PLATFORM_SWITCH
void PcWriteLivePackAvatar(int player, unsigned int skinId);
#endif

#endif
