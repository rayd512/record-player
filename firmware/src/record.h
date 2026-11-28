#pragma once

// The screen: a spinning vinyl record. Runs as its own task on core 0, reading
// touch and redrawing from the shared player state.

void recordStart();
