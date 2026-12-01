import re, numpy as np, cv2, sys

def decode_sixel(sixel_path, out_png):
    with open(sixel_path, 'rb') as f:
        data = f.read()

    # Parse all Sixel DCS blocks (supports single-frame and multi-strip CSI-positioned Sixel)
    # Windows Terminal Sixel virtual cell size is 10x20.
    blocks = []
    pos = 0
    cur_x_orig, cur_y_orig = 0, 0
    while pos < len(data):
        m_csi = re.search(rb'\x1b\[(?:(\d+);(\d+))?H', data[pos:])
        m_dcs = re.search(rb'\x1bP[0-9;]*q', data[pos:])
        if not m_dcs:
            break
        if m_csi and m_csi.start() < m_dcs.start():
            row = int(m_csi.group(1)) if m_csi.group(1) else 1
            col = int(m_csi.group(2)) if m_csi.group(2) else 1
            cur_y_orig = (row - 1) * 20
            cur_x_orig = (col - 1) * 10
        dcs_start = pos + m_dcs.end()
        st_rel = data[dcs_start:].find(b'\x1b\\')
        dcs_end = dcs_start + st_rel if st_rel != -1 else len(data)
        blocks.append((cur_x_orig, cur_y_orig, data[dcs_start:dcs_end]))
        pos = dcs_end + 2 if st_rel != -1 else len(data)

    if not blocks:
        print(f"Error: no Sixel blocks in {sixel_path}")
        return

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
        L = len(body)
        y_limit = oy + h
        x_limit = ox + w

        while idx < L:
            b = body[idx]
            if b == ord('#'):
                j = idx + 1
                while j < L and (body[j] in b'0123456789;'):
                    j += 1
                parts = body[idx+1:j].split(b';')
                if len(parts) == 1 and parts[0]:
                    cur_col = int(parts[0])
                elif len(parts) == 5:
                    p_idx = int(parts[0])
                    r = int(int(parts[2]) * 255 / 100)
                    g = int(int(parts[3]) * 255 / 100)
                    b_val = int(int(parts[4]) * 255 / 100)
                    pal[p_idx] = (b_val, g, r)
                idx = j
            elif b == ord('$'):
                x = ox
                idx += 1
            elif b == ord('-'):
                x = ox
                y += 6
                idx += 1
            elif b == ord('!'):
                j = idx + 1
                while j < L and (ord('0') <= body[j] <= ord('9')):
                    j += 1
                count = int(body[idx+1:j])
                char = body[j] - 63
                idx = j + 1
                c_rgb = pal[cur_col]
                for bit in range(6):
                    py = y + bit
                    if (char & (1 << bit)) and py < y_limit:
                        img[py, x:min(x+count, x_limit)] = c_rgb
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

    cv2.imwrite(out_png, img)
    print(f"Saved {out_png}")

if __name__ == '__main__':
    if len(sys.argv) >= 3:
        decode_sixel(sys.argv[1], sys.argv[2])
    else:
        for mode in ['none', 'ordered', 'diffusion', 'noise']:
            decode_sixel(f'Test/chafa_{mode}.sixel', f'Test/chafa_{mode}.png')
