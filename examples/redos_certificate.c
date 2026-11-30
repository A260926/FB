/*************************************************
*       PCRE2 ReDoS certificate analysis        *
*************************************************/

/* End-to-end demonstration of the ReDoS certificate library on three locally
synthesized patterns:

  1. an exponentially ambiguous pattern that must yield a verifiable witness;
  2. a finite-ambiguity pattern that must NOT be certified;
  3. a pattern with an all-byte accepting bypass that must NOT be certified.

Nothing connects to a service and no wall-clock timing is used.  The exact
output line is:

  REDOS_EXAMPLE certificate=verified finite=not_certified \
               accepting_bypass=not_certified
*/

#define PCRE2_CODE_UNIT_WIDTH 8
#include "pcre2.h"
#include "pcre2_redos.h"

#include <stdio.h>
#include <string.h>

#define EXAMPLE_OPTIONS \
  (PCRE2_NO_AUTO_POSSESS | PCRE2_NO_START_OPTIMIZE | PCRE2_DOTALL)
#define EXAMPLE_BUDGET 2000000u

static pcre2_code *compile_local(const char *pattern)
{
  int error;
  PCRE2_SIZE offset;
  return pcre2_compile((PCRE2_SPTR)pattern, PCRE2_ZERO_TERMINATED,
    EXAMPLE_OPTIONS, &error, &offset, NULL);
}

/* Try to obtain and independently verify a certificate.  Returns 1 when a
verified witness exists, 0 when the pattern cannot be certified (which is a
valid "not proven vulnerable" outcome, never a safety claim). */

static int certified(const char *pattern)
{
  pcre2_code *re = compile_local(pattern);
  pcre2_redos_certificate *cert = NULL;
  int result = 0;
  int rc;

  if (re == NULL) return 0;
  rc = pcre2_redos_find(re, EXAMPLE_BUDGET, &cert);
  if (rc == PCRE2_REDOS_WITNESS && cert != NULL)
    result = (pcre2_redos_verify(re, cert) == 1);
  pcre2_redos_free(cert);
  pcre2_code_free(re);
  return result;
}

int main(void)
{
  static const char *witness_pattern = "\\A(a|aa)+\\z";
  static const char *finite_pattern = "\\A(?:a|aa)\\z";
  static const char *bypass_pattern =
    "\\A(?:(a|aa)+|[\\x00-\\xff]*)\\z";

  int witness_ok = certified(witness_pattern);
  int finite_not_certified = !certified(finite_pattern);
  int bypass_not_certified = !certified(bypass_pattern);

  if (!witness_ok || !finite_not_certified || !bypass_not_certified)
    {
    fprintf(stderr,
      "redos example: unexpected analysis outcome "
      "(witness=%d finite_not_certified=%d bypass_not_certified=%d)\n",
      witness_ok, finite_not_certified, bypass_not_certified);
    return 1;
    }

  printf("REDOS_EXAMPLE certificate=verified finite=not_certified "
         "accepting_bypass=not_certified\n");
  return 0;
}
