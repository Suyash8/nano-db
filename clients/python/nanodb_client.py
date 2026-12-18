import socket


class NanoDBError(RuntimeError):
    """Raised when the NanoDB server returns an ERR response or closes unexpectedly."""


class NanoDBClient:
    def __init__(self, host: str = "127.0.0.1", port: int = 8080, timeout: float = 5.0) -> None:
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.sock.settimeout(timeout)
        self.sock.connect((host, port))
        self._reader = self.sock.makefile("r", encoding="utf-8", newline="\n")

    def _readline(self) -> str:
        line = self._reader.readline()
        if not line:
            raise NanoDBError("Connection closed by server")
        return line.rstrip("\r\n")

    def _send_line(self, cmd_str: str) -> str:
        self.sock.sendall((cmd_str + "\n").encode("utf-8"))
        return self._readline()

    def insert(self, ts: int, val: float) -> bool:
        response = self._send_line(f"insert {ts} {val!r}")
        if response == "OK":
            return True
        if response.startswith("ERR "):
            raise NanoDBError(response[4:])
        return False

    def query(self, start: int, end: int) -> list[tuple[int, float]]:
        header = self._send_line(f"query {start} {end}")
        if header.startswith("ERR "):
            raise NanoDBError(header[4:])
        if not header.startswith("RESULT "):
            raise NanoDBError(f"Unexpected query response header: {header!r}")

        count = int(header.split(" ", 1)[1])
        results: list[tuple[int, float]] = []
        for _ in range(count):
            row = self._readline()
            ts_str, val_str = row.split(": ", 1)
            results.append((int(ts_str), float(val_str)))
        return results

    def save(self, filename: str) -> bool:
        response = self._send_line(f"save {filename}")
        if response == "OK":
            return True
        raise NanoDBError(response)

    def load(self, filename: str) -> bool:
        response = self._send_line(f"load {filename}")
        if response == "OK":
            return True
        raise NanoDBError(response)

    def stats(self) -> str:
        return self._send_line("stats")

    def close(self) -> None:
        try:
            self._send_line("quit")
        except OSError:
            pass
        finally:
            self._reader.close()
            self.sock.close()

    def __enter__(self) -> "NanoDBClient":
        return self

    def __exit__(self, exc_type, exc, tb) -> None:
        self.close()
