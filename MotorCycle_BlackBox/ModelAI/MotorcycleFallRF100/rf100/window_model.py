"""RF100 inference on one raw MPU6050 window."""
import numpy as np

from .features import preprocess, window_features


class RawImuFallModel:
    sample_count = 2000
    sample_hz = 1000

    def __init__(self, trained_bundle):
        self.forest = trained_bundle["model"]
        self.settings = trained_bundle["settings"]
        self.gyro_bias = trained_bundle["calibration"]["gyro_bias_deg_s"]
        self.threshold = trained_bundle["threshold"]
        self.positive_index = list(self.forest.classes_).index(1)

    def predict(self, samples):
        """Return 1 (fall) or 0 from 2,000 consecutive MPU6050 samples."""
        raw = np.asarray(samples)
        if (raw.shape != (self.sample_count, 6)
                or not np.issubdtype(raw.dtype, np.integer)
                or np.any(raw < -32768) or np.any(raw > 32767)):
            raise ValueError("Expected 2000 x 6 signed 16-bit IMU counts at 1 kHz")
        scale = np.array([9.80665 / 4096] * 3 + [1 / 65.5] * 3)
        seconds = np.arange(self.sample_count) / self.sample_hz
        _, filtered = preprocess(seconds, raw * scale, self.sample_hz, self.settings, self.gyro_bias)
        vector = window_features(filtered[None], self.settings["sampling_hz"])
        probability = self.forest.predict_proba(vector)[0, self.positive_index]
        return int(probability >= self.threshold)
