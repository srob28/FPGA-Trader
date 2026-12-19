"""Build compact, causal depth and trade-flow snapshots from the five original Parquets."""
from pathlib import Path
import numpy as np,pandas as pd,pyarrow.parquet as pq,hashlib
ROOT=Path(__file__).resolve().parent
LAGS=[0,25,100,250,500]
def groups(name,cols):
    last=None;pieces=[]
    for batch in pq.ParquetFile(next((ROOT/'data').glob(name+'-*.parquet'))).iter_batches(250000,columns=['ticker','ts_recv']+cols):
        d=batch.to_pandas()
        for key,g in d.groupby('ticker',sort=False):
            if last!=key and pieces:
                yield last,pd.concat(pieces,ignore_index=True)
                pieces=[]
            pieces.append(g);last=key
    if pieces:yield last,pd.concat(pieces,ignore_index=True)
def level_book(d,grid):
    # Each snapshot replaces both sides. Add signed changes in integer hundredths.
    ts=d.ts_recv.array.asi8
    sn=d.is_snapshot.to_numpy()
    starts=np.flatnonzero(sn & np.r_[True,(~sn[:-1])|(ts[1:]!=ts[:-1])])
    if not len(starts) or starts[0]!=0:raise ValueError('Missing opening snapshot')
    out=np.zeros((len(grid),2,5,2),dtype='int32')
    for a,z in zip(starts,np.r_[starts[1:],len(d)]):
        lo=grid.searchsorted(ts[a]);hi=grid.searchsorted(ts[z]) if z<len(d) else len(grid)
        if hi<=lo:continue
        chunk=d.iloc[a:z]
        for sideidx,side in enumerate(['yes','no']):
            c=chunk[chunk.side==side]
            prices,idx=np.unique(np.rint(c.price.to_numpy()*1000).astype(int),return_inverse=True)
            if len(prices)==0:continue
            idx=idx.ravel()
            levels=np.zeros((hi-lo+1,len(prices)),dtype=np.int64)
            slots=grid[lo:hi].searchsorted(c.ts_recv.array.asi8)
            np.add.at(levels,(slots,idx),np.rint(c['size'].to_numpy()*100).astype('int64'))
            levels=levels[:-1].cumsum(axis=0)
            available=levels[:,::-1]>0
            for k in range(5):
                j=len(prices)-1-available.argmax(axis=1)
                rows=np.arange(len(j));valid=available[rows,len(prices)-1-j]
                out[lo:hi,sideidx,k,0]=np.where(valid,prices[j],0)
                out[lo:hi,sideidx,k,1]=np.where(valid,levels[rows,j],0)
                available[rows,len(prices)-1-j]=False
    return out
def build():
    for line in (ROOT/'SHA256SUMS').read_text().splitlines():
        digest,name=line.split()
        with (ROOT/name).open('rb') as f:
            if hashlib.file_digest(f,'sha256').hexdigest()!=digest:raise ValueError(name)
    def metadata(label):
        return pd.read_parquet(next((ROOT/'data').glob(label+'-*.parquet')),filters=[('series','=','KXBTC15M')]).set_index('ticker')
    m=metadata('markets');s=metadata('settlements')
    keys=m[(m.open_ts>=pd.Timestamp('2026-10-25',tz='UTC'))&(m.close_ts<=pd.Timestamp('2026-10-26',tz='UTC'))].sort_values('open_ts').index
    def active(n,cols):return ((t,g) for t,g in groups(n,cols) if t in keys)
    streams=[active('book_l2',['is_snapshot','side','price','size']),active('bbo',['yes_bid','yes_ask','yes_bid_size','yes_ask_size']),active('trades',['size','taker_side'])]
    books=[];flows=[];audit=[];fresh=[]
    for key,(t,d),(u,b),(v,tr) in zip(keys,*streams,strict=True):
        assert key==t==u==v
        mm=m.loc[key];start=mm.open_ts.value;end=mm.close_ts.value
        assert end-start==900*10**9 and mm.result in ['yes','no'] and mm.fee_multiplier==1
        if key in s.index:assert s.loc[key].result==mm.result
        grid=(start+np.arange(900)[:,None]*10**9+np.array(LAGS)*10**6).ravel()
        assert d.ts_recv.is_monotonic_increasing
        depth=level_book(d,grid)
        b=b.sort_values('ts_recv',kind='stable')
        ts=b.ts_recv.array.asi8
        ix=ts.searchsorted(grid,'right')-1
        expected=np.rint(np.stack([b.yes_bid*1000,b.yes_bid_size*100,(1-b.yes_ask)*1000,b.yes_ask_size*100],axis=1))
        expected=np.nan_to_num(expected[ix]);expected[ix<0]=0
        ok=(expected==depth[:,:,0,:].reshape(-1,4)).all(axis=1)
        valid=ok&(ix>=0)&(grid-ts[ix]<=2*10**9)&(depth[:,:,0,0]>0).all(axis=1)&(depth[:,:,0,0].sum(axis=1)<1000)
        fresh.append(valid.reshape(900,-1))
        books.append(depth.reshape(900,len(LAGS),2,5,2))
        tr=tr.sort_values('ts_recv',kind='stable')
        indices=tr.ts_recv.array.asi8.searchsorted(grid[::len(LAGS)],'right')
        flows.append(np.stack([np.r_[0.,np.cumsum(tr['size'].where(tr.taker_side==side,0).to_numpy())][indices] for side in ['yes','no']],axis=1))
        bb=b[(ts>=start)&(ts<end)&(b.yes_bid_size>0)&(b.yes_ask_size>0)]
        spread=np.rint(1000*(bb.yes_ask-bb.yes_bid))
        audit.append(dict(ticker=key,open_utc=mm.open_ts.isoformat(),result=mm.result,source='settlements' if key in s.index else 'markets',l2=len(d),trades=len(tr),bbo=len(b),checked=len(grid),matched=ok.sum(),usable=valid.sum(),crossed=(spread<0).sum(),min_pair_cost=1+spread.min()/1000))
        print(key,ok.sum(),valid.sum(),flush=True)
    pd.DataFrame(audit).to_csv(ROOT/'coverage.csv',index=False)
    np.savez_compressed(ROOT/'market.npz',book=np.array(books),flow=np.array(flows),valid=np.array(fresh),lags=LAGS)
if __name__=='__main__':build()
