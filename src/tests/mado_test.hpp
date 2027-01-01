#pragma once

// Reports a failed check; mado-test then ends with an error.
void check(bool ok, const char* what);

// mado_interaction_test.cpp: who gets the mouse, and what it sees.
void test_interaction();
