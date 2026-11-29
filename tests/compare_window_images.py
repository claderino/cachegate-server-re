#!/usr/bin/env python3
"""Compare two captured console screenshots: size, non-white text area, pixel difference.

Usage: python compare_window_images.py <a.png> <b.png>
"""
import sys
from PIL import Image, ImageChops

a = Image.open(sys.argv[1]).convert('RGB')
b = Image.open(sys.argv[2]).convert('RGB')
print('sizes:', a.size, b.size)
if a.size != b.size:
    b = b.resize(a.size)
diff = ImageChops.difference(a, b)
pix = list(diff.getdata())
changed = sum(1 for p in pix if max(p) > 12)
print('changed_pixels: %d / %d (%.1f%%)' % (changed, len(pix), 100.0 * changed / len(pix)))
# Count dark (text) pixels in the log area (y=35..310), excluding the title bar and controls.
for name, img in (('a', a), ('b', b)):
    crop = img.crop((5, 35, img.size[0] - 20, 310))
    dark = sum(1 for p in crop.getdata() if max(p) < 140)
    print('%s log-area dark pixels: %d' % (name, dark))
