Import("env")
from pathlib import Path

model = Path(env.subst("$PROJECT_DIR")) / "model" / "generated"
if not all((model / name).is_file() for name in ("fall_model.cpp", "fall_model.h", "rf100_parameters.h")):
    raise RuntimeError(f"RF100 deployment is missing at {model}. Run firmware/model/tools/export_model.py with the raw IMU joblib first.")
env.Append(CPPPATH=[str(model)])
env.BuildSources(str(Path(env.subst("$BUILD_DIR")) / "fall_model"), str(model), src_filter=["+<fall_model.cpp>"])
