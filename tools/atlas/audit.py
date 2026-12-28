"""Inspect Linux game builds without ATLAS, including a linker map of the shipping executable."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[2]
for name in ['plain', 'shipping']:
    exe = root / 'build' / name / 'bin/seed-and-sprocket'
    symbols = subprocess.check_output(['nm', '-C', exe], text=True)
    strings = subprocess.check_output(['strings', exe], text=True)
    for term in ('atlas::Runtime', 'atlas::Controls', 'ImGui::', 'atlas::Preview', 'PRKOS_ATLAS',
                 '--atlas ', 'prkos.profile.atlas', 'ATLAS stress', 'ATLAS trace', 'atlas-captures', 'RHIZOME', '--rhizome'):
        if term in symbols or term in strings:
            raise SystemExit(f'{name} contains {term}')
    test = subprocess.run([exe, '--atlas', 'panels'], capture_output=True, text=True)
    if test.returncode != 2 or "unknown option '--atlas'" not in test.stderr:
        raise SystemExit(f'{name} did not reject the development option')
    print(name, exe.stat().st_size, 'bytes, no ATLAS symbols, options, UI or bridge')
link_map = (root / 'build/atlas/ship.map').read_text()
if any(term in link_map for term in ('libatlas_core', 'libatlas_ui', 'libatlas_rhizome', 'libprkos_rhizome', 'libprkos_imgui', 'libprkos_toolkit')):
    raise SystemExit('Shipping link map contains a development library')
print('Shipping link map clean')
