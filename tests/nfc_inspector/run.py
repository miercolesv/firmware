"""Run the parser and the actual inspector against a simulated PN532."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

here = Path(__file__).resolve().parent
src = here.parents[1] / "src/modules/rfid"
with tempfile.TemporaryDirectory() as work:
    tmp = Path(work)
    (tmp / "core").mkdir()
    (tmp / "core/display.h").touch()
    (tmp / "PN532.h").touch()
    for header in ("core/mykeyboard.h", "core/sd_functions.h", "esp_random.h"):
        (tmp / header).touch()
    for name in ("nfc_inspector.cpp", "nfc_inspector.h", "classic_inspector.cpp", "classic_inspector.h"):
        shutil.copyfile(src / name, tmp / name)
    for name in ("test.cpp", "reader.cpp", "permissions.cpp"):
        exe = tmp / "test"
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++14", "-Wall", "-Wextra",
                        "-Werror", "-I", work, str(here / name), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True, timeout=10)
