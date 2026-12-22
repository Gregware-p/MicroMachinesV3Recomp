/* Micro Machines V3 (PAL, SLES-00016): ladder core (hidden package mmv3.ladder).
 *
 * The race -> track lookup and the per-race AI speed lookup of the single-player Challenge ladder
 * (one function each per language, in the MICRO executable) are overridden by this plugin ONLY: the
 * framework allows a single override per address. Other plugins (hidden stages) hook in through the
 * filters below. Filters are plain C pointers set from an activation callback, so a pointer is
 * non-NULL only while its feature is in the plan; clear them from a session-reset callback.
 *
 * "race" given to the filters is the race slot AFTER the optional random-order permutation.
 */
#ifndef MMV3_LADDER_H
#define MMV3_LADDER_H

#include <stdint.h>

struct CPUState;

/* Track filter: return 1 and set *track (index 0..42) to replace the lookup, 0 to let it run. */
typedef int (*MMV3LadderTrackFilter)(uint32_t g, int row, int race, uint32_t* track);

/* Speed filter: return 1 and set *row_out / *race_out to be the (row, race) the original AI speed
 * function sees; the caller restores G+0x2958 / G+0x2959 afterwards. */
typedef int (*MMV3LadderSpeedFilter)(uint32_t g, int row, int race, uint32_t* row_out, uint32_t* race_out);

/* Foreign handler: some addresses owned by the ladder are also another plugin's function in another
 * language build (ITA track lookup 0x80018B00 = ENG result write, SPA 0x80018B08 = FRA result read).
 * When the ladder's own guard words do not match at such an address it forwards the call here; the
 * handler returns 1 if it handled it, 0 to decline. */
typedef int (*MMV3LadderForeign)(uint32_t addr, struct CPUState* cpu);

void mmv3_ladder_set_hooks(MMV3LadderTrackFilter track, MMV3LadderSpeedFilter speed,
                           MMV3LadderForeign foreign);

/* 1 if the ladder arms an override at this guest address (pure data, callable at any time). */
int mmv3_ladder_owns(uint32_t addr);

#endif
