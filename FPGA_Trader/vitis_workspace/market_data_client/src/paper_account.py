"""One local, simulated cash account. All monetary amounts are integer $0.0001."""
from concurrent.futures import ThreadPoolExecutor
import json
import multiprocessing as mp
from pathlib import Path
import queue
import re
import sqlite3
import time
import urllib.request

START = 10_000_000
ORDER_CAP = 100_000
MAX_QTY = 10
DB = Path(__file__).resolve().parents[4] / "paper_data" / "paper.sqlite3"
TICKER = r"KXBTC15M-[A-Z0-9-]{1,54}"
PLOT = re.compile(rf"PLOT ({TICKER}) (\d{{1,8}}) (\d{{1,5}}) (\d{{1,5}}) (\d{{1,2}})")
FILL = re.compile(rf"PAPER FILL ({TICKER}) (YES|NO) qty=(\d{{1,5}}) px=(\d{{1,4}}) fee_est=(\d{{1,5}}) cost=(\d{{1,6}})")
MARK = re.compile(rf"PAPER MARK ({TICKER}) (YES|NO) qty=(\d{{1,5}}) entry_cost=(\d{{1,6}}) unrealized=(NA|-?\d{{1,9}}) px=(\d{{1,4}}) fee_est=(\d{{1,5}})")


def money(units):
    sign = "-" if units < 0 else ""
    whole, fraction = divmod(abs(units), 10000)
    return f"{sign}${whole:,}.{fraction:04d}"


def fee_for(px, qty=MAX_QTY):
    """Standard taker estimate for one whole-contract fill, direct member precision."""
    return (7 * qty * px * (10000 - px) + 999_999) // 1_000_000


class Ledger:
    def __init__(self, path=DB):
        path = Path(path)
        path.parent.mkdir(parents=True, exist_ok=True)
        self.db = sqlite3.connect(path, timeout=1)
        self.db.execute("PRAGMA synchronous=FULL")
        with self.db:
            self.db.execute("BEGIN IMMEDIATE")
            self.db.execute("CREATE TABLE IF NOT EXISTS account(id INTEGER PRIMARY KEY CHECK(id=1), initial INTEGER NOT NULL CHECK(initial>=0))")
            self.db.execute("INSERT OR IGNORE INTO account VALUES (1,?)", (START,))
            columns = {row[1] for row in self.db.execute("PRAGMA table_info(fills)")}
            migrate = columns and "qty" not in columns
            if migrate:
                self.db.execute("ALTER TABLE fills RENAME TO single_fills")
            self.db.execute("""CREATE TABLE IF NOT EXISTS fills(
                ticker TEXT PRIMARY KEY, expiry INTEGER NOT NULL,
                side TEXT NOT NULL CHECK(side IN ('YES','NO')),
                px INTEGER NOT NULL CHECK(px BETWEEN 1 AND 9999),
                qty INTEGER NOT NULL CHECK(qty BETWEEN 1 AND 99999),
                fee INTEGER NOT NULL CHECK(fee BETWEEN 1 AND 99999),
                filled_at INTEGER NOT NULL,
                outcome TEXT CHECK(outcome IN ('YES','NO')), settled_at INTEGER)""")
            if migrate:
                self.db.execute("""INSERT INTO fills(ticker,expiry,side,px,qty,fee,filled_at,outcome,settled_at)
                    SELECT ticker,expiry,side,px,1,fee,filled_at,outcome,settled_at FROM single_fills""")
                self.db.execute("DROP TABLE single_fills")

    def totals(self):
        initial, = self.db.execute("SELECT initial FROM account WHERE id=1").fetchone()
        realized, pending, qty, settled = self.db.execute("""SELECT
            coalesce(sum(CASE WHEN outcome IS NOT NULL THEN
              (CASE WHEN side=outcome THEN 10000 ELSE 0 END)*qty-px*qty-fee END),0),
            coalesce(sum(CASE WHEN outcome IS NULL THEN px*qty+fee END),0),
            coalesce(sum(CASE WHEN outcome IS NULL THEN qty END),0),count(outcome) FROM fills""").fetchone()
        return dict(cash=initial+realized-pending, realized=realized, pending=pending,
                    open_count=qty, settled=settled)

    def position(self, ticker):
        return self.db.execute("SELECT side,px,fee,outcome,qty FROM fills WHERE ticker=?", (ticker,)).fetchone()

    def budget(self, ticker):
        if self.position(ticker):
            return 0
        return min(ORDER_CAP, max(0, self.totals()["cash"]))

    def fill(self, ticker, expiry, side, px, fee, cost, qty=MAX_QTY):
        if (not re.fullmatch(TICKER,ticker) or side not in ("YES","NO") or
                type(qty) is not int or not 1 <= qty <= MAX_QTY or not 0 < px <= 9600 or
                fee != fee_for(px,qty) or px*qty+fee != cost):
            raise ValueError("invalid simulated execution")
        with self.db:
            self.db.execute("BEGIN IMMEDIATE")
            existing = self.position(ticker)
            if existing:
                if existing[:3] != (side,px,fee) or existing[4] != qty:
                    raise ValueError("conflicting repeat fill")
                return False
            if cost > self.budget(ticker):
                raise ValueError("insufficient simulated cash")
            self.db.execute("INSERT INTO fills(ticker,expiry,side,px,qty,fee,filled_at) VALUES(?,?,?,?,?,?,?)",
                            (ticker,expiry,side,px,qty,fee,int(time.time())))
        return True

    def due(self, now):
        return [row[0] for row in self.db.execute(
            "SELECT ticker FROM fills WHERE outcome IS NULL AND expiry<=? ORDER BY expiry", (now,))]

    def settle(self, ticker, market):
        if (not isinstance(market,dict) or market.get("ticker") != ticker or
                market.get("status") != "finalized" or market.get("result") not in ("yes","no")):
            return False
        result = market["result"].upper()
        value = market.get("settlement_value_dollars")
        if value is not None and not re.fullmatch(("1" if result=="YES" else "0")+r"(?:\.0+)?", str(value)):
            return False
        with self.db:
            now = int(time.time())
            cur = self.db.execute("""UPDATE fills SET outcome=?,settled_at=?
                WHERE ticker=? AND outcome IS NULL AND expiry<=?""", (result,now,ticker,now))
            return cur.rowcount == 1


def result_lookup(ticker):
    if not re.fullmatch(TICKER,ticker):
        raise ValueError("unexpected ticker")
    url = "https://external-api.kalshi.com/trade-api/v2/markets/" + ticker
    with urllib.request.urlopen(url,timeout=5) as response:
        return json.load(response)["market"]


class PaperDesk:
    def __init__(self, path=DB, chart=True):
        self.ledger = Ledger(path)
        self.pool = ThreadPoolExecutor(max_workers=1)
        self.request = None
        self.next_check = 0
        self.rotation = 0
        self.ticker = ""
        self.expiry = self.limit = 0
        self.up = False
        self.mark = None
        self.latest = None
        self.failure = False
        self.events = None
        self.window = None
        self.chart = chart
        self.summary = self.ledger.totals()
        self.note = "Waiting for board"
        self.last_result = ""

    def __enter__(self):
        if self.chart:
            try:
                from paper_plot import run_chart
                context = mp.get_context("spawn")
                self.events = context.Queue(maxsize=64)
                self.window = context.Process(target=run_chart,args=(self.events,),daemon=True)
                self.window.start()
                self.events.cancel_join_thread()
            except Exception as exc:
                print("Chart unavailable",type(exc).__name__)
                self.window = self.events = None
        self.report()
        return self

    def __exit__(self,*_):
        self.pool.shutdown(wait=False,cancel_futures=True)
        self.ledger.db.close()
        if self.events is not None:
            try:
                self.events.put_nowait(None)
            except queue.Full:
                pass
            self.window.join(timeout=.4)
            self.events.close()

    def report(self):
        self.summary = self.ledger.totals()
        print("PAPER ACCOUNT cash",money(self.summary["cash"]),
              "realized",money(self.summary["realized"]),
              "open",self.summary["open_count"],flush=True)
        self.publish()

    def publish(self):
        if self.events is None or not self.window.is_alive():
            return
        item = dict(self.summary, ticker=self.ticker, expiry=self.expiry, note=self.note,
                    mark=self.mark, quote=self.latest, position=self.ledger.position(self.ticker),
                    result=self.last_result, up=self.up)
        try:
            self.events.put_nowait(item)
        except queue.Full:
            pass

    def arm(self, market):
        expiry,ticker = market
        if not re.fullmatch(TICKER,ticker):
            raise ValueError("unexpected market")
        self.expiry,self.ticker = expiry,ticker
        self.limit = 0 if self.failure else self.ledger.budget(ticker)
        self.latest = self.mark = None
        self.up = False
        self.note = "Connecting" if self.limit else "Entry blocked"
        self.publish()
        return f"PAPER2|{ticker}|{self.limit:06d}|{ORDER_CAP-self.limit:06d}\n".encode("ascii")

    def poll(self):
        if self.request is not None:
            if not self.request.done():
                return
            request,self.request = self.request,None
            try:
                result = request.result()
            except Exception as exc:
                print("PAPER settlement pending",self.checking,type(exc).__name__,flush=True)
            else:
                if self.ledger.settle(self.checking,result):
                    held = self.ledger.position(self.checking)
                    payout = 10000*held[4] if held[0]==held[3] else 0
                    self.last_result = f"{self.checking}   {held[3]}   {money(payout-held[1]*held[4]-held[2])}"
                    print("PAPER SETTLED",self.last_result,"payout",money(payout),flush=True)
                    self.report()
        if time.monotonic() < self.next_check:
            return
        due = self.ledger.due(int(time.time()))
        self.next_check = time.monotonic() + (20 if due else 5)
        if due:
            self.checking = due[self.rotation % len(due)]
            self.rotation += 1
            self.request = self.pool.submit(result_lookup,self.checking)

    def receive(self, line):
        if line.startswith(("WS rollover","Reconnect in","HTTPS retry","RTL DIAG","WS STOPPED")):
            self.up = False
            self.latest = self.mark = None
            self.note = "Waiting for next book"
        elif line.startswith("WS 101 verified: "+self.ticker+" "):
            self.up = True
            self.note = "Waiting for snapshot"
        elif not self.up:
            return
        elif match := PLOT.fullmatch(line):
            ticker,left,yes,no,state = match.groups()
            if ticker != self.ticker:
                return
            left,yes,no,state = map(int,(left,yes,no,state))
            if not (0<=left<=900000 and 0<=state<=11 and
                    ((yes==no==0) or (yes>0 and no>0 and yes+no<10000))):
                return
            self.latest = (time.time(),yes,no,state,self.expiry-left/1000)
            if not yes:
                self.mark = None
            self.note = ("Waiting","Armed","Late start","Book filter","Flow filter",
                         "Pending YES","Pending NO","Filled YES","Filled NO","Missed",
                         "Price filter","Cash or repeat entry blocked")[state]
            if state==11 and self.ledger.position(ticker):
                self.note="Already traded this market"
        elif (fill := FILL.fullmatch(line)) or (mark := MARK.fullmatch(line)):
            if fill:
                ticker,side,qty,px,fee,cost=fill.groups()
                new_mark=None
            else:
                ticker,side,qty,cost,pnl,px,fee=mark.groups()
                new_mark=None if pnl=="NA" else int(pnl)
            if ticker!=self.ticker:
                return
            try:
                if not self.ledger.position(ticker) and int(cost)>self.limit:
                    raise ValueError("fill exceeds the authorized paper limit")
                recorded=self.ledger.fill(ticker,self.expiry,side,int(px),int(fee),int(cost),int(qty))
            except ValueError as exc:
                self.failure=True
                self.note="Account check required"
                print("PAPER ACCOUNT BLOCKED",exc,flush=True)
            else:
                self.mark=new_mark
                if recorded:
                    self.note="Filled "+side
                    self.report()
        else:
            return
        if self.failure:
            self.note="Account check required"
        self.publish()
