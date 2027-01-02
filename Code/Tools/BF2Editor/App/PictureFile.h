// Reads picture files for the editor's imports: DDS and Targa with the editor's own readers, BMP, GIF, JPG, PNG and TIF
// with Windows. Editor-only code.
#ifndef BF2EDITOR_APP_PICTUREFILE_H
#define BF2EDITOR_APP_PICTUREFILE_H

#include "Framework/EditorConfig.h"

#include <string>

namespace bf2editor
{

// The file as a DDS: its own bytes when it is one, else an uncompressed DDS without mips of the picture, as the
// original's Add Texture made them. False with `error` when it cannot be read, or its sides are not powers of two.
bool readAsDds(const std::string& file, std::string& dds, std::string& error);

} // namespace bf2editor

#endif // BF2EDITOR_APP_PICTUREFILE_H
