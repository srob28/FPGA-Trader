"""Local two-sided bid chart. Run with --demo for a synthetic, offline preview."""
from collections import deque
import math
import queue
import time
import tkinter as tk

BG, PANEL, GRID = "#0c121d", "#131e2e", "#26354a"
WHITE, DIM, YES, NO, GOLD = "#f3f7ff", "#a1b2cb", "#4ce3bd", "#ff8c76", "#ffd27e"


def dollars(units, signed=False):
    if units is None:
        return "—"
    sign = "-" if units < 0 else "+" if signed and units else ""
    precision = 4 if units % 100 else 2
    return f"{sign}${abs(units)/10000:,.{precision}f}"


def cents(px):
    return f"{px/100:.2f}".rstrip("0").rstrip(".")+"¢" if px else "—"


class Board:
    def __init__(self, root, demo=False):
        self.demo = demo
        root.title("BTC 15m   /   Paper trading" + ("   /   DEMO" if demo else ""))
        root.geometry("1080x664")
        root.minsize(880,560)
        self.canvas = tk.Canvas(root, bg=BG, highlightthickness=0)
        self.canvas.pack(fill="both", expand=True)
        self.canvas.bind("<Configure>", lambda _: self.draw())
        self.points = deque(maxlen=2400)
        self.data = {}
        self.span = 300
        self.canvas.bind("<Button-1>", self.choose_range)

    def choose_range(self, event):
        i = (event.x - (self.canvas.winfo_width()-207)) // 56
        if 186 <= event.y <= 220 and 0 <= i < 3:
            self.span = (60,300,900)[i]
            self.draw()

    def accept(self, item):
        if self.data.get("ticker") != item["ticker"]:
            self.points.clear()
        elif self.data.get("up") and not item["up"] and self.points:
            self.points.append((time.time(),0,0,0))
        point = item["quote"]
        if point and (not self.points or point[0] > self.points[-1][0]):
            self.points.append(point)
        self.data = item

    def draw(self):
        c, d = self.canvas, self.data
        w, h = c.winfo_width(), c.winfo_height()
        if w < 400 or not d:
            return
        c.delete("all")
        def label(x,y,value,color=DIM,size=14,bold=False,anchor="w",mono=False):
            family = "Consolas" if mono else "Segoe UI"
            c.create_text(x,y,text=value,fill=color,anchor=anchor,
                          font=(family,-size,"bold" if bold else "normal"))
        def box(x,y,x1,y1,color=PANEL):
            c.create_rectangle(x,y,x1,y1,fill=color,outline="")
        def pnl_color(n):
            return YES if n and n>0 else NO if n and n<0 else WHITE

        now = time.time()
        q = d["quote"]
        left = max(0, math.ceil(d["expiry"]-now))
        fresh = bool(d["up"] and left and q and 0<=now-q[0]<=3 and q[1] and q[2])
        delayed = fresh and abs(now-q[4])>3
        live = fresh and not delayed
        status = ("DEMO" if self.demo else "DELAY" if delayed else "LIVE" if live
                  else "STALE" if q else "WAITING")
        label(28,32,"BTC  /  15m",WHITE,21,True)
        label(174,33,d["ticker"] or "Awaiting subscription",DIM,15,False,"w",True)
        label(w-284,33,"PAPER",GOLD,13,True)
        label(w-206,33,"●  "+status,YES if live and not self.demo else GOLD,13,True)
        label(w-28,33,f"{left//60:02d}:{left%60:02d}" if d["ticker"] else "--:--",WHITE,21,True,"e",True)
        mark = d["mark"] if live and d["position"] and not d["position"][3] else None
        stats = (("Available cash",d["cash"],WHITE),("Realized P&L",d["realized"],pnl_color(d["realized"])),
                 (f"Open cost  ·  {d['open_count']} held",d["pending"],WHITE),
                 ("Current unrealized P&L",mark,pnl_color(mark)))
        cell = (w-40)/4
        for i,(title,n,color) in enumerate(stats):
            x = 24+i*cell
            box(x,66,x+cell-8,155)
            label(x+16,89,title)
            label(x+16,125,dollars(n,i in (1,3)),color,min(28,int(cell/9)),True,"w",True)

        box(24,171,w-24,h-98)
        label(45,203,"Best bids",WHITE,18,True)
        for i,(name,color) in enumerate((("YES",YES),("NO",NO))):
            x = 177+147*i
            label(x,204,name,color,14,True)
            label(x+45,204,cents(q[i+1] if live else 0),color,20,True,"w",True)
        for i,sec in enumerate((60,300,900)):
            x = w-207+56*i
            if sec == self.span:
                box(x,187,x+52,219,GRID)
            label(x+26,203,str(sec//60)+"m",WHITE if sec==self.span else DIM,14,True,"center")
        x0,x1,y0,y1 = 83,w-54,246,h-142
        for i in range(6):
            y = y0+(y1-y0)*i/5
            c.create_line(x0,y,x1,y,fill=GRID)
            label(x0-12,y,f"{100-i*20}¢",DIM,13,False,"e",True)
            x = x0+(x1-x0)*i/5
            stamp = now-self.span*(5-i)/5
            label(x,y1+22,time.strftime("%H:%M:%S",time.localtime(stamp)),DIM,13,False,"center",True)
        seen = False
        for side,color in ((1,YES),(2,NO)):
            prev = None
            path = []
            def flush():
                if len(path)>2:
                    c.create_line(*path,fill=color,width=2,joinstyle="round")
                elif path:
                    x,y=path
                    c.create_oval(x-2,y-2,x+2,y+2,fill=color,outline="")
                path.clear()
            for p in self.points:
                t,px = p[0],p[side]
                if t < now-self.span or t > now:
                    continue
                if not px or (prev is not None and t-prev>3):
                    flush()
                if not px:
                    continue
                seen = True
                x = x1-(now-t)*(x1-x0)/self.span
                y = y1-px*(y1-y0)/10000
                if path:
                    path.extend((x,path[-1]))
                path.extend((x,y))
                prev = t
            if path and live:
                x,y=path[-2:]
                c.create_oval(x-4,y-4,x+4,y+4,fill=color,outline=PANEL)
            flush()
        if not seen:
            label((x0+x1)/2,(y0+y1)/2,"Waiting for a valid order book",DIM,17,False,"center")
        label(28,h-65,"Strategy",DIM)
        label(110,h-65,d["note"],WHITE,15,True)
        pos = d["position"]
        holding = (f"{pos[4]} {pos[0]} at {cents(pos[1])} each   +   {dollars(pos[2])} fee"
                   if pos else "No entry   ·   Up to 10 contracts")
        label(w-28,h-65,holding,WHITE,15,False,"e")
        label(28,h-30,f"{d['settled']} settled    /    "+(d["result"] or "No new settlements"),DIM,14,False,"w",True)
        label(w-28,h-30,"Synthetic prices" if self.demo else "FPGA  ·  COM3",GOLD if self.demo else DIM,13,True,"e")


def run_chart(events):
    root = tk.Tk()
    board = Board(root)
    def poll():
        for _ in range(64):
            try:
                event = events.get_nowait()
            except queue.Empty:
                break
            if event is None:
                root.destroy()
                return
            board.accept(event)
        board.draw()
        root.after(250,poll)
    root.after(1,poll)
    root.mainloop()


def demo():
    root = tk.Tk()
    board = Board(root,True)
    start = time.time()
    def sample(t):
        yes = 5100+int(1100*math.sin(t/35)+360*math.sin(t/8)+125*math.sin(t*1.7))
        board.accept(dict(ticker="KXBTC15M-DEMO",expiry=start+600,up=True,
                     quote=(start+t,yes,9900-yes,1,start+t),note="Armed",cash=10000000,
                     pending=0,open_count=0,realized=0,settled=0,result="",position=None,mark=None))
    for i in range(-900,0):
        sample(i)
    def tick():
        sample(time.time()-start)
        board.draw()
        root.after(500,tick)
    tick()
    root.mainloop()


if __name__ == "__main__":
    import sys
    if sys.argv[1:] == ["--demo"]:
        demo()
    else:
        print("Start Watch-WS.py for live data or use paper_plot.py --demo.")

