/*
 * main.c - thin process entry point for the abi-fuzz CLI.  All logic
 * lives in cli.c (af_cli_main) so the contract test runner can link the
 * same implementation into its own driver.
 */
#include "abi_fuzz.h"

int main(int argc, char **argv)
{
    return af_cli_main(argc, argv);
}
