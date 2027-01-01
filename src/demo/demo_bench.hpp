#pragma once

#include <windows.h>

// Times frames of stress scenes and prints a line for each. scene is a name from the table in
// demo_bench.cpp, or "all". Returns false on failure.
bool bench_run(HWND window, const wchar_t* scene, int width, int height, float scale);
