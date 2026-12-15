"""Compile the patched source with a fake CC1101, display and clock."""
from pathlib import Path
import tempfile, os, re, subprocess, sys
rf = Path(sys.argv[1] if len(sys.argv)>1 else '.') / 'src/modules/rf'
with tempfile.TemporaryDirectory() as d:
    p = Path(d)
    (p / 'core').mkdir()
    (p / 'core/display.h').touch()
    (p / 'rf_utils.h').touch()
    for name in ['rf_auto_search.h', 'rf_auto_search.cpp']:
        (p/name).write_bytes((rf/name).read_bytes())
    match = re.search(r'const float subghz_frequency_list\[\] = \{.*?\};',
                      (rf/'rf_utils.cpp').read_text(), re.S)
    assert match, 'Missing Bruce preset list'
    (p/'presets.h').write_text(match.group(0))
    exe = str(p/'test')
    subprocess.run([os.environ.get('CXX','c++'), '-std=c++14','-Wall','-Wextra','-Werror',
                    '-I'+d, str(Path(__file__).with_name('test.cpp')), '-o',exe],check=True)
    subprocess.run([exe],check=True,timeout=10)
