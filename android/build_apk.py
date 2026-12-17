"""Builds the Egg of Time APK from native libraries already built with CMake (one build folder per ABI), with the
Android SDK's own tools (javac, d8, aapt2, zipalign, apksigner): no Gradle.

  python android/build_apk.py --out EggOfTime.apk <build folder>...

A build folder holds libmain.so (the runtime), SDL's libSDL3.so, and TinyCC: libtcc.so (the compiler, a program)
and libtcc1.a (its runtime library); FFmpeg's libraries come from android/build_ffmpeg.sh. Its ABI is read from CMakeCache.txt (ANDROID_ABI), and so are SDL's and
TinyCC's source folders (SDL's Java sources, TinyCC's headers and licence).

The APK never holds the game's code: the phone builds it on the first start (runtime/game_build.c) with the kit
in assets/buildkit/ (not kit/: SDL opens a relative path in internal storage first, where the phone's copy
is kit/): the recompiler's config (config/: dsd's symbols and relocations, by version of the game), its
overrides.txt and extra_code.txt, the headers the generated code includes (TinyCC's own, android/tcc_include/,
runtime/recomp.h and dispatch.h), libtcc1.a by ABI, TinyCC's licence, and kit.id, a hash of all of it, of the
translator's sources (runtime/rom_extract.c, recomp_*.c) and of libtcc.so (a new one makes the phone build the game
again).
Signed with the debug keystore (~/.android/debug.keystore, made if missing), or with --release the release key."""
import argparse
import glob
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
FFMPEG = os.path.join(os.path.dirname(HERE), "build-android-ffmpeg")  # android/build_ffmpeg.sh's, a folder per ABI
FFMPEG_LIBS = ["lib%s.so" % name for name in ("avformat", "avcodec", "avutil", "swscale", "swresample")]


def sdk_dir():
    for var in ("ANDROID_HOME", "ANDROID_SDK_ROOT"):
        if os.environ.get(var):
            return os.environ[var]
    return os.path.join(os.environ.get("LOCALAPPDATA", ""), "Android", "Sdk")


def newest(pattern):
    found = sorted(glob.glob(pattern), key=lambda p: [int(x) if x.isdigit() else x for x in os.path.basename(p).replace("-", ".").split(".")])
    if not found:
        sys.exit("not found: " + pattern)
    return found[-1]


def tool(build_tools, name):
    for ext in ("", ".exe", ".bat"):
        path = os.path.join(build_tools, name + ext)
        if os.path.exists(path):
            return path
    sys.exit("not found: " + name + " in " + build_tools)


def run(*args):
    subprocess.run(list(args), check=True)


def cache_value(build, name):
    with open(os.path.join(build, "CMakeCache.txt"), encoding="utf-8") as f:
        for line in f:
            if line.startswith(name + ":"):
                return line.split("=", 1)[1].strip()
    sys.exit(build + ": no " + name + " in CMakeCache.txt")


def abi_of(build):
    return cache_value(build, "ANDROID_ABI")


def kit_files(builds):
    """The kit: {path in assets/buildkit/: file on disk}."""
    root = os.path.dirname(HERE)
    kit = {}
    for path in glob.glob(os.path.join(root, "config", "**", "*.txt"), recursive=True):
        if os.path.basename(path) in ("symbols.txt", "relocs.txt"):
            kit["config/" + os.path.relpath(path, os.path.join(root, "config")).replace(os.sep, "/")] = path
    for name in ("overrides.txt", "extra_code.txt"):
        kit["recomp/" + name] = os.path.join(root, "tools", "recomp", name)
    tcc = cache_value(builds[0], "TINYCC_SOURCE_DIR")
    for path in glob.glob(os.path.join(tcc, "include", "*.h")) + glob.glob(os.path.join(HERE, "tcc_include", "*.h")):
        kit["include/" + os.path.basename(path)] = path
    for name in ("recomp.h", "dispatch.h"):
        kit["include/" + name] = os.path.join(root, "runtime", name)
    kit["licenses/tinycc.txt"] = os.path.join(tcc, "COPYING")
    kit["licenses/xdelta3.txt"] = os.path.join(cache_value(builds[0], "XDELTA_SOURCE_DIR"), "xdelta3", "LICENSE")
    kit["licenses/liblzma.txt"] = os.path.join(cache_value(builds[0], "XZ_SOURCE_DIR"), "COPYING.0BSD")
    if cache_value(builds[0], "EGG_MEDIA") == "ON":
        kit["licenses/ffmpeg.txt"] = os.path.join(FFMPEG, abi_of(builds[0]), "COPYING.LGPLv2.1")
    for build in builds:
        kit["lib/%s/libtcc1.a" % abi_of(build)] = os.path.join(build, "libtcc1.a")
    return kit


def id_files(builds):
    """What else makes the game library, hashed into kit.id but not in the kit: the translator's sources (in
    libmain.so on the phone, as recomp.py is in the PC's kit) and each ABI's compiler. {name: file on disk}."""
    root = os.path.dirname(HERE)
    ids = {}
    for pattern in ("rom_extract.[ch]", "recomp_project.[ch]", "recomp_translate.[ch]", "recomp_gen.[ch]"):
        for path in glob.glob(os.path.join(root, "runtime", pattern)):
            ids["runtime/" + os.path.basename(path)] = path
    for build in builds:
        ids["tcc/%s/libtcc.so" % abi_of(build)] = os.path.join(build, "libtcc.so")
    return ids


def kit_id(kit, ids):
    """kit.id: a hash of the kit and of id_files' files (a new one makes the phone build the game again)."""
    digest = hashlib.sha1()
    for name, path in sorted(list(kit.items()) + list(ids.items())):
        with open(path, "rb") as f:
            data = f.read()
        digest.update(name.encode() + b"\0" + len(data).to_bytes(8, "little") + data)
    return digest.hexdigest()


def version_args(version):
    """aapt2's version name and code for a release (X.Y.Z: code X*10000 + Y*100 + Z, so updates install over it)."""
    if not version:
        return []
    x, y, z = (int(n) for n in version.lstrip("v").split("."))
    return ["--version-name", version.lstrip("v"), "--version-code", str(x * 10000 + y * 100 + z), "--replace-version"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sdl", help="SDL3 source folder (default: the first build's)")
    ap.add_argument("--out", default="EggOfTime.apk")
    ap.add_argument("--version", help="release version X.Y.Z (default: the manifest's, dev)")
    ap.add_argument("--release", action="store_true",
                    help="sign with the release key (~/.android/eggoftime-release.jks, its password in eggoftime-release.pass)")
    ap.add_argument("builds", nargs="+")
    a = ap.parse_args()

    sdk = sdk_dir()
    build_tools = newest(os.path.join(sdk, "build-tools", "*"))
    android_jar = os.path.join(newest(os.path.join(sdk, "platforms", "android-35*")), "android.jar")
    work = tempfile.mkdtemp(prefix="eggapk")
    try:
        classes = os.path.join(work, "classes")
        sdl = a.sdl or cache_value(a.builds[0], "SDL3_SOURCE_DIR")
        java = glob.glob(os.path.join(sdl, "android-project", "app", "src", "main", "java", "org", "libsdl", "app", "*.java"))
        java += glob.glob(os.path.join(HERE, "java", "**", "*.java"), recursive=True)
        run("javac", "--release", "11", "-nowarn", "-encoding", "UTF-8", "-cp", android_jar, "-d", classes, *java)
        dex = os.path.join(work, "dex")
        os.makedirs(dex)
        run(tool(build_tools, "d8"), "--release", "--min-api", "26", "--lib", android_jar, "--output", dex,
            *glob.glob(os.path.join(classes, "**", "*.class"), recursive=True))

        base, res = os.path.join(work, "base.apk"), os.path.join(work, "res.zip")
        run(tool(build_tools, "aapt2"), "compile", "--dir", os.path.join(HERE, "res"), "-o", res)  # the launcher icon
        run(tool(build_tools, "aapt2"), "link", "-o", base, "--manifest", os.path.join(HERE, "AndroidManifest.xml"), "-I", android_jar, res,
            *version_args(a.version))
        with zipfile.ZipFile(base, "a", zipfile.ZIP_DEFLATED) as z:
            z.write(os.path.join(dex, "classes.dex"), "classes.dex")
            for build in a.builds:
                abi = abi_of(build)
                libs = {"libmain.so": os.path.join(build, "libmain.so"),
                        "libSDL3.so": newest(os.path.join(build, "_deps", "sdl3-build", "libSDL3.so")),
                        "libtcc.so": os.path.join(build, "libtcc.so")}
                if cache_value(build, "EGG_MEDIA") == "ON":
                    for name in FFMPEG_LIBS:
                        libs[name] = os.path.join(FFMPEG, abi, "lib", name)
                for name, path in libs.items():
                    z.write(path, "lib/%s/%s" % (abi, name))
            kit = kit_files(a.builds)
            for name in sorted(kit):
                z.write(kit[name], "assets/buildkit/" + name)
            z.writestr("assets/buildkit/files.txt", "".join(name + "\n" for name in sorted(kit)))  # what the phone copies
            z.writestr("assets/buildkit/kit.id", kit_id(kit, id_files(a.builds)) + "\n")
            # The mod folders' readme files, copied to the data folder's mods/ where missing (main.c's make_mod_folders)
            for readme in sorted(glob.glob(os.path.join(HERE, "..", "res", "mods", "*", "readme.txt"))):
                z.write(readme, "assets/modreadme/%s/readme.txt" % os.path.basename(os.path.dirname(readme)))
        aligned = os.path.join(work, "aligned.apk")
        run(tool(build_tools, "zipalign"), "-p", "-f", "4", base, aligned)

        if a.release:  # every release signed with this one key: Android installs an update only over the same key
            keystore = os.path.join(os.path.expanduser("~"), ".android", "eggoftime-release.jks")
            password = keystore[:-len(".jks")] + ".pass"
            if not os.path.exists(keystore) or not os.path.exists(password):
                sys.exit("no release key: %s and %s (never make a new one: published APKs would not update)" % (keystore, password))
            run(tool(build_tools, "apksigner"), "sign", "--ks", keystore, "--ks-key-alias", "eggoftime", "--ks-pass", "file:" + password,
                "--out", a.out, aligned)
            print("built", a.out, "(release key)")
            return
        keystore = os.path.join(os.path.expanduser("~"), ".android", "debug.keystore")
        if not os.path.exists(keystore):
            os.makedirs(os.path.dirname(keystore), exist_ok=True)
            run("keytool", "-genkeypair", "-keystore", keystore, "-storepass", "android", "-alias", "androiddebugkey",
                "-keypass", "android", "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000", "-dname", "CN=Android Debug,O=Android,C=US")
        run(tool(build_tools, "apksigner"), "sign", "--ks", keystore, "--ks-pass", "pass:android", "--out", a.out, aligned)
        print("built", a.out)
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    main()
