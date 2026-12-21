#!/usr/bin/env python3
"""Builds a package that runs on a computer without any developer tools.

    python tools/package/package.py windows --release --msys C:/msys64
    python tools/package/package.py windows --build build-win --msys C:/msys64
    python3 tools/package/package.py mac --build build

--release makes the Windows release build itself, in a new folder build-package, from a clean checkout: the same commit
and the same MSYS2 packages give the same game, and the zip is the same byte for byte (fixed order and dates).
The result is a zip file in dist/. The data comes only from the files that git tracks, so the original files of
Dune II never get into a package, even if they lie in data/ or next to the game. check() makes sure of it.
"""
import argparse
import hashlib
import os
import plistlib
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OWN_PAKS = {"GFXHD.PAK", "LEGACY.PAK", "OPENSD2.PAK"}
CONFIG = ["ObjectData.ini.default", "QuantBot Config.ini.default", "Dune Legacy.ini", "README.md"]
SOURCE = "https://github.com/B43rli3/dune-legacy-hd"


def run(*command):
    result = subprocess.run([str(c) for c in command], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if result.returncode != 0:
        sys.exit(f"failed: {' '.join(str(c) for c in command)}\n{result.stdout}{result.stderr}")
    return result.stdout


def version():
    return run("git", "-C", ROOT, "rev-parse", "--short=7", "HEAD").strip()


def commit_time():
    return int(run("git", "-C", ROOT, "log", "-1", "--format=%ct", "HEAD").strip())


def write_zip(stage, target):
    """same files, same zip: sorted, with the date of the commit and without the rights of the local files"""
    import time
    date = time.gmtime(commit_time())[:6]
    target.parent.mkdir(exist_ok=True)
    target.unlink(missing_ok=True)
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for file in sorted(stage.rglob("*"), key=lambda f: f.relative_to(stage.parent).as_posix()):
            if file.is_file():
                info = zipfile.ZipInfo(file.relative_to(stage.parent).as_posix(), date)
                info.compress_type = zipfile.ZIP_DEFLATED
                info.external_attr = 0o644 << 16
                archive.writestr(info, file.read_bytes(), compresslevel=9)


def copy_data(target):
    """all files of data/ and the config templates, as git stores them in HEAD: the line endings of the checkout
    (core.autocrlf) do not matter and changes that are not committed do not get in"""
    import io
    import tarfile
    names = ["data"] + [f"config/{name}" for name in CONFIG]
    archive = subprocess.run(["git", "-C", str(ROOT), "archive", "--format=tar", "HEAD", "--"] + names,
                             capture_output=True, check=True).stdout
    with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
        for member in tar.getmembers():
            if member.isfile():
                path = Path(member.name)
                file = target / (path.relative_to("data") if path.parts[0] == "data" else path)
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_bytes(tar.extractfile(member).read())


def write_text(file, text, encoding, newline):
    # Path.write_text() knows newline only since Python 3.10, the Mac brings 3.9
    with open(file, "w", encoding=encoding, newline=newline) as stream:
        stream.write(text)


def copy_texts(target, system):
    for name in ("COPYING", "AUTHORS"):
        text = subprocess.run(["git", "-C", str(ROOT), "show", f"HEAD:{name}"], capture_output=True, check=True).stdout
        (target / f"{name}.txt").write_bytes(text)
    for name in ("LIESMICH", "README"):
        text = (Path(__file__).parent / f"{name}-{system}.txt").read_text(encoding="utf-8")
        text = text.replace("@VERSION@", version()).replace("@SOURCE@", SOURCE)
        newline = "\r\n" if system == "windows" else "\n"
        write_text(target / f"{name}.txt", text, "utf-8-sig" if system == "windows" else "utf-8", newline)


def check(folder):
    """stops if an original file of Dune II is in the package: by name and by checksum"""
    known = set(re.findall(r"\b[0-9a-f]{32}\b", (ROOT / "data/Dune2-Versions.txt").read_text(encoding="latin-1")))
    files = [f for f in folder.rglob("*") if f.is_file()]
    for file in files:
        if file.suffix.upper() == ".PAK" and file.name not in OWN_PAKS:
            sys.exit(f"not allowed in a package: {file}")
        if hashlib.md5(file.read_bytes()).hexdigest() in known:
            sys.exit(f"original file of Dune II: {file}")
    print(f"{len(files)} files, no original files of Dune II")


def new_folder(path):
    if path.exists():
        shutil.rmtree(path)
    path.mkdir(parents=True)
    return path


# ---------------------------------------------------------------------------------------------------- Windows

def windows_dlls(exe, ucrt):
    """every DLL of MSYS2 that the game needs, also indirectly"""
    found = {}
    todo = [exe]
    while todo:
        current = todo.pop()
        names = re.findall(r"DLL Name: (\S+)", run(ucrt / "bin/objdump.exe", "-p", current))
        if current.name == "SDL3_mixer.dll":
            # loads the libraries for the music formats only when it needs them, so they are not imports
            names += [n.decode() for n in re.findall(rb"lib[\w.+-]+\.dll", current.read_bytes())]
        for name in names:
            file = ucrt / "bin" / name
            if name.lower() not in found and file.exists():
                found[name.lower()] = file
                todo.append(file)
    return sorted(found.values())


def windows_licenses(dlls, msys, target):
    """the license texts of all packages the DLLs come from, and a list of these packages"""
    owner = {}
    for folder in (msys / "var/lib/pacman/local").iterdir():
        files = folder / "files"
        if files.exists():
            lines = files.read_text(encoding="utf-8", errors="replace").splitlines()
            for line in lines:
                owner[line] = (folder, lines)
    rows = []
    for folder, lines in {id(v[0]): v for v in (owner[f"ucrt64/bin/{dll.name}"] for dll in dlls)}.values():
        desc = (folder / "desc").read_text(encoding="utf-8", errors="replace")
        field = {k: v.strip().replace("\n", ", ") for k, v in re.findall(r"%(\w+)%\n(.*?)\n\n", desc + "\n\n", re.S)}
        name = field["BASE"].removeprefix("mingw-w64-")
        own = [dll.name for dll in dlls if owner[f"ucrt64/bin/{dll.name}"][0] == folder]
        rows.append(f"{name} {field['VERSION']}\n  {field.get('LICENSE', 'license: see the web page')}\n  {field.get('URL', '')}\n  {', '.join(own)}\n")
        for line in lines:
            if line.startswith("ucrt64/share/licenses/") and not line.endswith("/"):
                file = target / name / Path(line).relative_to("ucrt64/share/licenses")
                file.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(msys / line, file)
    text = "Libraries in this package, built by the MSYS2 project (https://packages.msys2.org has their source code)\n\n"
    target.mkdir(exist_ok=True)
    write_text(target / "libraries.txt", text + "\n".join(sorted(rows)), "utf-8", "\r\n")


def windows_release_build(msys):
    """configures and builds in a new folder, so nothing of an older build or of other settings gets in"""
    changed = run("git", "-C", ROOT, "status", "--porcelain", "--untracked-files=no").strip()
    if changed:
        sys.exit(f"the checkout has changes, a release package needs a clean one:\n{changed}")
    build = new_folder(ROOT / "build-package")
    shell = msys / "usr/bin/bash.exe"
    env = dict(os.environ, MSYSTEM="UCRT64", CHERE_INVOKING="1")
    # __FILE__ would put the path of the checkout (with the user name) into the exe: "." instead, so every folder gives the same exe
    prefix = f"-ffile-prefix-map={ROOT.as_posix()}=."
    if " " in prefix:
        sys.exit(f"the path of the checkout must not contain spaces: {ROOT}")
    for command in (f"cmake -S . -B build-package -G Ninja -DCMAKE_BUILD_TYPE=Release -DDUNELEGACY_BUILD_TESTS=OFF "
                    f"-DDUNELEGACY_BUILD_HD_TOOLS=OFF -DCMAKE_EXE_LINKER_FLAGS=-Wl,-s,--no-insert-timestamp "   # stripped, without build time
                    f"-DCMAKE_C_FLAGS={prefix} -DCMAKE_CXX_FLAGS={prefix}",
                    "cmake --build build-package"):
        print(command)
        result = subprocess.run([str(shell), "-lc", command], cwd=ROOT, env=env, capture_output=True, text=True,
                                encoding="utf-8", errors="replace")
        (build / "package-build.log").open("a", encoding="utf-8").write(result.stdout + result.stderr)
        if result.returncode != 0:
            sys.exit(f"failed: {command}, see {build / 'package-build.log'}\n{result.stdout[-3000:]}{result.stderr[-3000:]}")
    return build


def windows_build_info(stage, dlls, msys):
    """what the package was made of, to make the same one again"""
    gcc = run(msys / "ucrt64/bin/gcc.exe", "--version").splitlines()[0]
    cmake = run(msys / "ucrt64/bin/cmake.exe", "--version").splitlines()[0]
    exe = hashlib.sha256((stage / "dunelegacy.exe").read_bytes()).hexdigest()
    text = (f"Dune Legacy HD {version()}\n"
            f"commit {run('git', '-C', ROOT, 'rev-parse', 'HEAD').strip()} from {SOURCE}\n"
            f"built with MSYS2 UCRT64: {gcc}, {cmake}\n"
            f"dunelegacy.exe SHA-256 {exe}\n"
            f"{len(dlls)} DLLs, their packages and versions: licenses/libraries.txt\n"
            f"The shaders are compiled into dunelegacy.exe (src/shaders), for Direct3D 12, Vulkan and Metal.\n")
    write_text(stage / "BUILDINFO.txt", text, "utf-8", "\r\n")


def copy_asset_licenses(stage):
    """the fonts of the HD user interface come with their own license (SIL Open Font License)"""
    target = stage / "licenses" / "fonts"
    target.mkdir(parents=True, exist_ok=True)
    rows = []
    for text in sorted((stage / "hd/ui/fonts").glob("OFL-*.txt")):
        shutil.copyfile(text, target / text.name)
        fonts = sorted(f.name for f in text.parent.glob(text.stem[4:] + "*.ttf"))
        rows.append(f"{', '.join(fonts)}: SIL Open Font License 1.1, {text.name}")
    if not rows:
        sys.exit("no font licenses found in hd/ui/fonts")
    write_text(target / "fonts.txt", "Fonts in hd/ui/fonts\n\n" + "\n".join(rows) + "\n", "utf-8", "\r\n")


def windows(args):
    msys = Path(args.msys)
    build = windows_release_build(msys) if args.release else Path(args.build).resolve()
    name = f"Dune-Legacy-HD-{version()}-Windows"
    stage = new_folder(build / "package") / name
    stage.mkdir()
    copy_data(stage)
    copy_texts(stage, "windows")
    shutil.copyfile(build / "bin/dunelegacy.exe", stage / "dunelegacy.exe")
    if not args.release:
        run(msys / "ucrt64/bin/strip.exe", stage / "dunelegacy.exe")   # strip writes the time into the exe
    dlls = windows_dlls(stage / "dunelegacy.exe", msys / "ucrt64")
    for dll in dlls:
        shutil.copyfile(dll, stage / dll.name)
    print(f"{len(dlls)} DLLs")
    windows_licenses(dlls, msys, stage / "licenses")
    copy_asset_licenses(stage)
    windows_build_info(stage, dlls, msys)
    check(stage)

    target = ROOT / "dist" / f"{name}.zip"
    write_zip(stage, target)
    return target


# ---------------------------------------------------------------------------------------------------- Mac

def is_system(path):
    return path.startswith(("/usr/lib/", "/System/"))


def mac_references(file):
    """libraries a program or library loads, without its own name"""
    own = run("otool", "-D", file).splitlines()[1:]
    lines = run("otool", "-L", file).splitlines()[1:]
    return [line.strip().split(" (compatibility")[0] for line in lines if line.strip().split(" (compatibility")[0] not in own]


def mac_rpaths(file):
    return re.findall(r"cmd LC_RPATH\n\s*cmdsize \d+\n\s*path (.+) \(offset", run("otool", "-l", file))


def mac_min_version(file):
    versions = re.findall(r"^\s*minos ([\d.]+)", run("otool", "-l", file), re.M)
    return max((tuple(int(x) for x in v.split(".")) for v in versions), default=(0,))


def mac_resolve(reference, loader, rpaths):
    """real file behind a reference of the original file loader"""
    candidates = [reference]
    if reference.startswith("@rpath/"):
        candidates = [f"{rpath}/{reference[7:]}" for rpath in rpaths + ["/opt/homebrew/lib", "/usr/local/lib"]]
    for candidate in candidates:
        candidate = candidate.replace("@loader_path", str(loader.parent)).replace("@executable_path", str(loader.parent))
        if os.path.exists(candidate):
            return Path(candidate).resolve()
    sys.exit(f"{loader} needs {reference}, not found")


def mac_embed(program, frameworks):
    """copies all libraries that do not belong to macOS into the app and changes the references"""
    frameworks.mkdir()
    copied = {}                                                             # real file -> file in the app
    todo = [(program, program)]
    while todo:
        original, file = todo.pop()
        changes = []
        rpaths = mac_rpaths(original)
        for reference in mac_references(original):
            if is_system(reference):
                continue
            library = mac_resolve(reference, original, rpaths)
            if library not in copied:
                target = frameworks / library.name
                if target.exists():
                    sys.exit(f"two libraries with the same name: {library}")
                shutil.copyfile(library, target)
                target.chmod(0o755)
                copied[library] = target
                todo.append((library, target))
            changes += ["-change", reference, f"@executable_path/../Frameworks/{copied[library].name}"]
        if file != program:
            changes += ["-id", f"@executable_path/../Frameworks/{file.name}"]
        for rpath in mac_rpaths(file):
            changes += ["-delete_rpath", rpath]
        if changes:
            run("install_name_tool", *changes, file)
    return copied


def mac_loaded_later(original, references):
    """names of libraries in a file that are not references: SDL3_mixer loads the music formats only when needed"""
    names = {n.decode() for n in re.findall(rb"[\w./+@-]*lib[\w.+-]+\.dylib", original.read_bytes())}
    return sorted(n for n in names if Path(n).name not in {Path(r).name for r in references} | {original.name})


def mac_check(file):
    """nothing may point outside of the app any more"""
    for reference in mac_references(file):
        if not is_system(reference) and not reference.startswith("@executable_path/../Frameworks/"):
            sys.exit(f"{file} still needs {reference}")


def mac_licenses(libraries, target):
    target.mkdir()
    rows = set()
    for library in libraries:
        # /opt/homebrew/Cellar/<formula>/<version>/lib/...
        parts = library.parts
        if "Cellar" not in parts:
            rows.add(library.name)
            continue
        i = parts.index("Cellar")
        formula, number = parts[i + 1], parts[i + 2]
        rows.add(f"{formula} {number}, https://formulae.brew.sh/formula/{formula}")
        for file in Path(*parts[:i + 3]).iterdir():
            if file.is_file() and re.match(r"(LICEN[CS]E|COPYING|COPYRIGHT|NOTICE)", file.name, re.I):
                (target / formula).mkdir(exist_ok=True)
                shutil.copyfile(file, target / formula / file.name)
    text = "Libraries in this package, built by the Homebrew project (its web pages have their source code)\n\n"
    (target / "libraries.txt").write_text(text + "\n".join(sorted(rows)) + "\n", encoding="utf-8")


def mac(args):
    build = Path(args.build).resolve()
    name = f"Dune-Legacy-HD-{version()}-Mac"
    stage = new_folder(build / "package") / name
    contents = stage / "Dune Legacy HD.app/Contents"
    resources = contents / "Resources"
    (contents / "MacOS").mkdir(parents=True)
    resources.mkdir()

    # the app of the build also has everything else that lies in data/, so a new one is put together here
    program = contents / "MacOS/dunelegacy"
    shutil.copyfile(build / "bin/dunelegacy.app/Contents/MacOS/dunelegacy", program)
    program.chmod(0o755)
    copy_data(resources)
    shutil.copyfile(ROOT / "dunelegacy.icns", resources / "dunelegacy.icns")
    copied = mac_embed(program, contents / "Frameworks")
    print(f"{len(copied)} libraries")
    mac_licenses(copied, stage / "licenses")
    binaries = list(copied.values()) + [program]
    for file in binaries:
        mac_check(file)
    for library in copied:
        if library.name.startswith("libSDL3_mixer"):
            later = mac_loaded_later(library, mac_references(library))
            print(f"loaded later by {library.name} and not in the app: {', '.join(later) if later else 'nothing'}")
    min_version = ".".join(str(x) for x in max(mac_min_version(file) for file in binaries))
    print(f"needs macOS {min_version}")

    number = re.search(r"project\(DuneLegacy VERSION ([\d.]+)", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"))[1]
    (contents / "Info.plist").write_bytes(plistlib.dumps({
        "CFBundleDevelopmentRegion": "en",
        "CFBundleExecutable": "dunelegacy",
        "CFBundleIconFile": "dunelegacy.icns",
        "CFBundleIdentifier": "net.dunelegacy.DuneLegacy",
        "CFBundleInfoDictionaryVersion": "6.0",
        "CFBundleName": "Dune Legacy HD",
        "CFBundlePackageType": "APPL",
        "CFBundleShortVersionString": number,
        "CFBundleVersion": number,
        "LSApplicationCategoryType": "public.app-category.games",
        "LSMinimumSystemVersion": min_version,
        "NSHighResolutionCapable": True,
        "NSPrincipalClass": "NSApplication",
    }))
    copy_texts(stage, "mac")
    check(stage)

    # changed programs need a new signature; "-" is one without a (paid) developer account
    for file in copied.values():
        run("codesign", "--force", "--sign", "-", file)
    run("codesign", "--force", "--sign", "-", contents.parent)
    run("codesign", "--verify", "--deep", "--strict", contents.parent)

    target = ROOT / "dist" / f"{name}.zip"
    target.parent.mkdir(exist_ok=True)
    target.unlink(missing_ok=True)
    # without extended attributes, otherwise every file gets a second one that starts with "._"
    run("ditto", "-c", "-k", "--norsrc", "--noextattr", "--keepParent", stage, target)
    return target


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("system", choices=["windows", "mac"])
    parser.add_argument("--build", help="folder of a finished release build")
    parser.add_argument("--release", action="store_true", help="Windows: make the release build first, in build-package")
    parser.add_argument("--msys", default="C:/msys64", help="folder of MSYS2 (Windows)")
    args = parser.parse_args()
    if not args.build and not (args.release and args.system == "windows"):
        parser.error("--build is needed (or --release for Windows)")
    target = windows(args) if args.system == "windows" else mac(args)
    digest = hashlib.sha256(target.read_bytes()).hexdigest()
    print(f"{target} ({target.stat().st_size / 1e6:.0f} MB, SHA-256 {digest})")


if __name__ == "__main__":
    main()
