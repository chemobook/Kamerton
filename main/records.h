#pragma once
// The manual measurements of the stick (hold the blue button on the first page of an instrument): up to 10 for all instruments together,
// kept in the NVS over a switch-off. The page lists them (GET /api/records), marks them added and deletes them.
#include <cstdint>

#include "meas.h"
#include "records_core.h"

namespace records {
void begin();                              // reads what is kept
uint32_t boot_id();                        // changes at every start of the stick
// Newest first. Returns how many.
int list(Rec *out, int max);
// Keeps the result of meas (state DONE) as a new record; the oldest makes room when ten are kept (one already added goes first).
// false: no room in the NVS (nothing was lost: the older ones stay).
bool save(const meas::State &m, bool zeroed);
bool remove(uint32_t id);
bool mark_added(uint32_t id);
}  // namespace records
