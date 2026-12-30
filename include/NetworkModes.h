// port: choices for network games that the menus of the original leave out. The code of the races is the original's.
#ifndef NETWORKMODES_H
#define NETWORKMODES_H

struct lua_State;
class File;

// Compiles a script of the menus with the missing choices in it. Returns the result of Lua, or -1 for all other files, which are
// not read then. A file whose lines are not those of the original is compiled without the choices
int LoadChangedScript(lua_State *L, const char *fileName, File &file, const char *chunkName);

#endif
