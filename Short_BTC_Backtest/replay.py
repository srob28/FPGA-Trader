"""One strategy: dynamically size a long NO position (short YES exposure)."""
import numpy as np,pandas as pd
from pathlib import Path
from functools import lru_cache
ROOT=Path(__file__).resolve().parent
CAPS=[100,250,500,1000,2500,5000]
DEFAULT=dict(cap=1000,lag=25,step=15,window=30,threshold=20,depth=10,slip=1,flatten=30,budget=1000)
@lru_cache(None)
def load():
    with np.load(ROOT/'market.npz') as f:return f['book'],f['flow'],f['valid'],f['lags'],pd.read_csv(ROOT/'coverage.csv')
def fees(p,q):return ((7*q*p*(1000-p)+999999)//1000000)*1000 # money in 1/100000 USD, cent ceiling
def run(**settings):
    cfg={**DEFAULT,**settings}
    cap,lag,step,window,threshold,depth,slip,flatten,budget=[int(cfg[k]) for k in DEFAULT]
    book,flow,valid,lags,meta=load()
    if not (1<=cap<=100000 and lag in lags and 1<=step<=300 and 1<=window<=300 and 1<=threshold<=99 and 1<=depth<=100 and 0<=slip<=20 and 0<=flatten<=300 and 1<=budget<=1000000):raise ValueError('Check inputs against START_HERE.txt')
    li=list(lags).index(lag)
    games=[];orders=[];fills=[]
    for g,m in enumerate(meta.itertuples()):
        pos=cost=revenue=fee=peak=0;used={};before=len(orders);base=len(fills)
        for t in sorted(set(range(window,900,step))|set(range(900-flatten,900,5))):
            if not valid[g,t,0]:continue
            top=book[g,t,0];spread=1000-int(top[0,0,0])-int(top[1,0,0])
            volume=flow[g,t]-flow[g,t-window]
            sizes=top[:,:3,1].sum(axis=1)
            def skew(x):return (x[1]-x[0])/max(1,x.sum())
            score=100*(skew(volume)+skew(sizes))/2
            target=pos
            if t>=900-flatten or score<=0:target=0
            elif score>=threshold and spread<=20 and volume.sum()>0:
                target=cap if score>=2*threshold else max(1,cap//2)
            elif score<threshold/2:target=min(pos,cap//2)
            if target==pos:continue
            buy=target>pos;side=0 if buy else 1
            limit=int(top[side,0,0])-slip*10
            requested=abs(target-pos);remain=requested;old=pos
            act='BUY NO' if buy else 'SELL NO'
            if valid[g,t,li]:
                for level,(px,sz) in enumerate(book[g,t,li,side]):
                    px=int(px);sz=int(sz)
                    if px<=0 or px<limit or remain==0:break
                    p=1000-px if buy else px
                    # Do not reuse the same price's participation allowance within this interval.
                    key=(side,px)
                    q=min(remain,max(0,sz*depth//10000-used.get(key,0)))
                    if buy:
                        available=budget*100000+revenue-cost-fee
                        q=min(q,max(0,available//(100*p)))
                        while q and 100*p*q+fees(p,q)>available:q-=1
                    if not q:continue
                    used[key]=used.get(key,0)+q
                    charge=fees(p,q);fee+=charge;remain-=q
                    if buy:pos+=q;cost+=100*p*q
                    else:pos-=q;revenue+=100*p*q
                    peak=max(peak,pos)
                    fills.append(dict(ticker=m.ticker,signal_s=t,arrival_ms=t*1000+lag,action=act,level=level+1,price=p/1000,quantity=q,fee=charge/100000,no_held=pos,displayed=sz/100))
            orders.append(dict(ticker=m.ticker,second=t,score=round(score,3),prior=old,target=target,action=act,requested=requested,filled=requested-remain,position=pos,closing=t>=900-flatten))
        payoff=pos if m.result=='no' else 0
        gross=(revenue-cost)/100000+payoff
        games.append(dict(ticker=m.ticker,open_utc=m.open_utc,result=m.result,orders=len(orders)-before,fills=len(fills)-base,peak_no=peak,held=pos,buy_cost=cost/100000,sales=revenue/100000,payout=payoff,gross=round(gross,5),fees=fee/100000,net=round(gross-fee/100000,5)))
    d=pd.DataFrame(games);d['cumulative']=d.net.cumsum().round(5)
    o=pd.DataFrame(orders,columns='ticker second score prior target action requested filled position closing'.split())
    f=pd.DataFrame(fills,columns='ticker signal_s arrival_ms action level price quantity fee no_held displayed'.split())
    n=int((d.peak_no>0).sum())
    stats=dict(**cfg,markets=len(d),active=n,wins=int((d.net>0).sum()),losses=int((d.net<0).sum()),win_pct=round(100*(d.net>0).sum()/n,2) if n else None,
        orders=len(o),partial=int(((o.filled>0)&(o.filled<o.requested)).sum()),missed=int((o.filled==0).sum()),peak=int(d.peak_no.max()),exposed=int((d.held>0).sum()),
        gross=round(d.gross.sum(),4),fees=round(d.fees.sum(),4),net=round(d.net.sum(),4),drawdown=round((d.cumulative.cummax().clip(lower=0)-d.cumulative).max(),4))
    return stats,d,o,f
def save(result,path):
    path.mkdir(exist_ok=True,parents=True)
    for x,name in zip([pd.DataFrame([result[0]]),*result[1:]],['stats','markets','orders','fills']):x.to_csv(path/(name+'.csv'),index=False)
if __name__=='__main__':
    root=ROOT/'baseline';save(run(),root)
    z=pd.DataFrame([run(cap=c,lag=int(l))[0] for c in CAPS for l in load()[3]])
    z.to_csv(root/'sweep.csv',index=False);print(z[z.lag==25].to_string(index=False))
