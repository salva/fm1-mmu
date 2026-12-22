"""Local check for this G1 0.2.0 unit. No USB or installer operations."""
import hashlib
import sys
import zipfile
import zlib
from pathlib import Path
from build import BSP, OTA, OUT

sys.path.insert(0, str(BSP / "tools"))
import fm1_install
import fm1pkg


def check(condition, message):
    if not condition:
        raise SystemExit(message)


def validate(image):
    area = bytearray(image[0x4000:0x93000])
    fm1pkg.sfc(area, 0, len(area), 0, fm1pkg.KEY)
    end = int.from_bytes(area[8:12], "little")
    check(area[16:29] == b"app_area_head" and 0x120 < end <= len(area), "Unexpected app header")
    check(fm1pkg.crc16(area[2:32]) == int.from_bytes(area[:2], "little"), "Header CRC mismatch")
    check(fm1pkg.crc16(area[32:end]) == int.from_bytes(area[2:4], "little"), "App CRC mismatch")
    check(area[0x120:0x124] == bytes.fromhex("04818000"), "Unexpected startup")
    return area[0x120:end]


def main():
    with zipfile.ZipFile(sys.argv[1]) as archive:
        flash = archive.read("flash.bin")
    check(len(flash) == 0x100000, "Expected a 1 MiB backup")
    head = flash[:0x4000]
    check(hashlib.sha256(head).hexdigest() == "ff32f92a9a1b5b808f1bb6c70302624c0cc09a1d9710c23a780b0ddd2535a0d5",
          "Unexpected boot region")
    validate(flash)
    ota = OTA.read_bytes()
    check(hashlib.sha256(ota).hexdigest() == "4314438cd9cbdeed3f2565a5baaedada6060728f03f1b653acb62ba855eacfb5",
          "Unexpected loader")
    monitor = OUT / "monitor.fwsc"
    product, logical = fm1_install.load_package(monitor, False)
    check(product == "FM-1_472000100" and logical[0x93400:] == ota, "Unexpected package")
    app = (OUT / "monitor.bin").read_bytes()
    image = logical[0x400:0x93400]
    check(validate(image).startswith(app), "Wrong monitor payload")
    # Even though the BSP loader excludes the head, use its existing bytes
    # in both local packages rather than the SDK placeholder.
    for path, body, identity in (
        (OUT / "install.fwsc", head + image[0x4000:], product),
        (Path(sys.argv[2]), flash[:0x93000], "FM-1_471000200"),
    ):
        package = fm1pkg.ufw(body, ota, identity)
        if path == OUT / "install.fwsc" and path.exists():
            path.unlink()
        if path.exists():
            check(path.read_bytes() == package, f"Refusing to overwrite {path}")
        else:
            with path.open("xb") as file:
                path.chmod(0o600)
                file.write(package)
        name, data = fm1_install.load_package(path, False)
        check(name == identity and data[0x400:] == body + ota and body[:0x4000] == head,
              "Package round trip failed")
        print(path.name, name, hashlib.sha256(package).hexdigest())
    print(f"Expected boot CRC32 {zlib.crc32(head):08x}")


if __name__ == "__main__":
    main()
