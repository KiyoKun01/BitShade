import re
import sys
from PIL import Image
import numpy as np

def parse_sixel(filename, out_filename):
    data = open(filename, 'rb').read()
    m = re.search(rb'\x1bP[^\"]*\"(\d+);(\d+);(\d+);(\d+)', data)
    if not m:
        w, h = 1280, 720
    else:
        w, h = int(m.group(3)), int(m.group(4))
    
    print('Sixel image dimensions:', w, h)
    
    pal = {}
    q_pos = data.find(b'q')
    stream = data[q_pos+1:]
    st_pos = stream.rfind(b'\x1b\\')
    if st_pos != -1:
        stream = stream[:st_pos]
        
    img = np.zeros((h, w, 3), dtype=np.uint8)
    
    x = 0
    y = 0
    cur_color = 0
    
    i = 0
    L = len(stream)
    while i < L:
        b = stream[i]
        if b == ord('#'):
            j = i + 1
            while j < L and (stream[j] in b'0123456789;'):
                j += 1
            param = stream[i+1:j].split(b';')
            if len(param) == 1 and len(param[0]) > 0:
                cur_color = int(param[0])
            elif len(param) == 5:
                idx = int(param[0])
                r = int(int(param[2]) * 255 / 100)
                g = int(int(param[3]) * 255 / 100)
                b = int(int(param[4]) * 255 / 100)
                pal[idx] = (r, g, b)
            i = j
        elif b == ord('$'):
            x = 0
            i += 1
        elif b == ord('-'):
            x = 0
            y += 6
            i += 1
        elif b == ord('!'):
            j = i + 1
            while j < L and (ord('0') <= stream[j] <= ord('9')):
                j += 1
            count = int(stream[i+1:j])
            c = stream[j]
            i = j + 1
            val = c - 63
            color = pal.get(cur_color, (0, 0, 0))
            for k in range(count):
                if x < w:
                    for bit in range(6):
                        if (val & (1 << bit)) and (y + bit < h):
                            img[y + bit, x] = color
                x += 1
        elif 63 <= b <= 126:
            val = b - 63
            color = pal.get(cur_color, (0, 0, 0))
            if x < w:
                for bit in range(6):
                    if (val & (1 << bit)) and (y + bit < h):
                        img[y + bit, x] = color
            x += 1
            i += 1
        else:
            i += 1
            
    Image.fromarray(img).save(out_filename)
    print(f'Saved {out_filename} successfully!')

if __name__ == '__main__':
    src = sys.argv[1] if len(sys.argv) > 1 else 'test_exact_nonoise.sixel'
    dst = sys.argv[2] if len(sys.argv) > 2 else 'test_exact_decoded.png'
    parse_sixel(src, dst)
