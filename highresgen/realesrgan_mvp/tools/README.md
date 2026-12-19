# CPRSMALL 遮罩生成工具

`generate_cprsmall_masks.py` 用于基于 X4 `TWCRPORT` 帧和低分辨率 `CPRSMALL` 引导图重新构建 `special-data/cprsmall-mask-atlas.png`。

所需 Python 依赖包：

```powershell
pip install numpy pillow scipy rembg onnxruntime-directml
```

脚本依赖 BiRefNet 人像（portrait）和通用（general）两个 ONNX 模型。当前图集使用以下模型生成：

- `onnx-community/BiRefNet-portrait-ONNX`：`onnx/model_fp16.onnx`
- `onnx-community/BiRefNet-ONNX`：`onnx/model_fp16.onnx`

人像模型预测提供干净的主体轮廓，通用模型预测用于在对齐后的引导包络内补全边缘肢体与装备细节。最终遮罩以每行 16 列、每格 232x256 的图集格式存储。

运行示例：

```powershell
python generate_cprsmall_masks.py `
  --source-dir path/to/SPRITES4X/TWCRPORT `
  --guide-dir path/to/SPRITES2X/CPRSMALL `
  --portrait-model path/to/birefnet-portrait-fp16.onnx `
  --secondary-model path/to/birefnet-general-fp16.onnx `
  --work-dir path/to/work `
  --atlas special-data/cprsmall-mask-atlas.png
```

添加 `--resume` 可保留已完成的预测结果；添加 `--resume --reuse-predictions` 可直接复用已保存的预测重建最终遮罩和图集，无需重新运行模型推理。
