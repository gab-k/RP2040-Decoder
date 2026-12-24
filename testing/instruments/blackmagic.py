"""Batch GDB transport for the ESP32-S2 Black Magic probe."""

import re
import subprocess


def run_gdb(config, commands, directory, name=None, timeout=None):
    host, port = config["host"], config["port"]
    if not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9.-]*", host) or not 1 <= port <= 65535:
        raise ValueError("Invalid probe address")
    script = directory / f"{name or 'session'}.gdb"
    script.write_text(f"""set pagination off
set remotetimeout 10
set architecture arm
target extended-remote {host}:{port}
if $_inferior_thread_count > 0
  detach
end
monitor version
monitor swdp_scan
{commands}
monitor targets
disconnect
""")
    log_path = directory / f"{name or 'gdb'}.log"
    with log_path.open("w") as log:
        process = subprocess.run(
            [config["gdb"], "-nx", "-q", "-batch", "-x", script.name],
            cwd=directory, stdout=log, stderr=subprocess.STDOUT,
            timeout=timeout or config["timeout_s"])
    output = log_path.read_text(errors="replace")
    if process.returncode:
        error = re.search(r"Error in sourced command file:\s*([^\n]+)", output)
        detail = error.group(1) if error else f"GDB exited with status {process.returncode}"
        if "cannot resolve name" in detail:
            detail += " — use --host with the probe's IP address"
        raise OSError(f"{detail} (see {log_path})")
    return output
