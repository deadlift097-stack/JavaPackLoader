#!/usr/bin/env python3
import argparse
import json
import pathlib
import zipfile


def main() -> None:
    parser = argparse.ArgumentParser(description="Package libJavaPackLoader.so into a .levipack archive")
    parser.add_argument("--library", required=True)
    parser.add_argument("--manifest", required=True)
    parser.add_argument("--version", default="1.0.0")
    parser.add_argument("--output", required=True)
    args = parser.parse_args()

    manifest = json.loads(pathlib.Path(args.manifest).read_text(encoding="utf-8"))
    manifest["version"] = args.version

    out_path = pathlib.Path(args.output)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(out_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        zf.writestr("manifest.json", json.dumps(manifest, indent=2))
        zf.write(args.library, arcname=pathlib.Path(args.library).name)

    print(f"Packaged {out_path}")


if __name__ == "__main__":
    main()
