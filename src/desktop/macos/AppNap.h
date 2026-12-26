#pragma once

// Keeps macOS from slowing the process down while no window of it can be seen.
// Lasts until the process ends.
void preventAppNap();
