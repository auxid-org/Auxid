#!/usr/bin/python3

import os
import subprocess
from pathlib import Path


def _cmd_chain_argv(command: str) -> list[str]:
  argv: list[str] = []
  segments = command.split(" && ")
  for index, segment in enumerate(segments):
    if index > 0:
      argv.append("&&")
    argv.extend(segment.split())
  return argv


def run_command(command: str, cwd: Path) -> None:
  subprocess.run(["cmd", "/c", *_cmd_chain_argv(command)], cwd=cwd, check=True)


def build_benchmarks(root_dir: Path) -> None:
  for preset in ("x64-windows-clang-bench", "x64-windows-mingw-gcc-bench"):
    run_command(f"cmake --preset {preset} && cmake --build --preset {preset}", root_dir)


def main() -> None:
  benchmark_dir = Path(__file__).resolve().parent
  root_dir = benchmark_dir.parent
  os.chdir(root_dir)
  build_benchmarks(root_dir)


if __name__ == "__main__":
  main()
