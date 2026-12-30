#ifndef CLI_H
#define CLI_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
  uint8_t options;

  const char *input_file;
  const char *output_file;
  const char *overlay_file;

  double trim_start;
  double trim_end;
  double overlay_start;

  bool has_overlay_start;
} CLI_OPTIONS;

enum cli_flags {
  OPT_SUMMARY = 1U << 0,
  OPT_INFO    = 1U << 1,
  OPT_TAGS    = 1U << 2,
  OPT_LENGTH  = 1U << 3,
  OPT_PLAY    = 1U << 4,
  OPT_CUT     = 1U << 5,
  OPT_MIX     = 1U << 6,
  OPT_HELP    = 1U << 7,
};

int validargs(int argc, char *argv[], CLI_OPTIONS *options);

#endif // !CLI_H
