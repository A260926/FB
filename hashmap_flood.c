// Copyright 2026. Use of this source code is governed by an MIT-style
// license that can be found in the LICENSE file.

#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "hashmap_flood.h"

// The flood backing store is an AVL tree ordered by the map's strict total
// order compare callback. Every operation visits O(log(n+1)) nodes and
// rebalancing only relinks nodes: element records never move between nodes
// except for the single elsize-byte copy performed by set/delete.

#define FLOOD_ITER_STACK_CAP 256

struct flood_node {
    struct flood_node *left;
    struct flood_node *right;
    size_t height;
    unsigned char data[];
};

struct flood_index {
    struct flood_node *root;
    size_t work;       // cumulative node visits during searches
    size_t rotations;  // cumulative AVL rotations
    void *(*malloc_fn)(size_t);
    void (*free_fn)(void *);
    struct flood_node *itstack[FLOOD_ITER_STACK_CAP];
    size_t ittop;
};

static size_t node_height(const struct flood_node *n) {
    return n ? n->height : 0;
}

static size_t size_max(size_t a, size_t b) {
    return a > b ? a : b;
}

static void node_refresh(struct flood_node *n) {
    n->height = 1 + size_max(node_height(n->left), node_height(n->right));
}

static int node_balance(const struct flood_node *n) {
    if (!n) return 0;
    return (int)node_height(n->left) - (int)node_height(n->right);
}

static void *node_data(struct flood_node *n) {
    return n->data;
}

static struct flood_node *node_alloc(struct flood_index *f,
                                    const void *item, size_t elsize) {
    struct flood_node *n = f->malloc_fn(sizeof(struct flood_node) + elsize);
    if (!n) return NULL;
    n->left = NULL;
    n->right = NULL;
    n->height = 1;
    memcpy(n->data, item, elsize);
    return n;
}

static struct flood_node *rotate_right(struct flood_index *f,
                                      struct flood_node *y) {
    struct flood_node *x = y->left;
    y->left = x->right;
    x->right = y;
    node_refresh(y);
    node_refresh(x);
    f->rotations++;
    return x;
}

static struct flood_node *rotate_left(struct flood_index *f,
                                     struct flood_node *x) {
    struct flood_node *y = x->right;
    x->right = y->left;
    y->left = x;
    node_refresh(x);
    node_refresh(y);
    f->rotations++;
    return y;
}

// Rebalances n after a child subtree changed. Returns the new subtree root.
static struct flood_node *node_rebalance(struct flood_index *f,
                                         struct flood_node *n) {
    node_refresh(n);
    int b = node_balance(n);
    if (b > 1) {
        if (node_balance(n->left) < 0) {
            n->left = rotate_left(f, n->left);
        }
        return rotate_right(f, n);
    }
    if (b < -1) {
        if (node_balance(n->right) > 0) {
            n->right = rotate_right(f, n->right);
        }
        return rotate_left(f, n);
    }
    return n;
}

struct flood_index *flood_index_new(void *(*malloc_fn)(size_t),
                                  void (*free_fn)(void *)) {
    if (!malloc_fn || !free_fn) return NULL;
    struct flood_index *f = malloc_fn(sizeof(struct flood_index));
    if (!f) return NULL;
    memset(f, 0, sizeof(*f));
    f->malloc_fn = malloc_fn;
    f->free_fn = free_fn;
    return f;
}

static void destroy_nodes(struct flood_index *f, struct flood_node *n,
                         size_t elsize, void (*elfree)(void *item)) {
    if (!n) return;
    destroy_nodes(f, n->left, elsize, elfree);
    destroy_nodes(f, n->right, elsize, elfree);
    if (elfree) elfree(node_data(n));
    f->free_fn(n);
}

void flood_destroy(struct flood_index *f, size_t elsize,
                  void (*elfree)(void *item)) {
    if (!f) return;
    destroy_nodes(f, f->root, elsize, elfree);
    f->free_fn(f);
}

const void *flood_get(const struct flood_index *f, const void *key,
                     flood_compare_fn compare, void *udata) {
    const struct flood_node *n = f->root;
    while (n) {
        int c = compare(key, n->data, udata);
        if (c == 0) return n->data;
        n = c < 0 ? n->left : n->right;
    }
    return NULL;
}

// Recursive set. *mode is one of FLOOD_OK_NEW/FLOOD_OK_REPLACED on success
// and FLOOD_OOM when the leaf node allocation failed. On OOM the returned
// subtree root is the unchanged, consistent subtree.
static struct flood_node *set_rec(struct flood_index *f,
                                 struct flood_node *node, const void *item,
                                 size_t elsize, flood_compare_fn compare,
                                 void *udata, void *spare, int *mode) {
    if (!node) {
        struct flood_node *n = node_alloc(f, item, elsize);
        if (!n) {
            *mode = FLOOD_OOM;
            return NULL;
        }
        *mode = FLOOD_OK_NEW;
        return n;
    }
    f->work++;
    int c = compare(item, node->data, udata);
    if (c == 0) {
        if (spare) memcpy(spare, node->data, elsize);
        memcpy(node->data, item, elsize);
        *mode = FLOOD_OK_REPLACED;
        return node;
    }
    if (c < 0) {
        node->left = set_rec(f, node->left, item, elsize, compare, udata,
                             spare, mode);
    } else {
        node->right = set_rec(f, node->right, item, elsize, compare, udata,
                              spare, mode);
    }
    if (*mode == FLOOD_OOM) return node;
    return node_rebalance(f, node);
}

enum flood_set_result flood_set(struct flood_index *f, const void *item,
                               size_t elsize, flood_compare_fn compare,
                               void *udata, void *spare) {
    int mode = FLOOD_OK_NEW;
    f->root = set_rec(f, f->root, item, elsize, compare, udata, spare, &mode);
    return (enum flood_set_result)mode;
}

int flood_insert(struct flood_index *f, const void *item, size_t elsize,
                 flood_compare_fn compare, void *udata) {
    int mode = FLOOD_OK_NEW;
    f->root = set_rec(f, f->root, item, elsize, compare, udata, NULL, &mode);
    return mode == FLOOD_OOM ? -1 : 0;
}

// Removes the leftmost node of the subtree rooted at *parent_slot-like
// direct handling below; returns the replacement root for the subtree.
static struct flood_node *delete_rec(struct flood_index *f,
                                    struct flood_node *node, const void *key,
                                    size_t elsize, flood_compare_fn compare,
                                    void *udata, void *spare, int *found) {
    if (!node) {
        *found = 0;
        return NULL;
    }
    f->work++;
    int c = compare(key, node->data, udata);
    if (c == 0) {
        *found = 1;
        memcpy(spare, node->data, elsize);
        if (!node->left) {
            struct flood_node *r = node->right;
            f->free_fn(node);
            return r;
        }
        if (!node->right) {
            struct flood_node *l = node->left;
            f->free_fn(node);
            return l;
        }
        // Two children: replace this record with the in-order successor's
        // record, then unlink the successor node. Element bytes move once
        // (successor record into this node); no records are scanned.
        struct flood_node *parent = node;
        struct flood_node *succ = node->right;
        f->work++;
        while (succ->left) {
            f->work++;
            parent = succ;
            succ = succ->left;
        }
        memcpy(node->data, succ->data, elsize);
        if (parent == node) {
            node->right = succ->right;
        } else {
            parent->left = succ->right;
        }
        f->free_fn(succ);
        return node_rebalance(f, node);
    }
    if (c < 0) {
        node->left = delete_rec(f, node->left, key, elsize, compare, udata,
                                 spare, found);
    } else {
        node->right = delete_rec(f, node->right, key, elsize, compare, udata,
                                 spare, found);
    }
    return node_rebalance(f, node);
}

const void *flood_delete(struct flood_index *f, const void *key,
                        size_t elsize, flood_compare_fn compare,
                        void *udata, void *spare) {
    int found = 0;
    f->root = delete_rec(f, f->root, key, elsize, compare, udata, spare,
                         &found);
    return found ? spare : NULL;
}

static bool scan_rec(const struct flood_node *n,
                    bool (*iter)(const void *item, void *udata),
                    void *udata) {
    if (!n) return true;
    if (!scan_rec(n->left, iter, udata)) return false;
    if (!iter(n->data, udata)) return false;
    return scan_rec(n->right, iter, udata);
}

bool flood_scan(const struct flood_index *f,
                bool (*iter)(const void *item, void *udata), void *udata) {
    return scan_rec(f->root, iter, udata);
}

bool flood_iter_next(struct flood_index *f, size_t *cursor, void **item,
                     size_t elsize) {
    (void)elsize;
    if (*cursor == 0) {
        f->ittop = 0;
        struct flood_node *n = f->root;
        while (n) {
            if (f->ittop < FLOOD_ITER_STACK_CAP) {
                f->itstack[f->ittop++] = n;
            }
            n = n->left;
        }
    }
    if (f->ittop == 0) return false;
    struct flood_node *n = f->itstack[--f->ittop];
    *item = node_data(n);
    (*cursor)++;
    n = n->right;
    while (n) {
        if (f->ittop < FLOOD_ITER_STACK_CAP) {
            f->itstack[f->ittop++] = n;
        }
        n = n->left;
    }
    return true;
}

size_t flood_height(const struct flood_index *f) {
    return node_height(f->root);
}

size_t flood_work(const struct flood_index *f) {
    return f->work;
}

size_t flood_rotations(const struct flood_index *f) {
    return f->rotations;
}
