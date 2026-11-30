/*
 * client.c -- the real CK hazard-pointer client.
 *
 * Each role step below performs actual CK calls (ck_pr loads/exchanges,
 * ck_hp_set_fence, ck_hp_retire, ck_hp_reclaim) against a fresh ck_hp_t
 * domain.  The canonical hc_state is updated alongside so the explorer can
 * build a closure; it contains slot indices, generation numbers and owner
 * positions only.
 *
 * The unprotected window this explorer is meant to explain is modelled
 * faithfully: after LOAD and before PUBLISH the pointer is not yet a hazard,
 * so the writer may reclaim that generation in between.  A correct client
 * recovers in RECHECK (it re-reads the root and binds whatever generation is
 * live at the address); the faulty clients deliberately keep the older
 * binding and leave a witness.
 */
#include <ck_hp.h>
#include <ck_pr.h>
#include <stdlib.h>
#include <string.h>

#include "hc_internal.h"

struct hc_domain *
hc_domain_create(const hc_config *c)
{
	struct hc_domain *d;
	unsigned i, role;

	d = calloc(1, sizeof(*d));
	if (d == NULL)
		return NULL;

	d->readers = c->readers;
	d->rounds = c->rounds;
	d->republish = c->republish;
	d->mode = c->mode;

	ck_hp_init(&d->hp, 1, 1, hc_destroy_cb);
	for (role = 0; role < (unsigned)HC_MAX_ROLES; role++) {
		d->hazard_slots[role][0] = NULL;
	}
	for (i = 0; i < d->readers; i++)
		ck_hp_register(&d->hp, &d->records[i],
			       &d->hazard_slots[i][0]);
	ck_hp_register(&d->hp, &d->records[d->readers],
		       &d->hazard_slots[d->readers][0]);

	/* Slot 0 starts as generation 1; slots 1..3 are initially unused. */
	d->st.gen_counter = 0;
	for (i = 0; i < HC_SLOT_COUNT; i++) {
		d->st.slots[i].status = HC_SLOT_UNUSED;
		d->st.slots[i].generation = 0;
	}
	d->st.root_slot = 0;
	for (i = 0; i < d->readers; i++) {
		d->st.readers[i].phase = HC_R_LOAD;
		d->st.readers[i].cand_slot = HC_NONE;
		d->st.readers[i].cand_gen = 0;
		d->st.readers[i].bound_gen = 0;
		d->st.readers[i].haz_slot = HC_NONE;
	}
	d->st.writer.phase = HC_W_UNLINK;
	d->st.writer.round = 0;
	d->st.writer.saved_slot = HC_NONE;
	d->st.writer.npending = 0;

	hc_monitor_begin(d);
	hc_monitor_reset(d);

	if (hc_monitor_construct(d, 0) != 0) {
		hc_monitor_end();
		free(d);
		return NULL;
	}
	d->root = &d->pool[0];
	return d;
}

void
hc_domain_destroy(struct hc_domain *d)
{
	if (d == NULL)
		return;
	/* Drop any real pending objects so the header-owned hazard stacks are
	 * not left dangling.  Destruction here is bookkeeping only. */
	d->suppress_latch = 1;
	hc_monitor_end();
	free(d);
}

static unsigned
ptr_slot(struct hc_domain *d, const void *p)
{
	unsigned i;

	for (i = 0; i < HC_SLOT_COUNT; i++) {
		if (p == (const void *)&d->pool[i])
			return i;
	}
	return HC_NONE;
}

static int
slot_destroyed(struct hc_domain *d, unsigned slot, unsigned gen)
{
	unsigned i;

	for (i = 0; i < d->ndestroyed[slot]; i++) {
		if (d->destroyed_gen[slot][i] == gen)
			return 1;
	}
	return 0;
}

static void
pending_push(hc_writer_state *w, unsigned slot, unsigned gen)
{
	unsigned k;

	if (w->npending >= HC_MAX_PENDING)
		return;
	for (k = w->npending; k > 0; k--) {
		w->pending_slot[k] = w->pending_slot[k - 1];
		w->pending_gen[k] = w->pending_gen[k - 1];
	}
	w->pending_slot[0] = (uint8_t)slot;
	w->pending_gen[0] = (uint8_t)gen;
	w->npending++;
}

static void
pending_reconcile(struct hc_domain *d, hc_writer_state *w)
{
	unsigned i, out = 0;

	for (i = 0; i < w->npending; i++) {
		unsigned slot = w->pending_slot[i];
		unsigned gen = w->pending_gen[i];

		if (slot_destroyed(d, slot, gen))
			continue;
		w->pending_slot[out] = (uint8_t)slot;
		w->pending_gen[out] = (uint8_t)gen;
		out++;
	}
	w->npending = (uint8_t)out;
}

static void
reader_step(struct hc_domain *d, unsigned role)
{
	hc_reader_state *r = &d->st.readers[role];
	struct ck_hp_record *rec = &d->records[role];
	void *rootp;
	unsigned slot, gen;
	hc_violation violation;
	unsigned expected, actual;

	switch (r->phase) {
	case HC_R_LOAD:
		rootp = ck_pr_load_ptr(&d->root);
		if (rootp == NULL) {
			r->phase = HC_R_DONE;
			break;
		}
		slot = ptr_slot(d, rootp);
		if (slot == HC_NONE) {
			/* The root must always be a pool slot in this model. */
			hc_monitor_latch(d, HC_RECLAIMED, HC_NONE, 0, 0);
			r->phase = HC_R_DONE;
			break;
		}
		r->cand_slot = (uint8_t)slot;
		r->cand_gen = d->st.slots[slot].generation;
		r->bound_gen = 0;
		r->haz_slot = HC_NONE;
		r->phase = HC_R_PUBLISH;
		break;

	case HC_R_PUBLISH:
		/* Real publication of the candidate address as a hazard. */
		ck_hp_set_fence(rec, 0, &d->pool[r->cand_slot]);
		r->haz_slot = r->cand_slot;
		switch (d->mode) {
		case HC_SKIP_RECHECK:
			/* Deliberately keep the LOAD-time generation. */
			r->bound_gen = r->cand_gen;
			r->phase = HC_R_USE;
			break;
		case HC_EARLY_CLEAR:
		case HC_CORRECT:
		default:
			r->phase = HC_R_RECHECK;
			break;
		}
		break;

	case HC_R_RECHECK:
		rootp = ck_pr_load_ptr(&d->root);
		if (rootp == NULL || ptr_slot(d, rootp) != r->cand_slot) {
			/* Address changed: the protected object is not the one
			 * published now.  Clear and retry from LOAD. */
			ck_hp_set_fence(rec, 0, NULL);
			r->haz_slot = HC_NONE;
			r->cand_slot = HC_NONE;
			r->cand_gen = 0;
			r->phase = HC_R_LOAD;
			break;
		}
		/* Same address: bind the generation that is alive right now.
		 * This may legitimately differ from the LOAD-time generation
		 * if the address was reclaimed and republished in between. */
		gen = hc_monitor_bind(d, r->cand_slot);
		if (gen == HC_NONE) {
			/* Cannot happen: the root only points at a live object. */
			r->bound_gen = r->cand_gen;
		} else {
			r->bound_gen = (uint8_t)gen;
		}
		if (d->mode == HC_EARLY_CLEAR)
			r->phase = HC_R_CLEAR_PRE;
		else
			r->phase = HC_R_USE;
		break;

	case HC_R_CLEAR_PRE:
		/* Controlled fault: drop the hazard before USE. */
		ck_hp_set_fence(rec, 0, NULL);
		r->haz_slot = HC_NONE;
		r->phase = HC_R_USE;
		break;

	case HC_R_USE:
		if (hc_monitor_use(d, r->cand_slot, r->bound_gen,
				   &violation, &expected, &actual) != 0) {
			hc_monitor_latch(d, violation, r->cand_slot,
					 expected, actual);
			r->phase = HC_R_DONE;
			break;
		}
		/* The monitor has permitted this read; touch the payload. */
		d->last_payload = ck_pr_load_uint(&d->pool[r->cand_slot].payload);
		if (d->mode == HC_CORRECT)
			r->phase = HC_R_CLEAR_POST;
		else
			r->phase = HC_R_DONE;
		break;

	case HC_R_CLEAR_POST:
		ck_hp_set_fence(rec, 0, NULL);
		r->haz_slot = HC_NONE;
		r->phase = HC_R_DONE;
		break;

	default:
		break;
	}
}

static void
writer_step(struct hc_domain *d)
{
	hc_writer_state *w = &d->st.writer;
	struct ck_hp_record *rec = &d->records[d->readers];
	void *old;
	unsigned i, slot;

	switch (w->phase) {
	case HC_W_UNLINK:
		old = ck_pr_fas_ptr(&d->root, NULL);
		if (old == NULL) {
			w->saved_slot = HC_NONE;
		} else {
			w->saved_slot = (uint8_t)ptr_slot(d, old);
			d->st.root_slot = HC_NONE;
		}
		w->phase = HC_W_RETIRE;
		break;

	case HC_W_RETIRE:
		if (w->saved_slot != HC_NONE) {
			slot = w->saved_slot;
			ck_hp_retire(rec, &d->pool[slot].hazard,
				     &d->pool[slot], &d->pool[slot]);
			pending_push(w, slot, d->st.slots[slot].generation);
			w->saved_slot = HC_NONE;
		}
		w->phase = HC_W_SCAN;
		break;

	case HC_W_SCAN:
		/* Real reclamation of this owner's retired batch. */
		ck_hp_reclaim(rec);
		pending_reconcile(d, w);
		w->round++;
		/* A republish always refreshes the root after a scan, on the final
		 * cycle too; then the writer either starts another cycle or ends. */
		w->phase = d->republish ? HC_W_PUBLISH : HC_W_DONE;
		break;

	case HC_W_PUBLISH:
		slot = HC_NONE;
		for (i = 0; i < HC_SLOT_COUNT; i++) {
			if ((d->st.slots[i].status == HC_SLOT_UNUSED ||
			     d->st.slots[i].status == HC_SLOT_RECLAIMED) &&
			    (slot == HC_NONE || i < slot))
				slot = i;
		}
		if (slot == HC_NONE) {
			/* Not runnable; the scheduler must not call us. */
			return;
		}
		hc_monitor_construct(d, slot);
		ck_pr_store_ptr(&d->root, &d->pool[slot]);
		d->st.root_slot = (uint8_t)slot;
		w->phase = (w->round >= d->rounds) ? HC_W_DONE : HC_W_UNLINK;
		break;

	default:
		break;
	}
}

int
hc_client_runnable(const hc_state *st, unsigned readers, unsigned role)
{
	if (role < readers)
		return st->readers[role].phase != HC_R_DONE;

	if (st->writer.phase == HC_W_DONE)
		return 0;
	if (st->writer.phase == HC_W_PUBLISH) {
		unsigned i;

		for (i = 0; i < HC_SLOT_COUNT; i++) {
			if (st->slots[i].status == HC_SLOT_UNUSED ||
			    st->slots[i].status == HC_SLOT_RECLAIMED)
				return 1;
		}
		return 0;
	}
	return 1;
}

int
hc_state_terminal(const hc_state *st, unsigned readers)
{
	unsigned i;

	for (i = 0; i < readers; i++) {
		if (st->readers[i].phase != HC_R_DONE)
			return 0;
	}
	return st->writer.phase == HC_W_DONE;
}

int
hc_client_step(struct hc_domain *d, unsigned role)
{
	if (role < d->readers)
		reader_step(d, role);
	else if (role == d->readers)
		writer_step(d);
	else
		return -1;
	return 0;
}

/* Clear hazards and reclaim everything that is left after the run reached a
 * terminal state.  This is deliberately outside the witness: it cannot make
 * a previously observed error appear or disappear. */
void
hc_client_cleanup(struct hc_domain *d)
{
	unsigned i;

	d->suppress_latch = 1;
	for (i = 0; i < d->readers; i++)
		ck_hp_set_fence(&d->records[i], 0, NULL);
	ck_hp_purge(&d->records[d->readers]);
	d->suppress_latch = 0;
}

/* ---------------------------------------------------------------- */
/* Canonical state equality shared with explore.c and the tests.     */

int
hc_state_key_equal(const hc_state *a, const hc_state *b)
{
	unsigned i;

	/* Compare field by field so struct padding can never make two
	 * semantically identical states compare unequal (nor equal). */
	for (i = 0; i < HC_SLOT_COUNT; i++) {
		if (a->slots[i].status != b->slots[i].status ||
		    a->slots[i].generation != b->slots[i].generation)
			return 0;
	}
	if (a->root_slot != b->root_slot || a->gen_counter != b->gen_counter)
		return 0;
	for (i = 0; i < HC_MAX_READERS; i++) {
		const hc_reader_state *ra = &a->readers[i], *rb = &b->readers[i];

		if (ra->phase != rb->phase ||
		    ra->cand_slot != rb->cand_slot ||
		    ra->cand_gen != rb->cand_gen ||
		    ra->bound_gen != rb->bound_gen ||
		    ra->haz_slot != rb->haz_slot)
			return 0;
	}
	if (a->writer.phase != b->writer.phase ||
	    a->writer.round != b->writer.round ||
	    a->writer.saved_slot != b->writer.saved_slot ||
	    a->writer.npending != b->writer.npending)
		return 0;
	if (a->writer.npending != 0) {
		for (i = 0; i < a->writer.npending; i++) {
			if (a->writer.pending_slot[i] != b->writer.pending_slot[i] ||
			    a->writer.pending_gen[i] != b->writer.pending_gen[i])
				return 0;
		}
	}
	return 1;
}
