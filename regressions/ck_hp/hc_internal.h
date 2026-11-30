/*
 * Internal definitions shared by explore.c, client.c and monitor.c.
 *
 * Everything in this header is an implementation detail.  In particular,
 * hc_state is the *canonical* search state: it contains only slot indices,
 * generation numbers, owner positions and local client values.  It never
 * contains a host pointer, padding bytes, or the full schedule prefix.
 */
#ifndef HC_INTERNAL_H
#define HC_INTERNAL_H

#include <ck_hp.h>
#include <stddef.h>
#include <stdint.h>

#include "explore.h"

#define HC_SLOT_COUNT 4
#define HC_MAX_READERS 2
#define HC_MAX_ROLES 3		/* HC_MAX_READERS readers + 1 writer */
#define HC_MAX_PENDING 4
#define HC_SLOT_HISTORY 4	/* destroyed generations remembered per slot */

#define HC_NONE 0xFFu

enum {
	HC_SLOT_UNUSED = 0,
	HC_SLOT_ALIVE = 1,
	HC_SLOT_RECLAIMED = 2
};

/* Next action of a reader.  Numbering is part of the canonical key. */
enum {
	HC_R_LOAD = 0,
	HC_R_PUBLISH,
	HC_R_RECHECK,
	HC_R_USE,
	HC_R_CLEAR_POST,
	HC_R_CLEAR_PRE,
	HC_R_DONE
};

/* Next action of the single writer. */
enum {
	HC_W_UNLINK = 0,
	HC_W_RETIRE,
	HC_W_SCAN,
	HC_W_PUBLISH,
	HC_W_DONE
};

/* One physical pool slot.  Index in this array is the only identity ever
 * exposed by the model; host addresses never reach hc_state. */
struct hc_slot {
	ck_hp_hazard_t hazard;	/* real intrusive hazard node, retired by CK */
	unsigned payload;
	unsigned generation;	/* generation of the object stored here */
	unsigned constructed;
	unsigned alive;
};

typedef struct {
	uint8_t status;		/* HC_SLOT_UNUSED / ALIVE / RECLAIMED */
	uint8_t generation;
} hc_slot_state;

typedef struct {
	uint8_t phase;
	uint8_t cand_slot;	/* address selected by LOAD */
	uint8_t cand_gen;	/* generation observed by LOAD */
	uint8_t bound_gen;	/* generation accepted by RECHECK / faulty binding */
	uint8_t haz_slot;	/* slot currently in the CK hazard pointer */
} hc_reader_state;

typedef struct {
	uint8_t phase;
	uint8_t round;
	uint8_t saved_slot;	/* unlinked object waiting to be retired */
	uint8_t npending;	/* writer-retired objects still on CK pending */
	/* Retire order as observed at the owner: [0] is the most recent
	 * push (CK's stack head), exactly as ck_hp_reclaim will walk it. */
	uint8_t pending_slot[HC_MAX_PENDING];
	uint8_t pending_gen[HC_MAX_PENDING];
} hc_writer_state;

typedef struct {
	hc_slot_state slots[HC_SLOT_COUNT];
	uint8_t root_slot;	/* HC_NONE when the published root is NULL */
	uint8_t gen_counter;	/* generation of the most recent construction */
	hc_reader_state readers[HC_MAX_READERS];
	hc_writer_state writer;
} hc_state;

struct hc_domain {
	void *self_raw;		/* allocation handle for aligned pool storage */

	ck_hp_t hp;
	ck_hp_record_t records[HC_MAX_ROLES];
	void *hazard_slots[HC_MAX_ROLES][1];
	struct hc_slot pool[HC_SLOT_COUNT];
	void *root;

	hc_state st;
	unsigned readers, rounds, republish;
	hc_mode mode;

	/* Independent monitor bookkeeping (not part of hc_state). */
	unsigned destroyed_gen[HC_SLOT_COUNT][HC_SLOT_HISTORY];
	unsigned ndestroyed[HC_SLOT_COUNT];
	unsigned double_destroy;

	/* Violation latched by a client step or by the real destructor. */
	hc_violation violation;
	unsigned viol_slot, viol_expected, viol_actual;
	unsigned last_payload;
	unsigned suppress_latch;
};

/* monitor.c */
void hc_destroy_cb(void *);
void hc_monitor_begin(struct hc_domain *);
void hc_monitor_end(void);
void hc_monitor_reset(struct hc_domain *);
void hc_monitor_latch(struct hc_domain *, hc_violation, unsigned, unsigned, unsigned);
int hc_monitor_construct(struct hc_domain *, unsigned slot);
unsigned hc_monitor_bind(struct hc_domain *, unsigned slot);
int hc_monitor_use(struct hc_domain *, unsigned slot, unsigned bound,
		   hc_violation *violation, unsigned *expected, unsigned *actual);

/* client.c */
struct hc_domain *hc_domain_create(const hc_config *);
void hc_domain_destroy(struct hc_domain *);
int hc_client_runnable(const hc_state *, unsigned readers, unsigned role);
int hc_state_terminal(const hc_state *, unsigned readers);
int hc_client_step(struct hc_domain *, unsigned role);
void hc_client_cleanup(struct hc_domain *);

/* explore.c, exposed only so the regression tests can inspect canonical
 * state / retire order directly.  It is not part of the public contract. */
int hc_config_valid(const hc_config *);
hc_status hc_debug_execute(const hc_config *, const uint8_t *, size_t,
			   hc_state *, hc_report *);
int hc_state_key_equal(const hc_state *, const hc_state *);

#endif /* HC_INTERNAL_H */