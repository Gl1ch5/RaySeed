"""
Generate clean, minimalist Unreal Engine 5-style Prototype PBR texture sets for RaySeed.
Design inspired directly by UE5's clean First Person / WorldGrid look:
  - Calm flat matte base surface (zero clutter, zero noisy speckles)
  - Razor-thin 1.0 m metallic grid inlay lines (catch crisp sun specular!)
  - Whisper-subtle 0.5 m secondary hairline
  - Subtle chamfered normal along the 1.0 m line so grazing sun catches a delicate rim
Outputs seamless 1024x1024 (2m x 2m) albedo.png, normal.png, roughness.png, metallic.png.
"""
import json
import os
import numpy as np
from PIL import Image

OUT_DIR = os.path.dirname(os.path.abspath(__file__))
SIZE = 1024  # 2.0m x 2.0m tile

PRESETS = [
    {
        "id": "proto_light",
        "folder": "ue5_light",
        "display": "UE5 Light Grey / Silver Inlay",
        "base": (0.76, 0.76, 0.75),
        "line_major": (0.52, 0.54, 0.57),
        "line_minor": (0.67, 0.67, 0.68),
        "rough_base": 0.78,
    },
    {
        "id": "proto_dark",
        "folder": "ue5_grey",
        "display": "UE5 Mid-Dark Grey / Brushed Silver Inlay",
        "base": (0.34, 0.34, 0.35),
        "line_major": (0.60, 0.62, 0.66),
        "line_minor": (0.40, 0.40, 0.42),
        "rough_base": 0.80,
    },
    {
        "id": "proto_blue",
        "folder": "ue5_blue",
        "display": "UE5 Prototype Blue / Satin Silver Inlay",
        "base": (0.09, 0.42, 0.86),
        "line_major": (0.58, 0.78, 1.00),
        "line_minor": (0.19, 0.50, 0.90),
        "rough_base": 0.74,
    },
    {
        "id": "proto_orange",
        "folder": "ue5_orange",
        "display": "UE5 Prototype Orange / Warm Steel Inlay",
        "base": (0.86, 0.38, 0.12),
        "line_major": (0.96, 0.78, 0.62),
        "line_minor": (0.78, 0.32, 0.10),
        "rough_base": 0.76,
    },
    {
        "id": "proto_green",
        "folder": "ue5_green",
        "display": "UE5 Prototype Green / Satin Titanium Inlay",
        "base": (0.18, 0.62, 0.36),
        "line_major": (0.66, 0.90, 0.74),
        "line_minor": (0.15, 0.54, 0.31),
        "rough_base": 0.76,
    },
    {
        "id": "proto_yellow",
        "folder": "ue5_yellow",
        "display": "UE5 Prototype Yellow / Brushed Gold Inlay",
        "base": (0.90, 0.70, 0.14),
        "line_major": (1.00, 0.90, 0.56),
        "line_minor": (0.78, 0.60, 0.10),
        "rough_base": 0.74,
    },
]


def smoothstep(e0, e1, x):
    t = np.clip((x - e0) / max(e1 - e0, 1e-6), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def tileable_noise(size, freq, seed):
    rng = np.random.default_rng(seed)
    grid = rng.random((freq, freq), dtype=np.float32)
    coords = np.linspace(0, freq, size, endpoint=False, dtype=np.float32)
    x0 = np.floor(coords).astype(np.int32) % freq
    x1 = (x0 + 1) % freq
    fx = coords - np.floor(coords)
    fx = fx * fx * (3.0 - 2.0 * fx)
    gy, gx = np.meshgrid(x0, x0, indexing="ij")
    gy1, gx1 = np.meshgrid(x1, x1, indexing="ij")
    fy, fxm = np.meshgrid(fx, fx, indexing="ij")
    return ((grid[gy, gx] * (1 - fxm) + grid[gy, gx1] * fxm) * (1 - fy)
            + (grid[gy1, gx] * (1 - fxm) + grid[gy1, gx1] * fxm) * fy)


def generate_preset(p, idx):
    folder = os.path.join(OUT_DIR, p["folder"])
    os.makedirs(folder, exist_ok=True)

    t = np.linspace(0.0, 2.0, SIZE, endpoint=False, dtype=np.float32)
    y, x = np.meshgrid(t, t, indexing="ij")
    u = np.mod(x, 1.0)
    v = np.mod(y, 1.0)

    # Very subtle matte surface variation (calm, clean clay/concrete feel)
    micro = tileable_noise(SIZE, 32, 10 + idx * 5) * 0.6 + tileable_noise(SIZE, 128, 20 + idx * 5) * 0.4
    micro_c = micro - 0.5

    # Distance to 1.0m major grid line
    du = np.minimum(u, 1.0 - u)
    dv = np.minimum(v, 1.0 - v)
    d_major = np.minimum(du, dv)
    major = 1.0 - smoothstep(0.0055, 0.0110, d_major)

    # Distance to whisper-subtle 0.5m secondary grid line
    du_h = np.abs(u - 0.5)
    dv_h = np.abs(v - 0.5)
    d_minor = np.minimum(du_h, dv_h)
    minor = (1.0 - smoothstep(0.0028, 0.0062, d_minor)) * (1.0 - major)

    base_col = np.array(p["base"], dtype=np.float32)
    col_maj = np.array(p["line_major"], dtype=np.float32)
    col_min = np.array(p["line_minor"], dtype=np.float32)

    alb = base_col[None, None, :] * (1.0 + micro_c[..., None] * 0.03)
    alb = alb * (1.0 - minor[..., None] * 0.55) + col_min[None, None, :] * (minor[..., None] * 0.55)
    alb = alb * (1.0 - major[..., None] * 0.90) + col_maj[None, None, :] * (major[..., None] * 0.90)

    # Clean matte base vs crisp glossy metallic inlay stripes
    rough = p["rough_base"] + micro_c * 0.05
    rough = rough * (1.0 - minor) + 0.52 * minor
    rough = rough * (1.0 - major) + 0.16 * major
    rough = np.clip(rough, 0.08, 0.95)

    metal = np.clip(np.maximum(major * 0.92, minor * 0.28), 0.0, 1.0)

    # Delicate chamfered seam normal (very subtle bevel around the 1m metallic inlay)
    height = (0.50 + micro_c * 0.015 - major * 0.18 - minor * 0.05).astype(np.float32)
    dx = np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)
    dy = np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)
    strength = 2.6
    nx, ny, nz = -dx * strength, dy * strength, np.ones_like(dx)
    ln = np.sqrt(nx * nx + ny * ny + nz * nz)
    normal = np.stack([nx / ln * 0.5 + 0.5, ny / ln * 0.5 + 0.5, nz / ln * 0.5 + 0.5], axis=-1)

    Image.fromarray(np.clip(alb * 255.0, 0, 255).astype(np.uint8), "RGB").save(os.path.join(folder, "albedo.png"))
    Image.fromarray(np.clip(normal * 255.0, 0, 255).astype(np.uint8), "RGB").save(os.path.join(folder, "normal.png"))
    Image.fromarray(np.clip(rough * 255.0, 0, 255).astype(np.uint8), "L").save(os.path.join(folder, "roughness.png"))
    Image.fromarray(np.clip(metal * 255.0, 0, 255).astype(np.uint8), "L").save(os.path.join(folder, "metallic.png"))
    print(f"  [OK] {p['folder']}")


def main():
    print("Generating clean UE5-style Prototype PBR pack...")
    for i, p in enumerate(PRESETS):
        generate_preset(p, i)
    with open(os.path.join(OUT_DIR, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump({"tile_meters": 2.0, "resolution": SIZE, "presets": PRESETS}, f, indent=2)
    print("Done!")


if __name__ == "__main__":
    main()
