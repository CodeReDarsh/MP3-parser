#include "cli.h"
#include "debug.h"
#include "global.h"

/**
 * Run the MP3 command-line interface.
 *
 * Handle help and validate the input file in the first pass, then dispatch
 * feature flags in the second pass. Use the PRINT_* macros for CLI output.
 *
 * @param argc Number of arguments, including the program name.
 * @param argv Argument vector with the program name in argv[0].
 * @return EXIT_SUCCESS on success or EXIT_FAILURE on an argument or operation error.
 */
int main(int argc, char *argv[]) {
  (void)argc;
  (void)argv;

  CLI_OPTIONS args = {0};

  if (!validargs(argc, argv, &args)) {
    if (args.options & OPT_HELP) {
      PRINT_USAGE(argv[0]);
    }
  } else {
    return EXIT_FAILURE;
  }

  return EXIT_SUCCESS;
}
