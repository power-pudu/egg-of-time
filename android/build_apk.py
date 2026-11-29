"""Builds the Egg of Time APK from native libraries already built with CMake (one build folder per ABI), with the
Android SDK's own tools (javac, d8, aapt2, zipalign, apksigner): no Gradle.

  python android/build_apk.py --sdl <SDL3 source> --out EggOfTime.apk <build folder>...

A build folder holds libmain.so (the runtime), SDL's libSDL3.so and, unless built with EGG_RUNTIME_ONLY,
game/eggoftime_game.so (packed as libeggoftime_game.so). Its ABI is read from CMakeCache.txt (ANDROID_ABI).
Signed with the debug keystore (~/.android/debug.keystore, made if missing)."""
import argparse
import glob
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))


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


def abi_of(build):
    with open(os.path.join(build, "CMakeCache.txt"), encoding="utf-8") as f:
        for line in f:
            if line.startswith("ANDROID_ABI:"):
                return line.split("=", 1)[1].strip()
    sys.exit(build + ": not an Android build (no ANDROID_ABI)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sdl", required=True, help="SDL3 source folder (its android-project Java sources)")
    ap.add_argument("--out", default="EggOfTime.apk")
    ap.add_argument("builds", nargs="+")
    a = ap.parse_args()

    sdk = sdk_dir()
    build_tools = newest(os.path.join(sdk, "build-tools", "*"))
    android_jar = os.path.join(newest(os.path.join(sdk, "platforms", "android-35*")), "android.jar")
    work = tempfile.mkdtemp(prefix="eggapk")
    try:
        classes = os.path.join(work, "classes")
        java = glob.glob(os.path.join(a.sdl, "android-project", "app", "src", "main", "java", "org", "libsdl", "app", "*.java"))
        java += glob.glob(os.path.join(HERE, "java", "**", "*.java"), recursive=True)
        run("javac", "--release", "11", "-nowarn", "-encoding", "UTF-8", "-cp", android_jar, "-d", classes, *java)
        dex = os.path.join(work, "dex")
        os.makedirs(dex)
        run(tool(build_tools, "d8"), "--release", "--min-api", "26", "--lib", android_jar, "--output", dex,
            *glob.glob(os.path.join(classes, "**", "*.class"), recursive=True))

        base = os.path.join(work, "base.apk")
        run(tool(build_tools, "aapt2"), "link", "-o", base, "--manifest", os.path.join(HERE, "AndroidManifest.xml"), "-I", android_jar)
        with zipfile.ZipFile(base, "a", zipfile.ZIP_DEFLATED) as z:
            z.write(os.path.join(dex, "classes.dex"), "classes.dex")
            for build in a.builds:
                abi = abi_of(build)
                libs = {"libmain.so": os.path.join(build, "libmain.so"),
                        "libSDL3.so": newest(os.path.join(build, "_deps", "sdl3-build", "libSDL3.so"))}
                game = os.path.join(build, "game", "eggoftime_game.so")
                if os.path.exists(game):
                    libs["libeggoftime_game.so"] = game
                for name, path in libs.items():
                    z.write(path, "lib/%s/%s" % (abi, name))
        aligned = os.path.join(work, "aligned.apk")
        run(tool(build_tools, "zipalign"), "-p", "-f", "4", base, aligned)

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
