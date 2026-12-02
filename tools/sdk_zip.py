"""Write a staged SDK and its SHA-256 manifest with stable ZIP metadata."""
import hashlib
import stat
import zipfile


def write_sdk_zip(root, destination):
    def member(relative, executable=False):
        info = zipfile.ZipInfo(f"{root.name}/{relative}")
        info.create_system = 3
        info.compress_type = zipfile.ZIP_DEFLATED
        info.external_attr = (stat.S_IFREG | (0o755 if executable else 0o644)) << 16
        return info

    manifest = []
    with zipfile.ZipFile(destination, "w") as archive:
        for path in sorted(p for p in root.rglob("*") if p.is_file()):
            relative = path.relative_to(root).as_posix()
            status = path.stat()
            info = member(relative, bool(status.st_mode & 0o111))
            info.file_size = status.st_size
            digest = hashlib.sha256()
            with path.open("rb") as source, archive.open(info, "w") as target:
                while block := source.read(1024 * 1024):
                    digest.update(block)
                    target.write(block)
            manifest.append(f"{digest.hexdigest()}  {relative}\n")
        archive.writestr(member("SHA256SUMS"), "".join(manifest).encode("utf-8"))
    with zipfile.ZipFile(destination) as archive:
        bad = archive.testzip()
        if bad is not None:
            raise ValueError(f"Corrupt SDK archive member: {bad}")
