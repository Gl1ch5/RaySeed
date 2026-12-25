"""Pack engine/assets/pbr/{fabric,wood,brick,metal,leather}/*.jpg into pbr_pack.bin (APBR v1, 5 layers)."""
import json
import os
import struct
import sys

try:
    import numpy as np
    from PIL import Image
except ImportError as e:
    print(f"[RaySeed PBR] WARNING: Pillow/numpy not installed ({e}); skipping pbr_pack.bin build.")
    sys.exit(0)

DIR = os.path.dirname(os.path.abspath(__file__))
LAYER_ORDER = ["fabric", "wood", "brick", "metal", "leather"]
BASE_SIZE = 512
MIPS = 9  # 512 -> 256 -> ... -> 2


def mip_chain(arr_rgba_u8, mips, is_normal=False):
    out = []
    cur = arr_rgba_u8
    for m in range(mips):
        if m == 0:
            out.append(cur)
        else:
            h, w, _ = cur.shape
            img = Image.fromarray(cur).resize(
                (max(1, w // 2), max(1, h // 2)), Image.Resampling.BOX
            )
            nxt = np.array(img, dtype=np.uint8)
            if is_normal:
                n = nxt[..., :3].astype(np.float32) * (2.0 / 255.0) - 1.0
                ln = np.sqrt(np.maximum(np.sum(n * n, axis=-1, keepdims=True), 1e-6))
                nxt[..., :3] = np.clip((n / ln * 0.5 + 0.5) * 255.0, 0, 255).astype(np.uint8)
                nxt[..., 3] = 255
            out.append(nxt)
            cur = nxt
    return out


def load_resized_rgb(path, size):
    img = Image.open(path).convert("RGB")
    if img.size != (size, size):
        img = img.resize((size, size), Image.Resampling.LANCZOS)
    return np.array(img, dtype=np.uint8)


def load_resized_gray(path, size):
    img = Image.open(path).convert("L")
    if img.size != (size, size):
        img = img.resize((size, size), Image.Resampling.LANCZOS)
    return np.array(img, dtype=np.uint8)


def main():
    manifest_path = os.path.join(DIR, "manifest.json")
    if not os.path.exists(manifest_path):
        print(f"[RaySeed PBR] WARNING: {manifest_path} not found; skipping.")
        return

    with open(manifest_path, "r", encoding="utf-8") as f:
        man = json.load(f)

    albedo_chains = []
    normal_chains = []
    rough_chains = []
    layers_built = 0

    for key in LAYER_ORDER:
        if key not in man:
            continue
        fd = os.path.join(DIR, key)
        alb_p = os.path.join(fd, "albedo.jpg")
        nrm_p = os.path.join(fd, "normal.jpg")
        rgh_p = os.path.join(fd, "rough.jpg")
        if not (os.path.exists(alb_p) and os.path.exists(nrm_p) and os.path.exists(rgh_p)):
            print(f"[RaySeed PBR] WARNING: missing textures in {fd}, skipping layer {key}")
            continue

        alb = load_resized_rgb(alb_p, BASE_SIZE)
        nrm = load_resized_rgb(nrm_p, BASE_SIZE)
        rgh = load_resized_gray(rgh_p, BASE_SIZE)
        ones = np.full((BASE_SIZE, BASE_SIZE, 1), 255, dtype=np.uint8)

        alb_rgba = np.concatenate([alb, ones], axis=-1)
        nrm_rgba = np.concatenate([nrm, ones], axis=-1)
        rgh_rgba = np.stack([rgh, rgh, rgh, np.full((BASE_SIZE, BASE_SIZE), 255, dtype=np.uint8)], axis=-1)

        albedo_chains.append(mip_chain(alb_rgba, MIPS, is_normal=False))
        normal_chains.append(mip_chain(nrm_rgba, MIPS, is_normal=True))
        rough_chains.append(mip_chain(rgh_rgba, MIPS, is_normal=False))
        layers_built += 1

    if layers_built == 0:
        print("[RaySeed PBR] WARNING: no PBR layers found; skipping pbr_pack.bin.")
        return

    out_path = os.path.join(DIR, "pbr_pack.bin")
    with open(out_path, "wb") as f:
        f.write(b"APBR")
        f.write(struct.pack("<IIII", 1, layers_built, BASE_SIZE, MIPS))
        for chains in (albedo_chains, normal_chains, rough_chains):
            for layer_mips in chains:
                for mip in layer_mips:
                    f.write(mip.tobytes())

    sz_mb = os.path.getsize(out_path) / (1024 * 1024)
    print(f"[RaySeed PBR] Built {out_path} ({layers_built} layers, {BASE_SIZE}x{BASE_SIZE}, {MIPS} mips, {sz_mb:.2f} MB)")


if __name__ == "__main__":
    main()
