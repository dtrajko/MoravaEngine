"""Makes ../D3D12BuiltinShaders.h from the .hlsl files here, with the Vulkan SDK's DXC. Run it after changing one of them:

    python src/RHI/D3D12/Shaders/make_shaders.py

The backend's own few shaders are kept as DXIL in the source: a game has no compiler.
"""
import os
import pathlib
import subprocess
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
PROFILES = {"VS": "vs_6_0", "PS": "ps_6_0", "CS": "cs_6_0"}


def main():
    dxc = pathlib.Path(os.environ["VULKAN_SDK"]) / "Bin" / "dxc.exe"
    text = ["#pragma once", "", "#include <cstdint>", "", "",
            "// Made by Shaders/make_shaders.py from the .hlsl files beside it: change those, not this", "namespace RHI::D3D12", "{"]
    for source in sorted(HERE.glob("*.hlsl")):
        with tempfile.TemporaryDirectory() as folder:
            output = pathlib.Path(folder) / "shader.dxil"
            subprocess.run([str(dxc), "-nologo", "-T", PROFILES[source.stem[-2:]], "-E", "main", "-HV", "2021", "-Qstrip_debug", "-Qstrip_reflect",
                            "-Fo", str(output), str(source)], check=True)
            data = output.read_bytes()
        if data[4:20] == bytes(16):
            raise SystemExit(f"{source.name}: not signed")
        data += bytes(-len(data) % 4)
        words = [int.from_bytes(data[i:i + 4], "little") for i in range(0, len(data), 4)]
        text.append(f"\tinline constexpr uint32_t s_{source.stem}[] = {{")
        for i in range(0, len(words), 12):
            text.append("\t\t" + " ".join(f"0x{word:08x}," for word in words[i:i + 12]))
        text.append("\t};")
        print(f"{source.name}: {len(data)} bytes")
    text.append("}")
    (HERE.parent / "D3D12BuiltinShaders.h").write_text("\r\n".join(text) + "\r\n", encoding="ascii", newline="")


if __name__ == "__main__":
    main()
