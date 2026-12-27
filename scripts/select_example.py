"""Select the sketch before PlatformIO discovers and preprocesses .ino files."""
from pathlib import Path

Import("env")  # SCons injects `env` into globals
env = globals()["env"]  # pyright: ignore[reportArgumentType]

examples = Path(env.subst("$PROJECT_DIR")) / "examples"  # pyright: ignore[reportUndefinedVariable]
name = env.GetProjectOption("custom_example")
# Sketches live grouped: examples/<Group>/<Sketch>/<Sketch>.ino
matches = [p for p in examples.rglob(name) if p.is_dir() and any(p.glob("*.ino"))]
assert len(matches) == 1, f"No unique sketch {name} under {examples}: {matches}"
env.Replace(PROJECT_SRC_DIR=str(matches[0]))
print(f"Building sketch: {matches[0].name}")
