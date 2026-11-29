#!/usr/bin/env python
"""
turmeric-godot SConstruct.

Driven by the standard godot-cpp SConstruct.

Build:
    python3 -m SCons platform=macos   arch=arm64  target=template_debug  # macOS
    python3 -m SCons platform=linux   arch=x86_64 target=template_debug  # Linux
    python3 -m SCons platform=windows arch=x86_64 target=template_debug  # Windows

libturi.a (in ../turmeric) must be built PIC on Linux so it can link into the
GDExtension .so -- configure it with -DCMAKE_POSITION_INDEPENDENT_CODE=ON.
See README.md "Build" for the full prerequisite steps.

Windows is a MinGW-w64 / UCRT64 build (run this from an MSYS2 UCRT64 shell, and
build godot-cpp with use_mingw=yes). PE code is position-independent already, so
there is no PIC prerequisite there. See the libturi block below for which build
tree is picked up.

Binaries land under examples/spike/bin/ so the bundled Godot test project can
load them via `res://bin/...`.
"""

import os

env = SConscript("godot-cpp/SConstruct")

# --- libturi linkage ---------------------------------------------------------
# TURMERIC_ROOT may be set via env or ARGUMENTS; defaults to ../turmeric
turmeric_root = ARGUMENTS.get(
    "turmeric_root",
    os.environ.get("TURMERIC_ROOT", os.path.abspath("../turmeric")),
)
#
# Which build tree to take libturi.a from. `libturi=<path>` (or TURMERIC_LIBTURI)
# names the archive outright; otherwise we search, because the Windows bring-up
# builds into `build-win/` rather than `build-rel/` and requiring a second
# Release tree just to link the shim would be a needless step. The chosen path
# is printed -- picking up a Debug archive when you meant Release is exactly the
# kind of thing that should not happen silently.
#
libturi_a = ARGUMENTS.get("libturi", os.environ.get("TURMERIC_LIBTURI", ""))
if not libturi_a:
    if env["platform"] == "windows":
        candidates = ["build-win-rel", "build-win", "build-rel"]
    else:
        candidates = ["build-rel"]
    for cand in candidates:
        probe = os.path.join(turmeric_root, cand, "src", "libturi.a")
        if os.path.isfile(probe):
            libturi_a = probe
            break
    else:
        print("ERROR: libturi.a not found under {} in any of: {}".format(
            turmeric_root, ", ".join(candidates)))
        if env["platform"] == "windows":
            print("Build it from an MSYS2 UCRT64 shell with:")
            print("  (cd {} && cmake --build build-win --target libturi -j)".format(turmeric_root))
        else:
            print("Build it with: (cd {} && cmake --build build-rel --target libturi -j)".format(turmeric_root))
        print("Or point at one explicitly: scons libturi=/path/to/libturi.a")
        Exit(1)
elif not os.path.isfile(libturi_a):
    print("ERROR: libturi.a not found at {} (from libturi= / TURMERIC_LIBTURI)".format(libturi_a))
    Exit(1)
print("[turmeric-godot] linking libturi from {}".format(libturi_a))

env.Append(CPPPATH=["src/", os.path.join(turmeric_root, "src")])

# --- SPIKE: in-process JIT (turmeric docs/archive/jit-godot-embedding-spike.md)
# `jit=yes` links what the in-process route needs and nothing in the default
# build does: libtur_mir.a, which a JIT-enabled libturi.a references and does
# not hold. That is all. The first cut also had to name tur_front's object
# files out of the CMake build tree and link libturi.a whole; libturi now
# carries the front half and a table of its own runtime functions
# (turmeric docs/archive/jit-embedding-is-not-toolchain-free.md).
jit = ARGUMENTS.get("jit", "no") in ("yes", "1", "true")
jit_c_objects = []
if jit:
    build_tree = os.path.dirname(os.path.dirname(libturi_a))
    mir_a = os.path.join(build_tree, "libtur_mir.a")
    if not os.path.isfile(mir_a):
        print("ERROR: jit=yes needs a -DTUR_JIT=ON build tree; missing: " + mir_a)
        Exit(1)
    print("[turmeric-godot] jit=yes: MIR from {}".format(mir_a))
    env.Append(CPPDEFINES=["TG_SPIKE_JIT"])
    c_env = env.Clone()
    c_env.Append(CPPDEFINES=[("TUR_HAVE_JIT", 1), "_GNU_SOURCE"])
    jit_c_objects = [c_env.SharedObject("src/jit/jit_front.c")]
    env.Append(LIBS=[File(libturi_a), File(mir_a)])
else:
    env.Append(LIBS=[File(libturi_a)])

sources = Glob("src/*.cpp") + Glob("src/bridge/*.cpp") + Glob("src/aot/*.cpp")
sources += jit_c_objects

if env["platform"] == "macos":
    library = env.SharedLibrary(
        "examples/spike/bin/libturmeric-godot.{}.{}.framework/libturmeric-godot.{}.{}".format(
            env["platform"], env["target"], env["platform"], env["target"]
        ),
        source=sources,
    )
else:
    library = env.SharedLibrary(
        "examples/spike/bin/libturmeric-godot{}{}".format(env["suffix"], env["SHLIBSUFFIX"]),
        source=sources,
    )

Default(library)

# --- Sync built framework into every examples/*/ project ---------------------
# Each demo project (paddle-pong-tur, future examples) holds its own
# turmeric-godot.gdextension manifest pointing at res://bin/... -- and
# needs the built framework dropped under its bin/. Rather than the
# user copying after every build, post a SCons action that mirrors
# examples/spike/bin/ into every sibling example with a manifest.
import shutil

def _sync_examples(target, source, env):
    spike_bin = "examples/spike/bin"
    if not os.path.isdir(spike_bin):
        return
    artifacts = [os.path.join(spike_bin, e) for e in os.listdir(spike_bin)
                 if not e.startswith(".")]
    if not artifacts:
        return
    for entry in os.listdir("examples"):
        proj = os.path.join("examples", entry)
        if entry == "spike" or not os.path.isdir(proj):
            continue
        if not os.path.isfile(os.path.join(proj, "turmeric-godot.gdextension")):
            continue
        dst_bin = os.path.join(proj, "bin")
        os.makedirs(dst_bin, exist_ok=True)
        for art in artifacts:
            dst = os.path.join(dst_bin, os.path.basename(art))
            if os.path.isdir(art):
                if os.path.exists(dst):
                    shutil.rmtree(dst)
                shutil.copytree(art, dst, symlinks=False)
            else:
                shutil.copy2(art, dst)
        print("[turmeric-godot] synced bin -> {}".format(dst_bin))

env.AddPostAction(library, _sync_examples)
