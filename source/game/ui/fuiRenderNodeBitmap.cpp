#include "game/ui/fuiRenderNodeBitmap.hpp"

#include "game/client/render/C4JRender.hpp"
#include "game/client/render/Renderer.hpp"
#include "game/ui/fui.hpp"
#include "game/ui/fuiBitmap.hpp"
#include "game/ui/fuiFile.hpp"
#include "game/ui/fuiSymbol.hpp"

fuiRenderNodeBitmap::fuiRenderNodeBitmap(fuiRenderNode* parent, fuiRenderNode* root, fuiObject* object,
                                         unsigned int symbolIndex, unsigned char depth, fuiRGBA* color,
                                         unsigned char clipDepth, bool visible, fuiFile* file)
    : fuiRenderNode(parent, root, object, symbolIndex, eFuiObjectType_Bitmap, depth, color, clipDepth, visible, file)
{
    fuiBitmap* bitmap = static_cast<fuiBitmap*>(m_object);
    m_bounds.xMin = 0.0f;
    m_bounds.xMax = (float)bitmap->width * file->getBitmapCoordinateScale(bitmap);
    m_bounds.yMin = 0.0f;
    m_bounds.yMax = (float)bitmap->height * file->getBitmapCoordinateScale(bitmap);
}

fuiRenderNodeBitmap::~fuiRenderNodeBitmap()
{
}

void fuiRenderNodeBitmap::gather(bool)
{
}

void fuiRenderNodeBitmap::preRender()
{
}

void fuiRenderNodeBitmap::render(fuiRect* bounds, fuiMatrix* matrix)
{
    if (!isVisible())
    {
        return;
    }

    pushMatrix();
    pushColor();
    pushFilterFlags();

    {
        fuiBitmap* bitmap = static_cast<fuiBitmap*>(m_object);
        const float width = bitmap->width * m_file->getBitmapCoordinateScale(bitmap);
        const float height = bitmap->height * m_file->getBitmapCoordinateScale(bitmap);
        float vertices[12];
        vertices[0] = 0.0f;
        vertices[1] = 0.0f;
        vertices[2] = width;
        vertices[3] = height;
        vertices[4] = 0.0f;
        vertices[5] = height;
        vertices[6] = 0.0f;
        vertices[7] = 0.0f;
        vertices[8] = width;
        vertices[9] = 0.0f;
        vertices[10] = width;
        vertices[11] = height;

        auto* textureFile = m_file;
        if (auto* skin = gFui->m_bitmapSkin; skin != nullptr && bitmap->symbolIndex < m_file->header.symbolCount)
        {
            const auto* symbol = skin->findSymbol(m_file->symbolData[bitmap->symbolIndex].name);
            if (symbol != nullptr && symbol->objectType == eFuiObjectType_Bitmap)
            {
                // The timeline still controls the layout and animation of the glyph.
                textureFile = skin;
                bitmap = &skin->bitmaps[symbol->objectIndex];
            }
        }
        textureFile->initialiseRenderTexture(bitmap, true);
        gRenderer->TextureBind(bitmap->textureId);
        gRenderer->StateSetTextureScaleUI(1.0f / width, 1.0f / height, 0.0f, 0.0f);

        const float redMultiply = gFui->m_colorStack[gFui->m_colorDepth].redMultiply;
        const float greenMultiply = gFui->m_colorStack[gFui->m_colorDepth].greenMultiply;
        const float blueMultiply = gFui->m_colorStack[gFui->m_colorDepth].blueMultiply;
        const float alphaMultiply = gFui->m_colorStack[gFui->m_colorDepth].alphaMultiply;
        const float redAdd = gFui->m_colorStack[gFui->m_colorDepth].redAdd;
        const float greenAdd = gFui->m_colorStack[gFui->m_colorDepth].greenAdd;
        const float blueAdd = gFui->m_colorStack[gFui->m_colorDepth].blueAdd;
        const float alphaAdd = gFui->m_colorStack[gFui->m_colorDepth].alphaAdd;

        // One filter decision for every draw of this bitmap, cropped or not, so a cropped button
        // is sampled exactly like the other buttons (the skin's smoothing flag decides).
        const int filterMode = (gFui->m_filterStack[gFui->m_filterDepth] & 1) ? 1 : 0;
        gRenderer->TextureSetParam(1, filterMode);
        gRenderer->TextureSetParam(2, filterMode);
        gRenderer->StateSetColour(redMultiply, greenMultiply, blueMultiply, alphaMultiply);
        gRenderer->StateSetColourAdd(redAdd, greenAdd, blueAdd, alphaAdd);

        // Pixel-preserving crop for buttons that were shrunk with FJ_Base::ResizeObject.
        // The node matrix scales X by s, which would squash the whole texture. Instead draw
        //   [ left part, 1:1 ][ right-most edgePx pixels, 1:1 ]
        // and drop the pixels in between. Only wide background art is affected.
        const float cropEdge = gFui->m_pixelCropEdgePx;
        const float cropScale = gFui->m_pixelCropScaleX;
        if (cropEdge > 0.0f && cropScale > 0.0f && gFui->m_pixelCropRootWidth > 0.0f
            && width >= gFui->m_pixelCropRootWidth * 0.9f && width > cropEdge)
        {
            // The normal buttons end up in the renderer's sharp-UI sampling mode (nearest magnify
            // filter, which the PC renderer turns into the shader's "sharp bilinear"). The
            // skin's smoothing flag made these cropped draws plain bilinear instead, which
            // smears the pixel art, so request the same nearest/sharp state explicitly.
            gRenderer->TextureSetParam(1, 0);
            gRenderer->TextureSetParam(2, 0);

            // Size of one texture pixel on screen, in FUI pixels. The stock buttons are drawn
            // scaled (400px art shown ~450px wide), so a texel is not 1 FUI px. The crop leaves
            // the vertical scale untouched, so use it to keep the pixels square.
            const float texel = gFui->m_pixelCropScaleY > 0.0f ? gFui->m_pixelCropScaleY : 1.0f;

            // Width the button should occupy (node width, plus the offset in texels), as whole texels.
            float visibleTexels = static_cast<float>(static_cast<int>(cropScale * width / texel + gFui->m_pixelCropOffsetPx + 0.5f));
            if (visibleTexels < cropEdge)
                visibleTexels = cropEdge;
            if (visibleTexels > width)
                visibleTexels = width;

            const float leftTexels = visibleTexels - cropEdge;       // whole texture pixels kept on the left
            const float leftLocal = leftTexels * texel / cropScale;  // same span in this node's local units
            const float edgeLocal = cropEdge * texel / cropScale;    // edge piece, same pixel size
            const float uScale = cropScale / (texel * width);        // texture u per local unit

            auto drawSlice = [&](float x0, float x1, float uOffset)
            {
                float quad[12] = {x0, 0.0f, x1, height, x0, height, x0, 0.0f, x1, 0.0f, x1, height};
                gRenderer->StateSetTextureScaleUI(uScale, 1.0f / height, uOffset, 0.0f);
                gRenderer->DrawVertices(C4JRender::ePrimitiveType_Triangles, 6, quad, C4JRender::eVertexType_UI,
                                        C4JRender::ePixelShaderType_UIColourAdd, NULL);
            };
            if (leftLocal > 0.0f)
                drawSlice(0.0f, leftLocal, 0.0f);
            // u at x = leftLocal must be (width - edge) / width.
            drawSlice(leftLocal, leftLocal + edgeLocal, (width - cropEdge - leftTexels) / width);
        }
        else
        {
            gRenderer->DrawVertices(C4JRender::ePrimitiveType_Triangles, 6, vertices, C4JRender::eVertexType_UI,
                                    C4JRender::ePixelShaderType_UIColourAdd, NULL);
        }
    }

    popFilterFlags();
    popColor();
    popMatrix();
}
