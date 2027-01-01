#pragma once

#include "mado.hpp"

#include <string>
#include <vector>

// A long text, as an example of content an app draws itself: it only uses mado.hpp.

struct TextView
{
    std::vector<std::string> lines;
    MadoScroll scroll;
    int widest = 0; // columns
    int caret_line = 0;
    int caret_offset = 0;
    double caret_moved = 0.0; // when; the caret is solid for a moment after
};

// Fills view with about 25,000 lines of text.
void text_view_load_sample(TextView& view);

// Handles input for the view and draws it in rect. Words that match find are highlighted.
void text_view_frame(TextView& view, const char* label, MadoRect rect, const std::string& find);
