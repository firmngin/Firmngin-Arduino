#!/usr/bin/env python3
"""Generate clangd host-context entries inside of compile_commands.json.

Motivation: the ESP TUs compile with xtensa gcc flags (ELF sections). Stock
clangd cannot emulate the Xtensa target, so parsing ESP TUs on the host always
emits mach-o section-attribute noise. This script adds host-g++ entries for:
  - test/native/compile_commands.json : the two Unity test TUs
  - compile_commands.json             : src/ota_manifest.h, src/identity_meta.h
so clangd can check those pure-logic files with a real host toolchain.

Run again after any `pio run -t compiledb` (PIO rewrites the databases).
"""
import json
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SDK_CXX = "/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/include/c++/v1"
UNITY = ROOT / "test/native/.pio/libdeps/native/Unity/src"

BASE = (
    "/usr/bin/g++ -nostdinc++ -isystem {sdk} -std=c++17 -DPLATFORMIO=60119 "
    "-I{src} -I{stubs} -I{unity} -I{testdir} "
).format(
    sdk=SDK_CXX,
    src=ROOT / "src",
    stubs=ROOT / "test/stubs",
    unity=UNITY,
    testdir=ROOT / "test/native",
)

OK = "g++ -nostdinc++ -isystem"
TEST_TUS = [
    "test_ota_manifest/test_main.cpp",
    "test_identity_meta/test_main.cpp",
]
HEADERS = ["ota_manifest.h", "identity_meta.h"]


def fix(db_path, entries):
    p = pathlib.Path(db_path)
    directory = str(p.parent)
    if not p.exists():
        return f"missing db: {db_path}"
    db = json.load(open(p))
    kept = [e for e in db if not e["file"].endswith(tuple(entries + HEADERS))]
    db = kept + [
        {
            "directory": directory,
            "command": BASE + "-x c++ -c " + str(ROOT / f),
            "file": str(ROOT / f),
        }
        for f in entries
    ]
    json.dump(db, open(p, "w"))
    return f"{p.name}: {len(db)} entries ({entries[0].split('/')[0]} group)"


if __name__ == "__main__":
    print(fix(
        ROOT / "test/native/compile_commands.json",
        ["test/native/test/" + tu for tu in TEST_TUS],
    ))
    print(fix(
        ROOT / "compile_commands.json",
        ["src/" + h for h in HEADERS],
    ))
    # Self-check: every generated command must compile cleanly with the host g++.
    dbs = [ROOT / "test/native/compile_commands.json", ROOT / "compile_commands.json"]
    failures = 0
    for db in dbs:
        for e in json.load(open(db)):
            if "-x c++" in e["command"]:
                tokens = {"shlex": e["command"]}
                argv = tokens and __import__("shlex").split(e["command"])
                r = subprocess.run(argv, cwd=e["directory"], capture_output=True, text=True)
                if r.returncode != 0:
                    failures += 1
                    print("FAIL:", e["file"], "\n", r.stderr[:400])
    sys.exit(1 if failures else 0)
