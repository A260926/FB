#ifndef CONTIGUOUS_MODE_CONTRACT_H
#define CONTIGUOUS_MODE_CONTRACT_H
#include <yara/scanner.h>
/* Also declare this public API in libyara/include/yara/scanner.h. */
int yr_scanner_set_contiguous_mode(YR_SCANNER* scanner, uint32_t max_states);
#endif
