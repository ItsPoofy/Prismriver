"""Build one versioned converter download from the desktop conversion indexes."""
import argparse
import hashlib
import json
from pathlib import Path


def package(directory, manifest):
    config = json.loads(manifest.read_text(encoding="utf8"))
    game = config["game"]
    data = (directory / "converter.bin").read_bytes()
    if not data.startswith(f"CTR1\t{int(game[2:])}\n".encode()):
        raise ValueError("Wrong conversion index")
    offset = 0
    if game == "th06":
        offset = len(data)
        classic = (directory / "classic.bin").read_bytes()
        if not classic.startswith(b"CTR1\t6\ninput\tth06CM.dat"):
            raise ValueError("Wrong Steam Classic index")
        data += classic
    config["converter"] = {"size": len(data), "sha256": hashlib.sha256(data).hexdigest(),
                           "classicOffset": offset}
    (directory.parent / f"{game}-converter.bin").write_bytes(data)
    manifest.write_bytes((json.dumps(config, indent=2) + "\n").encode())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    package(parser.parse_args().directory, Path("updates.json"))
