"""Windows helper: identify current contract and sign ONLY the WebSocket GET."""
import base64, hashlib, json, os, re, struct, time, urllib.request, getpass
from pathlib import Path
from datetime import datetime
from cryptography.hazmat.primitives import serialization, hashes
from cryptography.hazmat.primitives.asymmetric import rsa, padding, ed25519

URL = "https://external-api.kalshi.com/trade-api/v2/markets?series_ticker=KXBTC15M&status=open&limit=20"

def discover():
    with urllib.request.urlopen(URL, timeout=5) as response:
        markets = json.load(response)["markets"]
    now = time.time()
    candidates = []
    for m in markets:
        t = m["ticker"]
        if not re.fullmatch(r"KXBTC15M-[A-Z0-9-]{1,54}", t):
            continue
        start, end = [datetime.fromisoformat(m[k].replace("Z","+00:00")).timestamp()
                      for k in ("open_time","close_time")]
        if start <= now < end-4:
            candidates.append((int(end), t))
    return min(candidates) if candidates else None

def seed():
    body = os.urandom(48)+struct.pack("<I",int(time.time()))
    return b"SD02"+body+hashlib.sha256(body).digest()

def auth(key, kid, market):
    expiry, ticker = market
    nonce = base64.b64encode(os.urandom(16))
    accept = base64.b64encode(hashlib.sha1(nonce+b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11").digest())
    ts = str(time.time_ns()//1000000).encode()
    msg = ts+b"GET/trade-api/ws/v2"
    if isinstance(key, ed25519.Ed25519PrivateKey):
        sig = key.sign(msg)
    elif isinstance(key, rsa.RSAPrivateKey):
        sig = key.sign(msg,padding.PSS(mgf=padding.MGF1(hashes.SHA256()),salt_length=32),hashes.SHA256())
    else:
        raise ValueError("Use a Kalshi RSA or Ed25519 PEM key.")
    return b"|".join([b"WS1",ticker.encode(),str(expiry).encode(),kid.encode(),ts,
                     base64.b64encode(sig),nonce,accept])+b"\n"

def send(port, packet):
    for start in range(0,len(packet),8):
        port.write(packet[start:start+8])
        time.sleep(.012)

def main():
    import msvcrt, serial
    from paper_account import PaperDesk
    kid = input("Production Kalshi API key ID: ").strip()
    if not re.fullmatch(r"[A-Za-z0-9_-]{1,100}",kid):
        raise ValueError("Enter the key ID, not the private key.")
    path = Path(input("Path to your local PEM key file: ").strip().strip('"').strip("'")).expanduser()
    pem = path.read_bytes()
    password = getpass.getpass("PEM passphrase: ").encode() if b"ENCRYPTED" in pem else None
    key = serialization.load_pem_private_key(pem,password=password)
    del pem,password
    if not isinstance(key,(rsa.RSAPrivateKey,ed25519.Ed25519PrivateKey)):
        raise ValueError("Unsupported key type")
    with serial.Serial("COM3",115200,timeout=.15,write_timeout=3) as port, PaperDesk() as desk:
        print("Listening on COM3. Run market_data_client in Vitis now. Q stops the stream.")
        buf = bytearray()
        market = None
        while True:
            desk.poll()
            if msvcrt.kbhit() and msvcrt.getwch().lower()=="q":
                port.write(b"\x03")
                print("Stop sent.")
                return
            buf.extend(port.read(max(1,port.in_waiting)))
            while b"\n" in buf:
                row,_,buf = buf.partition(b"\n")
                line = row.decode("ascii","replace").strip()
                if not line: continue
                if line.startswith(("PLOT ","PAPER ","WS 101 verified: ","WS rollover","Reconnect in","HTTPS retry","RTL DIAG","WS STOPPED")):
                    desk.receive(line)
                if not line.startswith("PLOT "):
                    print(line,flush=True)
                if line=="SEED READY SD02":
                    send(port,seed())
                elif line=="WS SIGN":
                    if not market or market[0]<=time.time()+4:
                        try:
                            market=discover()
                        except (OSError,ValueError,KeyError) as exc:
                            print("Discovery failed, will retry:",exc)
                            continue
                    if market:
                        print("Subscribing to",market[1])
                        send(port,desk.arm(market))
                        send(port,auth(key,kid,market))
                    else:
                        print("Waiting for next 15-minute contract.")
                elif line.startswith(("CHECK FAIL","RNG FAIL","WS STOPPED","WS AUTH FAILED")):
                    return
if __name__=="__main__":
    main()
