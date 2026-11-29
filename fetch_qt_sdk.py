from pathlib import Path
import urllib.request
import xml.etree.ElementTree as ET
import re
import subprocess

root=Path(__file__).resolve().parent
base='https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/'
html=urllib.request.urlopen(base,timeout=30).read().decode()
names=re.findall(r'href="(qt6_[^"/]+)[/]?"',html)
print('Qt repositories:',names[-30:],flush=True)
# Public Qt 6 ABI is backwards compatible; use a stable SDK no newer than OBS.
choices=['qt6_6111','qt6_6110','qt6_6103','qt6_6102','qt6_6100','qt6_683','qt6_680']
for name in choices:
    if name not in names: continue
    try:
        repository=base+name+'/'+name+'_msvc2022_64/'
        tree=ET.fromstring(urllib.request.urlopen(repository+'Updates.xml',timeout=30).read())
    except Exception as error:
        print(name,str(error),flush=True); continue
    for p in tree.findall('PackageUpdate'):
        package=p.findtext('Name','')
        if (package.endswith('.win64_msvc2022_64') or package.endswith('.win64_msvc2019_64')) and '.debug_info.' not in package:
            archives=p.findtext('DownloadableArchives','').split(',')
            archive=next((s.strip() for s in archives if s.strip().startswith('qtbase-')),None)
            if not archive: continue
            version=p.findtext('Version')
            url=repository+package+'/'+version+archive
            out=root/'build-deps'; out.mkdir(exist_ok=True)
            dest=out/'qtbase-sdk.7z'
            print('Downloading:',url,flush=True)
            with urllib.request.urlopen(url,timeout=180) as src, dest.open('wb') as target:
                while chunk:=src.read(1024*1024):target.write(chunk)
            print('Extracting Qt development headers and import libraries',flush=True)
            subprocess.run(['7z','x','-y',str(dest),'-o'+str(out/'qt'),'include\\*','lib\\*.lib'],check=True,stdout=subprocess.DEVNULL)
            (out/'SOURCE.txt').write_text(url,encoding='utf-8')
            print('Ready:',out,flush=True)
            raise SystemExit(0)
raise RuntimeError('No suitable Qt SDK found: '+str(names))
