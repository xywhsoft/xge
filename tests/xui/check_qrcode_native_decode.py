"""Decode the native Windows QR capture matrix with Pillow and zxing-cpp."""

import sys
from pathlib import Path

from PIL import Image
import zxingcpp


def main(directory: Path) -> int:
    failures = []
    count = 0
    for dpi in (100, 125, 150, 200):
        for version in range(1, 11):
            for style in range(3):
                path = directory / f"qr-{dpi:03d}-{version:02d}-{style}.png"
                count += 1
                if not path.is_file():
                    failures.append(f"{path.name}: missing capture")
                    continue
                with Image.open(path) as image:
                    result = zxingcpp.read_barcode(image, formats=zxingcpp.BarcodeFormat.QRCode)
                if result is None or result.bytes != b"hello":
                    failures.append(f"{path.name}: {None if result is None else result.bytes!r}")
    print(f"qrcode native decode: {count - len(failures)}/{count} matched the original bytes")
    if failures:
        print(*failures, sep="\n")
    return int(bool(failures))


if __name__ == "__main__":
    sys.exit(main(Path(sys.argv[1])))
