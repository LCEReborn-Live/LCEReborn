"""Build update manifests and packages from prepared distributions."""

import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import struct
from urllib.request import Request, urlopen
import zlib


LOCAL_MANIFEST = "lce-install.json"
RELEASE_MANIFEST = "LCE-Windows-Install.json"
CATALOG = "LCE-Windows-Updates.json"
MAGIC = b"LCEUPD1\n"
CHUNK = 1024 * 1024
METADATA_LIMIT = 16 * CHUNK
PERSONAL_ROOTS = {"saves", "worlds", "profiles", "logs", "crash-reports", "screenshots", "shaderpacks",
                  "launcher_profiles.json", "launcher.ini", "launcher-instance.lock", LOCAL_MANIFEST, ".lce-update"}
REQUIRED = {"LCERebornLauncher.exe", "LCERebornUpdateHelper.exe", "LCEReborn.exe", "Qt6Core.dll"}
LINUX_REQUIRED = {"LCERebornLauncher", "LCEReborn"}
IMAGE_BLOCK_SIZE = 128 * 1024


def release_prefix(platform, architecture):
    return "LCE-Windows" if platform == "windows" else f"LCE-Linux-{architecture}"


def encode(data):
    return (json.dumps(data, ensure_ascii=False, sort_keys=True, separators=(",", ":")) + "\n").encode("utf-8")


def sha(data):
    return hashlib.sha256(data).hexdigest()


def fingerprint(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while chunk := stream.read(CHUNK):
            digest.update(chunk)
    return {"bytes": path.stat().st_size, "sha256": digest.hexdigest()}


def check_path(name):
    components = name.split("/")
    if (any(not part or part[-1] in ". " or re.search(r'[\x00-\x1f<>:"\\|?*]', part)
            or re.fullmatch(r"(?i:con|prn|aux|nul|com[1-9¹²³]|lpt[1-9¹²³])", part.split(".")[0].strip())
            for part in components)
            or components[0].lower() in PERSONAL_ROOTS or components[0].lower().startswith(("unins", ".lce-"))):
        raise ValueError(f"Unsafe managed path: {name!r}")


def manifest(version, build, files, platform="windows", architecture="x64"):
    paths = {}
    for name in files:
        check_path(name)
        parts = name.split("/")
        for count in range(1, len(parts) + 1):
            prefix = "/".join(parts[:count])
            key = prefix.casefold()
            if key in paths and paths[key] != prefix:
                raise ValueError(f"Case collision at {prefix}")
            paths[key] = prefix
            if count < len(parts) and prefix in files:
                raise ValueError(f"File and directory collision at {prefix}")
    required = REQUIRED if platform == "windows" else LINUX_REQUIRED
    if not version or not build or not required <= files.keys():
        raise ValueError("The distribution is missing its build/version or required programs.")
    if platform == "linux" and any(not files[name]["executable"] for name in required):
        raise ValueError("The launcher and game must be executable.")
    return encode({"schema": 1, "version": version, "build": build, "platform": platform,
                   "architecture": architecture, "files": files})


def from_entries(entries, version, build, platform="windows", architecture="x64", executables=()):
    files = {}
    for name, data in entries:
        data = data.encode("utf-8") if isinstance(data, str) else data
        files[name] = {"bytes": len(data), "sha256": sha(data)}
        if platform == "linux":
            files[name]["executable"] = name in executables
    if len(files) != len(entries):
        raise ValueError("Duplicate managed file in the distribution.")
    return manifest(version, build, files, platform, architecture)


def from_folder(root, version, build):
    files = {}
    for path in root.rglob("*"):
        if path.is_symlink() or (os.name == "nt" and path.is_junction()):
            raise ValueError(f"Unexpected link in distribution: {path}")
        if path.is_file() and path != root / LOCAL_MANIFEST:
            files[path.relative_to(root).as_posix()] = fingerprint(path)
    return manifest(version, build, files)


def parse(raw):
    if len(raw) > METADATA_LIMIT:
        raise ValueError("Manifest is too large.")
    data = json.loads(raw)
    if data["schema"] != 1 or (data["platform"], data["architecture"]) not in (
            ("windows", "x64"), ("linux", "x64"), ("linux", "arm64")):
        raise ValueError("Unsupported install manifest.")
    for item in data["files"].values():
        if (not isinstance(item["bytes"], int) or not 0 <= item["bytes"] < 1 << 50
                or not re.fullmatch(r"[0-9a-f]{64}", item["sha256"])
                or (data["platform"] == "linux" and not isinstance(item.get("executable"), bool))):
            raise ValueError("Invalid managed file fingerprint.")
    manifest(data["version"], data["build"], data["files"], data["platform"], data["architecture"])
    return data


def delta(base, target):
    if (base["platform"], base["architecture"]) != (target["platform"], target["architecture"]):
        raise ValueError("The source and target must use the same platform and architecture.")
    old, new = base["files"], target["files"]
    folded = {name.casefold(): name for name in old}
    if any(folded.get(name.casefold(), name) != name for name in new):
        raise ValueError("Case-only renames require a full update.")
    return {
        "add": sorted(new.keys() - old.keys()),
        "replace": sorted(name for name in old.keys() & new.keys() if old[name] != new[name]),
        "remove": sorted(old.keys() - new.keys()),
    }


def compatible(plan, platform="windows"):
    paths = [name.lower() for names in plan.values() for name in names]
    if platform == "linux":
        return not any(path.startswith(("lib/", "plugins/platforms/")) or path == "qt.conf" for path in paths)
    return not any((path.startswith("qt6") and path.endswith(".dll")) or path.startswith("platforms/") for path in paths)


def write_patch(directory, base_raw, target_raw, root):
    base, target = parse(base_raw), parse(target_raw)
    plan = delta(base, target)
    names = plan["add"] + plan["replace"]
    base_id = sha(base_raw)
    header = encode({"base": base_id, "target": base64.b64encode(target_raw).decode("ascii"),
                     "write": names, "remove": plan["remove"]})
    if len(header) > METADATA_LIMIT:
        raise ValueError("Patch header is too large.")
    prefix = release_prefix(target["platform"], target["architecture"])
    output = directory / f"{prefix}-{base_id[:16]}-{sha(target_raw)[:16]}.lcepatch"
    temporary = output.with_suffix(".tmp")
    try:
        with temporary.open("wb") as archive:
            archive.write(MAGIC + struct.pack(">I", len(header)) + header)
            for name in names:
                digest = hashlib.sha256()
                size = 0
                path = root / name
                with path.open("rb") as stream:
                    while chunk := stream.read(CHUNK):
                        compressed = zlib.compress(chunk)
                        archive.write(struct.pack(">I", len(compressed)) + compressed)
                        digest.update(chunk)
                        size += len(chunk)
                expected = target["files"][name]
                if (size != expected["bytes"] or digest.hexdigest() != expected["sha256"]
                        or (target["platform"] == "linux"
                            and bool(path.stat().st_mode & stat.S_IXUSR) != expected["executable"])):
                    raise ValueError(f"Target file changed during packaging: {name}")
        temporary.replace(output)
    finally:
        temporary.unlink(missing_ok=True)
    return {"from": base_id, "from_version": base["version"], "name": output.name, **fingerprint(output), **plan}


def make_catalog(root, destination, baselines):
    target_raw = (root / LOCAL_MANIFEST).read_bytes()
    target = parse(target_raw)
    prefix = release_prefix(target["platform"], target["architecture"])
    destination.mkdir(parents=True, exist_ok=True)
    packages = []
    for data in baselines:
        if data != target_raw and not any(sha(data) == item["from"] for item in packages):
            try:
                plan = delta(parse(data), target)
            except ValueError as error:
                print(f"Skipping incompatible source: {error}")
                continue
            if compatible(plan, target["platform"]):
                packages.append(write_patch(destination, data, target_raw, root))
            else:
                print("Skipping source with different Qt startup dependencies.")
    (destination / f"{prefix}-Install.json").write_bytes(target_raw)
    catalog = {"schema": 1, "platform": target["platform"], "architecture": target["architecture"], "version": target["version"],
               "target": sha(target_raw), "packages": packages}
    (destination / f"{prefix}-Updates.json").write_bytes(encode(catalog))
    return catalog


def fetch(url, *, token=None):
    headers = {"User-Agent": "LCEReborn-Windows-Packager"}
    if token:
        headers["Authorization"] = f"Bearer {token}"
    with urlopen(Request(url, headers=headers), timeout=45) as response:
        data = response.read(METADATA_LIMIT + 1)
    if len(data) > METADATA_LIMIT:
        raise ValueError("GitHub metadata exceeded the size limit.")
    return data


def release_baselines(repo, current, manifest_name=RELEASE_MANIFEST):
    if repo.lower() != "lcereborn-live/lcereborn":
        raise ValueError("Expected the official LCEReborn Live repository.")
    releases = json.loads(fetch(f"https://api.github.com/repos/{repo}/releases?per_page=30",
                               token=os.environ.get("GH_TOKEN")))
    metadata = json.loads(fetch(f"https://api.github.com/repos/{repo}/releases/tags/update-manifests",
                               token=os.environ.get("GH_TOKEN")))
    # Keep three stable sources and two beta sources independently.
    counts = {False: 0, True: 0}
    for release in releases:
        prerelease = release["prerelease"]
        if (release["draft"] or release["tag_name"] in (current, 'game-assets', 'update-manifests')
                or counts[prerelease] >= (2 if prerelease else 3)):
            continue
        name = release['tag_name'] + '--' + manifest_name
        for asset in metadata["assets"]:
            if asset["name"] != name or not 0 < asset["size"] <= METADATA_LIMIT:
                continue
            url = asset["browser_download_url"]
            if url != f"https://github.com/{repo}/releases/download/update-manifests/{name}":
                raise ValueError("Unexpected baseline source URL.")
            data = fetch(url)
            if asset.get("digest") != f"sha256:{sha(data)}" or len(data) != asset["size"]:
                raise ValueError(f"Baseline checksum mismatch: {release['tag_name']}")
            if parse(data)["version"] != release["tag_name"]:
                raise ValueError("Baseline version does not match its release tag.")
            counts[prerelease] += 1
            yield data
            break


def image_manifest(image, version, architecture):
    blocks = []
    digest = hashlib.sha256()
    size = 0
    with image.open("rb") as stream:
        while block := stream.read(IMAGE_BLOCK_SIZE):
            digest.update(block)
            size += len(block)
            blocks.append([zlib.adler32(block), sha(block)])
    if not blocks:
        raise ValueError("AppImage is empty.")
    return encode({"schema": 1, "version": version, "architecture": architecture,
                   "asset": image.name, "bytes": size, "sha256": digest.hexdigest(),
                   "block_size": IMAGE_BLOCK_SIZE, "blocks": blocks})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    inventory = sub.add_parser("inventory")
    inventory.add_argument("root", type=Path)
    inventory.add_argument("--version", required=True)
    inventory.add_argument("--build", required=True)
    for name in ("make", "plan"):
        cmd = sub.add_parser(name)
        cmd.add_argument("base", type=Path)
        cmd.add_argument("target", type=Path)
        if name == "make":
            cmd.add_argument("output", type=Path)
    ci = sub.add_parser("ci")
    ci.add_argument("target", type=Path)
    ci.add_argument("output", type=Path)
    ci.add_argument("--repo", required=True)
    image = sub.add_parser("appimage")
    image.add_argument("image", type=Path)
    image.add_argument("output", type=Path)
    image.add_argument("--version", required=True)
    image.add_argument("--architecture", choices=("x64", "arm64"), required=True)
    args = parser.parse_args()
    if args.command == "inventory":
        (args.root / LOCAL_MANIFEST).write_bytes(from_folder(args.root, args.version, args.build))
    elif args.command == "ci":
        target = parse((args.target / LOCAL_MANIFEST).read_bytes())
        prefix = release_prefix(target["platform"], target["architecture"])
        baselines = release_baselines(args.repo, target["version"], f"{prefix}-Install.json")
        catalog = make_catalog(args.target, args.output, baselines)
        print(json.dumps(catalog, indent=2))
    elif args.command == "appimage":
        args.output.mkdir(parents=True, exist_ok=True)
        prefix = release_prefix("linux", args.architecture)
        (args.output / f"{prefix}-AppImage.json").write_bytes(image_manifest(args.image, args.version, args.architecture))
    else:
        base = (args.base / LOCAL_MANIFEST).read_bytes()
        if args.command == "plan":
            import tempfile
            with tempfile.TemporaryDirectory() as temp:
                catalog = make_catalog(args.target, Path(temp), [base])
        else:
            catalog = make_catalog(args.target, args.output, [base])
        print(json.dumps(catalog, indent=2))


if __name__ == "__main__":
    main()
