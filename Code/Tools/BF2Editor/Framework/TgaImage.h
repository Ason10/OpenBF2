// Reads a Targa picture into 32-bit bgra: 24- and 32-bit colour and 8-bit grey, plain or run-length encoded, the
// formats the retail terrain editor's import pictures use. Engine-free. Editor-only code.
#ifndef BF2EDITOR_FRAMEWORK_TGAIMAGE_H
#define BF2EDITOR_FRAMEWORK_TGAIMAGE_H

#include "Framework/EditorConfig.h"
#include "Framework/DdsImage.h"

#include <string>

namespace bf2editor
{

// The picture in `bytes`, rows top to bottom whichever way the file stores them; alpha is 255 where the file has none.
// False with `error` for a format it does not read or a file that ends early.
bool readTga(const std::string& bytes, DdsImage& image, std::string& error);

// The part of `image` that covers terrain patch x, z (file indices, from the south-west corner) of a square terrain
// with `patches` patches per side, when the picture has north at the top. Its rows run south to north, as the terrain
// textures' do. The picture's sides must be a multiple of `patches`.
DdsImage terrainTile(const DdsImage& image, int patches, int x, int z);

} // namespace bf2editor

#endif // BF2EDITOR_FRAMEWORK_TGAIMAGE_H
