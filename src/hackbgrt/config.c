#include <grub/misc.h>
#include <grub/mm.h>
#include <grub/random.h>
#include <grub/safemath.h>
#include "config.h"

static grub_err_t
parse_number (const char *str, int *out)
{
  const char *end;
  unsigned long n = grub_strtoul (str, &end, 10);

  if (!grub_isdigit (*str) || *end || grub_errno || n > GRUB_INT_MAX)
    return grub_error (GRUB_ERR_BAD_ARGUMENT, "invalid number '%s'", str);
  *out = n;
  return GRUB_ERR_NONE;
}

static grub_err_t
parse_coordinate (const char *value, int *out)
{
  if (grub_strcmp (value, "center") == 0)
    *out = HACKBGRT_COORD_AUTO;
  else if (grub_strcmp (value, "keep") == 0)
    *out = HACKBGRT_COORD_KEEP;
  else
    return parse_number (value, out);
  return GRUB_ERR_NONE;
}

static grub_err_t
parse_option (char *option, const char *esp, grub_uint32_t *total,
              struct hackbgrt_config *config)
{
  const char *image = NULL, *x = NULL, *y = NULL, *weight = NULL;
  struct hackbgrt_config candidate = { 0 };
  int w = 1;

  while (option)
    {
      char *next = grub_strchr (option, ',');
      if (next)
        *next++ = '\0';
      char *value = grub_strchr (option, '=');
      if (value == NULL || !value[1])
        return grub_error (GRUB_ERR_BAD_ARGUMENT, "expected key=value in '%s'", option);
      *value++ = '\0';
      if (grub_strcmp (option, "image") == 0 && !image)
        image = value;
      else if (grub_strcmp (option, "x") == 0 && !x)
        x = value;
      else if (grub_strcmp (option, "y") == 0 && !y)
        y = value;
      else if (grub_strcmp (option, "weight") == 0 && !weight)
        weight = value;
      else
        return grub_error (GRUB_ERR_BAD_ARGUMENT, "unknown or duplicate key '%s'", option);
      option = next;
    }

  if (image && image[0] == '/')
    candidate.action = HACKBGRT_REPLACE;
  else if (image && grub_strcmp (image, "keep") == 0)
    candidate.action = HACKBGRT_KEEP;
  else if (image && grub_strcmp (image, "remove") == 0)
    candidate.action = HACKBGRT_REMOVE;
  else
    return grub_error (GRUB_ERR_BAD_ARGUMENT, "expected image=/path, image=keep or image=remove");

  candidate.x = candidate.y = candidate.action == HACKBGRT_KEEP ? HACKBGRT_COORD_KEEP : HACKBGRT_COORD_AUTO;
  if ((x && parse_coordinate (x, &candidate.x)) || (y && parse_coordinate (y, &candidate.y)) ||
      (weight && parse_number (weight, &w)))
    return grub_errno;
  if (w == 0)
    return GRUB_ERR_NONE;

  grub_uint32_t previous = *total;
  if (grub_add (previous, w, total))
    return grub_error (GRUB_ERR_BAD_ARGUMENT, "sum of image weights is too large");
  if (previous != 0)
    {
      grub_uint32_t random;
      if (grub_crypto_get_random (&random, sizeof (random)))
        return grub_errno;
      if (((grub_uint64_t) random * *total >> 32) >= (unsigned) w)
        return GRUB_ERR_NONE;
    }
  if (candidate.action == HACKBGRT_REPLACE)
    {
      candidate.image_path = grub_xasprintf ("%s%s", esp, image);
      if (!candidate.image_path)
        return grub_errno;
    }
  grub_free (config->image_path);
  *config = candidate;
  return GRUB_ERR_NONE;
}

grub_err_t
hackbgrt_read_config (const char *esp, int argc, char **argv, struct hackbgrt_config *config)
{
  grub_uint32_t total = 0;
  for (int i = 0; i < argc; i++)
    {
      char *option = grub_strdup (argv[i]);
      if (!option)
        return grub_errno;
      grub_err_t err = parse_option (option, esp, &total, config);
      grub_free (option);
      if (err)
        return err;
    }
  if (total == 0)
    return grub_error (GRUB_ERR_BAD_ARGUMENT, "at least one image must have a positive weight");
  return GRUB_ERR_NONE;
}
