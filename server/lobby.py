"""X DiVE Online lobby: the room list the mod loader's Online page shows.

TCP, one JSON object per line. The two channels are always open and pinned on top; rooms that players make close
when their last player leaves. The same protocol is served by a LAN host's loader for LAN / Direct IP rooms.

client -> server
  {"op":"hello","name":"...","ver":"..."}                 -> {"op":"welcome","id":<client id>}
  {"op":"list"}                                           -> {"op":"rooms","rooms":[room...]}
  {"op":"create","name":"...","mods":[{"key","name"}],"max":4}   -> {"op":"joined","room":room}
  {"op":"join","id":"..."}                                -> {"op":"joined","room":room} or {"op":"error","msg":"..."}
  {"op":"leave"}   {"op":"chat","text":"..."}
server -> client (pushed): {"op":"room","room":room} when its players change, {"op":"chat","from":"...","text":"..."}

room = {"id","name","pinned","rule":"none"|"collab"|"custom","mods":[{"key","name"}],"max","host","players":[names]}

co-op rooms (the game's own connection, opened from DiVE > Co-op; it says which channel it plays in):
  {"op":"hello","name":"...","ver":"...","game":true,"channel":"ch1"}
  {"op":"coop_list","stage":<id or 0>}                    -> {"op":"coop_rooms","rooms":[croom...]}   (open rooms of the channel)
  {"op":"coop_create","stage":<id>,"name":"...","public":bool}   -> {"op":"coop_joined","room":croom}
  {"op":"coop_join","id":"..."}                           -> {"op":"coop_joined","room":croom} or {"op":"error","msg":"..."}
  {"op":"coop_leave"}                                     -> {"op":"coop_left"}
  {"op":"coop_info","info":{...}}   the player's card for the room (character, weapons, power): shown to the others
  {"op":"coop_ready","on":bool}     {"op":"coop_stage","stage":<id>}   (host: change the stage)
  {"op":"coop_start"}   host, everyone else ready  -> every member gets {"op":"coop_start","room":croom}
  {"op":"coop_end"}   back in the room after the stage (the room opens again)
  {"op":"relay","d":...}   forwarded to the room's other members as {"op":"relay","from":"...","d":...} (battle data)
server -> client (pushed): {"op":"coop_room","room":croom} when it changes
croom = {"id","name","stage","public","host","max","channel","started","members":[{"name","ready","info"}]}
  rule "none": no mods allowed.  "collab": exactly the three collab restorations (keys MHR, DMC, SFV).
  "custom": the host's mods; a joiner must have every one of them.
Loaders with an empty server box find the lobby with a UDP broadcast "XDIVE_LOBBY?" on the same port; it answers
"XDIVE_LOBBY <port>".
Battle data goes over UDP on the same port (the welcome carries "key" and "udp", this machine's addresses):
  {"t":"hi","id":<client id>,"key":"..."}     every second in a stage: the lobby learns the player's UDP address and
                                               answers {"t":"peers","p":[{"n":name,"a":[ip,port]}...]} (the room's others)
  {"t":"r","id":..,"key":..,"d":{...}}        relayed to the room's others as {"t":"d","f":name,"d":{...}}, for players
                                               who can't reach each other directly (players send straight to each other)
usage: python lobby.py [port]   (default 8790)
"""
import asyncio, itertools, json, secrets, socket, sys, time

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8790
COLLABS = [{"key": "MHR", "name": "Monster Hunter collab"}, {"key": "DMC", "name": "Devil May Cry collab"},
           {"key": "SFV", "name": "Street Fighter collab"}]
rooms = {
    "ch1": {"id": "ch1", "name": "CH 1 - Revival X", "pinned": True, "rule": "none", "mods": [], "max": 200, "host": ""},
    "ch2": {"id": "ch2", "name": "CH 2 - Revival Zero", "pinned": True, "rule": "collab", "mods": COLLABS, "max": 200,
            "host": ""},
}
members = {k: [] for k in rooms}   # room id -> [Client]
coop = {}                          # co-op room id -> croom (members are Clients until sent)
COOP_MAX = 3
ids = itertools.count(1)
clients = {}                       # client id -> Client (for UDP)
bad = {}                           # address -> unreadable packets (logged a few times only)


def my_ips():   # this machine's addresses, for players who reached the lobby through a tunnel (adb reverse: 127.0.0.1)
    out = []
    try:
        u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); u.connect(("8.8.8.8", 53)); out.append(u.getsockname()[0]); u.close()
    except OSError: pass
    try:
        for a in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET):
            if a[4][0] not in out and not a[4][0].startswith("127."): out.append(a[4][0])
    except OSError: pass
    return out


def log(*a): print(time.strftime("%H:%M:%S"), *a, flush=True)


def view(rid):
    r = dict(rooms[rid]); r["players"] = [c.name for c in members[rid]]; return r


class Client:
    def __init__(self, w): self.w, self.name, self.room, self.id = w, "Player", None, next(ids); self.channel, self.coop, self.info, self.ready = "", None, {}, False; self.key, self.ua = secrets.token_hex(8), None; clients[self.id] = self

    def send(self, o):
        try: self.w.write((json.dumps(o, ensure_ascii=False) + "\n").encode())
        except Exception: pass


def push(rid):
    for c in members.get(rid, []): c.send({"op": "room", "room": view(rid)})


def leave(c):
    rid, c.room = c.room, None
    if rid not in members or c not in members[rid]: return
    members[rid].remove(c); log(f"{c.name} left {rooms[rid]['name']}")
    if not members[rid] and not rooms[rid]["pinned"]: del rooms[rid], members[rid]; log(f"room {rid} closed")
    else:
        if rooms[rid]["host"] == c.name and members[rid]: rooms[rid]["host"] = members[rid][0].name
        push(rid)


def enter(c, rid):
    leave(c); members[rid].append(c); c.room = rid; log(f"{c.name} joined {rooms[rid]['name']}")
    c.send({"op": "joined", "room": view(rid)}); push(rid)


def cview(rid):
    r = dict(coop[rid]); r["members"] = [{"name": x.name, "ready": x.ready or x.name == r["host"], "info": x.info} for x in r["members"]]; return r


def cpush(rid):
    v = cview(rid)
    for x in coop[rid]["members"]: x.send({"op": "coop_room", "room": v})


def cleave(c):
    rid, c.coop = c.coop, None; c.ready = False
    if rid not in coop or c not in coop[rid]["members"]: return
    r = coop[rid]; r["members"].remove(c); log(f"{c.name} left co-op room {r['name']}")
    if not r["members"]: del coop[rid]; log(f"co-op room {rid} closed"); return
    if r["host"] == c.name: r["host"] = r["members"][0].name; r["members"][0].ready = False
    r["started"] = False; cpush(rid)


def center(c, rid):
    cleave(c); r = coop[rid]; r["members"].append(c); c.coop = rid; c.ready = False
    log(f"{c.name} joined co-op room {r['name']} (stage {r['stage']})"); c.send({"op": "coop_joined", "room": cview(rid)}); cpush(rid)


def handle_coop(c, m, op):
    if op == "coop_list":
        st = int(m.get("stage") or 0)
        c.send({"op": "coop_rooms", "rooms": [cview(k) for k, r in coop.items() if r["channel"] == c.channel and r["public"] and not r["started"]
                                              and len(r["members"]) < r["max"] and (not st or r["stage"] == st)]})
    elif op == "coop_create":
        rid = f"c{next(ids)}"
        coop[rid] = {"id": rid, "name": (str(m.get("name") or f"{c.name}'s room"))[:40], "stage": int(m.get("stage") or 0),
                     "public": bool(m.get("public", True)), "host": c.name, "max": COOP_MAX, "channel": c.channel, "started": False, "members": []}
        center(c, rid)
    elif op == "coop_join":
        rid = m.get("id"); r = coop.get(rid)
        if not r or r["channel"] != c.channel: c.send({"op": "error", "msg": "ROOM_NOT_EXIST"})
        elif len(r["members"]) >= r["max"]: c.send({"op": "error", "msg": "ROOM_MEMBER_FULL"})
        elif r["started"]: c.send({"op": "error", "msg": "ROOM_CANNOT_JOIN"})
        else: center(c, rid)
    elif op == "coop_leave": cleave(c); c.send({"op": "coop_left"})
    elif c.coop in coop:
        r = coop[c.coop]
        if op == "coop_info": c.info = m.get("info") if isinstance(m.get("info"), dict) else {}; cpush(c.coop)
        elif op == "coop_ready": c.ready = bool(m.get("on")); cpush(c.coop)
        elif op == "coop_stage" and r["host"] == c.name: r["stage"] = int(m.get("stage") or r["stage"]); [setattr(x, "ready", False) for x in r["members"]]; cpush(c.coop)
        elif op == "coop_start":
            if r["host"] != c.name: c.send({"op": "error", "msg": "ROOM_OWNER_ONLY"})
            elif len(r["members"]) < 2: c.send({"op": "error", "msg": "COOP_ROOM_MEMBER_NOT_ENOUGH"})
            elif not all(x.ready or x.name == r["host"] for x in r["members"]): c.send({"op": "error", "msg": "ROOM_MEMBER_READY"})
            else:
                r["started"] = True; v = cview(c.coop); log(f"co-op room {r['name']} starts stage {r['stage']}")
                for x in r["members"]: x.send({"op": "coop_start", "room": v})
        elif op == "coop_end": r["started"] = False; c.ready = False; cpush(c.coop)   # back in the room after the stage
        elif op == "relay":
            for x in r["members"]:
                if x is not c: x.send({"op": "relay", "from": c.name, "d": m.get("d")})


def handle(c, m):
    op = str(m.get("op") or "")
    if op == "hello":
        c.name = (str(m.get("name") or "Player").strip() or "Player")[:24]; c.channel = str(m.get("channel") or "")[:16]; c.send({"op": "welcome", "id": c.id, "key": c.key, "udp": my_ips()})
    elif op.startswith("coop_") or op == "relay": handle_coop(c, m, op)
    elif op == "list":
        order = sorted(rooms, key=lambda k: (not rooms[k]["pinned"], k))
        c.send({"op": "rooms", "rooms": [view(k) for k in order]})
    elif op == "create":
        rid = f"r{next(ids)}"
        mods = [{"key": str(x.get("key", ""))[:120], "name": str(x.get("name", ""))[:80]} for x in m.get("mods", [])][:64]
        rooms[rid] = {"id": rid, "name": (str(m.get("name") or f"{c.name}'s room"))[:40], "pinned": False,
                      "rule": "custom", "mods": mods, "max": max(2, min(4, int(m.get("max", 4)))), "host": c.name}
        members[rid] = []; enter(c, rid)
    elif op == "join":
        rid = m.get("id")
        if rid not in rooms: c.send({"op": "error", "msg": "That room has closed."})
        elif len(members[rid]) >= rooms[rid]["max"]: c.send({"op": "error", "msg": "That room is full."})
        else: enter(c, rid)
    elif op == "leave": leave(c); c.send({"op": "left"})
    elif op == "chat" and c.room:
        for o in members[c.room]: o.send({"op": "chat", "from": c.name, "text": str(m.get("text", ""))[:200]})


async def serve(r, w):
    c = Client(w); log("connect", w.get_extra_info("peername"))
    try:
        while line := await r.readline():
            try: m = json.loads(line)
            except ValueError: continue
            handle(c, m); await w.drain()
    except (ConnectionError, asyncio.IncompleteReadError): pass
    finally: leave(c); cleave(c); clients.pop(c.id, None); w.close(); log("disconnect", c.name)


class Finder(asyncio.DatagramProtocol):   # answers the loaders' "where is the lobby?" broadcast, and carries battle data
    def connection_made(self, t): self.t = t
    def datagram_received(self, data, addr):
        if data.startswith(b"XDIVE_LOBBY?"): self.t.sendto(f"XDIVE_LOBBY {PORT}".encode(), addr); log("found by", addr[0]); return
        if not data.startswith(b"{"): return
        try: m = json.loads(data)
        except ValueError as e:
            bad[addr] = bad.get(addr, 0) + 1
            if bad[addr] <= 3: log(f"unreadable battle data from {addr[0]}:{addr[1]} ({len(data)} bytes): {e}; starts {data[:120]!r}")
            return
        c = clients.get(m.get("id"))
        if not c or m.get("key") != c.key: log(f"battle data with a wrong id/key from {addr[0]}:{addr[1]}"); return
        if c.ua != addr: c.ua = addr; log(f"{c.name} sends battle data from {addr[0]}:{addr[1]}")
        others = [x for x in coop[c.coop]["members"] if x is not c] if c.coop in coop else []
        if m.get("t") == "hi":
            self.t.sendto(json.dumps({"t": "peers", "p": [{"n": x.name, "a": list(x.ua)} for x in others if x.ua]}).encode(), addr)
        elif m.get("t") == "r":
            out = json.dumps({"t": "d", "f": c.name, "d": m.get("d")}).encode()
            for x in others:
                if x.ua: self.t.sendto(out, x.ua)
            c.relayed = getattr(c, "relayed", 0) + 1
            if c.relayed in (1, 10) or c.relayed % 600 == 0: log(f"relayed {c.relayed} packets from {c.name} ({len(data)} bytes) to {[x.name for x in others if x.ua]}")


async def main():
    srv = await asyncio.start_server(serve, "0.0.0.0", PORT); log(f"X DiVE Online lobby on port {PORT}")
    await asyncio.get_running_loop().create_datagram_endpoint(Finder, local_addr=("0.0.0.0", PORT), allow_broadcast=True)
    async with srv: await srv.serve_forever()

if __name__ == "__main__": asyncio.run(main())
