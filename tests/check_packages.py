"""Read both release packages back and check them against the staged build."""

import os
from pathlib import Path
import sys
from zipfile import ZipFile


def check(directory):
    save = "SYS_R3CONFIGURATOR"
    files = {
        "copy.icn", "del.icn", "icon.sys", "list.icn", "title.cfg", "APPINFO.PBT",
        "r3configurator.elf", "README.md", "FONT-LICENSE",
    }
    title = (directory / "title.cfg").read_text(encoding="utf-8")
    version, = [line.removeprefix("Version=") for line in title.splitlines() if line.startswith("Version=")]
    assert version and version == os.environ.get("CI_VERSION", version), "Unexpected SAS version"
    script = (directory / "APPINFO.PBT").read_bytes().splitlines()
    assert [line for line in script if line.startswith(b'SET "VERSION"')] == [f'SET "VERSION" "{version}"'.encode()]

    with ZipFile(directory / f"{save}.zip") as archive:
        assert sorted(archive.namelist()) == sorted(files | {"r3configurator.cnf"})
        for name in archive.namelist():
            assert archive.read(name) == (directory / name).read_bytes(), name

    # Golden creation and modification bytes from the manually packed save.
    folder_time = bytes.fromhex("00 0a 1f 0e 15 0c 32 08")
    file_time = bytes.fromhex("00 0a 1f 06 15 0c 32 08")
    with (directory / f"{save}.psu").open("rb") as archive:
        def header(name, mode, length, timestamp):
            record = archive.read(512)
            assert len(record) == 512, name
            assert record[64:96].rstrip(b"\0") == name.encode("ascii"), name
            assert int.from_bytes(record[:2], "little") == mode, name
            assert int.from_bytes(record[4:8], "little") == length, name
            assert record[8:16] == record[24:32] == timestamp, name

        header(save, 0x8427, len(files) + 2, folder_time)
        header(".", 0x8427, 0, folder_time)
        header("..", 0x8427, 0, folder_time)
        for name in sorted(files, key=str.casefold):
            data = (directory / name).read_bytes()
            header(name, 0x8497, len(data), file_time)
            assert archive.read(len(data)) == data, name
            padding = (-len(data)) % 1024
            assert archive.read(padding) == bytes(padding), name
        assert not archive.read(1), "Unexpected trailing PSU data"
    print(f"Verified ZIP and PSU contents, APPINFO.PBT version {version}, SAS timestamps and record padding.")


if __name__ == "__main__":
    check(Path(sys.argv[1]))
