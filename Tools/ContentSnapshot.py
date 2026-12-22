"""Version the local Content dependencies without publishing the binaries."""
import argparse
import hashlib
from pathlib import Path
import subprocess
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "Tools/LocalContent.sha256"
EXCLUDED = ("Content/Developers/", "Content/Collections/", "Content/Traversal/Generated/")


def dependencies():
    paths = subprocess.check_output(
        ["git", "ls-files", "-z", "--others", "--ignored", "--exclude-standard", "--", "Content"],
        cwd=ROOT,
    ).decode("utf-8").split("\0")
    return sorted(p for p in paths if p.endswith((".uasset", ".umap", ".ubulk", ".uexp"))
                  and not p.startswith(EXCLUDED))


def sha(stream):
    digest = hashlib.sha256()
    for part in iter(lambda: stream.read(1024 * 1024), b""):
        digest.update(part)
    return digest.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--snapshot", action="store_true", help="Create a private ZIP and update the dependency manifest")
    args = parser.parse_args()
    entries = {}
    for path in dependencies():
        with (ROOT / path).open("rb") as stream:
            entries[path] = sha(stream)
    if not entries:
        raise SystemExit("No local dependencies found. Check Content and .gitignore.")
    data = "".join(f"{digest}  {path}\n" for path, digest in entries.items()).encode("utf-8")
    version = hashlib.sha256(data).hexdigest()[:16]
    if args.snapshot:
        folder = ROOT / "LocalBackups"
        folder.mkdir(exist_ok=True)
        archive = folder / f"Content-{version}.zip"
        if not archive.exists():
            temp = archive.with_suffix(".partial")
            with ZipFile(temp, "w", ZIP_DEFLATED, compresslevel=1) as output:
                for path in entries:
                    output.write(ROOT / path, path)
                output.writestr("LocalContent.sha256", data)
        with ZipFile(archive if archive.exists() else temp) as check:
            for path, expected in entries.items():
                with check.open(path) as stream:
                    if sha(stream) != expected:
                        raise SystemExit(f"Snapshot mismatch for {path}")
        if not archive.exists():
            temp.rename(archive)
        MANIFEST.write_bytes(data)
        print(archive)
    else:
        expected = {line[66:]: line[:64] for line in MANIFEST.read_text(encoding="utf-8").splitlines()}
        differences = [p for p in sorted(entries.keys() | expected.keys()) if entries.get(p) != expected.get(p)]
        if differences:
            for path in differences:
                kind = "missing" if path not in entries else "new" if path not in expected else "modified"
                print(kind, path)
            raise SystemExit(f"{len(differences)} local content differences")
    print(f"Local dependencies verified: {len(entries)}, version {version}")


if __name__ == "__main__":
    main()
