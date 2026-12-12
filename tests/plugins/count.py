import json, sys
def send(m):
    b = json.dumps(m).encode()
    sys.stdout.buffer.write(b"Content-Length: %d\r\n\r\n" % len(b) + b)
    sys.stdout.buffer.flush()
while True:
    n = 0
    while True:
        l = sys.stdin.buffer.readline()
        if not l: sys.exit(0)
        if l == b"\r\n": break
        n = int(l.split(b":")[1])
    m = json.loads(sys.stdin.buffer.read(n))
    if m["method"] == "count":
        print("counting", file=sys.stderr, flush=True)
        send({"method": "progress", "params": {"done": 50}})
        send({"id": m["id"], "result": {"words": len(m["params"]["text"].split())}})
    elif m["method"] == "oops":
        send({"id": m["id"], "error": {"code": 1, "message": "no such thing"}})
    elif m["method"] == "die":
        sys.exit(3)
