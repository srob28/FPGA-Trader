"""Optional retrieval of original CC BY-NC files, only needed to rebuild market.npz."""
import urllib.request,hashlib,shutil
from pathlib import Path
root=Path(__file__).resolve().parent
(root/'data').mkdir(exist_ok=True)
for line in (root/'SHA256SUMS').read_text().splitlines():
    digest,path=line.split();file=root/path
    kind=file.name.split('-')[0]
    url='https://huggingface.co/datasets/KalshiEye/kalshi-order-book-sample/resolve/main/kalshieye-data/'+kind+'/date=2026-10-25/'+('series=KXBTC15M/' if 'KXBTC15M' in file.name else '')+file.name
    if not file.exists():
        print('Downloading',file.name)
        temp=file.with_suffix('.part')
        with urllib.request.urlopen(url,timeout=180) as r,temp.open('wb') as f:shutil.copyfileobj(r,f)
        with temp.open('rb') as f:assert hashlib.file_digest(f,'sha256').hexdigest()==digest
        temp.rename(file)
    with file.open('rb') as f:assert hashlib.file_digest(f,'sha256').hexdigest()==digest
    print('Verified',file.name)
