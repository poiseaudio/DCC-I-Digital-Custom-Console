import pathlib
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

worker, fixture, dcci = map(pathlib.Path, sys.argv[1:])
with tempfile.TemporaryDirectory(prefix='dcc-i-scan-203-') as folder:
    result = pathlib.Path(folder) / 'scan result.xml'
    subprocess.run([str(worker), '--self-test'], check=True, timeout=10)
    subprocess.run([str(worker), '--message-loop-test', str(result)], check=True, timeout=15)
    root = ET.parse(result).getroot()
    assert root.get('mainThread') == '1' and root.get('application') == '1'
    assert root.get('initialising') == '0', root.attrib
    subprocess.run([str(worker), '--scan', 'VST3', str(fixture), str(result)], check=True, timeout=30)
    names = [node.get('name') for node in ET.parse(result).getroot()]
    assert names == ['Context Shell One', 'Context Shell Two'], names
    subprocess.run([str(worker), '--scan', 'VST3', str(dcci.parents[2]), str(result)], check=True, timeout=30)
    names = [node.get('name') for node in ET.parse(result).getroot()]
    assert 'DCC-I' in names, names
print('Native scanner application context, two-class factory enumeration and DCC-I self-discovery passed')
