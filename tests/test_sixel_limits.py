import sys

def generate_tests():
    # Test 1: Sixel with 512 registers
    header = '\x1bPq"1;1;512;12'
    for i in range(512):
        r = int((i / 511.0) * 100)
        g = int(((511 - i) / 511.0) * 100)
        b = 50
        header += f'#{i};2;{r};{g};{b}'

    # Draw 512 pixels in band 1
    body = ''
    for i in range(512):
        body += f'#{i}~'
    body += '-\x1b\\'

    with open('Test/test_512_colors.sixel', 'wb') as f:
        f.write((header + body).encode('ascii'))
    print('Created Test/test_512_colors.sixel')

    # Test 2: Mid-stream register redefinition
    # Band 0: define #1 as Pure Red, draw 100 pixels
    # Band 1: define #1 as Pure Green, draw 100 pixels
    # Band 2: define #1 as Pure Blue, draw 100 pixels
    s = '\x1bPq"1;1;100;18'
    s += '#1;2;100;0;0' # Red
    s += '#1!100~-'    # 100 pixels, next band
    s += '#1;2;0;100;0' # Redefined to Green
    s += '#1!100~-'    # 100 pixels, next band
    s += '#1;2;0;0;100' # Redefined to Blue
    s += '#1!100~-'    # 100 pixels, next band
    s += '\x1b\\'

    with open('Test/test_redefine.sixel', 'wb') as f:
        f.write(s.encode('ascii'))
    print('Created Test/test_redefine.sixel')

if __name__ == '__main__':
    generate_tests()
