#pragma once
#include <string>
#include <vector>

// Places the player saved, kept in RiffedMenuIV\locations.ini (one per line: name|x|y|z|heading).
// Separate from configs, so loading a config doesn't change them. Render thread only.
namespace Locations {

struct Location { std::string name; float x, y, z, heading; };

const std::vector<Location>& All();
void Add(const std::string& name, float x, float y, float z, float heading);   // replaces one with the same name
void Remove(int index);
void Clear();                             // factory reset: deletes the file

}
