from replay import *
from matplotlib.figure import Figure
LABELS=['Max NO contracts','Delay (ms)','Rebalance every (s)','Trade window (s)','Pressure threshold','Depth share (%)','Price tolerance (¢)','Close ahead (s)','Interval budget ($)']
def chart(r,index=0):
    s,d,o,f=r
    fig=Figure(figsize=(11,7),layout='constrained')
    axes=fig.subplots(3,1,height_ratios=[2,1,1.3])
    fig.suptitle(f"NO rebalancing    /    {s['cap']:,} cap    /    {s['lag']} ms    /    {s['wins']} wins · {s['losses']} losses",weight='bold',color='#16324b')
    ax=axes[0]
    ax.plot(np.arange(len(d)+1),np.r_[0,d.gross.cumsum()],color='#2676ae',label=f"Gross  {s['gross']:+,.2f}")
    ax.plot(np.arange(len(d)+1),np.r_[0,d.cumulative],color='#b34429',lw=2,label=f"Net  {s['net']:+,.2f}")
    ax.set_ylabel('Cumulative USD');ax.legend(frameon=False)
    ax.set_title(f"Fees USD {s['fees']:,.2f}     •     Drawdown USD {s['drawdown']:,.2f}     •     Partial orders  {s['partial']:,}",fontsize=10)
    axes[1].bar(np.arange(1,len(d)+1),d.net,color=np.where(d.net>=0,'#108579','#b34429'))
    axes[1].set_ylabel('Net USD');axes[1].set_xlabel('Completed markets')
    m=d.iloc[index];orders=o[o.ticker==m.ticker];fills=f[f.ticker==m.ticker]
    ax=axes[2];ax.set_title(f"{m.ticker}    /    {m.result.upper()} settled    /    Net USD {m.net:,.2f}",fontsize=10)
    ax.step([0,*orders.second,900],[0,*orders.target,orders.target.iloc[-1] if len(orders) else 0],where='post',color='#8898ab',ls='--',label='Requested')
    ax.step([0,*(fills.arrival_ms/1000),900],[0,*fills.no_held,m.held],where='post',color='#006960',label='Filled')
    ax.legend(frameon=False,loc='upper right');ax.set_ylabel('NO contracts');ax.set_xlabel('Seconds since open');ax.set_xlim(0,900)
    for a in axes:a.grid(axis='y',alpha=.2);a.spines[['top','right']].set_visible(False)
    return fig
def notebook():
    import ipywidgets as w
    from IPython.display import display,Image
    from io import BytesIO
    def display_run(interval,**args):
        result=run(**args);buf=BytesIO();chart(result,interval-1).savefig(buf,format='png')
        display(Image(data=buf.getvalue()));display(pd.DataFrame([result[0]]))
    fields={k:(w.Dropdown(options=[0,25,100,250,500],value=v,description=l) if k=='lag' else w.IntText(value=v,description=l)) for (k,v),l in zip(DEFAULT.items(),LABELS)}
    for field in fields.values():field.style.description_width='150px'
    display(w.interactive(display_run,interval=w.IntSlider(min=1,max=96,continuous_update=False),**fields))
