"""Run stationary bench checks."""

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import subprocess
import sys
import tomllib

from experiments.probe_check import run

ROOT = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="experiment", required=True)
    probe = commands.add_parser("probe-check", help="Halt and inspect both RP2040 cores")
    probe.add_argument("--bench", action="store_true", required=True,
                       help="Confirm motor and track are disconnected")
    probe.add_argument("--host", help="Override the configured probe hostname or IPv4")
    args = parser.parse_args()
    start = datetime.now(timezone.utc)
    directory = ROOT / "results" / f"{start:%Y%m%dT%H%M%S.%fZ}-{args.experiment}"
    directory.mkdir(parents=True)
    metadata = dict(experiment=args.experiment, started=start.isoformat(), status="failed")
    try:
        config = tomllib.loads((ROOT / "config/instruments.toml").read_text())["blackmagic"]
        if args.host:
            config["host"] = args.host
        metadata["probe"] = config
        metadata["targets"] = run(config, directory)
        metadata["status"] = "passed"
    except (OSError, ValueError, subprocess.SubprocessError, KeyError) as error:
        metadata["error"] = str(error)
        print(error, file=sys.stderr)
    finally:
        metadata["finished"] = datetime.now(timezone.utc).isoformat()
        (directory / "result.json").write_text(json.dumps(metadata, indent=2) + "\n")
        print(metadata["status"], directory)
    return int(metadata["status"] != "passed")


if __name__ == "__main__":
    sys.exit(main())
