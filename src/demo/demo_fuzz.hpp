#pragma once

// Random testing. Draws random shapes that change a little every frame, then plays random input
// into the demo, and after each frame checks that the window's picture is exactly what drawing
// all of it again would give. The same seed always does the same. Returns false if it isn't.
bool demo_fuzz_run(unsigned seed, int frames);
