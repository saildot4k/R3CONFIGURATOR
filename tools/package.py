"""Build the release ZIP and a flat PS2 memory-card save from the staged files."""

import argparse
from datetime import datetime, timedelta, timezone
from pathlib import Path
import struct
from zipfile import ZIP_DEFLATED, ZipFile


SAVE = "SYS_R3CONFIGURATOR"
FILES = (
    "README.md", "FONT-LICENSE", "r3configurator.elf", "r3configurator.cnf",
    "title.cfg", "APPINFO.PBT", "icon.sys", "copy.icn", "del.icn", "list.icn",
)


def sas_timestamp():
    """SAS-TIMESTAMPSTOMLV3 ranks SYS_ names within category day 10."""
    base = datetime(2099, 1, 1, 7, 59, 59, tzinfo=timezone.utc)
    alphabet = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ_-."
    payload = SAVE.removeprefix("SYS_").replace("-", "")
    rank = 0
    for char in payload:
        rank = rank * len(alphabet) + alphabet.index(char) + 1
    # The original 48-digit zero padding cancels in this ratio.
    slot = rank * 86400 // len(alphabet) ** len(payload)
    return base - timedelta(days=10, seconds=slot)


def entry(name, mode, size, time):
    stamp = struct.pack("<x5BH", time.second, time.minute, time.hour,
                        time.day, time.month, time.year)
    # 512-byte PS2 directory record, with matching creation and modification times.
    return struct.pack("<H2xI8s8x8s32x32s416x", mode, size, stamp, stamp, name.encode("ascii"))


def write_psu(output, files):
    timestamp = sas_timestamp()
    # The Windows packer reads directory times from psu.toml (UTC) and file
    # times from the local filesystem (Pacific standard time in December).
    local_time = timestamp.astimezone(timezone(timedelta(hours=-8)))
    with output.open("wb") as psu:
        psu.write(entry(SAVE, 0x8427, len(files) + 2, timestamp))
        for name in (".", ".."):
            psu.write(entry(name, 0x8427, 0, timestamp))
        for name in sorted(files, key=str.casefold):
            data = files[name]
            psu.write(entry(name, 0x8497, len(data), local_time))
            psu.write(data)
            psu.write(bytes(-len(data) % 1024))


def package(directory):
    # Use a manifest so old build products and the archives themselves stay out.
    files = {name: (directory / name).read_bytes() for name in FILES}
    with ZipFile(directory / f"{SAVE}.zip", "w", ZIP_DEFLATED) as archive:
        for name, data in files.items():
            archive.writestr(name, data)
    # Preserve user settings when installing an update over an existing save.
    del files["r3configurator.cnf"]
    write_psu(directory / f"{SAVE}.psu", files)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, nargs="?", default=Path("release"))
    package(parser.parse_args().directory)
