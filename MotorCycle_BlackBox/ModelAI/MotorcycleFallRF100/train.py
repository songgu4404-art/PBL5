"""Train, evaluate and package RF100 for raw-IMU inference."""
from pathlib import Path
from datetime import datetime
import argparse
import subprocess
import sys


def main():
    root = Path(__file__).resolve().parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--augmentation-dir", type=Path,
                        default=root.parents[1] / "Simulate" / "MotorcycleIMULab",
                        help="MotorcycleIMULab root or AUGMENTED/results/RUN_... (default: this project's simulation)")
    parser.add_argument("--original-run", help="Original result directory if it was moved away from the MATLAB project")
    parser.add_argument("--allow-partial", action="store_true", help="Explicitly allow incomplete augmentation; actual counts remain visible")
    parser.add_argument("--out", type=Path, help="Result directory")
    parser.add_argument("--resume", action="store_true", help="Reuse validated features in --out; unfinished model fitting restarts")
    args = parser.parse_args()
    if args.resume and not args.out: parser.error("--resume requires --out")
    try:
        from rf100.pipeline import run
    except ModuleNotFoundError as error:
        if error.name not in {"joblib", "numpy", "scipy", "pandas", "sklearn", "matplotlib"}:
            raise
        venv = root / ".venv"
        python = venv / ("Scripts/python.exe" if sys.platform == "win32" else "bin/python")
        if python.is_file() and Path(sys.prefix).resolve() != venv.resolve():
            print(f"Using ModelAI Python: {python}", flush=True)
            raise SystemExit(subprocess.call([str(python), "-u", str(__file__), *sys.argv[1:]]))
        parser.exit(1, f"Missing dependency: {error.name}. Set up ModelAI's .venv "
                       "and install requirements.txt as described in README.md.\n")
    output = args.out or root / "results" / datetime.now().strftime("RUN_%Y%m%d_%H%M%S_%f")
    run(root, output, args.augmentation_dir, args.original_run, args.allow_partial, args.resume)


if __name__ == "__main__": main()
