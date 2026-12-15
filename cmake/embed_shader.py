"""Embeds an assembled shader binary as a C++ byte array.

    python embed_shader.py SHADER.shbin OUTPUT.hpp
"""
import sys
from pathlib import Path

data = Path(sys.argv[1]).read_bytes()
Path(sys.argv[2]).write_text('#pragma once\n#include <cstdint>\n'
                             'alignas(4) static const uint8_t touhou_ctr_sprite_shader[] = {'
                             + ','.join(map(str, data)) + '};\n')
