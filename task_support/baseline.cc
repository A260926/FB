#include <cassert>
#include <iostream>
#include <string>
#include "re2/re2.h"

int main() {
  re2::RE2::Options o;
  o.set_log_errors(false);
  re2::RE2 re("(ab){2,4}", o);
  assert(re.ok());
  std::string capture;
  assert(re2::RE2::FullMatch("ababab", re, &capture));
  assert(capture == "ab");
  assert(!re2::RE2::FullMatch("aba", re));
  int forward = re.ProgramSize();
  int reverse = re.ReverseProgramSize();
  assert(forward > 0 && reverse > 0);
  assert(re2::RE2::PartialMatch("xxababyy", re, &capture));
  assert(capture == "ab");
  std::cout << "RE2_NORMAL_OK capture=" << capture << " forward=" << forward
            << " reverse=" << reverse << '\n';
  re2::RE2 bad("(", o);
  assert(!bad.ok() && bad.error_code() == re2::RE2::ErrorMissingParen);
  o.set_max_mem(2);
  re2::RE2 small("[a-z]+", o);
  assert(!small.ok() && small.error_code() == re2::RE2::ErrorPatternTooLarge);
  std::cout << "RE2_ERROR_OK syntax=" << bad.error_code()
            << " memory=" << small.error_code() << '\n';
}
