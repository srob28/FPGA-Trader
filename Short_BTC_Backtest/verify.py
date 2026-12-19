from replay import *
import socket
def blocked(*args):raise AssertionError('Network access attempted')
socket.socket.connect=blocked
b,flow,v,lags,m=load()
assert len(m)==96 and m.ticker.is_unique and m.matched.sum()==m.checked.sum()==432000
assert (m.crossed==0).all() and (m.min_pair_cost>=1).all()
s,d,o,f=run()
assert fees(500,100)==175000
assert f.no_held.between(0,s['cap']).all()
assert (f.quantity<=f.displayed*s['depth']/100+1e-8).all()
assert (f.arrival_ms==f.signal_s*1000+s['lag']).all()
assert (o.filled<=o.requested).all()
for row in d.itertuples():
    z=f[f.ticker==row.ticker]
    changes=np.where(z.action=='BUY NO',z.quantity,-z.quantity)
    np.testing.assert_array_equal(np.cumsum(changes),z.no_held)
    assert sum(changes)==row.held
    charges=np.ceil(.07*z.price*(1-z.price)*z.quantity*100-1e-8)/100
    np.testing.assert_allclose(charges,z.fee)
    assert abs(row.net-(-sum(changes*z.price)-charges.sum()+row.held*(row.result=='no')))<1e-6
assert abs(d.net.sum()-s['net'])<1e-6
cut=400
orig=flow[0,cut+1:].copy();flow[0,cut+1:]=0
try:
    test=run()[2]
    def prefix(frame):return frame[(frame.ticker==m.ticker.iloc[0])&(frame.second<=cut)]
    pd.testing.assert_frame_equal(prefix(o),prefix(test))
finally:flow[0,cut+1:]=orig
print('Verified offline replay, sampled BBO agreement, positions, depth, delays, fees, settlement and trade-flow prefix.')
