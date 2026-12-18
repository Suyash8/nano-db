import socket


class NanoDBError(RuntimeError):
    pass


class NanoDBClient:
    def __init__(self, host="127.0.0.1", port=8080, timeout=5.0):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.sock.settimeout(timeout)
        self.sock.connect((host, port))
        self._reader = self.sock.makefile("r", encoding="utf-8", newline="\n")

    def _readline(self):
        line = self._reader.readline()
        if not line:
            raise NanoDBError("Connection closed by server")
        return line.rstrip("\r\n")

    def _send(self, cmd):
        self.sock.sendall((cmd + "\n").encode("utf-8"))
        return self._readline()

    def insert(self, ts, val):
        resp = self._send(f"insert {ts} {val!r}")
        if resp == "OK":
            return True
        if resp.startswith("ERR "):
            raise NanoDBError(resp[4:])
        return False

    def query(self, start, end):
        header = self._send(f"query {start} {end}")
        if header.startswith("ERR "):
            raise NanoDBError(header[4:])
        if not header.startswith("RESULT "):
            raise NanoDBError(f"Unexpected response: {header!r}")

        count = int(header.split(" ", 1)[1])
        rows = []
        for _ in range(count):
            ts_str, val_str = self._readline().split(": ", 1)
            rows.append((int(ts_str), float(val_str)))
        return rows

    def save(self, filename):
        resp = self._send(f"save {filename}")
        if resp == "OK":
            return True
        raise NanoDBError(resp)

    def load(self, filename):
        resp = self._send(f"load {filename}")
        if resp == "OK":
            return True
        raise NanoDBError(resp)

    def stats(self):
        return self._send("stats")

    def close(self):
        try:
            self._send("quit")
        except OSError:
            pass
        finally:
            self._reader.close()
            self.sock.close()

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc, tb):
        self.close()
