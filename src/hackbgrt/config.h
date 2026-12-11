#pragma once

#include <grub/err.h>

enum hackbgrt_action
{
  HACKBGRT_KEEP,
  HACKBGRT_REPLACE,
  HACKBGRT_REMOVE
};

enum hackbgrt_coordinate
{
  HACKBGRT_COORD_AUTO = -1,
  HACKBGRT_COORD_KEEP = -2
};

struct hackbgrt_config
{
  enum hackbgrt_action action;
  char *image_path;
  int x, y;
};

grub_err_t hackbgrt_read_config (const char *esp, int argc, char **argv,
                                 struct hackbgrt_config *config);
