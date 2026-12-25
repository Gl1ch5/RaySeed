"""Pack RaySeed/assets/prototype/*/albedo,normal,roughness,metallic.png into prototype_pack.bin (APBR format)."""
import json
import os
import struct
import numpy as np
from PIL import Image

DIR = os.path.dirname(os.path.abspath(__file__))


def mip_chain(arr_rgba_u8, mips, is_normal=False):
    out = []
    cur = arr_rgba_u8
    for m in range(mips):
        if m == 0:
            out.append(cur)
        else:
            h, w, c = cur.shape
            img = Image.fromarray(cur, "RGBA").resize((max(1, w // 2), max(1, h // 2)), Image.Resampling.BOX)
            nxt = np.array(img, dtype=np.uint8)
            if is_normal:
                n = nxt[..., :3].astype(np.float32) * (2.0 / 255.0) - 1.0
                ln = np.sqrt(np.maximum(np.sum(n * n, axis=-1, keepdims=True), 1e-6))
                nxt[..., :3] = np.clip((n / ln * 0.5 + 0.5) * 255.0, 0, 255).astype(np.uint8)
                nxt[..., 3] = 255
            out.append(nxt)
            cur = nxt
    return out


def main():
    with open(os.path.join(DIR, "manifest.json"), "r", encoding="utf-8") as f:
        man = json.load(f)
    presets = man["presets"]
    base_size = int(man["resolution"])
    layers = len(presets)
    mips = 10  # 1024 -> 512 -> ... -> 2

    albedo_chains = []
    normal_chains = []
    orm_chains = []

    for p in presets:
        fd = os.path.join(DIR, p["folder"])
        alb = np.array(Image.open(os.path.join(fd, "albedo.png")).convert("RGB"), dtype=np.uint8)
        nrm = np.array(Image.open(os.path.join(fd, "normal.png")).convert("RGB"), dtype=np.uint8)
        rgh = np.array(Image.open(os.path.join(fd, "roughness.png")).convert("L"), dtype=np.uint8)
        met = np.array(Image.open(os.path.join(fd, "metallic.png")).convert("L"), dtype=np.uint8)

        alb_rgba = np.concatenate([alb, np.full((base_size, base_size, 1), 255, dtype=np.uint8)], axis=-1)
        nrm_rgba = np.concatenate([nrm, np.full((base_size, base_size, 1), 255, dtype=np.uint8)], axis=-1)
        # ORMH packing: R=AO (255), G=Roughness, B=Metallic, A=Height/Alpha (255)
        ao = np.full((base_size, base_size), 255, dtype=np.uint8)
        orm_rgba = np.stack([ao, rgh, met, ao], axis=-1)

        albedo_chains.append(mip_chain(alb_rgba, mips, is_normal=False))
        normal_chains.append(mip_chain(nrm_rgba, mips, is_normal=True))
        orm_chains.append(mip_chain(orm_rgba, mips, is_normal=False))

    out_path = os.path.join(DIR, "prototype_pack.bin")
    with open(out_path, "wb") as f:
        f.write(b"APBR")
        f.write(struct.pack("<IIII", 1, layers, base_size, mips))
        for chains in (albedo_chains, normal_chains, orm_chains):
            for layer_mips in chains:
                for mip in layer_mips:
                    f.write(mip.tobytes())

    sz_mb = os.path.getsize(out_path) / (1024 * 1024)
    print(f"[OK] Wrote {out_path} ({layers} layers, {base_size}x{base_size}, {mips} mips, {sz_mb:.2f} MB)")


if __name__ == "__main__":
    main()
