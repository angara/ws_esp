"""Build offline release archives from pinned esptool and PlatformIO outputs."""
import os
import shutil
import subprocess
import tarfile
import zipfile
from pathlib import Path
from assets import assets

targets = {
    'linux-aarch64': ('linux', 'arm64'),
    'linux-amd64': ('linux', 'amd64'),
    'macos-arm64': ('darwin', 'arm64'),
    'windows-amd64': ('windows', 'amd64'),
}


def extract_tool(path, dest, suffix):
    wanted = {'esptool'+suffix, 'LICENSE'}
    if suffix:
        with zipfile.ZipFile(path) as archive:
            for name in archive.namelist():
                if Path(name).name in wanted:
                    (dest / Path(name).name).write_bytes(archive.read(name))
    else:
        with tarfile.open(path) as archive:
            for item in archive:
                if item.isfile() and Path(item.name).name in wanted:
                    (dest / Path(item.name).name).write_bytes(archive.extractfile(item).read())
    (dest / ('esptool'+suffix)).chmod(0o755)
    if not (dest / 'LICENSE').exists():
        raise ValueError('Missing esptool license')


def package(path):
    target = next(t for t in targets if t in path.name)
    system, arch = targets[target]
    suffix = '.exe' if system == 'windows' else ''
    name = os.environ['WS_VERSION'].replace('/', '-') + '-' + system + '-' + arch
    root = Path('build') / name
    if root.exists():
        shutil.rmtree(root)
    (root / 'bin').mkdir(parents=True)
    extract_tool(path, root / 'bin', suffix)
    subprocess.run(['go', 'build', '-trimpath', '-o', root / ('wsesp'+suffix), './cli'],
                   env=dict(os.environ, GOOS=system, GOARCH=arch, CGO_ENABLED='0'), check=True)
    for file in ('README.md', 'env.example'):
        shutil.copy(file, root)
    shutil.copytree('docs', root / 'docs')
    for board in ('esp32', 'esp32c3'):
        folder = root / 'firmware' / board
        folder.mkdir(parents=True)
        for part in ('bootloader', 'partitions', 'firmware', 'boot_app0'):
            shutil.copy(Path('.pio/build') / board / (part+'.bin'), folder)
    print(shutil.make_archive('dist/'+name, 'zip' if suffix else 'gztar', 'build', name))


def clean_output():
    for folder in Path('build').glob('ws_esp-*'):
        if folder.is_dir():
            shutil.rmtree(folder)
        else:
            folder.unlink()
    for pattern in ('ws_esp-*.tar.gz', 'ws_esp-*.zip'):
        for archive in Path('dist').glob(pattern):
            archive.unlink()


if __name__ == '__main__':
    clean_output()
    for asset in assets():
        package(asset)
