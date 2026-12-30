#!/usr/bin/env python3
"""Fetches the PDBs of the given images from Microsoft's public symbol server.

fetch_symbols.py OUTDIR IMAGE...   (OUTDIR/<pdb name>/<guid+age>/<pdb name>, as symbol stores are laid out)"""
import os
import sys
import urllib.error
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pe import PE  # noqa: E402

out, images = sys.argv[1], sys.argv[2:]
for path in images:
    if not os.path.exists(path):
        print('%-28s no such file' % os.path.basename(path))
        continue
    info = PE(path).pdb()
    if not info:
        print('%-28s no debug directory' % os.path.basename(path))
        continue
    name, key = os.path.basename(info[0].replace('\\', '/')), info[1]
    target = os.path.join(out, name, key, name)
    state = 'have'
    if not os.path.exists(target):
        url = 'https://msdl.microsoft.com/download/symbols/%s/%s/%s' % (name, key, name)
        try:
            request = urllib.request.Request(url, headers={'User-Agent': 'Microsoft-Symbol-Server/10.0.0.0'})
            with urllib.request.urlopen(request, timeout=60) as r:
                data = r.read()
            os.makedirs(os.path.dirname(target), exist_ok=True)
            with open(target, 'wb') as f:
                f.write(data)
            state = 'fetched %d bytes' % len(data)
        except urllib.error.HTTPError as e:
            state = 'HTTP %d' % e.code
        except OSError as e:
            state = 'error %s' % e
    print('%-28s %s/%s  %s' % (os.path.basename(path), name, key, state), flush=True)
