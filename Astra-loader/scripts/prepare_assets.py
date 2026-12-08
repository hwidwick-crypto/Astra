"""Reproducible dependency preparation. No downloaded repository scripts are executed."""
from pathlib import Path
import io
import sys
import urllib.request
import zipfile
sys.path.insert(0, str(ROOT_TOOLS := Path(__file__).resolve().parents[1] / ".tools"))
from PIL import Image
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

ROOT = Path(__file__).resolve().parents[1]

def fetch(url):
    req = urllib.request.Request(url, headers={"User-Agent": "RageLoader-build"})
    with urllib.request.urlopen(req, timeout=45) as response:
        return response.read()

def main():
    vendor = ROOT / "vendor" / "imgui"
    vendor.mkdir(parents=True, exist_ok=True)
    archive = zipfile.ZipFile(io.BytesIO(fetch("https://codeload.github.com/ocornut/imgui/zip/refs/tags/v1.92.0")))
    wanted = {"imgui.cpp", "imgui.h", "imgui_internal.h", "imconfig.h", "imgui_draw.cpp",
              "imgui_tables.cpp", "imgui_widgets.cpp", "imstb_rectpack.h", "imstb_textedit.h",
              "imstb_truetype.h", "LICENSE.txt", "backends/imgui_impl_win32.h",
              "backends/imgui_impl_win32.cpp", "backends/imgui_impl_dx11.h", "backends/imgui_impl_dx11.cpp"}
    for entry in archive.infolist():
        rel = "/".join(entry.filename.split("/")[1:])
        if rel in wanted:
            target = vendor / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(archive.read(entry))
    fonts = ROOT / "assets" / "fonts"
    fonts.mkdir(parents=True, exist_ok=True)
    source = fetch("https://raw.githubusercontent.com/google/fonts/main/ofl/inter/Inter%5Bopsz%2Cwght%5D.ttf")
    for name, weight in (("Inter-Regular.ttf", 400), ("Inter-SemiBold.ttf", 600)):
        font = TTFont(io.BytesIO(source))
        instantiateVariableFont(font, {"opsz": 14, "wght": weight}, inplace=True)
        font.save(fonts / name)
    (fonts / "Inter-OFL.txt").write_bytes(fetch("https://raw.githubusercontent.com/google/fonts/main/ofl/inter/OFL.txt"))
    logo_source = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "assets" / "rage-original.png"
    image = Image.open(logo_source).convert("RGBA")
    if logo_source != ROOT / "assets" / "rage-original.png":
        image.save(ROOT / "assets" / "rage-original.png")
    output = Image.new("RGBA", image.size)
    pixels = []
    for r, g, b, a in image.getdata():
        alpha = max(r, g, b) / 255.0
        if alpha < 0.025:
            pixels.append((255, 210, 48, 0))
        else:
            pixels.append((min(255, round(r / alpha)), min(255, round(g / alpha)),
                           min(255, round(b / alpha)), round(a * alpha)))
    output.putdata(pixels)
    output = output.crop(output.getbbox())
    output.save(ROOT / "assets" / "rage-mark.png")
    icon = Image.new("RGBA", (256, 256), (14, 14, 19, 255))
    mark = output.copy()
    mark.thumbnail((164, 164), Image.Resampling.LANCZOS)
    icon.alpha_composite(mark, ((256-mark.width)//2, (256-mark.height)//2))
    icon.save(ROOT / "assets" / "app.ico", sizes=[(16,16),(32,32),(48,48),(64,64),(256,256)])
    print("Prepared Dear ImGui v1.92.0, fallback Inter fonts, and the supplied RAGE mark.")

if __name__ == "__main__":
    main()
