#!/usr/bin/env python3
"""The version in aprs_ng.c and manifest.json: two numbers up to 255, the same in both, and above the published one.
   python3 aprs_ng/tests/version_test.py [published ref, default origin/HEAD]"""
import json, os, re, subprocess, sys
app = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ref = sys.argv[1] if len(sys.argv) > 1 else 'origin/HEAD'
def numbers(v):
    m = re.fullmatch(r'(0|[1-9]\d{0,2})\.(0|[1-9]\d{0,2})', v)
    if not m or max(map(int, m.groups())) > 255:
        sys.exit(f'WRONG: "{v}" is not MAJOR.MINOR, each up to 255')
    return tuple(map(int, m.groups()))
manifest = json.load(open(f'{app}/manifest.json', encoding='utf-8'))
code = re.findall(r'^#define APP_VERSION\s+"([^"]*)"', open(f'{app}/aprs_ng.c', encoding='utf-8').read(), re.M)
if code != [manifest['version']]:
    sys.exit(f'WRONG: aprs_ng.c has {code}, manifest.json has {manifest["version"]}')
now = numbers(manifest['version'])
subprocess.run(['git', '-C', app, 'rev-parse', '--verify', '-q', ref], check=True, stdout=subprocess.DEVNULL)
old = subprocess.run(['git', '-C', app, 'show', f'{ref}:aprs_ng/manifest.json'], capture_output=True, text=True)
if old.returncode == 0 and now <= numbers(json.loads(old.stdout)['version']):
    sys.exit(f'WRONG: {manifest["version"]} is not above the published {json.loads(old.stdout)["version"]}')
for f in manifest['sources']:
    if not os.path.exists(f'{app}/{f}'):
        sys.exit(f'WRONG: {f} is not there')
if subprocess.run([sys.executable, f'{app}/text/pack.py', '--check']).returncode:
    sys.exit(1)
print('version', manifest['version'], 'ok;', 'nothing published yet' if old.returncode else 'above the published one')
