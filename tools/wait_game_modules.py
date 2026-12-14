"""Wait for the restored game's modules using the loader's WOW64-aware snapshot."""
import argparse
import time

from load_source_dll import modules


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pid", type=int, required=True)
    parser.add_argument("--timeout", type=float, default=90)
    args = parser.parse_args()
    required = {"client.dll", "engine.dll", "serverbrowser.dll", "gameoverlayrenderer.dll"}
    deadline = time.monotonic() + args.timeout
    while True:
        try:
            loaded = modules(args.pid)
        except OSError as error:
            print(f"Game module snapshot failed: {error}", flush=True)
            return 1
        missing = required.difference(loaded)
        if not missing:
            print(f"All required game modules loaded in PID {args.pid} ({len(loaded)} modules).", flush=True)
            return 0
        if time.monotonic() >= deadline:
            print("Game modules still missing: " + ", ".join(sorted(missing)), flush=True)
            return 1
        time.sleep(0.5)


if __name__ == "__main__":
    raise SystemExit(main())
