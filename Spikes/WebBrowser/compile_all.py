"""Compiles the sources named on stdin for the web, ten at a time; an object newer than its source is kept.
Usage: python compile_all.py <python of emsdk> <folder of emcc.py> <output folder> <flags for all> <flags for C++>"""
import concurrent.futures
import os
import re
import subprocess
import sys

python, tools, out, flags, more = sys.argv[1:6]
os.makedirs(out, exist_ok=True)


def compile_one(source):
    output = os.path.join(out, re.sub(r"[^A-Za-z0-9]", "_", source.split("MoravaEngine/", 1)[-1]) + ".o")
    if os.path.exists(output) and os.path.getmtime(output) > os.path.getmtime(source):
        return ""
    tool, extra = ("emcc.py", []) if source.endswith(".c") else ("em++.py", more.split())
    r = subprocess.run([python, os.path.join(tools, tool), *flags.split(), *extra, "-c", source, "-o", output],
                       capture_output=True, text=True, stdin=subprocess.DEVNULL)
    return f"{source}:\n{r.stderr[:2000]}" if r.returncode else ""


sources = [line.strip() for line in sys.stdin if line.strip()]
with concurrent.futures.ThreadPoolExecutor(10) as pool:
    failed = [text for text in pool.map(compile_one, sources) if text]
print("\n".join(failed) or f"{len(sources)} sources compiled")
sys.exit(1 if failed else 0)
