"""Compare the native model with Python on raw, quantized IMU windows."""
from pathlib import Path
import argparse
import subprocess
import sys
import tempfile

import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2] / "ModelAI" / "MotorcycleFallRF100"
sys.path.insert(0, str(ROOT))
from rf100.features import preprocess, window_features
from export_model import DEFAULT_FIRMWARE_MODEL_DIR, load_raw_model

BRIDGE = r"""
#include <cstdio>
#include "fall_model.cpp"
int main(int argc, char **argv) {
    if (argc != 2) return 2;
    FILE *input = fopen(argv[1], "rb");
    if (!input) return 3;
    fall_model::Window raw;
    while (fread(raw, sizeof raw, 1, input) == 1) {
        float f[24];
        features(raw, f);
        printf("%d", int(fall_model::predict(raw)));
        for (float value : f) printf(",%.9g", value);
        puts("");
    }
    fclose(input);
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("model", type=Path, help="Path to rf100_raw_imu.joblib")
    parser.add_argument("--firmware-dir", type=Path, default=DEFAULT_FIRMWARE_MODEL_DIR)
    args = parser.parse_args()
    raw_model = load_raw_model(args.model)
    # The checker predicts one window at a time; avoid starting worker threads per window.
    raw_model.forest.n_jobs = 1
    settings, bias = raw_model.settings, raw_model.gyro_bias
    scales = np.array([9.80665/4096]*3 + [1/65.5]*3)
    windows, features, stream_features = [], [], []
    for file in sorted((ROOT / "data/original").glob("*.csv")):
        x = np.loadtxt(file, delimiter="\t", skiprows=1, usecols=range(1, 7), encoding="latin-1")
        raw = np.clip(np.rint(x/scales), -32768, 32767).astype("<i2")
        calibrated = raw * scales
        t = np.arange(len(raw)) / 1000
        _, streamed = preprocess(t, calibrated, 1000, settings, bias)
        for start in range(0, len(raw)-1999, 500):
            stop = start+2000
            _, y = preprocess(t[start:stop], calibrated[start:stop], 1000, settings, bias)
            windows.append(raw[start:stop])
            features.append(window_features(y[None], 100)[0])
            stream_features.append(window_features(streamed[start//10:stop//10][None], 100)[0])
    assert windows, "No IMU windows found"
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        source, exe, samples = tmp/"bridge.cpp", tmp/"bridge.exe", tmp/"samples.bin"
        source.write_text(BRIDGE, encoding="utf-8")
        np.asarray(windows).tofile(samples)
        include_dir = str(args.firmware_dir.resolve())
        if Path(args.cxx).stem.lower() == "cl":
            command = [args.cxx, "/nologo", "/O2", "/I", include_dir, str(source), f"/Fe:{exe}"]
        else:
            command = [args.cxx, "-std=c++11", "-O2", "-I", include_dir, str(source), "-o", str(exe)]
        subprocess.run(command, cwd=tmp, check=True)
        lines = subprocess.run([str(exe), str(samples)], check=True, capture_output=True, text=True).stdout.splitlines()
    native = np.loadtxt(lines, delimiter=",", ndmin=2)
    reference = np.array(features)
    np.testing.assert_allclose(native[:, 1:], reference, rtol=2e-5, atol=5e-6)
    labels = [raw_model.predict(window) for window in windows]
    np.testing.assert_array_equal(native[:, 0], labels)
    historical = (raw_model.forest.predict_proba(np.array(stream_features))[:, raw_model.positive_index]
                  >= raw_model.threshold)
    print(f"{len(labels)} windows: all 24 features and native/Python labels agree")
    print(f"Independent-window versus continuous-filter label changes: {np.count_nonzero(historical != labels)}")


if __name__ == "__main__":
    main()
