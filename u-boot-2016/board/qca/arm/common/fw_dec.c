// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2026 chenxin527. All Rights Reserved.
 *
 * This file is part of the project uboot-qsdk12.5-build
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, see <http://www.gnu.org/licenses/>.
 */

#include <common.h>
#include <ipq_api.h>
#include <failsafe/fw_dec.h>

#define U16_DATA_AT_OFFSET(n) (*((const u16 *)(n)))
#define U32_DATA_AT_OFFSET(n) (*((const u32 *)(n)))
#define U64_DATA_AT_OFFSET(n) (*((const u64 *)(n)))

static u16 xiaomi_le16(const u8 *p)
{
	return (u16)p[0] | ((u16)p[1] << 8);
}

static u32 xiaomi_le32(const u8 *p)
{
	return (u32)p[0] | ((u32)p[1] << 8) | \
	       ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static int xiaomi_name_eq(const u8 *name, const char *want)
{
	while (*want) {
		if (*name != (u8)*want)
			return 0;
		name++;
		want++;
	}

	return *name == '\0';
}

static int xiaomi_section_is_ubi(const u8 *buf, size_t size, u32 off,
				 const void **ubi_addr, size_t *ubi_size)
{
	u32 sec_size;
	u32 data_off;

	if (off > size || size - off < XIAOMI_HDR1_FILE_HDR_SIZE)
		return -1;
	if (xiaomi_le16(buf + off) != HEADER_MAGIC_XIAOMI_FILE)
		return -1;

	data_off = off + XIAOMI_HDR1_FILE_HDR_SIZE;
	sec_size = xiaomi_le32(buf + off + 8);
	if (!sec_size || sec_size > size - data_off)
		return -1;
	if (buf[data_off] != 'U' || buf[data_off + 1] != 'B' ||
	    buf[data_off + 2] != 'I' || buf[data_off + 3] != '#')
		return -1;

	*ubi_addr = buf + data_off;
	*ubi_size = sec_size;
	return 0;
}

int get_xiaomi_hdr1_ubi(const void *addr, size_t size,
			const void **ubi_addr, size_t *ubi_size)
{
	const u8 *buf = addr;
	int i;
	u32 off;

	if (!buf || !ubi_addr || !ubi_size || size < XIAOMI_HDR1_HEADER_SIZE)
		return -1;
	if (buf[0] != 'H' || buf[1] != 'D' || buf[2] != 'R' || buf[3] != '1')
		return -1;

	/* Prefer the named root.ubi section used by official firmware. */
	for (i = 0; i < XIAOMI_HDR1_MAX_SECTIONS; i++) {
		off = xiaomi_le32(buf + 16 + i * 4);
		if (!off)
			continue;
		if (off > size || size - off < XIAOMI_HDR1_FILE_HDR_SIZE)
			continue;
		if (!xiaomi_name_eq(buf + off + 16, "root.ubi"))
			continue;
		if (!xiaomi_section_is_ubi(buf, size, off, ubi_addr, ubi_size))
			return 0;
	}

	/* Fallback: accept any HDR1 section whose payload starts with UBI#. */
	for (i = 0; i < XIAOMI_HDR1_MAX_SECTIONS; i++) {
		off = xiaomi_le32(buf + 16 + i * 4);
		if (!off)
			continue;
		if (!xiaomi_section_is_ubi(buf, size, off, ubi_addr, ubi_size))
			return 0;
	}

	return -1;
}

fw_type_t check_fw_type(uintptr_t addr, size_t size)
{
	switch (U32_DATA_AT_OFFSET(addr)) {
	case HEADER_MAGIC_CDT:
		return FW_TYPE_CDT;
	case HEADER_MAGIC_ELF:
		if (get_mibib_and_ptable_addr((const void *)addr,
				size, NULL, NULL, MIBIB_TYPE_NOR) == 0)
			return FW_TYPE_SIMG_NOR;
		return FW_TYPE_ELF;
	case HEADER_MAGIC_FIT:
		if (U32_DATA_AT_OFFSET(addr + 0x5C) == HEADER_MAGIC_QSDK) {
			switch (U32_DATA_AT_OFFSET(addr + 0x65)) {
			case HEADER_MAGIC_GLINET_V3: return FW_TYPE_GLINET_V3;
			case HEADER_MAGIC_GLINET_V4: return FW_TYPE_GLINET_V4;
			case HEADER_MAGIC_JDCLOUD: return FW_TYPE_JDCLOUD;
			default: return FW_TYPE_FIT;
			}
		}
		return FW_TYPE_FIT;
	case HEADER_MAGIC_LEGACY_IMAGE:
		if (U32_DATA_AT_OFFSET(addr + 0x40) == HEADER_MAGIC_ASUSWRT_EMMC)
			return FW_TYPE_ASUSWRT_EMMC;
		return FW_TYPE_LEGACY_IMAGE;
	case HEADER_MAGIC_MBN1:
		if (U32_DATA_AT_OFFSET(addr + 0x4) == HEADER_MAGIC_MBN2) {
			if (U64_DATA_AT_OFFSET(addr + 0x100) == HEADER_MAGIC_PTABLE)
				return FW_TYPE_MIBIB_NOR;
			if (U64_DATA_AT_OFFSET(addr + 0x800) == HEADER_MAGIC_PTABLE)
				return FW_TYPE_MIBIB_NAND;
		}
		return FW_TYPE_UNKNOWN;
	case HEADER_MAGIC_SBL_NAND1:
		if (U32_DATA_AT_OFFSET(addr + 0x4) == HEADER_MAGIC_SBL_NAND2)
			return FW_TYPE_SIMG_NAND;
		return FW_TYPE_UNKNOWN;
	case HEADER_MAGIC_SYSUPGRADE1:
		if (U32_DATA_AT_OFFSET(addr + 0x4) == HEADER_MAGIC_SYSUPGRADE2)
			return FW_TYPE_SYSUPGRADE;
		return FW_TYPE_UNKNOWN;
	case HEADER_MAGIC_UBI:
		return FW_TYPE_UBI;
	case HEADER_MAGIC_XIAOMI_HDR1:
	{
		const void *ubi_addr;
		size_t ubi_size;

		if (!get_xiaomi_hdr1_ubi((const void *)addr, size,
					 &ubi_addr, &ubi_size))
			return FW_TYPE_XIAOMI_HDR1;
		return FW_TYPE_UNKNOWN;
	}
	default:
		if (U16_DATA_AT_OFFSET(addr + 0x1FE) == HEADER_MAGIC_GPT)
			return FW_TYPE_GPT;
		return FW_TYPE_UNKNOWN;
	}
}

char *fw_type_to_string(fw_type_t fw_type)
{
	switch (fw_type) {
	case FW_TYPE_ASUSWRT_EMMC:
		return "ASUSWRT";
	case FW_TYPE_CDT:
		return "CDT";
	case FW_TYPE_ELF:
		return "ELF";
	case FW_TYPE_LEGACY_IMAGE:
		return "Legacy Image";
	case FW_TYPE_FIT:
		return "FIT Image";
	case FW_TYPE_GLINET_V3:
		return "GLiNet Official Firmware (Version: 3.x)";
	case FW_TYPE_GLINET_V4:
		return "GLiNet Official Firmware (Version: 4.x)";
	case FW_TYPE_GPT:
		return "GPT (Single Image for eMMC device)";
	case FW_TYPE_JDCLOUD:
		return "JDCloud Official Firmware";
	case FW_TYPE_MIBIB_NAND:
		return "MIBIB for NAND device";
	case FW_TYPE_MIBIB_NOR:
		return "MIBIB for SPI-NOR device";
	case FW_TYPE_SIMG_NAND:
		return "Single Image for NAND device";
	case FW_TYPE_SIMG_NOR:
		return "Single Image for SPI-NOR device";
	case FW_TYPE_SYSUPGRADE:
		return "Sysupgrade Firmware";
	case FW_TYPE_UBI:
		return "UBI Firmware";
	case FW_TYPE_XIAOMI_HDR1:
		return "Xiaomi Official Firmware (HDR1)";
	case FW_TYPE_UNKNOWN:
	default:
		return "Unknown";
	}
}
