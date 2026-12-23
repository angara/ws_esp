from pathlib import Path
import hashlib, subprocess

def assets():
    for line in Path('tools/assets.txt').read_text().splitlines():
        digest, url = line.split()
        path = Path('.tools/assets') / url.split('/')[-1]
        path.parent.mkdir(exist_ok=True, parents=True)
        if not path.exists():
            tmp = path.with_suffix('.part')
            subprocess.run(['curl','-fLsS','--retry','3','-o',tmp,url],check=True)
            tmp.replace(path)
        if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
            raise ValueError(f'Checksum mismatch: {path}')
        yield path

if __name__ == '__main__':
    for path in assets():
        print(path)
