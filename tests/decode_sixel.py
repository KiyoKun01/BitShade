import re
import sys
import numpy as np
from PIL import Image


def decode_sixel(sixel_path: str, out_png: str) -> None:
    with open(sixel_path, "rb") as f:
        data = f.read()

    # Parse all Sixel DCS blocks (supports single-frame and multi-strip CSI-positioned Sixel)
    # Windows Terminal Sixel virtual cell size is 10x20.
    blocks = []
    pos = 0
    cur_x_orig, cur_y_orig = 0, 0
    while pos < len(data):
        m_csi = re.search(rb"\x1b\[(?:(\d+);(\d+))?H", data[pos:])
        m_dcs = re.search(rb"\x1bP[0-9;]*q", data[pos:])
        if not m_dcs:
            break
        if m_csi and m_csi.start() < m_dcs.start():
            row = int(m_csi.group(1)) if m_csi.group(1) else 1
            col = int(m_csi.group(2)) if m_csi.group(2) else 1
            cur_y_orig = (row - 1) * 20
            cur_x_orig = (col - 1) * 10
        dcs_start = pos + m_dcs.end()
        st_rel = data[dcs_start:].find(b"\x1b\\")
        dcs_end = dcs_start + st_rel if st_rel != -1 else len(data)
        blocks.append((cur_x_orig, cur_y_orig, data[dcs_start:dcs_end]))
        pos = dcs_end + 2 if st_rel != -1 else len(data)

    if not blocks:
        raise ValueError(f"No Sixel DCS blocks found in {sixel_path}")

    max_w, max_h = 0, 0
    parsed_blocks = []
    for ox, oy, blk in blocks:
        m_dim = re.search(rb'\"(\d+);(\d+);(\d+);(\d+)', blk)
        if not m_dim:
            continue
        w = int(m_dim.group(3))
        h = int(m_dim.group(4))
        max_w = max(max_w, ox + w)
        max_h = max(max_h, oy + h)
        parsed_blocks.append((ox, oy, w, h, blk[m_dim.end():]))

    print(f"Decoding {sixel_path}: {max_w}x{max_h} ({len(parsed_blocks)} block(s))")
    img = np.zeros((max_h, max_w, 3), dtype=np.uint8)
    pal = np.zeros((256, 3), dtype=np.uint8)

    for ox, oy, w, h, body in parsed_blocks:
        idx = 0
        x, y, cur_col = ox, oy, 0
        length = len(body)
        y_limit = oy + h
        x_limit = ox + w

        while idx < length:
            b = body[idx]
            if b == ord("#"):
                j = idx + 1
                while j < length and body[j] in b"0123456789;":
                    j += 1
                parts = body[idx + 1 : j].split(b";")
                if len(parts) == 1 and parts[0]:
                    cur_col = int(parts[0])
                elif len(parts) == 5:
                    p_idx = int(parts[0])
                    r = int(int(parts[2]) * 255 / 100)
                    g = int(int(parts[3]) * 255 / 100)
                    b_val = int(int(parts[4]) * 255 / 100)
                    pal[p_idx] = (r, g, b_val)
                idx = j
            elif b == ord("$"):
                x = ox
                idx += 1
            elif b == ord("-"):
                x = ox
                y += 6
                idx += 1
            elif b == ord("!"):
                j = idx + 1
                while j < length and (48 <= body[j] <= 57):
                    j += 1
                count = int(body[idx + 1 : j])
                char = body[j] - 63
                idx = j + 1
                c_rgb = pal[cur_col]
                for bit in range(6):
                    py = y + bit
                    if (char & (1 << bit)) and py < y_limit:
                        img[py, x : min(x + count, x_limit)] = c_rgb
                x += count
            elif 63 <= b <= 126:
                char = b - 63
                c_rgb = pal[cur_col]
                for bit in range(6):
                    py = y + bit
                    if (char & (1 << bit)) and py < y_limit and x < x_limit:
                        img[py, x] = c_rgb
                x += 1
                idx += 1
            else:
                idx += 1

    Image.fromarray(img).save(out_png)
    print(f"Saved {out_png}")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print("Usage: python tests/decode_sixel.py <input.sixel> [output.png]")
        sys.exit(1)
    src = sys.argv[1]
    dst = sys.argv[2] if len(sys.argv) >= 3 else f"{src}.png"
    decode_sixel(src, dst)
