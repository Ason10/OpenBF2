// Reference-property pickers for mounted animation/sound files, engine templates and materials.
// Selections return the value written to the file; texture thumbnails use TexturePalette.
#ifndef BF2EDITOR_APP_PROPERTYPICKERS_H
#define BF2EDITOR_APP_PROPERTYPICKERS_H

#include "Framework/EditorConfig.h"

#include <string>

namespace bf2editor
{

class EditSession;

namespace PropertyPickers
{

// Whether a picker serves this property (its name without a set/get prefix, any case).
bool serves(const std::string& property);
// The button beside the property's text and its popup; true when something was picked (`out` is the value).
bool button(const char* id, const std::string& property, const std::string& value, EditSession& session, std::string& out);
// The far mesh of an object that can grow as overgrowth, "Objects/.../<object>_lod.staticmesh"; "" when it has none.
std::string overgrowthMesh(const std::string& object);
// Forgets the files found under Objects: another level brings its own.
void forgetFiles();

} // namespace PropertyPickers

} // namespace bf2editor

#endif // BF2EDITOR_APP_PROPERTYPICKERS_H
