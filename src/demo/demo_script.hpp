#pragma once

// Plays a list of input into the demo without showing its window, for checking how it looks and
// behaves. Time only passes as the script says, so a script always gives the same pictures. One
// command per line:
//
//     size <width> <height> <scale>
//     move <x> <y>            down | up              click <x> <y>
//     double <x> <y>          right <x> <y>          wheel <notches>
//     key [ctrl+][shift+][alt+]<name>                text <characters>
//     wait <milliseconds>     png <path>             # comment
//     check                   the window's picture must match drawing all of it again
//
// Returns false, with a message in the log, if a line is wrong or drawing fails.
bool demo_script_run(const wchar_t* path);
