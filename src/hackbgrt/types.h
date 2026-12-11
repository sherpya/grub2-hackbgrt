#pragma once

#include <grub/acpi.h>

struct grub_acpi_bgrt
{
  struct grub_acpi_table_header header;
  grub_uint16_t version;
  grub_uint8_t status;
  grub_uint8_t image_type;
  grub_uint64_t image_address;
  grub_uint32_t image_offset_x, image_offset_y;
} GRUB_PACKED;

struct bitmap_header
{
  grub_uint16_t signature;
  grub_uint32_t size, reserved, pixel_data_offset, dib_header_size;
  grub_int32_t width, height;
  grub_uint16_t planes, bpp;
  grub_uint32_t compression, data_size, ppm_horiz, ppm_vert;
  grub_uint32_t palette_colors, important_colors;
} GRUB_PACKED;

struct xsdt
{
  struct grub_acpi_table_header header;
  grub_uint64_t entries[];
} GRUB_PACKED;
