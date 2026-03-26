import pathlib
import sys


def format_bytes(data: bytes) -> str:
    chunks = [f"0x{byte:02X}" for byte in data]
    lines = []
    width = 12
    for index in range(0, len(chunks), width):
        lines.append("    " + ", ".join(chunks[index:index + width]))
    return ",\n".join(lines)


def main() -> int:
    if len(sys.argv) != 4:
        print("Usage: bin_to_header.py <input-bin> <output-header> <array-name>", file=sys.stderr)
        return 1

    input_path = pathlib.Path(sys.argv[1])
    output_path = pathlib.Path(sys.argv[2])
    array_name = sys.argv[3]

    data = input_path.read_bytes()
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(
        "#pragma once\n"
        "#include <cstddef>\n"
        "#include <cstdint>\n\n"
        f"inline constexpr std::uint8_t {array_name}[] = {{\n"
        f"{format_bytes(data)}\n"
        "};\n"
        f"inline constexpr std::size_t {array_name}Size = sizeof({array_name});\n",
        encoding="ascii",
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
