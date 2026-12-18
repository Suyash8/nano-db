import argparse
from nanodb_client import NanoDBClient


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8080)
    args = parser.parse_args()

    with NanoDBClient(host=args.host, port=args.port) as client:
        assert client.insert(2000, 3.14) is True
        assert client.insert(2001, 2.71) is True

        assert client.query(0, 10) == []

        data = client.query(2000, 2005)
        assert len(data) == 2
        assert data[0][0] == 2000 and abs(data[0][1] - 3.14) < 1e-12
        assert data[1][0] == 2001 and abs(data[1][1] - 2.71) < 1e-12

        print(f"Passed ({len(data)} points, {client.stats()})")


if __name__ == "__main__":
    main()
