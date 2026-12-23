"""The call signatures C# uses to call C++, from ScriptCore/NativeApi.cs.

In a browser a call through a function pointer needs glue code made when the program is built, one piece per WebAssembly
signature. .NET's build makes it for the [DllImport] methods it finds, not for the pointers in NativeApi: this writes a
[DllImport] per distinct signature (never called), and the empty C functions they name.
Usage: python gen_signatures.py <output folder>"""
import os
import re
import sys

here = os.path.dirname(os.path.abspath(__file__))
source = open(os.path.join(here, "../../ScriptCore/NativeApi.cs"), encoding="utf-8").read()
kinds = {"ulong": "L", "long": "L", "int": "I", "uint": "I", "float": "F", "double": "D", "void": "V", "IntPtr": "I"}
cs = {"L": "ulong", "I": "int", "F": "float", "D": "double", "V": "void"}
c = {"L": "unsigned long long", "I": "int", "F": "float", "D": "double", "V": "void"}


def kind(name):
    return "I" if name.endswith("*") else kinds[name]


pointers = re.findall(r"delegate\* unmanaged<([^>]*)>", source)
signatures = sorted({"".join(kind(t.strip()) for t in p.split(",")) for p in pointers})
managed, native = [], []
for s in signatures:
    *args, result = s
    name = f"Spike_Signature_{s}"
    managed.append(f'    [DllImport("spike")] static extern {cs[result]} {name}({", ".join(f"{cs[a]} a{i}" for i, a in enumerate(args))});')
    native.append(f'{c[result]} {name}({", ".join(f"{c[a]} a{i}" for i, a in enumerate(args)) or "void"}) {{ {"" if result == "V" else "return 0; "}}}')
os.makedirs(sys.argv[1], exist_ok=True)
with open(os.path.join(sys.argv[1], "Signatures.g.cs"), "w") as f:
    f.write("using System.Runtime.InteropServices;\n\nstatic class NativeSignatures\n{\n" + "\n".join(managed) + "\n}\n")
with open(os.path.join(sys.argv[1], "Signatures.g.c"), "w") as f:
    f.write("\n".join(native) + "\n")
print(f"{len(pointers)} functions in NativeApi, {len(signatures)} signatures")
