"""Verify the vendored font files and generate the runtime catalog."""

import hashlib
import json
from pathlib import Path
import sys


def main():
    root, destination = map(Path, sys.argv[1:])
    catalog = json.loads((root / "design/interface-fonts.json").read_text(encoding="utf-8"))
    entries = []
    for family in catalog:
        for key in ("font", "license"):
            entry = family[key]
            data = (root / entry["runtime_path"]).read_bytes()
            if len(data) != entry["bytes"] or hashlib.sha256(data).hexdigest() != entry["sha256"]:
                raise SystemExit(f"Font asset does not match its pin: {entry['runtime_path']}")
        font = family["font"]
        strings = (
            family["name"], family["family"], font["runtime_path"], font["sha256"],
        )
        quoted = ", ".join(json.dumps(value) for value in strings)
        entries.append(f"    {{{quoted}, {font['bytes']}}},")

    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text(
        "#pragma once\n"
        "#include <cstddef>\n"
        "#include <string_view>\n\n"
        "namespace kr::design {\n"
        "struct BundledFont {\n"
        "  std::string_view name, family, path, sha256;\n"
        "  std::size_t bytes;\n"
        "};\n"
        "inline constexpr BundledFont kBundledFonts[]{\n"
        + "\n".join(entries)
        + "\n};\n}  // namespace kr::design\n",
        encoding="utf-8",
    )


if __name__ == "__main__":
    main()
