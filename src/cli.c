#include "cli.h"
#include "global.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Valid args Error Messages
 *
 * used during valid args:
 * PRINT_ERROR_OPEN_FILE
 * PRINT_ERROR_TRIM_REQUIRES
 * PRINT_ERROR_OVERLAY_REQUIRES
 * PRINT_ERROR_UNKNOWN_OPTION
 * PRINT_ERROR_MISSING_F_FLAG
 * PRINT_ERROR_F_REQUIRES_FILENAME  - either filename is missing or invalid filename? same diff I
 * think PRINT_ERROR_DURATION_FAILED      - probably when the duration is misformed input
 * */


int validargs(int argc, char *argv[], CLI_OPTIONS *args) {
  // I guess we're not checking for infinitely many options? haha

  // first pass validating -f and -h
  for (size_t i = 1; i < argc; i++) {
    if (i == 1 && strcmp(argv[i], "-f")) {
      if (i + 1 > argc) {
        return -1;
      } else if (argv[i + 1] == "\0" || !mp3file_exists(argv[i + 1])) {
      }
    } else if (strcmp(argv[i], "-h")) {
      args->options |= OPT_HELP;
      return 0;
    }
  }
  return 0;
}


bool mp3file_exists(const char *filename) {
  FILE *file = fopen(filename, "rb"); // check if file is readable.
  if (file && strcmp(strrchr(filename, '.'), ".mp3")) {
    fclose(file);
    return true;
  }
  return false;
}
