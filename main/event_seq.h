#pragma once
#include <stdint.h>
#include <stdbool.h>

// True only if the persisted seq state is both intact (CRC matches) and
// grounded (it descends from a successful backend resume). An intact
// counter isn't enough: after a failed resume it holds a placeholder that
// would collide with seqs the backend already stored. False means the
// caller must resume from the backend before labeling any event seq_valid.
bool event_seq_is_trusted(void);

// Increments the persisted sequence counter and returns the new value.
// Only meaningful while event_seq_is_trusted() is true.
uint32_t event_seq_next(void);

// Force-sets the counter to `from`, marks it trusted, and returns it.
// Call only with a resume point the backend just confirmed.
uint32_t event_seq_resume(uint32_t from);

// Records that no trustworthy resume point was available: sets a
// placeholder seq of 0 and marks the counter untrusted, so every later
// wake keeps retrying the resume instead of counting up from 0.
// Returns the placeholder.
uint32_t event_seq_mark_untrusted(void);
