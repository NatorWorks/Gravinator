# Converts Depth Anything V2 Small (ONNX, Apache-2.0) into the compact file used by src/depth.cpp
# usage: convert.py depth_anything_v2_vits.onnx depth.bin   (needs numpy and onnx)
import struct, sys
import numpy as np, onnx
from onnx import numpy_helper
ts = [(i.name, numpy_helper.to_array(i).astype(np.float32)) for i in onnx.load(sys.argv[1]).graph.initializer]
ts = [t for t in ts if t[0].startswith(('pretrained.', 'depth_head.'))]
with open(sys.argv[2], 'wb') as f:
    f.write(b'GVDEPTH1' + struct.pack('<I', len(ts)))
    for n, a in ts:
        q = a.ndim >= 2 and a.size > 4000 and 'embed' not in n  # large weights: 8 bit with one scale per output channel
        f.write(struct.pack('<HBB', len(n), int(q), a.ndim) + n.encode() + struct.pack(f'<{a.ndim}I', *a.shape))
        if q:
            r = a.reshape(a.shape[0], -1); s = np.maximum(np.abs(r).max(1), 1e-12) / 127
            f.write(s.astype('<f4').tobytes() + np.rint(r / s[:, None]).astype(np.int8).tobytes())
        else:
            f.write(a.astype('<f4').tobytes())
