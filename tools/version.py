Import("env")
import shutil
import subprocess
from pathlib import Path


def git(*args):
    return subprocess.check_output(['git', *args], text=True).strip()


version = 'ws_esp/' + git('log', '-1', '--format=%cs') + '.' + git('rev-list', '--count', 'HEAD')
folder = Path(env.subst("$BUILD_DIR"))
folder.mkdir(exist_ok=True, parents=True)
header = folder / 'ws_version.h'
data = '#define WS_VERSION "' + version + '"\n'
if not header.exists() or header.read_text() != data:
    header.write_text(data)
env.Append(CPPPATH=[str(folder)])
framework = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
shutil.copy(Path(framework) / "tools/partitions/boot_app0.bin", folder)
