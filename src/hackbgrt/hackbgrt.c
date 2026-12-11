#include <grub/command.h>
#include <grub/dl.h>
#include <grub/efi/efi.h>
#include <grub/efi/graphics_output.h>
#include <grub/file.h>
#include <grub/i18n.h>
#include <grub/misc.h>
#include <grub/mm.h>
#include <grub/safemath.h>
#include <grub/video.h>
#include "config.h"
#include "types.h"

GRUB_MOD_LICENSE ("GPLv3+");

static grub_guid_t acpi20_guid = GRUB_EFI_ACPI_20_TABLE_GUID;

/* The published tables and image must outlive the module. Only reclaim our
   previous allocations after successfully switching away from that RSDP. */
static struct grub_acpi_rsdp_v20 *published_rsdp;
static struct xsdt *published_xsdt;
static struct grub_acpi_bgrt *published_bgrt;
static struct bitmap_header *published_image;

static void *
efi_alloc (grub_efi_memory_type_t type, grub_size_t size)
{
  void *p;
  if (grub_efi_system_table->boot_services->allocate_pool (type, size, &p) != GRUB_EFI_SUCCESS)
    {
      grub_error (GRUB_ERR_OUT_OF_MEMORY, "cannot allocate EFI memory for boot logo");
      return NULL;
    }
  return p;
}

static void
efi_free (void *p)
{
  if (p)
    grub_efi_system_table->boot_services->free_pool (p);
}

static grub_uint32_t
bitmap_height (const struct bitmap_header *bmp)
{
  return bmp->height < 0 ? -(grub_int64_t) bmp->height : bmp->height;
}

static struct bitmap_header *
load_bmp (const char *path)
{
  struct bitmap_header hdr, *bmp = NULL;
  grub_file_t file = grub_file_open (path, GRUB_FILE_TYPE_PIXMAP);
  grub_uint32_t stride, pixels, end;
  if (!file)
    return NULL;

  if (grub_file_read (file, &hdr, sizeof (hdr)) != sizeof (hdr) ||
      grub_memcmp (&hdr.signature, "BM", 2) || hdr.pixel_data_offset != sizeof (hdr) ||
      hdr.dib_header_size != 40 || hdr.planes != 1 || hdr.bpp != 24 || hdr.compression ||
      hdr.width <= 0 || !hdr.height || hdr.palette_colors || hdr.important_colors ||
      grub_mul (hdr.width, 3U, &stride) || grub_add (stride, 3U, &stride) ||
      grub_mul (stride & ~3U, bitmap_height (&hdr), &pixels) ||
      grub_add (sizeof (hdr), pixels, &end) || end > hdr.size ||
      (hdr.data_size && hdr.data_size != pixels) || hdr.size > grub_file_size (file) ||
      hdr.size - sizeof (hdr) > GRUB_SSIZE_MAX)
    {
      grub_error (GRUB_ERR_BAD_FILE_TYPE, "invalid 24-bit BMP '%s'", path);
      goto out;
    }
  bmp = efi_alloc (GRUB_EFI_BOOT_SERVICES_DATA, hdr.size);
  if (bmp)
    {
      *bmp = hdr;
      grub_size_t rest = hdr.size - sizeof (hdr);
      if (grub_file_read (file, bmp + 1, rest) != (grub_ssize_t) rest)
        {
          grub_error (GRUB_ERR_READ_ERROR, "incomplete BMP '%s'", path);
          efi_free (bmp);
          bmp = NULL;
        }
    }
out:
  grub_file_close (file);
  return bmp;
}

static void *
physical_ptr (grub_uint64_t address)
{
  grub_addr_t ptr;
  return grub_cast (address, &ptr) ? NULL : (void *) ptr;
}

static int
is_bgrt (grub_uint64_t address)
{
  struct grub_acpi_table_header *hdr = physical_ptr (address);
  return hdr && grub_memcmp (hdr->signature, "BGRT", 4) == 0;
}

static grub_uint32_t
coordinate (int value, grub_int64_t automatic, grub_uint32_t native)
{
  if (value == HACKBGRT_COORD_KEEP)
    return native;
  if (value == HACKBGRT_COORD_AUTO)
    return grub_min (grub_max (automatic, 0), GRUB_UINT_MAX);
  return value;
}

static int
get_screen_size (grub_uint32_t *width, grub_uint32_t *height)
{
  static grub_guid_t gop_guid = GRUB_EFI_GOP_GUID;
  struct grub_efi_gop *gop;
  struct grub_video_mode_info mode;

  /* The firmware console can still report its initial mode after gfxterm
     has selected a different framebuffer on another GOP handle. */
  if (grub_video_get_driver_id () != GRUB_VIDEO_DRIVER_NONE)
    {
      if (grub_video_get_info (&mode) == GRUB_ERR_NONE
          && !(mode.mode_type & GRUB_VIDEO_MODE_TYPE_PURE_TEXT)
          && mode.width && mode.height)
        {
          *width = mode.width;
          *height = mode.height;
          return 1;
        }
      grub_errno = GRUB_ERR_NONE;
    }

  gop = grub_efi_open_protocol (grub_efi_system_table->console_out_handler,
                                &gop_guid, GRUB_EFI_OPEN_PROTOCOL_GET_PROTOCOL);
  if (!gop || !gop->mode || !gop->mode->info)
    gop = grub_efi_locate_protocol (&gop_guid, NULL);
  if (!gop || !gop->mode || !gop->mode->info)
    return 0;
  *width = gop->mode->info->width;
  *height = gop->mode->info->height;
  return *width && *height;
}

static void
set_position (struct grub_acpi_bgrt *table, const struct hackbgrt_config *config,
              const struct bitmap_header *bmp, const struct grub_acpi_bgrt *old)
{
  grub_int64_t x = 0, y = 0;
  grub_uint32_t old_x = old ? old->image_offset_x : 0, old_y = old ? old->image_offset_y : 0;
  if (config->x == HACKBGRT_COORD_AUTO || config->y == HACKBGRT_COORD_AUTO)
    {
      grub_uint32_t width, height;
      if (get_screen_size (&width, &height))
        {
          /* Match HackBGRT's placement around the upper third of the screen. */
          x = ((grub_int64_t) width - bmp->width) / 2;
          grub_uint32_t area = grub_divmod64 ((grub_uint64_t) height * 2, 3, NULL);
          y = ((grub_int64_t) area - bitmap_height (bmp)) / 2;
        }
      else if (old)
        {
          struct bitmap_header *native = physical_ptr (old->image_address);
          if (native)
            {
              x = old_x + ((grub_int64_t) native->width - bmp->width) / 2;
              y = old_y + ((grub_int64_t) bitmap_height (native) - bitmap_height (bmp)) / 2;
            }
        }
    }
  table->image_offset_x = coordinate (config->x, x, old_x);
  table->image_offset_y = coordinate (config->y, y, old_y);
}

static grub_err_t
update_bgrt (const struct hackbgrt_config *config)
{
  struct grub_acpi_rsdp_v20 *rsdp = grub_efi_find_configuration_table (&acpi20_guid);
  struct grub_acpi_rsdp_v20 *new_rsdp = NULL;
  struct xsdt *xsdt, *new_xsdt = NULL;
  struct grub_acpi_bgrt *old = NULL, *table = NULL;
  struct bitmap_header *image = NULL, *bmp = NULL;
  grub_uint32_t count, used = 0, length;
  int found = 0;

  if (!rsdp && config->action != HACKBGRT_REPLACE)
    return GRUB_ERR_NONE;
  if (!rsdp || grub_memcmp (rsdp->rsdpv1.signature, GRUB_RSDP_SIGNATURE, 8) ||
      rsdp->rsdpv1.revision < 2 || rsdp->length < sizeof (*rsdp) ||
      grub_byte_checksum (rsdp, sizeof (rsdp->rsdpv1)) || grub_byte_checksum (rsdp, rsdp->length))
    return grub_error (GRUB_ERR_BAD_DEVICE, "missing or invalid ACPI 2.0 RSDP");
  xsdt = physical_ptr (rsdp->xsdt_addr);
  if (!xsdt || grub_memcmp (xsdt->header.signature, "XSDT", 4) ||
      xsdt->header.length < sizeof (*xsdt) || (xsdt->header.length - sizeof (*xsdt)) % 8 ||
      grub_byte_checksum (xsdt, xsdt->header.length))
    return grub_error (GRUB_ERR_BAD_DEVICE, "missing or invalid XSDT");

  count = (xsdt->header.length - sizeof (*xsdt)) / sizeof (xsdt->entries[0]);
  for (grub_uint32_t i = 0; i < count; i++)
    if (is_bgrt (xsdt->entries[i]))
      {
        struct grub_acpi_bgrt *entry = physical_ptr (xsdt->entries[i]);
        found = 1;
        if (!old && entry->header.length == sizeof (*entry) && entry->version == 1 &&
            entry->image_type == 0 && !grub_byte_checksum (entry, sizeof (*entry)))
          old = entry;
      }
  if (config->action == HACKBGRT_REMOVE && !found)
    return GRUB_ERR_NONE;
  if (config->action == HACKBGRT_KEEP)
    {
      if (!found || (config->x == HACKBGRT_COORD_KEEP && config->y == HACKBGRT_COORD_KEEP))
        return GRUB_ERR_NONE;
      if (!old || !(bmp = physical_ptr (old->image_address)))
        return grub_error (GRUB_ERR_BAD_DEVICE, "invalid firmware BGRT image");
    }

  /* Build independent copies so that a read, allocation or install failure
     always leaves the firmware's current table and bitmap intact. */
  if (grub_add (xsdt->header.length, sizeof (xsdt->entries[0]), &length))
    return grub_error (GRUB_ERR_OUT_OF_RANGE, "XSDT too large");
  new_rsdp = efi_alloc (GRUB_EFI_ACPI_RECLAIM_MEMORY, rsdp->length);
  if (!new_rsdp)
    goto fail;
  new_xsdt = efi_alloc (GRUB_EFI_ACPI_RECLAIM_MEMORY, length);
  if (!new_xsdt)
    goto fail;
  new_xsdt->header = xsdt->header;
  for (grub_uint32_t i = 0; i < count; i++)
    if (!is_bgrt (xsdt->entries[i]))
      new_xsdt->entries[used++] = xsdt->entries[i];

  if (config->action != HACKBGRT_REMOVE)
    {
      table = efi_alloc (GRUB_EFI_ACPI_RECLAIM_MEMORY, sizeof (*table));
      if (!table)
        goto fail;
      if (config->action == HACKBGRT_KEEP)
        *table = *old;
      else
        {
          image = bmp = load_bmp (config->image_path);
          if (!image)
            goto fail;
          grub_memset (table, 0, sizeof (*table));
          grub_memcpy (table->header.signature, "BGRT", 4);
          table->header.length = sizeof (*table);
          table->header.revision = 1;
          grub_memcpy (table->header.oemid, "GRUB_2", 6);
          grub_memcpy (table->header.oemtable, "HackBGRT", 8);
          table->header.oemrev = 1;
          grub_memcpy (table->header.creator_id, "GRUB", 4);
          table->header.creator_rev = 1;
          table->version = 1;
          table->image_address = (grub_addr_t) image;
        }
      set_position (table, config, bmp, old);
      /* Only firmware can attest that its original logo was drawn here.
         Preserve the rotation bits when moving an existing image. */
      if (config->action == HACKBGRT_KEEP &&
          (table->image_offset_x != old->image_offset_x || table->image_offset_y != old->image_offset_y))
        table->status &= ~1U;
      table->header.checksum = 0;
      table->header.checksum = -grub_byte_checksum (table, sizeof (*table));
      new_xsdt->entries[used++] = (grub_addr_t) table;
    }
  new_xsdt->header.length = sizeof (*xsdt) + used * sizeof (xsdt->entries[0]);
  new_xsdt->header.checksum = 0;
  new_xsdt->header.checksum = -grub_byte_checksum (new_xsdt, new_xsdt->header.length);
  grub_memcpy (new_rsdp, rsdp, rsdp->length);
  new_rsdp->xsdt_addr = (grub_addr_t) new_xsdt;
  new_rsdp->checksum = 0;
  new_rsdp->checksum = -grub_byte_checksum (new_rsdp, new_rsdp->length);
  if (grub_efi_system_table->boot_services->install_configuration_table (&acpi20_guid, new_rsdp) != GRUB_EFI_SUCCESS)
    {
      grub_error (GRUB_ERR_IO, "firmware refused to install the updated ACPI table");
      goto fail;
    }
  if (rsdp == published_rsdp)
    {
      if (published_image && published_image == bmp)
        image = published_image;
      else
        efi_free (published_image);
      efi_free (published_bgrt);
      efi_free (published_xsdt);
      efi_free (published_rsdp);
    }
  published_rsdp = new_rsdp;
  published_xsdt = new_xsdt;
  published_bgrt = table;
  published_image = image;
  return GRUB_ERR_NONE;

fail:
  efi_free (image);
  efi_free (table);
  efi_free (new_xsdt);
  efi_free (new_rsdp);
  return grub_errno;
}

static grub_err_t
grub_cmd_hackbgrt (grub_command_t cmd __attribute__ ((unused)), int argc, char **argv)
{
  struct hackbgrt_config config = { 0 };
  if (argc < 2)
    return grub_error (GRUB_ERR_BAD_ARGUMENT, N_("EFI system partition (ESP) and image= argument expected"));
  grub_size_t len = grub_strlen (argv[0]);
  if (len < 3 || argv[0][0] != '(' || argv[0][len - 1] != ')')
    return grub_error (GRUB_ERR_BAD_ARGUMENT, N_("format (hd0,gpt1) expected"));
  grub_err_t err = hackbgrt_read_config (argv[0], argc - 1, argv + 1, &config);
  if (!err)
    err = update_bgrt (&config);
  grub_free (config.image_path);
  return err;
}

static grub_command_t cmd;

GRUB_MOD_INIT (hackbgrt)
{
  cmd = grub_register_command_lockdown ("hackbgrt", grub_cmd_hackbgrt,
      N_("EFI_PARTITION image=/path/to/bmp|keep|remove[,x=N|center|keep,y=N|center|keep][,weight=N] [image=...]"),
      N_("Change the BGRT image."));
}

GRUB_MOD_FINI (hackbgrt)
{
  grub_unregister_command (cmd);
}
