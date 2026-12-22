"""Exercise production allocation-failure and pack texture ownership code without the game."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def function(source, signature):
    start = source.index(signature)
    opening = source.index('{', start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    packs = (ROOT / 'source/game/ui/FJ_List_MultiList.cpp').read_text()
    textures = (ROOT / 'source/game/client/render/Textures.cpp').read_text()
    tracker = (ROOT / 'source/game/core/MemoryTracker.cpp').read_text()
    shared = packs[packs.index('struct PackTexture'):packs.index('class PackButtonNode')]
    acquire = function(packs, 'int AcquireTexture(')
    get = function(textures, 'int Textures::getTexture(BufferedImage*')
    gen = function(tracker, 'int MemoryTracker::genTextures()')
    code = r'''
#include <cassert>
#include <map>
#include <string>
#include <vector>
struct Fui {
    int acquisitions = 0, releases = 0, next = 1;
    bool fail = false, borrowed = false;
    int getCustomTexture(const std::wstring&, unsigned int* w, unsigned int* h, bool* b) {
        ++acquisitions; *w = 128; *h = 64; *b = borrowed;
        return fail ? -1 : next++;
    }
    void releaseCustomTexture(int id) { assert(id >= 0); ++releases; }
} fui;
Fui* gFui = &fui;
namespace GlStateManager { int result = -1; int genTexture() { return result; } }
namespace MemoryTracker { int genTextures(); }
std::vector<int> textureObjects;
struct BufferedImage {};
struct C4JRender { enum eTextureFormat { eTextureFormat_RGBA8 }; };
C4JRender::eTextureFormat sTextureFormat = C4JRender::eTextureFormat_RGBA8;
bool sTextureMipmap = true;
struct Textures {
    int uploads = 0;
    std::map<int, BufferedImage*> mTextureImages;
    void loadTexture(BufferedImage*, int id) { assert(id >= 0); ++uploads; }
    int getTexture(BufferedImage*, C4JRender::eTextureFormat, bool);
};
'''
    code += gen + '\n' + get + '\n' + shared + '\n' + acquire
    code += r'''
int main() {
    Textures textures;
    BufferedImage image;
    assert(textures.getTexture(&image, C4JRender::eTextureFormat_RGBA8, false) == -1);
    assert(textures.uploads == 0 && textures.mTextureImages.empty() && textureObjects.empty());
    GlStateManager::result = 7;
    assert(textures.getTexture(&image, C4JRender::eTextureFormat_RGBA8, false) == 7);
    assert(textures.uploads == 1 && textureObjects.size() == 1);
    unsigned int w, h; bool alpha;
    for (int cycle = 0; cycle < 10; ++cycle) {
        int before = fui.acquisitions;
        std::vector<int> ids;
        for (int row = 0; row < 600; ++row) {
            ids.push_back(AcquireTexture(L"normal", w, h, alpha));
            ids.push_back(AcquireTexture(L"selected", w, h, alpha));
            ids.push_back(AcquireTexture(L"unknown", w, h, alpha));
            assert(w == 128 && h == 64);
        }
        assert(fui.acquisitions - before == 3);
        int released = fui.releases;
        for (unsigned int i = 0; i < ids.size(); ++i) ReleasePackTexture(ids[i]);
        assert(fui.releases - released == 3 && sPackTextures.empty());
    }
    fui.fail = true;
    assert(AcquireTexture(L"failed", w, h, alpha) == -1 && sPackTextures.empty());
    fui.fail = false;
    int normal = AcquireTexture(L"normal", w, h, alpha);
    fui.fail = true;
    assert(AcquireTexture(L"selected", w, h, alpha) == -1);
    ReleasePackTexture(normal);
    assert(sPackTextures.empty());
    fui.fail = false; fui.borrowed = true;
    int borrowed = AcquireTexture(L"external", w, h, alpha);
    int released = fui.releases;
    ReleasePackTexture(borrowed);
    assert(fui.releases == released && sPackTextures.empty());
}
'''
    with tempfile.TemporaryDirectory(prefix='pack-texture-test-') as directory:
        tmp = Path(directory)
        source = tmp / 'test.cpp'
        source.write_text(code)
        exe = tmp / 'test.exe'
        if os.name == 'nt':
            vcvars = Path(os.environ.get('ProgramFiles(x86)', r'C:\Program Files (x86)')) / 'Microsoft Visual Studio/2022/BuildTools/VC/Auxiliary/Build/vcvars64.bat'
            script = tmp / 'build.cmd'
            script.write_text(f'@echo off\ncall "{vcvars}" >nul\ncl /nologo /EHsc /std:c++17 "{source}" /Fe:"{exe}" /Fo:"{tmp / "test.obj"}"\n')
            subprocess.run(['cmd', '/c', str(script)], check=True)
        else:
            subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++17', str(source), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
    print('PASS: failed allocation, shared textures, repeated teardown, partial failure, borrowed textures')


if __name__ == '__main__':
    main()
