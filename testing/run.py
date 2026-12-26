"""Run stationary bench checks."""

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import subprocess
import sys
import tomllib

from experiments import deploy, probe_check

ROOT = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="experiment", required=True)
    experiments = {
        "probe-check": (probe_check, "targets", "Halt and inspect both RP2040 cores"),
        "deploy": (deploy, "deploy", "Program a decoder build, verify it and reboot"),
    }
    for name, (*_, description) in experiments.items():
        command = commands.add_parser(name, help=description)
        command.add_argument("--bench", action="store_true", required=True,
                             help="Confirm motor and track are disconnected")
        command.add_argument("--host", help="Override the configured probe hostname or IPv4")
    commands.choices["deploy"].add_argument(
        "--board", choices=("Legacy", "USB"), required=True, help="Hardware revision of the connected decoder")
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
        experiment, key, _ = experiments[args.experiment]
        options = dict(board=args.board) if args.experiment == "deploy" else {}
        metadata[key] = experiment.run(config, directory, **options)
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
