/*
 * monitor.c -- independent observer of pool generations and of the real CK
 * destructor callback.
 *
 * The monitor never infers reclamation from CK's pending/free stacks.  It
 * learns generations from exactly these events:
 *   - object construction (generation = last constructed + 1),
 *   - the real destructor callback registered with ck_hp_init,
 *   - a successful protected RECHECK (binds the generation alive now),
 *   - the explicit binding performed by the two faulty client modes.
 * USE is checked against that bookkeeping, so a stale binding is reported
 * even when the physical address has been reused by a new generation.
 *
 * The public API is documented as host-serialized and non-reentrant, so one
 * monitor context is active at a time.  It is still reset per run: nothing
 * carries over between configurations.
 */
#include <ck_hp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hc_internal.h"

static struct hc_domain *active_domain;

void
hc_monitor_begin(struct hc_domain *d)
{
	active_domain = d;
}

void
hc_monitor_end(void)
{
	active_domain = NULL;
}

/* The destructor registered with CK.  It only ends an object generation and
 * records it; pool storage is never freed.  A second destruction of the same
 * generation is an independent error and is latched. */
void
hc_destroy_cb(void *data){
	struct hc_domain *d = active_domain;
	struct hc_slot *s = (struct hc_slot *)data;
	unsigned slot, generation, i;

	if (d == NULL)
		return;
	if (s < d->pool || s >= d->pool + HC_SLOT_COUNT)
		return;

	slot = (unsigned)(s - d->pool);
	generation = s->generation;

	for (i = 0; i < d->ndestroyed[slot]; i++) {
		if (d->destroyed_gen[slot][i] == generation) {
			d->double_destroy++;
			hc_monitor_latch(d, HC_DOUBLE_DESTROY, slot,
					 generation, generation);
			return;
		}
	}
	if (d->ndestroyed[slot] < HC_SLOT_HISTORY)
		d->destroyed_gen[slot][d->ndestroyed[slot]++] = generation;

	/* The real slot is free for reuse the moment its generation ends.  The
	 * canonical state mirrors this without consulting CK internals. */
	if (d->st.slots[slot].status == HC_SLOT_ALIVE &&
	    d->st.slots[slot].generation == generation)
		d->st.slots[slot].status = HC_SLOT_RECLAIMED;
}

void
hc_monitor_reset(struct hc_domain *d)
{
	memset(d->destroyed_gen, 0, sizeof(d->destroyed_gen));
	memset(d->ndestroyed, 0, sizeof(d->ndestroyed));
	d->double_destroy = 0;
}

/* Construct the next generation in a physical slot.  Both the real CK world
 * and the canonical model learn about it here; generations are globally
 * increasing, which is why a generation number uniquely identifies where an
 * object can live. */
int
hc_monitor_construct(struct hc_domain *d, unsigned slot)
{
	struct hc_slot *s;

	if (slot >= HC_SLOT_COUNT)
		return -1;
	s = &d->pool[slot];
	s->generation = d->st.gen_counter + 1;
	s->payload = 0x10u + s->generation;
	s->constructed = 1;
	s->alive = 1;
	d->st.gen_counter = (uint8_t)s->generation;
	d->st.slots[slot].status = HC_SLOT_ALIVE;
	d->st.slots[slot].generation = (uint8_t)s->generation;
	return 0;
}

/* Bind to the generation alive at this address right now.  This is used by a
 * successful RECHECK (and, deliberately, by the faulty modes' specified
 * binding).  Returns HC_NONE when nothing alive is there. */
unsigned
hc_monitor_bind(struct hc_domain *d, unsigned slot)
{
	if (slot >= HC_SLOT_COUNT)
		return HC_NONE;
	if (d->st.slots[slot].status != HC_SLOT_ALIVE)
		return HC_NONE;
	d->pool[slot].alive = 1;	/* defensive: keep the real world in step */
	return d->st.slots[slot].generation;
}

/* USE gate.  Precedence follows the contract:
 *   - address now holds a different, newer generation -> HC_STALE_GENERATION
 *     (the same address must not make the generation difference disappear);
 *   - otherwise a dead / already-destroyed generation -> HC_RECLAIMED.
 * Returns 0 when the read is permitted. */
int
hc_monitor_use(struct hc_domain *d, unsigned slot, unsigned bound,
	       hc_violation *violation, unsigned *expected, unsigned *actual)
{
	hc_slot_state *st;
	unsigned i;

	if (slot >= HC_SLOT_COUNT) {
		*violation = HC_RECLAIMED;
		*expected = bound;
		*actual = HC_NONE;
		return -1;
	}
	st = &d->st.slots[slot];
	if (st->status == HC_SLOT_ALIVE && st->generation != bound) {
		*violation = HC_STALE_GENERATION;
		*expected = bound;
		*actual = st->generation;
		return -1;
	}
	if (st->status != HC_SLOT_ALIVE) {
		*violation = HC_RECLAIMED;
		*expected = bound;
		*actual = st->generation;
		return -1;
	}
	for (i = 0; i < d->ndestroyed[slot]; i++) {
		if (d->destroyed_gen[slot][i] == bound) {
			*violation = HC_RECLAIMED;
			*expected = bound;
			*actual = st->generation;
			return -1;
		}
	}
	return 0;
}

/* First latched violation wins; later observations never overwrite it. */
void
hc_monitor_latch(struct hc_domain *d, hc_violation violation, unsigned slot,
		 unsigned expected, unsigned actual)
{
	if (d->suppress_latch)
		return;
	if (d->violation != HC_NO_ERROR)
		return;
	d->violation = violation;
	d->viol_slot = slot;
	d->viol_expected = expected;
	d->viol_actual = actual;
}
