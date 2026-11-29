#!/usr/bin/env python3
"""Optional Linux EGL smoke test of real PBO/fence readback; no game assets needed."""

import ctypes as ct
import ctypes.util
import os
from pathlib import Path
import shlex
import subprocess
import tempfile
import time


def main():
    root = Path(__file__).resolve().parents[2]
    egl_path = ctypes.util.find_library("EGL")
    if not egl_path:
        raise SystemExit("This optional test needs Linux libEGL with surfaceless OpenGL support")
    egl = ct.CDLL(egl_path)

    def function(name, result, arguments):
        value = getattr(egl, name)
        value.restype = result
        value.argtypes = arguments
        return value

    pointer = ct.c_void_p
    integer = ct.c_int
    get_proc = function("eglGetProcAddress", pointer, [ct.c_char_p])
    get_display = ct.CFUNCTYPE(pointer, ct.c_uint, pointer, ct.POINTER(integer))(
        get_proc(b"eglGetPlatformDisplayEXT")
    )
    display = get_display(0x31DD, None, None)  # EGL_PLATFORM_SURFACELESS_MESA
    initialize = function("eglInitialize", ct.c_uint, [pointer, ct.POINTER(integer), ct.POINTER(integer)])
    major, minor = integer(), integer()
    assert initialize(display, ct.byref(major), ct.byref(minor))
    bind_api = function("eglBindAPI", ct.c_uint, [ct.c_uint])
    assert bind_api(0x30A2)  # EGL_OPENGL_API
    attributes = (integer * 11)(0x3033, 1, 0x3040, 8, 0x3024, 8, 0x3025, 24, 0x3026, 0, 0x3038)
    config, count = pointer(), integer()
    choose_config = function("eglChooseConfig", ct.c_uint,
                             [pointer, ct.POINTER(integer), ct.POINTER(pointer), integer, ct.POINTER(integer)])
    assert choose_config(display, attributes, ct.byref(config), 1, ct.byref(count)) and count.value == 1
    create_surface = function("eglCreatePbufferSurface", pointer, [pointer, pointer, ct.POINTER(integer)])
    surface = create_surface(display, config, (integer * 5)(0x3057, 4, 0x3056, 4, 0x3038))
    create_context = function("eglCreateContext", pointer, [pointer, pointer, pointer, ct.POINTER(integer)])
    context = create_context(display, config, None,
                             (integer * 7)(0x3098, 3, 0x30FB, 3, 0x30FD, 1, 0x3038))
    assert surface and context
    make_current = function("eglMakeCurrent", ct.c_uint, [pointer, pointer, pointer, pointer])
    assert make_current(display, surface, surface, context)

    def gl(name, result, *arguments):
        address = get_proc(name.encode("ascii"))
        assert address, name
        return ct.CFUNCTYPE(result, *arguments)(address)

    clear_depth = gl("glClearDepth", None, ct.c_double)
    clear = gl("glClear", None, ct.c_uint)
    flush = gl("glFlush", None)
    get_error = gl("glGetError", ct.c_uint)
    get_string = gl("glGetString", ct.c_char_p, ct.c_uint)
    print("OpenGL:", get_string(0x1F02).decode(), "Renderer:", get_string(0x1F01).decode(), flush=True)

    with tempfile.TemporaryDirectory(prefix="lce-depth-egl-") as temporary:
        directory = Path(temporary)
        glue = directory / "glue.cpp"
        glue.write_text('''#include "platform/pc/shaderpack/ShaderDepthReadback.hpp"
namespace Gl {
#define DEFINE_GL(ret, name, args) name##Function name = nullptr;
LCE_GL_FUNCTIONS(DEFINE_GL)
LCE_GL_OPTIONAL_FUNCTIONS(DEFINE_GL)
#undef DEFINE_GL
}
static ShaderDepthReadback readback;
extern "C" int init(void* (*load)(const char*)) {
    int missing = 0;
#define LOAD_GL(ret, name, args) Gl::name = reinterpret_cast<Gl::name##Function>(load("gl" #name)); missing += !Gl::name;
LCE_GL_FUNCTIONS(LOAD_GL)
#undef LOAD_GL
    return missing;
}
extern "C" void queue() { readback.Queue(2, 2); }
extern "C" int poll(float* depth) { return readback.Read(*depth); }
extern "C" void release() { readback.Release(); }
''', encoding="utf-8")
        library = directory / "readback.so"
        subprocess.run(shlex.split(os.environ.get("CXX", "c++")) + [
            "-std=c++17", "-O2", "-shared", "-fPIC", "-Wall", "-Wextra", "-Werror",
            "-I", str(root / "source"), str(glue),
            str(root / "source/platform/pc/shaderpack/ShaderDepthReadback.cpp"),
            "-o", str(library)], check=True)
        readback = ct.CDLL(str(library))
        readback.init.argtypes = [pointer]
        readback.poll.argtypes = [ct.POINTER(ct.c_float)]
        assert readback.init(ct.cast(get_proc, pointer)) == 0
        depth = ct.c_float(1.0)
        for expected in (0.375, 0.0, 1.0, 0.125, 0.75, 0.25, 0.5):
            clear_depth(expected)
            clear(0x100)  # GL_DEPTH_BUFFER_BIT
            readback.queue()
            flush()
            deadline = time.monotonic() + 2
            while not readback.poll(ct.byref(depth)):
                assert time.monotonic() < deadline, "readback did not complete"
                time.sleep(0.001)
            assert abs(depth.value - expected) < 0.00001, (depth.value, expected)
            assert get_error() == 0
        readback.queue()
        readback.release()
        assert not readback.poll(ct.byref(depth))
        assert get_error() == 0

    assert make_current(display, None, None, None)
    function("eglDestroyContext", ct.c_uint, [pointer, pointer])(display, context)
    function("eglDestroySurface", ct.c_uint, [pointer, pointer])(display, surface)
    function("eglTerminate", ct.c_uint, [pointer])(display)
    print("Real OpenGL PBO/fence readback: depth values, ring reuse and pending release passed")


if __name__ == "__main__":
    main()
