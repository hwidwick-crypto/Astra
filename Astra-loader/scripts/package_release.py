"""Package and verify the current standalone release and source tree."""
from pathlib import Path
import zipfile

ROOT = Path(__file__).resolve().parents[1]
DEST = ROOT / "dist"
DEST.mkdir(exist_ok=True)
EXE = ROOT / "bin/Release/RageLoader.exe"
MODULE = ROOT / "bin/Release/Astra-Main.dll"
runtime = DEST / "RageLoader-Windows-x64.zip"
source = DEST / "RageLoader-Source.zip"
with zipfile.ZipFile(runtime, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as package:
    package.write(EXE, "RageLoader.exe")
    # The loader injects this DLL; without it Inject reports a missing module.
    if MODULE.exists():
        package.write(MODULE, "Astra-Main.dll")
    package.write(ROOT / "README.md", "README.md")
    for path, name in (
        ("vendor/imgui/LICENSE.txt", "DearImGui-MIT.txt"),
        ("assets/fonts/Inter-OFL.txt", "Inter-OFL.txt"),
    ):
        package.write(ROOT / path, "licenses/" + name)
with zipfile.ZipFile(source, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as package:
    for file in sorted(ROOT.rglob("*")):
        if not file.is_file():
            continue
        relative = file.relative_to(ROOT)
        if relative.parts[0] in {"build", "bin", "dist", ".tools", ".vs", "design-history"}:
            continue
        if "__pycache__" in relative.parts or file.name.startswith("JetBrainsMono"):
            continue
        package.write(file, "RageLoader/" + relative.as_posix())
for file in (runtime, source):
    with zipfile.ZipFile(file) as package:
        assert package.testzip() is None
    print(f"Verified {file.name}: {file.stat().st_size} bytes")
with zipfile.ZipFile(runtime) as package:
    assert package.read("RageLoader.exe") == EXE.read_bytes()
