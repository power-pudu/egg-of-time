"""Assembles the Windows or Linux release: the runtime and the kit that builds the game on the player's machine.

The release holds no game code or data: runtime/game_build.c makes the game library from the player's ROM with
the tools in kit/ (see DESIGN.md, "Release builds"). This script copies

  <build>/Egg of Time.exe, SDL3, FFmpeg and libcurl DLLs,  the runtime (a build with -DEGG_RUNTIME_ONLY=OFF or ON),
  egg-steam.exe                                           and the Steam helper (32-bit, Windows)
  mods/
  librashader.dll (--librashader)                         librashader, which runs Slang shader mods
  kit/lib/libeggoftime.a                                  its import library, which the game library links against
  kit/include, kit/recomp, kit/config                     the recompiler and its inputs (runtime/recomp.h, dispatch.h)
  kit/dsd, kit/python, kit/llvm                           dsd, embeddable CPython, and the part of llvm-mingw that
                                                          compiles and links the game library (found by asking
                                                          clang for the headers and lld for the libraries it reads)
  kit/xdelta3 (--xdelta)                                  xdelta3, for translation patches in xdelta format
  kit/licenses, README.txt, LICENSE.md

and writes kit/kit.id, a hash of what decides the generated code, so a release with other code rebuilds it.

The Linux release (made on Linux) holds "Egg of Time" (SDL3 linked in statically), the FFmpeg shared libraries it
finds next to itself (RPATH $ORIGIN; libcurl is the system's), kit/include, kit/recomp, kit/config, kit/dsd and kit/zig
(the Zig executable and the headers it reads for the game library, so no system compiler or /usr/include is needed:
SteamOS has neither): the player's python3 does the rest, and the game library needs no import library. It is a .tar.gz, which keeps the executable bits,
and (--appimage) the same files as an AppImage: AppRun, a .desktop file and the icon added, packed by appimagetool
with the given type 2 runtime. With --appimage-update the AppImage carries that update information (appimagetool -u)
and gets a .zsync file next to it, which the release publishes so AppImageUpdate can fetch only the changed blocks.
The AppImage is read-only, so there the runtime keeps its data in
~/.local/share/EggOfTime/ (rt_data_dir, runtime/main.c).

The macOS release (made on macOS, Apple Silicon) is the Linux one as an app: "Egg of Time.app", with the executable
in Contents/MacOS, the FFmpeg dylibs (built from source, LGPL) in Contents/Frameworks, everything else in
Contents/Resources, plus kit/python (python-build-standalone: macOS has no Python of its own). Every Mach-O file is
ad-hoc signed, then the app; it is zipped by ditto. The app must stay unchanged, so the runtime keeps its data in
~/Library/Application Support/EggOfTime/.

Usage: python -I scripts/package.py --build <dir> --llvm <llvm-mingw dir> --python-embed <python-*-embed-amd64.zip>
           --dsd <dsd.exe> --dsd-license <file> --sdl <SDL3 dir> --ffmpeg <FFmpeg dir> --curl <curl dir>
           --rcheevos <rcheevos source dir> --out <dir> [--zip <file>]
           [--xdelta <xdelta3.exe> --xdelta-license <file>] [--librashader <dll> --librashader-license <file>]
       python3 -I scripts/package.py --build <dir> --dsd <dsd> --dsd-license <file> --zig <Zig dir> --sdl <SDL3 source dir>
           --ffmpeg <FFmpeg shared build dir> --rcheevos <rcheevos source dir> --out <dir> [--tar <file.tar.gz>] [--xdelta <xdelta3> --xdelta-license <file>]
           [--appimage <file.AppImage> --appimagetool <appimagetool> --appimage-runtime <runtime-x86_64>
            [--appimage-update <update information>]]
           [--librashader <librashader.so> --librashader-license <file>]
       python3 -I scripts/package.py (macOS) as on Linux, plus --python <python-build-standalone install_only dir>
           --version <tag>, with --zip <file.zip> and no AppImage options
"""

import argparse
import glob
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

WINDOWS = sys.platform == "win32"
MACOS = sys.platform == "darwin"
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FORBIDDEN = re.compile(r"(^|/)(gen|extract|asm|ghidra)/|\.(nds|sav|state)$", re.I)


def copy(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copy2(src, dst)


def copy_tree(src, dst, pattern="**/*"):
    for f in glob.glob(os.path.join(src, pattern), recursive=True):
        if os.path.isfile(f) and "__pycache__" not in f:
            copy(f, os.path.join(dst, os.path.relpath(f, src)))


def llvm_subset(llvm, kit_include, implib):
    """Files of llvm-mingw (relative paths) needed to compile and link the game library."""
    # clang and lld report absolute paths: a relative llvm would match none of them and leave out every header,
    # crt object and import library.
    llvm = os.path.abspath(llvm)
    files = set()
    for pattern in ("clang.exe", "clang-[0-9]*.exe", "ld.lld.exe", "lld.exe", "libLLVM-*.dll", "libclang-cpp.dll",
                    "libc++.dll", "libunwind.dll", "libwinpthread-1.dll", "*.cfg"):
        files.update(os.path.relpath(f, llvm) for f in glob.glob(os.path.join(llvm, "bin", pattern)))
    clang = os.path.join(llvm, "bin", "clang.exe")
    flags = ["-std=c11", "-O1", "-w", "-fwrapv", "-DNDEBUG", "-DEGG_SINGLE_SCREEN=1", "-DRT_GAME_LIB", "-I", kit_include]
    with tempfile.TemporaryDirectory() as tmp:
        probe = os.path.join(tmp, "probe.c")
        with open(probe, "w") as f:
            f.write('#include "dispatch.h"\nint probe(void) { return 0; }\n')
        deps = subprocess.run([clang, *flags, "-M", probe], check=True, capture_output=True, text=True).stdout
        for p in re.split(r"(?<!\\)\s+", deps.replace("\\\n", " ")):
            p = os.path.normpath(p.replace("\\ ", " "))
            if p.lower().startswith(os.path.normpath(llvm).lower()):
                files.add(os.path.relpath(p, llvm))
        obj = os.path.join(tmp, "probe.o")
        subprocess.run([clang, *flags, "-c", probe, "-o", obj], check=True)
        out = subprocess.run([clang, "-shared", "-o", os.path.join(tmp, "probe.dll"), obj, implib, "-Wl,--verbose"],
                             check=True, capture_output=True, text=True)
        for m in re.finditer(r"Reading (\S+\.(?:a|o))\s*$", out.stdout + out.stderr, re.M):
            p = os.path.normpath(m.group(1))
            if p.lower().startswith(os.path.normpath(llvm).lower()):
                files.add(os.path.relpath(p, llvm))
    for need in ("setjmp.h", "dllcrt2.o"):
        if not any(os.path.basename(f) == need for f in files):
            sys.exit(f"llvm-mingw subset lacks {need}: clang or lld did not report it under {llvm}")
    files.add("LICENSE.TXT")
    return sorted(files)


ZIG_TARGET = "aarch64-macos" if MACOS else "x86_64-linux-gnu"  # runtime/game_build.c, ZIG_TARGET
ZIG_FLAGS = ["cc", "-target", ZIG_TARGET, "-g0"]  # runtime/game_build.c, cc_command
ZIG_LINK = ["-Wl,-undefined,dynamic_lookup"] if MACOS else []  # runtime/game_build.c, build_thread


def zig_probe(zig, kit_include, tmp, deps=False):
    """Compiles and links a probe game library with zig as runtime/game_build.c does; its header list with deps."""
    flags = [*ZIG_FLAGS, "-std=c11", "-O1", "-w", "-fwrapv", "-DNDEBUG", "-DEGG_SINGLE_SCREEN=1", "-DRT_GAME_LIB",
             "-fPIC", "-Xclang", "-O1", "-I", kit_include]
    probe = os.path.join(tmp, "probe.c")
    with open(probe, "w") as f:
        f.write('#include "dispatch.h"\nint probe(void) { return 0; }\n')
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=os.path.join(tmp, "cache"), ZIG_LOCAL_CACHE_DIR=os.path.join(tmp, "cache"))
    headers = ""
    if deps:
        headers = subprocess.run([zig, *flags, "-M", probe], check=True, capture_output=True, text=True, env=env).stdout
    obj = os.path.join(tmp, "probe.o")
    subprocess.run([zig, *flags, "-c", probe, "-o", obj], check=True, env=env)
    subprocess.run([zig, *ZIG_FLAGS, "-shared", "-o", os.path.join(tmp, "probe.so"), "-nostdlib", *ZIG_LINK, obj],
                   check=True, env=env)
    return headers


def zig_subset(zig_dir, kit_include):
    """Files of Zig (relative paths) needed to compile and link the game library: the executable, the headers the
    probe reads, and lib/std/std.zig, by which zig finds its lib folder."""
    zig_dir = os.path.realpath(zig_dir)
    files = {"zig", "LICENSE", os.path.join("lib", "std", "std.zig")}
    if MACOS:  # what zig links macOS code with: its SDKSettings.json and libSystem stubs, not reported by -M
        darwin = os.path.join(zig_dir, "lib", "libc", "darwin")
        files.update(os.path.relpath(f, zig_dir) for f in glob.glob(os.path.join(darwin, "**", "*"), recursive=True)
                     if os.path.isfile(f))
    with tempfile.TemporaryDirectory() as tmp:
        deps = zig_probe(os.path.join(zig_dir, "zig"), kit_include, tmp, deps=True)
    for p in re.split(r"(?<!\\)\s+", deps.replace("\\\n", " ")):
        if not p or p.endswith(":"):
            continue
        # zig reports a path under the working directory relative to it (CI's deps/zig-*)
        p = os.path.realpath(p.replace("\\ ", " "))
        if p.startswith(zig_dir + os.sep):
            files.add(os.path.relpath(p, zig_dir))
    if not any(os.path.basename(f) == "setjmp.h" for f in files):
        sys.exit(f"Zig subset lacks setjmp.h: zig did not report it under {zig_dir}")
    return sorted(files)


def mode(name, isdir):
    """Executable only where it runs (copies from a Windows drive are all 0777)."""
    return 0o755 if isdir or name in ("Egg of Time", "dsd", "xdelta3", "zig", "AppRun", "install-desktop-entry.sh") or ".so." in name else 0o644

INFO_PLIST = """<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleExecutable</key><string>Egg of Time</string>
  <key>CFBundleIdentifier</key><string>io.github.power-pudu.eggoftime</string>
  <key>CFBundleName</key><string>Egg of Time</string>
  <key>CFBundleDisplayName</key><string>Egg of Time</string>
  <key>CFBundleIconFile</key><string>eggoftime</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>{version}</string>
  <key>CFBundleVersion</key><string>{version}</string>
  <key>LSMinimumSystemVersion</key><string>13.0</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.role-playing-games</string>
  <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
"""


def mac_icon(target):
    """res/icon.png as an .icns, by sips and iconutil."""
    with tempfile.TemporaryDirectory() as tmp:
        iconset = os.path.join(tmp, "eggoftime.iconset")
        os.makedirs(iconset)
        for size in (16, 32, 128, 256, 512):
            for scale in (1, 2):
                name = f"icon_{size}x{size}{'@2x' if scale == 2 else ''}.png"
                subprocess.run(["sips", "-z", str(size * scale), str(size * scale), os.path.join(ROOT, "res", "icon.png"),
                                "--out", os.path.join(iconset, name)], check=True, capture_output=True)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        subprocess.run(["iconutil", "-c", "icns", iconset, "-o", target], check=True)


def mac_bundle(app, ffmpeg, version):
    """Turns the release folder into a macOS app: the executable in Contents/MacOS, FFmpeg's dylibs in
    Contents/Frameworks (found by the executable's @executable_path/../Frameworks rpath), the rest in
    Contents/Resources (SDL_GetBasePath's folder in an app), then an ad-hoc signature over all of it."""
    contents = os.path.join(app, "Contents")
    res = os.path.join(contents, "Resources")
    flat = app + ".flat"
    os.rename(app, flat)
    os.makedirs(os.path.join(contents, "MacOS"))
    os.rename(flat, res)
    exe = os.path.join(contents, "MacOS", "Egg of Time")
    os.rename(os.path.join(res, "Egg of Time"), exe)
    frameworks = os.path.join(contents, "Frameworks")
    for f in glob.glob(os.path.join(ffmpeg, "lib", "lib*.dylib")):
        # Each library under the name the executable asks for (@rpath/libavcodec.62.dylib), not its symlinks.
        if re.search(r"/lib(avformat|avcodec|avutil|swscale|swresample)\.\d+\.dylib$", f):
            copy(os.path.realpath(f), os.path.join(frameworks, os.path.basename(f)))
    if len(glob.glob(os.path.join(frameworks, "*.dylib"))) != 5:
        sys.exit("FFmpeg's five dylibs not found in " + ffmpeg)
    rpaths = subprocess.run(["otool", "-l", exe], check=True, capture_output=True, text=True).stdout
    if "@executable_path/../Frameworks" not in rpaths:
        subprocess.run(["install_name_tool", "-add_rpath", "@executable_path/../Frameworks", exe], check=True)
    with open(os.path.join(contents, "Info.plist"), "w", newline="\n") as f:
        f.write(INFO_PLIST.format(version=version.lstrip("v")))
    mac_icon(os.path.join(res, "eggoftime.icns"))
    for d, dirs, files in os.walk(app):
        for n in dirs + files:
            path = os.path.join(d, n)
            if not os.path.islink(path):
                os.chmod(path, 0o755 if n in dirs or os.access(path, os.X_OK) else 0o644)
    # Apple Silicon runs no unsigned code: each tool and library in Resources (dsd, Zig, Python, librashader) is
    # signed on its own first, as the bundle's signature only seals them as resources.
    macho = (b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe")
    for d, dirs, files in os.walk(res):
        for n in files:
            path = os.path.join(d, n)
            if not os.path.islink(path):
                with open(path, "rb") as fh:
                    if fh.read(4) in macho:
                        subprocess.run(["codesign", "--force", "--sign", "-", path], check=True)
    subprocess.run(["codesign", "--force", "--deep", "--sign", "-", app], check=True)
    subprocess.run(["codesign", "--verify", "--deep", "--strict", app], check=True)


def anonymous(info):
    """A tar entry without the packager's user and group."""
    info.uid = info.gid = 0
    info.uname = info.gname = ""
    info.mode = mode(os.path.basename(info.name), info.isdir())
    return info


APP_RUN = """#!/bin/sh
here="$(dirname "$(readlink -f "$0")")"
exec "$here/Egg of Time" "$@"
"""

DESKTOP = """[Desktop Entry]
Type=Application
Name=Egg of Time
Comment=Native PC port of Chrono Trigger (Nintendo DS)
Exec=eggoftime %f
Icon=eggoftime
Categories=Game;RolePlaying;
Terminal=false
"""


INSTALL_DESKTOP = """#!/bin/sh
# Adds Egg of Time to the application menu, with its icon, for this folder where it is now.
here="$(dirname "$(readlink -f "$0")")"
apps="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
mkdir -p "$apps"
cat > "$apps/eggoftime.desktop" <<END
[Desktop Entry]
Type=Application
Name=Egg of Time
Comment=Native PC port of Chrono Trigger (Nintendo DS)
Exec="$here/Egg of Time" %f
Path=$here
Icon=$here/eggoftime.png
Categories=Game;RolePlaying;
Terminal=false
END
echo "Added $apps/eggoftime.desktop"
"""


def appimage(out, target, tool, runtime, update):
    """Packs the release folder as an AppImage, with its update information and .zsync file when update is given."""
    with tempfile.TemporaryDirectory() as tmp:
        appdir = os.path.join(tmp, "EggOfTime.AppDir")
        shutil.copytree(out, appdir, ignore=shutil.ignore_patterns("install-desktop-entry.sh"))
        for name, text in (("AppRun", APP_RUN), ("eggoftime.desktop", DESKTOP)):
            with open(os.path.join(appdir, name), "w", newline="\n") as f:
                f.write(text)
        copy(os.path.join(ROOT, "res", "icon.png"), os.path.join(appdir, "eggoftime.png"))
        copy(os.path.join(ROOT, "res", "icon.png"), os.path.join(appdir, ".DirIcon"))
        for d, dirs, files in os.walk(appdir):
            for n in dirs + files:
                os.chmod(os.path.join(d, n), mode(n, n in dirs))
        # appimagetool is itself an AppImage: extracting it avoids needing FUSE on the build machine.
        env = dict(os.environ, ARCH="x86_64", APPIMAGE_EXTRACT_AND_RUN="1")
        cmd = [tool, "--no-appstream", "--runtime-file", runtime]
        if update:
            cmd += ["-u", update]
        subprocess.run(cmd + [appdir, target], check=True, env=env, cwd=os.path.dirname(target))
    if update and not os.path.isfile(target + ".zsync"):
        sys.exit(f"appimagetool made no {target}.zsync")


def kit_id(kit):
    """Hash of everything that decides the game library's code."""
    h = hashlib.sha1()
    for part in ("recomp", "config", "include"):
        for f in sorted(glob.glob(os.path.join(kit, part, "**", "*"), recursive=True)):
            if os.path.isfile(f):
                h.update(os.path.relpath(f, kit).replace("\\", "/").encode() + b"\0")
                with open(f, "rb") as fh:
                    h.update(fh.read().replace(b"\r\n", b"\n") + b"\0")
    return h.hexdigest()


def main():
    ap = argparse.ArgumentParser()
    for a in ("build", "dsd", "dsd-license", "sdl", "ffmpeg", "rcheevos", "out"):
        ap.add_argument("--" + a, required=True)
    for a in ("llvm", "python-embed", "curl"):
        ap.add_argument("--" + a, required=WINDOWS)
    ap.add_argument("--zig", required=not WINDOWS)
    ap.add_argument("--python", required=MACOS)  # python-build-standalone's install_only folder ("python")
    ap.add_argument("--version", default="dev")
    ap.add_argument("--xdelta")
    ap.add_argument("--xdelta-license")
    ap.add_argument("--librashader")
    ap.add_argument("--librashader-license")
    ap.add_argument("--zip")
    ap.add_argument("--tar")
    for a in ("appimage", "appimagetool", "appimage-runtime", "appimage-update"):
        ap.add_argument("--" + a)
    args = ap.parse_args()
    out = os.path.abspath(args.out)
    if os.path.exists(out):
        shutil.rmtree(out)
    kit = os.path.join(out, "kit")

    # The runtime.
    exe = "Egg of Time.exe" if WINDOWS else "Egg of Time"
    if WINDOWS:
        for pattern in (exe, "SDL3.dll", "av*.dll", "sw*.dll", "libcurl*.dll", "egg-steam.exe"):
            for f in glob.glob(os.path.join(args.build, pattern)):
                copy(f, os.path.join(out, os.path.basename(f)))
    else:
        copy(os.path.join(args.build, exe), os.path.join(out, exe))
        # Each library under its soname (libavcodec.so.62), the name the executable asks for (macOS: mac_bundle).
        for f in glob.glob(os.path.join(args.ffmpeg, "lib", "lib*.so.*")):
            if re.search(r"/lib(avformat|avcodec|avutil|swscale|swresample)\.so\.\d+$", f.replace("\\", "/")):
                copy(os.path.realpath(f), os.path.join(out, os.path.basename(f)))
    if not os.path.exists(os.path.join(out, exe)):
        sys.exit(f"no '{exe}' in " + args.build)
    if args.librashader:
        lib = "librashader" + (".dll" if WINDOWS else ".dylib" if MACOS else ".so")
        copy(args.librashader, os.path.join(out, lib))
    for d in ("cutscenes", "music", "translation", "shaders", "graphics"):
        copy(os.path.join(ROOT, "res", "mods", d, "readme.txt"), os.path.join(out, "mods", d, "readme.txt"))
    readme = "README.txt" if WINDOWS else "README-macos.txt" if MACOS else "README-linux.txt"
    copy(os.path.join(ROOT, "res", "release", readme), os.path.join(out, "README.txt"))
    copy(os.path.join(ROOT, "LICENSE.md"), os.path.join(out, "LICENSE.md"))
    if not WINDOWS and not MACOS:  # the application menu entry; its name is the window's app ID (runtime/main.c)
        copy(os.path.join(ROOT, "res", "icon.png"), os.path.join(out, "eggoftime.png"))
        with open(os.path.join(out, "install-desktop-entry.sh"), "w", newline="\n") as f:
            f.write(INSTALL_DESKTOP)
        os.chmod(os.path.join(out, "install-desktop-entry.sh"), 0o755)
    # RecompLauncher reads it from the top of the release (and from the AppImage's root, made from this folder).
    copy(os.path.join(ROOT, "recomplauncher.json"), os.path.join(out, "recomplauncher.json"))
    implib = os.path.join(args.build, "libeggoftime.a")
    if WINDOWS:
        copy(implib, os.path.join(kit, "lib", "libeggoftime.a"))

    # The recompiler and its inputs.
    for h in ("recomp.h", "dispatch.h"):
        copy(os.path.join(ROOT, "runtime", h), os.path.join(kit, "include", h))
    for f in glob.glob(os.path.join(ROOT, "tools", "recomp", "*")):
        if f.endswith((".py", ".txt")) and not f.endswith("disfunc.py"):
            copy(f, os.path.join(kit, "recomp", os.path.basename(f)))
    copy_tree(os.path.join(ROOT, "config"), os.path.join(kit, "config"), "**/*.txt")
    copy_tree(os.path.join(ROOT, "config"), os.path.join(kit, "config"), "**/*.yaml")

    # The tools.
    copy(args.dsd, os.path.join(kit, "dsd", "dsd" + (".exe" if WINDOWS else "")))
    lic = os.path.join(kit, "licenses")
    if args.xdelta:
        xdelta = os.path.join(kit, "xdelta3", "xdelta3" + (".exe" if WINDOWS else ""))
        copy(args.xdelta, xdelta)
        if not WINDOWS:
            os.chmod(xdelta, 0o755)
        if args.xdelta_license:
            copy(args.xdelta_license, os.path.join(lic, "xdelta3.txt"))
    if WINDOWS:
        with zipfile.ZipFile(args.python_embed) as z:
            z.extractall(os.path.join(kit, "python"))
        # xdelta3.exe is built with the MSVC runtime: keep its DLLs beside it so a machine without the
        # redistributable can still apply xdelta translation patches.
        if args.xdelta:
            for dll in glob.glob(os.path.join(kit, "python", "vcruntime140*.dll")):
                copy(dll, os.path.join(kit, "xdelta3", os.path.basename(dll)))
        for rel in llvm_subset(args.llvm, os.path.join(kit, "include"), implib):
            copy(os.path.join(args.llvm, rel), os.path.join(kit, "llvm", rel))
        copy(os.path.join(args.llvm, "LICENSE.TXT"), os.path.join(lic, "llvm-mingw.txt"))
        copy(os.path.join(kit, "python", "LICENSE.txt"), os.path.join(lic, "python.txt"))
        copy(os.path.join(args.curl, "COPYING.txt"), os.path.join(lic, "curl.txt"))
    else:
        os.chmod(os.path.join(kit, "dsd", "dsd"), 0o755)
        for rel in zig_subset(args.zig, os.path.join(kit, "include")):
            copy(os.path.join(args.zig, rel), os.path.join(kit, "zig", rel))
        os.chmod(os.path.join(kit, "zig", "zig"), 0o755)
        copy(os.path.join(args.zig, "LICENSE"), os.path.join(lic, "zig.txt"))
        if MACOS:  # macOS has no Python of its own
            shutil.copytree(args.python, os.path.join(kit, "python"), symlinks=True)
            for f in glob.glob(os.path.join(kit, "python", "lib", "python3*", "LICENSE.txt")):
                copy(f, os.path.join(lic, "python.txt"))
        # The subset alone must do what the player's first start does.
        with tempfile.TemporaryDirectory() as tmp:
            zig_probe(os.path.join(kit, "zig", "zig"), os.path.join(kit, "include"), tmp)
    copy(args.dsd_license, os.path.join(lic, "dsd.txt"))
    copy(os.path.join(ROOT, "res", "licenses", "fusion-pixel-font.txt"), os.path.join(lic, "fusion-pixel-font.txt"))
    copy(os.path.join(args.sdl, "LICENSE.txt"), os.path.join(lic, "SDL3.txt"))
    ffmpeg_license = os.path.join(args.ffmpeg, "LICENSE.txt")
    if not os.path.isfile(ffmpeg_license):  # macOS: FFmpeg built from source, its LICENSE.md copied to its prefix
        ffmpeg_license = os.path.join(args.ffmpeg, "LICENSE.md")
    copy(ffmpeg_license, os.path.join(lic, "FFmpeg.txt"))
    copy(os.path.join(args.rcheevos, "LICENSE"), os.path.join(lic, "rcheevos.txt"))
    if args.librashader_license:
        copy(args.librashader_license, os.path.join(lic, "librashader.txt"))

    with open(os.path.join(kit, "kit.id"), "w", newline="\n") as f:
        f.write(kit_id(kit) + "\n")

    # Nothing of the game may be in the release.
    bad = [p for p in (os.path.relpath(f, out).replace("\\", "/") for f in glob.glob(os.path.join(out, "**", "*"),
                                                                                    recursive=True))
           if FORBIDDEN.search(p)]
    if bad:
        sys.exit("release contains game files: " + ", ".join(bad[:10]))

    if MACOS:
        mac_bundle(out, args.ffmpeg, args.version)
    size = sum(os.path.getsize(f) for f in glob.glob(os.path.join(out, "**", "*"), recursive=True) if os.path.isfile(f))
    print(f"{out}: {size / 1e6:.0f} MB")
    if args.zip and MACOS:  # ditto keeps the symlinks, executable bits and signature
        subprocess.run(["ditto", "-c", "-k", "--keepParent", out, args.zip], check=True)
        print(f"{args.zip}: {os.path.getsize(args.zip) / 1e6:.0f} MB")
    elif args.zip:
        with zipfile.ZipFile(args.zip, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for f in sorted(glob.glob(os.path.join(out, "**", "*"), recursive=True)):
                if os.path.isfile(f):
                    z.write(f, os.path.join("Egg of Time", os.path.relpath(f, out)))
        print(f"{args.zip}: {os.path.getsize(args.zip) / 1e6:.0f} MB")
    if args.tar:
        with tarfile.open(args.tar, "w:gz", compresslevel=9) as t:
            t.add(out, "Egg of Time", filter=anonymous)
        print(f"{args.tar}: {os.path.getsize(args.tar) / 1e6:.0f} MB")
    if args.appimage:
        appimage(out, os.path.abspath(args.appimage), os.path.abspath(args.appimagetool),
                 os.path.abspath(args.appimage_runtime), args.appimage_update)
        print(f"{args.appimage}: {os.path.getsize(args.appimage) / 1e6:.0f} MB")


if __name__ == "__main__":
    main()
