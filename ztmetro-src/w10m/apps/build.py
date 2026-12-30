#!/usr/bin/env python3
"""build.py [APP...]: builds the apps in the folders beside it (without a name all but the test programs) as packages, with clang and lld and
no Windows SDK. Result: work/apps/out/packages/<name>/ with AppxManifest.xml, resources.pri, the program and its pictures; beside it in
work/apps/out/<app>/ the generated headers, the map and the symbols.
ROOT is the drive whose DLLs they are linked against (default work/rootfs/full/c), LLVM and LLD the folders with clang and lld-link.
build.py --where APP OFFSET...: the lines of the source that belong to the "+123456" of the app's log."""
import json, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from xml.sax.saxutils import escape
HERE = os.path.dirname(os.path.abspath(__file__)); W = os.path.dirname(HERE); COMMON = os.path.join(HERE, 'common'); OUT = os.path.join(W, 'work/apps/out')
sys.path.insert(0, COMMON); sys.dont_write_bytecode = True
import icon, pri, winmd
SYSTEM32 = os.path.join(os.environ.get('ROOT') or os.path.join(W, 'work/rootfs/full/c'), 'Windows/System32')
LLVM = os.path.join(os.environ.get('LLVM') or '/opt/homebrew/opt/llvm@22/bin', ''); LLD = os.path.join(os.environ.get('LLD') or '/opt/homebrew/opt/lld@22/bin', 'lld-link')
FLAGS = ('--target=aarch64-pc-windows-msvc -std=c++20 -Os -ffreestanding -fshort-wchar -fms-extensions -fno-exceptions -fno-rtti -fno-threadsafe-statics -gcodeview -ffile-compilation-dir=. '
         '-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-missing-braces -Wno-microsoft-include').split()
LANGUAGES = ('en-US', 'zh-CN')
# To see the landscape layout where nothing turns the screen: TURN=landscape build.py APP makes a package that asks for it.
TURN = '<uap:InitialRotationPreference><uap:Rotation Preference="%s" /></uap:InitialRotationPreference>' % os.environ['TURN'] if os.environ.get('TURN') else ''


def read(p):
    with open(p, encoding='utf-8') as f: return f.read()
def write(p, data):  # only if it changes, so that a picture is not drawn again
    data = data if isinstance(data, bytes) else data.encode()
    if not os.path.exists(p) or open(p, 'rb').read() != data:
        os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'wb').write(data)


def library(dll):
    """An import library from the names that the image's DLL exports."""
    lib = os.path.join(OUT, 'lib', dll+'.lib')
    if not os.path.exists(lib):
        d = lib[:-4]+'.def'; write(d, subprocess.run([sys.executable, '-I', os.path.join(W, 'kernel/tools/pe.py'), os.path.join(SYSTEM32, dll)], check=True, capture_output=True).stdout)
        subprocess.run([LLVM+'llvm-dlltool', '-m', 'arm64', '-d', d, '-l', lib], check=True)
    return lib


def xaml_header(app):
    """Each NAME.xaml as xaml_NAME, without the spaces between its elements."""
    out = ['// Made by build.py from the *.xaml of the app. Do not edit.', '#pragma once']
    for f in sorted(os.listdir(app)):
        if not f.endswith('.xaml'): continue
        lines = [l.strip() for l in read(os.path.join(app, f)).split('\n')]; text = ''
        for l in lines: text += ('' if not text or text.endswith('>') else ' ')+l if l else ''
        out.append('inline constexpr char16_t xaml_%s[] =' % f[:-5])  # in pieces: C++ limits the length of one literal
        out += ['    u"%s"' % text[i:i+4000].replace('\\', '\\\\').replace('"', '\\"') for i in range(0, len(text), 4000)]; out[-1] += ';'
    return '\n'.join(out)+'\n'


def strings(a):
    """The texts that Windows shows outside the app, for resources.pri; the manifest names them ms-resource:NAME."""
    t = {'Title': a['title'], 'About': a['about']}
    for k in a.get('types', []): t['Type_'+k['name']] = k['title']
    return t


def manifest(a):
    x = lambda s: escape(s, {'"': '&quot;', "'": '&apos;'}); ext = ''
    for t in a.get('types', []):
        ext += ('<uap:Extension Category="windows.fileTypeAssociation"><uap:FileTypeAssociation Name="%s"><uap:DisplayName>%s</uap:DisplayName><uap:Logo>Assets\\Small.png</uap:Logo><uap:SupportedFileTypes>%s</uap:SupportedFileTypes></uap:FileTypeAssociation></uap:Extension>'
                % (x(t['name']), 'ms-resource:Type_'+x(t['name']), ''.join('<uap:FileType>%s</uap:FileType>' % x(e) for e in t['ends'])))
    for p in a.get('protocols', []): ext += '<uap:Extension Category="windows.protocol"><uap:Protocol Name="%s"><uap:DisplayName>%s</uap:DisplayName></uap:Protocol></uap:Extension>' % (x(p), 'ms-resource:Title')
    caps = ''.join('<%sCapability Name="%s" />' % (('uap:', c[4:]) if c.startswith('uap:') else ('', c)) for c in a.get('capabilities', []))
    caps += ''.join('<DeviceCapability Name="%s" />' % c for c in a.get('devices', []))
    return '''<?xml version="1.0" encoding="utf-8"?>
<!-- Made by apps/build.py. Do not edit. -->
<Package xmlns="http://schemas.microsoft.com/appx/manifest/foundation/windows10" xmlns:mp="http://schemas.microsoft.com/appx/2014/phone/manifest" xmlns:uap="http://schemas.microsoft.com/appx/manifest/uap/windows10" IgnorableNamespaces="uap mp">
  <Identity Name="%(name)s" Publisher="CN=W10M" Version="%(version)s.0" ProcessorArchitecture="arm64" />
  <mp:PhoneIdentity PhoneProductId="%(product)s" PhonePublisherId="00000000-0000-0000-0000-000000000000" />
  <Properties><DisplayName>%(title)s</DisplayName><PublisherDisplayName>W10M</PublisherDisplayName><Logo>Assets\\Store.png</Logo></Properties>
  <Dependencies><TargetDeviceFamily Name="Windows.Universal" MinVersion="10.0.14393.0" MaxVersionTested="10.0.15254.0" /></Dependencies>
  <Resources>%(languages)s</Resources>
  <Applications>
    <Application Id="App" Executable="%(exe)s.exe" EntryPoint="%(name)s.App">
      <uap:VisualElements DisplayName="%(title)s" Description="%(about)s" BackgroundColor="transparent" Square150x150Logo="Assets\\Tile.png" Square44x44Logo="Assets\\Small.png">
        <uap:DefaultTile Square71x71Logo="Assets\\Tile71.png" ShortName="%(title)s"><uap:ShowNameOnTiles><uap:ShowOn Tile="square150x150Logo" /></uap:ShowNameOnTiles></uap:DefaultTile>
        <uap:SplashScreen Image="Assets\\Splash.png" />%(turn)s
      </uap:VisualElements>%(extensions)s
    </Application>
  </Applications>%(capabilities)s
</Package>
''' % {'name': a['name'], 'exe': a['exe'], 'version': a['version'], 'product': a['product'], 'turn': TURN, 'title': 'ms-resource:Title', 'about': 'ms-resource:About', 'languages': ''.join('<Resource Language="%s" />' % l for l in LANGUAGES),
       'extensions': '\n      <Extensions>%s</Extensions>' % ext if ext else '', 'capabilities': '\n  <Capabilities>%s</Capabilities>' % caps if caps else ''}


def build(name, md):
    app = os.path.join(HERE, name); a = json.loads(read(os.path.join(app, 'app.json'))); gen = os.path.join(OUT, name); program = a.get('program'); exe = program or a['exe']
    pack = os.path.join(OUT, 'packages', '' if program else a['name'])  # a program without a window lies beside the packages
    os.makedirs(gen, exist_ok=True); os.makedirs(pack, exist_ok=True)
    sources = [os.path.join(d, f) for d in (COMMON, app) for f in sorted(os.listdir(d)) if f.endswith(('.hpp', '.cpp'))]
    write(os.path.join(gen, 'winrt.gen.h'), winmd.Header(md).text('\n'.join(map(read, sources)))); write(os.path.join(gen, 'xaml.gen.h'), xaml_header(app))
    # The pdb names the files, and the exe has the pdb's checksum: so nothing may say where this folder is, or everyone would get other files.
    run = lambda *c: subprocess.run([x.replace(W+os.sep, '') for x in c], capture_output=True, text=True, cwd=W)
    r = run(LLVM+'clang++', *FLAGS, '-I', COMMON, '-I', gen, '-c', os.path.join(app, 'main.cpp'), '-o', os.path.join(gen, exe+'.obj'))
    said = r.stdout+r.stderr
    if r.returncode: return name, said
    libs = [library(d) for d in ['KernelBase.dll', 'combase.dll']+a.get('dlls', [])]
    r = run(LLD, '/nologo', '/machine:arm64', '/entry:start', '/nodefaultlib', *(['/subsystem:console,10.0'] if program else ['/subsystem:windows,10.0', '/appcontainer']), '/opt:ref', '/opt:icf', '/debug', '/pdb:'+os.path.join(gen, exe+'.pdb'), '/pdbaltpath:'+exe+'.pdb', '/pdbsourcepath:/WinDroid',
            '/Brepro', '/map:'+os.path.join(gen, exe+'.map'), '/out:'+os.path.join(pack, exe+'.exe'), os.path.join(gen, exe+'.obj'), *libs)
    said += r.stdout+r.stderr
    if r.returncode: return name, said
    if program: return name, said+'%s.exe %s: program %d KB' % (exe, a['version'], os.path.getsize(os.path.join(pack, exe+'.exe'))//1024)
    # The pictures: the tile in the accent colour with the symbol, as Windows' own apps have it.
    mark = json.dumps([a['icon'], read(os.path.join(COMMON, 'icon.py'))]); stamp = os.path.join(gen, 'icon.txt')
    if not os.path.exists(stamp) or read(stamp) != mark or not os.path.exists(os.path.join(pack, 'Assets')):
        for f, w, h, s in (('Small', 176, 176, 150), ('Tile71', 284, 284, 150), ('Tile', 450, 450, 200), ('Splash', 1240, 600, 300), ('Store', 200, 200, 150)): write(os.path.join(pack, 'Assets', f+'.png'), icon.png(a['icon'], w, h, s))
        write(stamp, mark)
    write(os.path.join(pack, 'AppxManifest.xml'), manifest(a))
    write(os.path.join(pack, 'resources.pri'), pri.write(a['name'], LANGUAGES, strings(a), ['Assets\\'+f for f in sorted(os.listdir(os.path.join(pack, 'Assets')))]))
    size = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(pack) for f in fs)
    return name, said+'%s %s: program %d KB, package %d KB' % (a['name'], a['version'], os.path.getsize(os.path.join(pack, exe+'.exe'))//1024, size//1024)


if __name__ == '__main__':
    if sys.argv[1:2] == ['--where']:
        a = json.loads(read(os.path.join(HERE, sys.argv[2], 'app.json'))); exe = a.get('program') or a['exe']
        subprocess.run([LLVM+'llvm-symbolizer', '--relative-address', '--inlines', '-e', os.path.join(OUT, 'packages', '' if a.get('program') else a['name'], exe+'.exe')]+['0x%x' % (int(o, 16)-4) for o in sys.argv[3:]], cwd=os.path.join(OUT, sys.argv[2])); sys.exit()  # the program names its pdb without a folder
    names = sys.argv[1:] or sorted(d for d in os.listdir(HERE) if os.path.exists(os.path.join(HERE, d, 'app.json')) and '"test": true' not in read(os.path.join(HERE, d, 'app.json')))
    md = winmd.WinMD(os.path.join(SYSTEM32, 'WinMetadata/Windows.WinMD')); library('KernelBase.dll'); library('combase.dll'); bad = 0
    with ThreadPoolExecutor(3) as pool:
        for name, said in pool.map(lambda n: build(n, md), names): print(said); bad += ': program ' not in said
    sys.exit(bad > 0)
