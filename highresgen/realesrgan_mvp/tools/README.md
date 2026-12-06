# CPRSMALL mask generation

`generate_cprsmall_masks.py` rebuilds `special-data/cprsmall-mask-atlas.png`
from the X4 `TWCRPORT` frames and the low-resolution `CPRSMALL` guide.

Required Python packages:

```powershell
pip install numpy pillow scipy rembg onnxruntime-directml
```

The script expects the BiRefNet portrait and general ONNX models. The current
atlas was generated with:

- `onnx-community/BiRefNet-portrait-ONNX`: `onnx/model_fp16.onnx`
- `onnx-community/BiRefNet-ONNX`: `onnx/model_fp16.onnx`

The portrait prediction supplies the clean main subject. The general
prediction restores edge limbs and equipment inside the aligned guide envelope.
The final masks are stored as 16 columns of 232x256 tiles.

Example:

```powershell
python generate_cprsmall_masks.py `
  --source-dir path/to/SPRITES4X/TWCRPORT `
  --guide-dir path/to/SPRITES2X/CPRSMALL `
  --portrait-model path/to/birefnet-portrait-fp16.onnx `
  --secondary-model path/to/birefnet-general-fp16.onnx `
  --work-dir path/to/work `
  --atlas special-data/cprsmall-mask-atlas.png
```

Add `--resume` to keep completed predictions, or
`--resume --reuse-predictions` to rebuild the final masks and atlas from saved
predictions without running the models again.
