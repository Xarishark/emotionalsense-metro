"""Allow `python3 -m launcher` invocation."""

from launcher.metro_launcher import main

if __name__ == "__main__":
    raise SystemExit(main())
