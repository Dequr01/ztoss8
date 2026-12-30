#!/usr/bin/env python3
"""image.py: a frozen copy of the apps for the image in work/build/w10m-apps, and beside it w10m-service.toml and w10m-apps.toml:
entries for the profiles of crates/w10m-image. The test program (apps/probe) is not among them.
It builds nothing: it takes the files of work/apps/out/packages as they are, which are the ones that were tried out.
image.py --same: says whether the drive in the VM (GDIR) has exactly the delivered files, by their checksums."""
import hashlib, json, os, shutil, subprocess, sys
W = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
APPS, OUT = ['calculator', 'photos', 'notes', 'clock', 'camera'], f'{W}/work/build/w10m-apps'
if '--browser' in sys.argv: APPS.append('browser'); sys.argv.remove('--browser')  # with it the browser is the default for web pages
if sys.argv[1:] == ['--same']:
    drive = os.environ['GDIR'] + '/core/Programs/W10M'; adb = [os.path.expanduser('~/Library/Android/sdk/platform-tools/adb'), '-s', os.environ.get('DEV', '127.0.0.1:6521'), 'shell']
    there = {n[2:]: h for h, n in (l.split(None, 1) for l in subprocess.run([*adb, f'cd {drive} && find . -type f | xargs sha256sum'], check=True, capture_output=True, text=True).stdout.splitlines())}
    here = {os.path.relpath(os.path.join(d, f), OUT): hashlib.sha256(open(os.path.join(d, f), 'rb').read()).hexdigest() for d, _, fs in os.walk(OUT) for f in fs if not f.endswith('.toml')}
    other = [n for n in here if there.get(n) != here[n]]; print(f'{len(here) - len(other)} of {len(here)} files on the drive are the delivered ones; not:', *other or ['none']); sys.exit(bool(other))
shutil.rmtree(OUT, ignore_errors=True); os.makedirs(OUT)
shutil.copy(f'{W}/work/apps/out/packages/setup.exe', OUT)
family = {}
for a in APPS:
    about = json.load(open(f'{W}/apps/{a}/app.json')); family[a] = about['name'] + '_rsp95p9r8zdam'
    shutil.copytree(f'{W}/work/apps/out/packages/{about["name"]}', f'{OUT}/{about["name"]}')
# Two lists: what is in the image whatever the user answers (the service and its first job), and our apps, which need
# developer mode.
SERVICE = r'HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\W10MApps'
always, asked = [], ['description = "our own apps, registered for the user by the service W10MApps: they need developer mode, so leave this file out if you do not want that"\n']
def value(to, key, name, kind, data, reason): to.append(f"[[registry]]\nkey = '{key}'\nname = \"{name}\"\nkind = \"{kind}\"\nvalue = '{data}'\nreason = \"{reason}\"\n")
for d, _, files in sorted(os.walk(OUT)):
    for f in sorted(files):
        p = os.path.join(d, f); rel = os.path.relpath(p, OUT); name = rel.split('/')[0]; service = name == 'setup.exe'
        made = 'apps/build.py ' + ('setup' if service else name.split('.')[1].lower())
        (always if service else asked).append(f"[[ours]]\npath = 'Programs\\W10M\\{rel.replace('/', chr(92))}'\nsource = 'work/build/w10m-apps/{rel}'\n"
            f"sha256 = '{hashlib.sha256(open(p, 'rb').read()).hexdigest()}'\nmade_by = '{made}'\nreason = \"{'the service W10MApps' if service else 'our own apps'}: docs/research/11-apps.md\"\n")
always.append("""[[directory]]
paths = ['Programs\\W10M']
rights = 'O:SYG:SYD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;S-1-5-21-2702878673-795188819-444038987-2781)(A;OICI;0x1200a9;;;AC)'
reason = "neither the user nor an app may change what the service registers: docs/research/11-apps.md"
""")
why = 'the service W10MApps: has uninstallations written down, registers our own apps if there are any (apps/setup)'
for name, kind, data in (('ImagePath', 'REG_EXPAND_SZ', r'C:\Programs\W10M\setup.exe'), ('ObjectName', 'REG_SZ', 'LocalSystem'), ('DependOnService', 'REG_MULTI_SZ', '"UserManager"'),
                         ('Type', 'REG_DWORD', '0x10'), ('Start', 'REG_DWORD', '0x3'), ('ErrorControl', 'REG_DWORD', '0x0'), ('ServiceSidType', 'REG_DWORD', '0x1')): value(always, SERVICE, name, kind, data, why)
value(always, SERVICE, 'ChecksApps', 'REG_DWORD', '0x1', 'the kernel makes POCKETNT.APPS only when this service has written AppsComplete: setup.exe 1.3.0 and later do')
for i, (state, when) in enumerate((('7538BCA33E068A41', '418a063ea3bc3875, when Start is ready'), ('7558BCA3290B9011', '11900b29a3bc5875, when AppPreInstaller.exe has ended'), ('7590BDA33E06830D', '0d83063ea3bd9075, when an app was uninstalled'))):
    for name, kind, data in (('Type', 'REG_DWORD', '0x7'), ('Action', 'REG_DWORD', '0x1'), ('GUID', 'REG_BINARY', '16287A2D5E0CFC459CE7570E5ECDE9C9'), ('DataType0', 'REG_DWORD', '0x1'), ('Data0', 'REG_BINARY', state)):
        value(always, SERVICE + rf'\TriggerInfo\{i}', name, kind, data, 'its start: the WNF state ' + when)
# Developer mode is not in the image: setup.exe switches it on itself, after Windows' own apps are complete (apps/setup, developer_mode()).
BEFORE = {'photos': 'Microsoft.Windows.Photos_8wekyb3d8bbwe', 'browser': 'Microsoft.MicrosoftEdge_8wekyb3d8bbwe'}  # what the image had
for a, ends in (('photos', '.jpg .jpeg .png .bmp .gif'), ('notes', '.txt .csv'), ('browser', 'http https .htm .html')):
    if a not in APPS: continue
    for e in ends.split(): value(asked, r'HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\DefaultApplications', e, 'REG_SZ', family[a], f'the app that opens it: {BEFORE[a]} before' if a in BEFORE else 'the app that opens it: there was no entry')
for name, lines in (('w10m-service.toml', always), ('w10m-apps.toml', asked)):
    open(f'{OUT}/{name}', 'w').write('# Made by apps/image.py.\n' + '\n'.join(lines)); print(name, *(f"{sum(l.startswith(t) for l in lines)} {t}" for t in ('[[ours]]', '[[directory]]', '[[registry]]')))
print('setup.exe', hashlib.sha256(open(f'{OUT}/setup.exe', 'rb').read()).hexdigest())
