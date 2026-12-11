/*
 * Copyright (C) 2026 Lexbor contributors
 *
 * Matches a few positional selectors against generated pages whose lists
 * and tables have many siblings, at two sizes, and prints the time.
 *
 * Usage: long_siblings [rows]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <lexbor/html/html.h>
#include <lexbor/css/css.h>
#include <lexbor/selectors/selectors.h>


static const char *selectors_src[] = {
    "tbody > tr:nth-child(even) > td:first-child",
    "ul > li:nth-of-type(3n+1)",
};


static lxb_status_t
count_cb(lxb_dom_node_t *node, lxb_css_selector_specificity_t spec, void *ctx)
{
    (*(size_t *) ctx)++;

    return LXB_STATUS_OK;
}

static char *
build_page(size_t rows, size_t *out_len)
{
    size_t i, cap, len;
    char *buf;

    cap = rows * 160 + 256;
    buf = malloc(cap);
    if (buf == NULL) {
        return NULL;
    }

    len = (size_t) snprintf(buf, cap, "<html><body><table><tbody>");

    for (i = 0; i < rows; i++) {
        len += (size_t) snprintf(buf + len, cap - len,
                                 "<tr><td>%zu</td><td>x</td></tr>\n", i);
    }

    len += (size_t) snprintf(buf + len, cap - len, "</tbody></table><ul>");

    for (i = 0; i < rows; i++) {
        len += (size_t) snprintf(buf + len, cap - len,
                                 (i % 5 == 0) ? "<hr>\n" : "<li>%zu</li>\n", i);
    }

    len += (size_t) snprintf(buf + len, cap - len, "</ul></body></html>");

    *out_len = len;

    return buf;
}

static double
now_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);

    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static int
run(size_t rows)
{
    char *html;
    size_t i, len, count;
    double t0, t1;
    lxb_status_t status;
    lxb_dom_node_t *root;
    lxb_html_document_t *document;
    lxb_css_parser_t *parser;
    lxb_selectors_t *selectors;
    lxb_css_selector_list_t *list;

    html = build_page(rows, &len);
    if (html == NULL) {
        return EXIT_FAILURE;
    }

    document = lxb_html_document_create();
    status = lxb_html_document_parse(document, (const lxb_char_t *) html, len);
    if (status != LXB_STATUS_OK) {
        return EXIT_FAILURE;
    }

    parser = lxb_css_parser_create();
    status = lxb_css_parser_init(parser, NULL);
    if (status != LXB_STATUS_OK) {
        return EXIT_FAILURE;
    }

    selectors = lxb_selectors_create();
    status = lxb_selectors_init(selectors);
    if (status != LXB_STATUS_OK) {
        return EXIT_FAILURE;
    }

    root = lxb_dom_interface_node(document);

    for (i = 0; i < sizeof(selectors_src) / sizeof(selectors_src[0]); i++) {
        list = lxb_css_selectors_parse(parser,
                                       (const lxb_char_t *) selectors_src[i],
                                       strlen(selectors_src[i]));
        if (parser->status != LXB_STATUS_OK) {
            return EXIT_FAILURE;
        }

        count = 0;
        t0 = now_ms();
        status = lxb_selectors_find(selectors, root, list, count_cb, &count);
        t1 = now_ms();

        if (status != LXB_STATUS_OK) {
            return EXIT_FAILURE;
        }

        printf("rows=%-7zu %-46s matched=%-7zu %9.2f ms\n",
               rows, selectors_src[i], count, t1 - t0);

        lxb_css_selector_list_destroy_memory(list);
    }

    lxb_selectors_destroy(selectors, true);
    lxb_css_parser_destroy(parser, true);
    lxb_html_document_destroy(document);
    free(html);

    return EXIT_SUCCESS;
}

int
main(int argc, const char *argv[])
{
    size_t rows = 3000;

    if (argc > 1) {
        rows = (size_t) strtoul(argv[1], NULL, 10);
    }

    if (run(rows) != EXIT_SUCCESS || run(rows * 2) != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
