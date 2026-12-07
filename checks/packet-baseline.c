#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "terminal/parse.h"
#include "terminal/key.h"
int main(void) {
 KeyCode key=KEY_NONE;
 const char *normal="\033[97;5u";
 assert(term_parse_sequence(normal,strlen(normal),&key)==(ssize_t)strlen(normal));
 assert(key==(MOD_CTRL|'a'));
 printf("NORMAL_CTRL_A key=%u\n",(unsigned)key);
 const char *scalar="\033[97;1;233u";
 assert(term_parse_sequence(scalar,strlen(scalar),&key)==(ssize_t)strlen(scalar));
 assert(key=='a');
 printf("EXISTING_ASSOCIATED_SCALAR key=%u text_not_delivered=1\n",(unsigned)key);
 const char *many="\033[0;1;101:769u";
 assert(term_parse_sequence(many,strlen(many),&key)==(ssize_t)strlen(many));
 assert(key==KEY_IGNORE);
 printf("EXISTING_ASSOCIATED_MULTI ignored=%u\n",(unsigned)key);
 return 0;
}
