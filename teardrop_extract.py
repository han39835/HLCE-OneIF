#!/usr/bin/env python3
"""Extract fill-edge radius per frame for tail layers 25-35 from 144 PPMs."""
import struct, math, os

W, H = 1920, 1080
TILE_W, TILE_H = 320, 180
TAIL_LAYERS = range(25, 36)  # 11 layers
FRAMES = 144

def read_ppm(path):
    with open(path, 'rb') as f:
        assert f.readline().strip() == b'P6'
        dims = f.readline().split()
        w, h = int(dims[0]), int(dims[1])
        assert f.readline() == b'255\n'
        data = f.read()
    return w, h, data

def find_edge_radius(data, w, h, tile_row, tile_col):
    """Find the outermost bright ring radius in a 320x180 tile."""
    x0 = tile_col * TILE_W
    y0 = tile_row * TILE_H
    cx, cy = x0 + TILE_W // 2, y0 + TILE_H // 2
    max_r = 0
    for y in range(y0, min(y0 + TILE_H, h)):
        for x in range(x0, min(x0 + TILE_W, w)):
            idx = (y * w + x) * 3
            r, g, b = data[idx], data[idx+1], data[idx+2]
            brightness = (r + g + b) / 3
            if brightness > 128:  # "bright" pixel
                dist = math.sqrt((x - cx)**2 + (y - cy)**2)
                if dist > max_r:
                    max_r = dist
    return max_r

# Layer L is at tile position: row = L // 6, col = L % 6
results = {L: [] for L in TAIL_LAYERS}

for f in range(FRAMES):
    path = f"funnel/funnel_{f:04d}.ppm"
    if not os.path.exists(path):
        path = f"funnel/funnel_{f:04d}.ppm"
    if not os.path.exists(path):
        continue
    w, h, data = read_ppm(path)
    for L in TAIL_LAYERS:
        row, col = L // 6, L % 6
        r = find_edge_radius(data, w, h, row, col)
        results[L].append(r)

# Plot: r_L vs f, overlaid with teardrop
try:
    import matplotlib.pyplot as plt
    t = [i / FRAMES * 2 * math.pi for i in range(FRAMES)]
    teardrop = [math.sin(ti) * math.sin(ti/2)**2 for ti in t]
    max_r = max(max(v) for v in results.values()) or 1

    plt.figure(figsize=(12, 6))
    plt.plot(t, teardrop, 'k-', linewidth=2, label='sin(t)sin²(t/2)')
    for L in TAIL_LAYERS:
        if results[L]:
            plt.plot(t[:len(results[L])], [r/max_r for r in results[L]],
                    alpha=0.5, label=f'L{L}')
    plt.xlabel('frame (t)')
    plt.ylabel('edge radius (normalized)')
    plt.title('Tail layer edge radii vs analytic teardrop')
    plt.legend(fontsize=7)
    plt.savefig('teardrop_fit.png', dpi=150)
    print("Saved teardrop_fit.png")
except ImportError:
    # No matplotlib — just print the data
    for L in TAIL_LAYERS:
        print(f"L{L}: {results[L][:10]}...")

print("Done. 11 layers × 144 frames extracted.")
