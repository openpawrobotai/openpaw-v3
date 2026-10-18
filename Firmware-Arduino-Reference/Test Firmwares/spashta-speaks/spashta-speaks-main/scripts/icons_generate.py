from PIL import Image
import os

HEADER = r"""/**
 * @file        icons.h
 * @ingroup     components
 * @brief       Icons storage(auto-generated, DO NOT TOUCH)
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 * @{
 */
#ifndef ICONS_H
#define ICONS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif 
"""

FOOTER = r'''
#ifdef __cplusplus
}
#endif

#endif /* ICONS_H */
'''

OUTPUT_FILE = "../components/ui-manager/icons.h"


def image_to_c_buffer(image_file):
    """
    Converts an image to a C-compatible buffer of RGB565 values.

    Args:
        image_file: Path to the image file (BMP or PNG).

    Returns:
        A string representing the C buffer.
    """

    # Open the image (supports PNG and BMP)
    img = Image.open(image_file)

    # Convert to RGB mode if necessary
    img = img.convert('RGB')

    # Create a C-style buffer
    c_buffer = "static uint16_t _{}[8][16] = {{\n".format(
        os.path.splitext(os.path.basename(image_file))[0]
    )  # Use filename without extension

    # Iterate over pixels and convert to RGB565
    for y in range(img.height):
        c_buffer += "\t{"
        for x in range(img.width):
            r, g, b = img.getpixel((x, y))
            rgb555 = (r >> 3) << 11 | (g >> 2) << 6 | (b >> 3)
            c_buffer += f"0x{rgb555:04X}, "
        c_buffer = c_buffer[:-2] + "},\n"

    c_buffer += "};\n\n"

    return c_buffer


def process_folder(folder_path, output_file):
    """
    Processes all BMP and PNG files in a folder and writes C buffers to an output file.

    Args:
        folder_path: Path to the folder containing BMP and PNG files.
        output_file: Path to the output file.
    """

    with open(output_file, 'w') as f:
        f.write(HEADER)

        for filename in os.listdir(folder_path):
            if filename.lower().endswith((".bmp", ".png")):
                image_file = os.path.join(folder_path, filename)
                print(f'Processing file {image_file}')
                c_buffer = image_to_c_buffer(image_file)
                f.write(c_buffer)

        f.write(FOOTER)


if __name__ == "__main__":
    process_folder("raw", OUTPUT_FILE)
    print(f"C buffers written to {OUTPUT_FILE}")