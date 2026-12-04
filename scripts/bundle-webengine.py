#!/usr/bin/env python3
"""Copy a private Qt WebEngine runtime into the lmp RPM.

The libraries come from the Qt 6 packages installed on the build host. AlmaLinux
AppStream supplies Qt itself. Qt WebEngine and the libraries only it needs are
taken from EPEL at build time and installed under /usr/lib64/lmp so the
finished RPM does not require those packages.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

OK_REPOS = {"baseos", "appstream", "crb", "extras"}
FORCE_SONAMES = {
    "libQt6WebEngineCore.so.6",
    "libQt6WebEngineWidgets.so.6",
    "libQt6WebChannel.so.6",
    "libQt6Positioning.so.6",
    "libqt6keychain.so.1",
}
HUNSPELL_MARKERS = ("hunspell", "myspell", "nuspell")


def run(command, **kwargs):
    return subprocess.run(command, check=True, text=True, **kwargs)


def output(command):
    return subprocess.check_output(command, text=True, errors="replace")


def soname_paths():
    found = {}
    for line in output(["ldconfig", "-p"]).splitlines():
        if "=>" not in line:
            continue
        name, path = line.strip().split("=>")
        found.setdefault(name.split()[0], path.strip())
    return found


def package_info(path, cache):
    if path in cache:
        return cache[path]
    query = output(["rpm", "-qf", "--qf", "%{NAME}\t%{VERSION}-%{RELEASE}\t%{LICENSE}\n", path]).strip()
    name, version, license_tag = query.split("\t", 2)
    repos = [item for item in output(["dnf", "-q", "repoquery", "--qf", "%{repoid}", name]).split() if item]
    cache[path] = (name, version, license_tag, sorted(set(repos)))
    return cache[path]


def needed(path):
    names = []
    for line in output(["readelf", "-d", path]).splitlines():
        if "(NEEDED)" not in line or "[" not in line:
            continue
        names.append(line.split("[", 1)[1].split("]", 1)[0])
    return names


def reject_hunspell(name, license_tag):
    blob = f"{name} {license_tag}".lower()
    for marker in HUNSPELL_MARKERS:
        if marker in blob:
            raise SystemExit(f"Refusing to bundle {name}: spelling dictionaries are not shipped")


def collect(exclude_re):
    paths = soname_paths()
    queue = []
    for soname in sorted(FORCE_SONAMES):
        path = paths.get(soname)
        if not path:
            raise SystemExit(f"Build host is missing {soname}")
        queue.append((path, soname, True))
    process = "/usr/lib64/qt6/libexec/QtWebEngineProcess"
    if not os.path.exists(process):
        raise SystemExit(f"Build host is missing {process}")
    queue.append((process, "", True))

    cache = {}
    bundle = {}
    seen = set()
    while queue:
        path, soname, force = queue.pop(0)
        real = os.path.realpath(path)
        if real in seen:
            continue
        seen.add(real)
        name, version, license_tag, repos = package_info(real, cache)
        reject_hunspell(name, license_tag)
        epel_only = not any(repo in OK_REPOS for repo in repos)
        if not (epel_only or force or soname in FORCE_SONAMES):
            continue
        bundle[real] = {
            "soname": soname,
            "name": name,
            "version": version,
            "license": license_tag,
            "repos": repos,
        }
        if soname and not exclude_re.search(soname):
            raise SystemExit(
                f"{soname} is bundled but does not match the Requires exclude regex. "
                "Update __requires_exclude in packaging/lmp.spec."
            )
        for item in needed(real):
            if any(marker in item.lower() for marker in HUNSPELL_MARKERS):
                raise SystemExit(f"{os.path.basename(real)} needs {item}, and spelling libraries are not shipped")
            dependency = paths.get(item)
            if not dependency:
                raise SystemExit(f"{os.path.basename(real)} needs {item}, which is not installed")
            queue.append((dependency, item, item in FORCE_SONAMES))
    return bundle


def copy_library(real, entry, destination):
    target = os.path.join(destination, os.path.basename(real))
    shutil.copy2(real, target)
    os.chmod(target, 0o755)
    soname = entry["soname"]
    if soname and soname != os.path.basename(real):
        link = os.path.join(destination, soname)
        if os.path.lexists(link):
            os.remove(link)
        os.symlink(os.path.basename(real), link)
    return target


def set_runpath(path):
    run(["patchelf", "--set-rpath", "$ORIGIN", path])
    dynamic = output(["readelf", "-d", path])
    if "RUNPATH" not in dynamic:
        raise SystemExit(f"patchelf did not set RUNPATH on {path}")
    if "$ORIGIN" not in dynamic:
        raise SystemExit(f"RUNPATH on {path} does not contain $ORIGIN")


def drop_build_id(path):
    notes = output(["readelf", "-n", path])
    if "NT_GNU_BUILD_ID" not in notes:
        return
    run(["objcopy", "--remove-section", ".note.gnu.build-id", path])


def download_rpm(name, directory):
    run(["dnf", "-y", "download", "--destdir", directory, name])
    matches = [os.path.join(directory, item) for item in os.listdir(directory) if item.startswith(name + "-") and item.endswith(".rpm")]
    if not matches:
        raise SystemExit(f"dnf download did not produce an RPM for {name}")
    return matches[0]


def extract_locales(destination):
    with tempfile.TemporaryDirectory(prefix="lmp-webengine-") as temporary:
        rpm_path = download_rpm("qt6-qtwebengine", temporary)
        payload = subprocess.Popen(["rpm2cpio", rpm_path], stdout=subprocess.PIPE)
        extracted = os.path.join(temporary, "payload")
        os.makedirs(extracted)
        subprocess.check_call(
            ["cpio", "-id", "--quiet", "*qtwebengine_locales*", "*icudtl.dat"],
            stdin=payload.stdout,
            cwd=extracted,
        )
        payload.wait()
        if payload.returncode not in (0, None):
            raise SystemExit("rpm2cpio failed while reading Qt WebEngine locales")
        source = None
        icu = None
        for root, dirs, files in os.walk(extracted):
            if os.path.basename(root) == "qtwebengine_locales" and "en-US.pak" in files:
                source = root
            if "icudtl.dat" in files:
                icu = os.path.join(root, "icudtl.dat")
        if not source:
            raise SystemExit("Qt WebEngine RPM has no qtwebengine_locales/en-US.pak")
        target = os.path.join(destination, "translations", "qtwebengine_locales")
        shutil.copytree(source, target)
        return icu


def copy_resources(destination):
    source = "/usr/share/qt6/resources"
    required = [
        "qtwebengine_resources.pak",
        "qtwebengine_resources_100p.pak",
        "qtwebengine_resources_200p.pak",
        "qtwebengine_devtools_resources.pak",
        "v8_context_snapshot.bin",
    ]
    target = os.path.join(destination, "resources")
    os.makedirs(target, exist_ok=True)
    for name in required:
        path = os.path.join(source, name)
        if not os.path.exists(path):
            raise SystemExit(f"Build host is missing {path}")
        shutil.copy2(path, os.path.join(target, name))
    icu = os.path.join(source, "icudtl.dat")
    if os.path.exists(icu):
        shutil.copy2(icu, os.path.join(target, "icudtl.dat"))


def copy_licenses(bundle, destination):
    os.makedirs(destination, exist_ok=True)
    packages = {entry["name"] for entry in bundle.values()}
    packages.update({"qt6-qtbase", "qt6-qtpositioning", "qt6-qtwebchannel"})
    for name in sorted(packages):
        source = f"/usr/share/licenses/{name}"
        if not os.path.isdir(source):
            continue
        target = os.path.join(destination, name)
        shutil.copytree(source, target, dirs_exist_ok=True)
    notice = os.path.join(destination, "NOTICE")
    lines = [
        "Linux Media Player ships a private Qt WebEngine runtime under /usr/lib64/lmp.",
        "It is the Qt 6.10.1 WebEngine stack from the build host, including the libraries",
        "that stack needs and that AlmaLinux BaseOS, AppStream, and CRB do not provide.",
        "Qt WebEngine is licensed under the GNU LGPL. Chromium and the other libraries",
        "keep the license notices from the packages they were copied from.",
        "Spelling dictionaries are not included.",
        "",
        "Component\tVersion\tLicense",
    ]
    rows = sorted({(entry["name"], entry["version"], entry["license"]) for entry in bundle.values()})
    for name, version, license_tag in rows:
        lines.append(f"{name}\t{version}\t{license_tag}")
    with open(notice, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines) + "\n")


def install_path(path, buildroot):
    root = buildroot.rstrip("/")
    prefix = root + "/"
    if path == root:
        return "/"
    if not path.startswith(prefix):
        raise SystemExit(f"{path} is outside the build root {buildroot}")
    return "/" + path[len(prefix):]


def write_file_list(destination, license_dest, buildroot, file_list):
    paths = []
    for tree in (destination, license_dest):
        if not os.path.isdir(tree):
            continue
        for root, dirs, files in os.walk(tree):
            dirs.sort()
            paths.append("%dir " + install_path(root, buildroot))
            for name in sorted(files):
                paths.append(install_path(os.path.join(root, name), buildroot))
    with open(file_list, "w", encoding="utf-8") as handle:
        handle.write("\n".join(paths) + "\n")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--dest", required=True)
    parser.add_argument("--license-dest", required=True)
    parser.add_argument("--buildroot", required=True)
    parser.add_argument("--filelist", required=True)
    parser.add_argument("--exclude-regex", required=True)
    parser.add_argument("--binary")
    args = parser.parse_args()
    try:
        exclude_re = re.compile(args.exclude_regex)
    except re.error as error:
        raise SystemExit(f"Invalid Requires exclude regex: {error}") from error

    bundle = collect(exclude_re)
    bundled_sonames = {entry["soname"] for entry in bundle.values()}
    missing = FORCE_SONAMES - bundled_sonames
    if missing:
        raise SystemExit("The private runtime is missing " + ", ".join(sorted(missing)))

    os.makedirs(args.dest, exist_ok=True)
    copied = []
    for real, entry in sorted(bundle.items()):
        if os.path.basename(real) == "QtWebEngineProcess":
            target = os.path.join(args.dest, "QtWebEngineProcess")
            shutil.copy2(real, target)
            os.chmod(target, 0o755)
        else:
            target = copy_library(real, entry, args.dest)
        set_runpath(target)
        drop_build_id(target)
        copied.append(target)

    copy_resources(args.dest)
    icu = extract_locales(args.dest)
    if icu and not os.path.exists(os.path.join(args.dest, "resources", "icudtl.dat")):
        shutil.copy2(icu, os.path.join(args.dest, "resources", "icudtl.dat"))
    copy_licenses(bundle, args.license_dest)
    write_file_list(args.dest, args.license_dest, args.buildroot, args.filelist)

    if args.binary:
        dynamic = output(["readelf", "-d", args.binary])
        found = re.search(r"\((?:RPATH|RUNPATH)\)[^\[]*\[(\$ORIGIN[^\]]*lmp[^\]]*)\]", dynamic)
        if not found:
            raise SystemExit(f"{args.binary} has no private-runtime RPATH or RUNPATH")
        # The distribution linker records DT_RPATH. patchelf rewrites it as DT_RUNPATH.
        run(["patchelf", "--set-rpath", found.group(1), args.binary])
        dynamic = output(["readelf", "-d", args.binary])
        if "RUNPATH" not in dynamic or "lmp" not in dynamic:
            raise SystemExit(f"{args.binary} does not have a RUNPATH pointing at the private runtime")
    print(f"Bundled {len(copied)} ELF files into {args.dest}")


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as error:
        sys.exit(error.returncode or 1)
