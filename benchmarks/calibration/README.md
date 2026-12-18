# Native calibration (M15)

Run from the project root after the Release build and full CTest pass:

```powershell
python .\scripts\calibrate.py --bench .\build-m09\kernivex_bench.exe --output .\benchmarks\calibration\default.json --messages 6000 --seeds 1000
```

32 profiles, 64 successful runs per seed. Calibration seeds 1000–1999 are
reserved; evaluate using different seeds (1–999). The one-seed run is a quick
calibration, not a statistical conclusion. Use several seeds for experiments.
The script writes the native JSONL evidence next to the model. Neither a
fabricated default coefficient file nor native evidence is shipped.

Pass `--calibration .\benchmarks\calibration\default.json` to CAMO explicitly.
Without it, CAMO retains its M14 provisional model for backward compatibility.
Regenerate on a different Windows build, compiler, build type or processor
count. These checks do not uniquely identify a machine; calibrate on the
actual evaluation machine and keep its raw evidence.
