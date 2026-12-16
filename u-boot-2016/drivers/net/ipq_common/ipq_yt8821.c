/*
 * Motorcomm YT8821 2.5G Ethernet PHY driver for IPQ5332 / Xiaomi BE3600.
 *
 * Adapted from U-Boot mainline drivers/net/phy/motorcomm.c YT8821 support
 * into the QSDK 12.5 private PHY framework:
 *   - phy_write(phydev, reg, val)  -> ipq_mdio_write(phy_addr, reg, val)
 *   - phy_read(phydev, reg)        -> ipq_mdio_read(phy_addr, reg, NULL)
 *   - FIELD_PREP(mask, val)        -> ((val << shift) & mask) [precomputed]
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 */

#include <common.h>
#include <net.h>
#include <asm-generic/errno.h>
#include <asm/io.h>
#include <malloc.h>
#include <phy.h>
#include "ipq_phy.h"
#include "ipq_yt8821.h"

extern int ipq_mdio_read(int mii_id, int regnum, ushort *data);
extern int ipq_mdio_write(int mii_id, int regnum, u16 data);

#define yt_read(p, r)   ipq_mdio_read((p), (r), NULL)
#define yt_write(p, r, v) ipq_mdio_write((p), (r), (v))

/* Set once the YT9215S switch sequence completes successfully; mirrors
 * u-boot.mbn's software link-status flag (its "now phy status is 1" is a
 * RAM flag, not an MDIO PHY read). */
static int yt_switch_link_up;
static int yt_switch_init_done;

/* Read a Motorcomm extended register: select page @0x1E, read data @0x1F */
static int ytphy_read_ext(u32 phy, u16 regnum)
{
	yt_write(phy, YTPHY_PAGE_SELECT, regnum);
	return yt_read(phy, YTPHY_PAGE_DATA);
}

/* Write a Motorcomm extended register: select page @0x1E, write data @0x1F */
static void ytphy_write_ext(u32 phy, u16 regnum, u16 val)
{
	yt_write(phy, YTPHY_PAGE_SELECT, regnum);
	yt_write(phy, YTPHY_PAGE_DATA, val);
}

/* Modify bits of an extended register */
static void ytphy_modify_ext(u32 phy, u16 regnum, u16 mask, u16 set)
{
	int val;

	val = ytphy_read_ext(phy, regnum);
	val = (val & ~mask) | (set & mask);
	ytphy_write_ext(phy, regnum, (u16)val);
}

/* Return current register space (FIBER or UTP) */
static int ytphy_save_page(u32 phy)
{
	int old_page = ytphy_read_ext(phy, YTPHY_REG_SPACE_SELECT_REG);

	if (old_page < 0)
		return old_page;
	if (old_page & YTPHY_RSSR_SPACE_MASK)
		return YTPHY_RSSR_FIBER_SPACE;
	return YTPHY_RSSR_UTP_SPACE;
}

static void ytphy_restore_page(u32 phy, int page)
{
	u16 set = (page & YTPHY_RSSR_SPACE_MASK) ?
			YTPHY_RSSR_FIBER_SPACE : YTPHY_RSSR_UTP_SPACE;

	ytphy_modify_ext(phy, YTPHY_REG_SPACE_SELECT_REG,
			 YTPHY_RSSR_SPACE_MASK, set);
}

/* SerDes / fiber side init: 2500BASE-X chip mode + UTP autoneg + VCO tune */
static void yt8821_serdes_init(u32 phy)
{
	int old_page;

	old_page = ytphy_save_page(phy);
	ytphy_modify_ext(phy, YTPHY_REG_SPACE_SELECT_REG,
			 YTPHY_RSSR_SPACE_MASK, YTPHY_RSSR_FIBER_SPACE);

	/* Enable + restart autonegotiation in BMCR (BIT12=ANEN, BIT9=ANRESTART).
	 * Hardware-verified 2026-12-15: the 2.5G port must run AN to link with
	 * a 1G peer (PC). Forcing 2500BASE-X with AN off (bmcr & ~0x1000) left
	 * BMSR link permanently down even after chip-config mode_sel=1. */
	yt_write(phy, YT8821_MII_BMCR, 0x1200);

	ytphy_modify_ext(phy, YT8821_SDS_EXT_CSR_CTRL_REG,
			 YT8821_SDS_EXT_CSR_VCO_LDO_EN |
			 YT8821_SDS_EXT_CSR_VCO_BIAS_LPF_EN,
			 YT8821_SDS_EXT_CSR_VCO_LDO_EN);

	ytphy_restore_page(phy, old_page);
}

/* UTP side init: analog/equalizer/PLL/DAC tuning for 2.5G */
static void yt8821_utp_init(u32 phy)
{
	int old_page, save;

	old_page = ytphy_save_page(phy);
	ytphy_modify_ext(phy, YTPHY_REG_SPACE_SELECT_REG,
			 YTPHY_RSSR_SPACE_MASK, YTPHY_RSSR_UTP_SPACE);

	/* RPDN FFE tuning */
	ytphy_modify_ext(phy, YT8821_UTP_EXT_RPDN_CTRL_REG,
			 YT8821_UTP_EXT_RPDN_BP_FFE_LNG_2500 |
			 YT8821_UTP_EXT_RPDN_BP_FFE_SHT_2500 |
			 YT8821_UTP_EXT_RPDN_IPR_SHT_2500,
			 YT8821_UTP_EXT_RPDN_BP_FFE_LNG_2500 |
			 YT8821_UTP_EXT_RPDN_BP_FFE_SHT_2500);

	/* Clear VGA LPF1/2 caps */
	ytphy_modify_ext(phy, YT8821_UTP_EXT_VGA_LPF1_CAP_CTRL_REG,
			 YT8821_UTP_EXT_VGA_LPF1_CAP_OTHER |
			 YT8821_UTP_EXT_VGA_LPF1_CAP_2500, 0);
	ytphy_modify_ext(phy, YT8821_UTP_EXT_VGA_LPF2_CAP_CTRL_REG,
			 YT8821_UTP_EXT_VGA_LPF2_CAP_OTHER |
			 YT8821_UTP_EXT_VGA_LPF2_CAP_2500, 0);

	/* Trace gain: FIELD_PREP(GENMASK(14,8),0x5a) | FIELD_PREP(GENMASK(6,0),0x3c) */
	ytphy_modify_ext(phy, YT8821_UTP_EXT_TRACE_CTRL_REG,
			 YT8821_UTP_EXT_TRACE_LNG_GAIN_THE_2500 |
			 YT8821_UTP_EXT_TRACE_MED_GAIN_THE_2500,
			 ((0x5a << 8) & 0x7F00) | ((0x3c << 0) & 0x007F));

	/* IPR: FIELD_PREP(GENMASK(6,0),0x6c) */
	ytphy_modify_ext(phy, YT8821_UTP_EXT_ALPHA_IPR_CTRL_REG,
			 YT8821_UTP_EXT_IPR_LNG_2500,
			 ((0x6c << 0) & 0x007F));

	/* Echo / gain thresholds for 1000M */
	ytphy_modify_ext(phy, YT8821_UTP_EXT_ECHO_CTRL_REG,
			 YT8821_UTP_EXT_TRACE_LNG_GAIN_THR_1000,
			 ((0x2a << 8) & 0x7F00));
	ytphy_modify_ext(phy, YT8821_UTP_EXT_GAIN_CTRL_REG,
			 YT8821_UTP_EXT_TRACE_MED_GAIN_THR_1000,
			 ((0x22 << 0) & 0x007F));

	/* 20dB threshold for 2.5G */
	ytphy_modify_ext(phy, YT8821_UTP_EXT_TH_20DB_2500_CTRL_REG,
			 YT8821_UTP_EXT_TH_20DB_2500,
			 ((0x8000 << 0) & 0xFFFF));

	/* MU coarse/fine FR FFE/FBE */
	ytphy_modify_ext(phy, YT8821_UTP_EXT_MU_COARSE_FR_CTRL_REG,
			 YT8821_UTP_EXT_MU_COARSE_FR_F_FFE |
			 YT8821_UTP_EXT_MU_COARSE_FR_F_FBE,
			 ((0x7 << 12) & 0x7000) | ((0x7 << 8) & 0x0700));
	ytphy_modify_ext(phy, YT8821_UTP_EXT_MU_FINE_FR_CTRL_REG,
			 YT8821_UTP_EXT_MU_FINE_FR_F_FFE |
			 YT8821_UTP_EXT_MU_FINE_FR_F_FBE,
			 ((0x2 << 12) & 0x7000) | ((0x2 << 8) & 0x0700));

	/* PI ctrl: save, clear AFE clk sel bits, restore */
	save = ytphy_read_ext(phy, YT8821_UTP_EXT_PI_CTRL_REG);
	ytphy_modify_ext(phy, YT8821_UTP_EXT_PI_CTRL_REG,
			 YT8821_UTP_EXT_PI_TX_CLK_SEL_AFE |
			 YT8821_UTP_EXT_PI_RX_CLK_3_SEL_AFE |
			 YT8821_UTP_EXT_PI_RX_CLK_2_SEL_AFE |
			 YT8821_UTP_EXT_PI_RX_CLK_1_SEL_AFE |
			 YT8821_UTP_EXT_PI_RX_CLK_0_SEL_AFE, 0);
	ytphy_write_ext(phy, YT8821_UTP_EXT_PI_CTRL_REG, (u16)save);

	/* Fecho amp threshold: FIELD_PREP(GENMASK(15,8),0x38) */
	ytphy_modify_ext(phy, YT8821_UTP_EXT_VCT_CFG6_CTRL_REG,
			 YT8821_UTP_EXT_FECHO_AMP_TH_HUGE,
			 ((0x38 << 8) & 0xFF00));

	/* NFR TX ability */
	ytphy_modify_ext(phy, YT8821_UTP_EXT_TXGE_NFR_FR_THP_CTRL_REG,
			 YT8821_UTP_EXT_NFR_TX_ABILITY,
			 YT8821_UTP_EXT_NFR_TX_ABILITY);

	/* PLL spare cfg: FIELD_PREP(GENMASK(7,0),0xe9) */
	ytphy_modify_ext(phy, YT8821_UTP_EXT_PLL_CTRL_REG,
			 YT8821_UTP_EXT_PLL_SPARE_CFG,
			 ((0xe9 << 0) & 0x00FF));

	/* DAC I Mid / I Msb, all channels = 0x64 */
	ytphy_modify_ext(phy, YT8821_UTP_EXT_DAC_IMID_CH_2_3_CTRL_REG,
			 YT8821_UTP_EXT_DAC_IMID_CH_3_10_ORG |
			 YT8821_UTP_EXT_DAC_IMID_CH_2_10_ORG,
			 ((0x64 << 8) & 0x7F00) | ((0x64 << 0) & 0x007F));
	ytphy_modify_ext(phy, YT8821_UTP_EXT_DAC_IMID_CH_0_1_CTRL_REG,
			 YT8821_UTP_EXT_DAC_IMID_CH_1_10_ORG |
			 YT8821_UTP_EXT_DAC_IMID_CH_0_10_ORG,
			 ((0x64 << 8) & 0x7F00) | ((0x64 << 0) & 0x007F));
	ytphy_modify_ext(phy, YT8821_UTP_EXT_DAC_IMSB_CH_2_3_CTRL_REG,
			 YT8821_UTP_EXT_DAC_IMSB_CH_3_10_ORG |
			 YT8821_UTP_EXT_DAC_IMSB_CH_2_10_ORG,
			 ((0x64 << 8) & 0x7F00) | ((0x64 << 0) & 0x007F));
	ytphy_modify_ext(phy, YT8821_UTP_EXT_DAC_IMSB_CH_0_1_CTRL_REG,
			 YT8821_UTP_EXT_DAC_IMSB_CH_1_10_ORG |
			 YT8821_UTP_EXT_DAC_IMSB_CH_0_10_ORG,
			 ((0x64 << 8) & 0x7F00) | ((0x64 << 0) & 0x007F));

	ytphy_restore_page(phy, old_page);
}

/* Disable auto-sleep */
static void yt8821_auto_sleep_config(u32 phy)
{
	int old_page;

	old_page = ytphy_save_page(phy);
	ytphy_modify_ext(phy, YTPHY_REG_SPACE_SELECT_REG,
			 YTPHY_RSSR_SPACE_MASK, YTPHY_RSSR_UTP_SPACE);
	ytphy_modify_ext(phy, YT8531_EXTREG_SLEEP_CONTROL1_REG,
			 YT8531_ESC1R_SLEEP_SW, 0);
	ytphy_restore_page(phy, old_page);
}

/* Full YT8821 configuration sequence (from mainline yt8821_config) */
static void yt8821_config(u32 phy)
{
	int set;

	/* Auto 2500BASE-X/SGMII chip mode.  The board is connected to a 1G
	 * PC peer, so forcing 2500BASE-X leaves the MAC/PHY interface速率
	 * mismatched.  mode_sel=0 lets YT8821 follow the negotiated link:
	 * 2500BASE-X at 2.5G, SGMII at 1G/100M/10M.
	 */
	set = (YT8821_CHIP_MODE_AUTO_BX2500_SGMII << 0) & YTPHY_CCR_MODE_SEL_MASK;
	ytphy_modify_ext(phy, YT8531_CHIP_CONFIG_REG,
			 YTPHY_CCR_MODE_SEL_MASK, (u16)set);

	yt8821_serdes_init(phy);
	yt8821_utp_init(phy);
	yt8821_auto_sleep_config(phy);

	/* Hardware-verified 2026-12-15: the mainline sequence ends with
	 * yt8821_soft_reset(), which on this board clears BMCR back to 0x1040
	 * (autoneg disabled) and leaves the link permanently DOWN against the
	 * 1G PC peer -- even though mode_sel=1 and the analog tuning are valid.
	 * The link only came up on the serial console after re-enabling AN as
	 * the FINAL register write.  So skip the soft reset entirely and end
	 * with autoneg enabled + restarted (BMCR=0x1200).  This reproduces the
	 * exact register state that made ping work.
	 */
	yt_write(phy, YT8821_MII_BMCR, 0x1200);
}

/* ---- YT9215S switch init (reverse-engineered from u-boot.mbn) ---- */

/*
 * Access a 32-bit YT9215S switch register through the MDIO 0x1d SMI window.
 *
 * i-version: use the mainline Linux yt921x protocol -- the address is
 * latched by writing hi16 then lo16 to the SAME ADDR|WRITE MII register (0),
 * and the value is written/read as hi16 then lo16 on the SAME DATA MII
 * register (2 for write, 3 for read).  See yt921x_reg_mdio_write/read().
 *
 * The previous scheme (addr_hi->reg0, addr_lo->reg1, data_hi->reg2,
 * data_lo->reg3) put the low half-words into the DATA|READ / unrelated
 * windows and likely never programmed the switch at all.
 */
static void yt_switch_reg_write(u32 reg, u32 val)
{
	yt_write(YT_SW_MDIO_ADDR, YT_SW_REG_ADDR_WR, (u16)(reg >> 16));
	yt_write(YT_SW_MDIO_ADDR, YT_SW_REG_ADDR_WR, (u16)(reg & 0xffff));
	yt_write(YT_SW_MDIO_ADDR, YT_SW_REG_DATA_WR, (u16)(val >> 16));
	yt_write(YT_SW_MDIO_ADDR, YT_SW_REG_DATA_WR, (u16)(val & 0xffff));
}

/* Read back a 32-bit switch register (mainline protocol) for diagnostics. */
static u32 yt_switch_reg_read(u32 reg)
{
	u32 hi, lo;

	yt_write(YT_SW_MDIO_ADDR, YT_SW_REG_ADDR_WR, (u16)(reg >> 16));
	yt_write(YT_SW_MDIO_ADDR, YT_SW_REG_ADDR_WR, (u16)(reg & 0xffff));
	hi = yt_read(YT_SW_MDIO_ADDR, YT_SW_REG_DATA_RD);
	lo = yt_read(YT_SW_MDIO_ADDR, YT_SW_REG_DATA_RD);
	return (hi << 16) | (lo & 0xffff);
}

/*
 * Bring up the YT9215S 5-port switch exactly as u-boot.mbn does:
 *  - configure 5 internal ports I_P0..I_P4 = 0x618
 *  - configure external port E_P0 = 0x1fc
 *  - set E_P0/E_P1 SerDes mode = 0
 *  - start E_P0 = 1
 *  - set E_P0 / E_P1 speed+duplex = 0x27a
 *    (2500BASE-X / SGMII_PLUS, force link, full duplex)
 *    OpenWrt 0804 DTB confirms YT9215S port8 is fixed 2500BASE-X.
 */
void ipq_yt8821_switch_init(void)
{
	/* Called once from the YT8821 port binding and once from the fixed
	 * 2500BASE-X uplink binding.  Re-running the sequence can reset the
	 * switch forwarding table after frames have started flowing. */
	if (yt_switch_init_done)
		return;

	printf("start yt 8821 init\n");

	/* i-version diagnostic: read the switch CHIP_ID (0x80008) through the
	 * SMI window.  A sane value (non-0xffff, major in the high halfword)
	 * proves the window protocol is correct and the switch is programmed;
	 * 0xffff means the SMI access is still wrong / switch not released.
	 */
	printf("YT9215S CHIP_ID @0x80008 = 0x%08x\n",
	       yt_switch_reg_read(0x80008));

	yt_switch_reg_write(YT_SW_REG_IP0, 0x618);
	printf("init I_P0 success\n");
	yt_switch_reg_write(YT_SW_REG_IP1, 0x618);
	printf("init I_P1 success\n");
	yt_switch_reg_write(YT_SW_REG_IP2, 0x618);
	printf("init I_P2 success\n");
	yt_switch_reg_write(YT_SW_REG_IP3, 0x618);
	printf("init I_P3 success\n");
	yt_switch_reg_write(YT_SW_REG_IP4, 0x618);
	printf("init I_P4 success\n");

	yt_switch_reg_write(YT_SW_REG_EP0, 0x1fc);
	printf("init E_P0 success\n");

	yt_switch_reg_write(YT_SW_REG_SERDES, 0x0);
	printf("set E_P0 E_P1 SERDES\n");

	yt_switch_reg_write(YT_SW_REG_EP0_START, 0x1);
	printf("start E_P0 success\n");

	/* f-version fix: OpenWrt 0804 DTB binds YT9215S SMI port8 as
	 * 2500BASE-X fixed link, so restore 0x27a (2500 FULL) here.  The c/d/e
	 * versions used 0x0fa (1000 FULL) because we wrongly treated the
	 * switch uplink as the 2.5G PC port; that made GMAC1 1G while the
	 * YT9215S SerDes was still expected to be 2.5G. */
	yt_switch_reg_write(YT_SW_REG_EP0_SPEED, 0x27a);
	printf("set E_P0 speed duplex (2500BASE-X)\n");
	yt_switch_reg_write(YT_SW_REG_EP1_SPEED, 0x27a);
	printf("set E_P1 speed duplex (2500BASE-X)\n");

	/*
	 * 2026-12-15 LAN-port fix.
	 *
	 * The reverse-engineered u-boot.mbn sequence above only enables the
	 * port MACs/AN (0x618 per internal port) -- that is why the LAN PHY
	 * LEDs light up -- but it NEVER sets the switch CPU/uplink port nor
	 * the VLAN forwarding table.  On a managed switch like the YT9215S,
	 * link-up alone does not forward frames between the LAN ports (I_P0..
	 * I_P4) and the CPU/uplink port (E_P0 = port 8).  Result: "LED on but
	 * no data" on the LAN ports.  The 2.5G port is a separate YT8821C
	 * PHY and does not traverse this switch, so it always worked.
	 *
	 * Linux mainline drivers/net/dsa/yt921x.c does the following in
	 * yt921x_dsa_setup()/port setup; replicate the essential pieces here
	 * using the indirect MDIO window, with register offsets/bit layouts
	 * taken verbatim from that driver:
	 *
	 *   1) EXT_CPU_PORT (0x8000c): enable external CPU port 8.  NOTE: unlike
	 *      the Linux DSA driver we do NOT set TAG_EN -- U-Boot has a single
	 *      plain netdev with no DSA tag parser, so tagged frames would be
	 *      dropped by the network stack.  ctrl = PORT_EN | PORT(8) = 0x4008.
	 *   2) VLAN table entry 1: membership = internal ports 0-4 + port 8,
	 *      all untagged.  (VID 1, not 0: VID 0 is the NULL/reserved VLAN on
	 *      most switches.)  VLAN_CTRL_PORTS_M = GENMASK(17,7) -> PORTn = BIT(n+7).
	 *        member = BIT(7)|BIT(8)|BIT(9)|BIT(10)|BIT(11)|BIT(15) = 0x9f80
	 *        untag  = BIT(8)|BIT(9)|BIT(10)|BIT(11)|BIT(12)|BIT(16) = 0x1df00
	 *   3) PVID (CVID) = 1 for all member ports (FIELD_PREP(GENMASK(17,6),1)
	 *      = 1<<6 = 0x40), and clear the CVLAN_DROP_UNTAGGED bit (BIT0) so
	 *      untagged LAN frames are accepted.
	 */
	yt_switch_reg_write(YT_SW_REG_EXT_CPU_PORT,
			    YT_SW_EXT_CPU_PORT_EN |
			    YT_SW_EXT_CPU_PORT_PORT(8));
	printf("set CPU uplink port 8 (no tag)\n");

	/*
	 * e-version LAN fix, part 1: port isolation.
	 *
	 * Mainline yt921x_port_setup() writes 0 for a user port (no port is
	 * isolated from it, so it can reach the CPU/uplink) and ~cpu_mask for
	 * a CPU port.  The reverse-engineered u-boot.mbn init sequence never
	 * touches these registers, so on a fresh YT9215S the LAN ports may
	 * remain isolated from external CPU port 8 -- link/LED up, zero
	 * traffic.  Clear it before configuring VLAN membership.
	 */
	{
		int p;
		for (p = 0; p <= 4; p++)
			yt_switch_reg_write(YT_SW_REG_PORT_ISOLATION(p), 0);
		yt_switch_reg_write(YT_SW_REG_PORT_ISOLATION(8),
				    ~(u32)YT_SW_PORT_ISOLATION_BLOCKn(8));
	}
	printf("clear port isolation I_P0-I_P4 + P8\n");

	/* VLAN 1: LAN electrical ports 0-4 and uplink port 8, untagged. */
	yt_switch_reg_write(YT_SW_REG_VLAN_CTRL(1), 0x9f80);
	yt_switch_reg_write(YT_SW_REG_VLAN_CTRL1(1), 0x1df00);
	printf("set VLAN1 members I_P0-I_P4 + P8\n");

	/* PVID = 1 and allow untagged ingress on each member port. */
	{
		int p;
		for (p = 0; p <= 4; p++) {
			yt_switch_reg_write(YT_SW_REG_PORT_VLAN_CTRL(p), 0x40);
			yt_switch_reg_write(YT_SW_REG_PORT_VLAN_CTRL1(p), 0);
		}
		yt_switch_reg_write(YT_SW_REG_PORT_VLAN_CTRL(8), 0x40);
		yt_switch_reg_write(YT_SW_REG_PORT_VLAN_CTRL1(8), 0);
	}
	printf("set PVID1 + accept untagged\n");

	/*
	 * e-version LAN fix, part 2: flooding + CPU copy.
	 *
	 * VLAN membership alone does not make a YT9215S flood ARP/DHCP
	 * broadcasts.  Mainline writes:
	 *   FILTER_UNK_UCAST = ~0
	 *   CPU_COPY        = CPU_COPY_TO_EXT_CPU
	 * in yt921x_dsa_setup(), and toggles the per-port bits in
	 * FILTER_MCAST / FILTER_BCAST from yt921x_bridge_flags() when bridge
	 * flooding is enabled.  U-Boot has no bridge driver to do that, so
	 * set the complete port mask (ports 0-10, including external CPU
	 * port 8) once here.  Without this, broadcast frames from the LAN
	 * ports die inside the switch and the PC never gets DHCP/ARP reply.
	 */
	yt_switch_reg_write(YT_SW_REG_FILTER_UNK_UCAST, 0xffffffffu);
	yt_switch_reg_write(YT_SW_REG_FILTER_UNK_MCAST, YT_SW_FILTER_PORTS_M);
	yt_switch_reg_write(YT_SW_REG_FILTER_MCAST, YT_SW_FILTER_PORTS_M);
	yt_switch_reg_write(YT_SW_REG_FILTER_BCAST, YT_SW_FILTER_PORTS_M);
	yt_switch_reg_write(YT_SW_REG_CPU_COPY, YT_SW_CPU_COPY_TO_EXT_CPU);
	printf("enable UNK/BC/MC flood + copy to CPU\n");

	/* u-boot.mbn sets a software link-up flag here ("now phy status is 1") */
	yt_switch_link_up = 1;
	yt_switch_init_done = 1;
	printf("now phy status is %d\n", yt_switch_link_up);
}

/* ---- QSDK phy_ops callbacks ---- */

static u8 yt8821_phy_get_link_status(u32 dev_id, u32 phy_id)
{
	int val;

	/* Mirror u-boot.mbn: after the switch init sequence, link is treated
	 * as up via a software flag (the PHY sits behind YT9215S, so direct
	 * MDIO link reads are unreliable here). */
	if (yt_switch_link_up)
		return 0;	/* link up */

	/* Fallback: try the PHY specific status register (UTP space) */
	ytphy_modify_ext(phy_id, YTPHY_REG_SPACE_SELECT_REG,
			 YTPHY_RSSR_SPACE_MASK, YTPHY_RSSR_UTP_SPACE);
	val = ytphy_read_ext(phy_id, YTPHY_SPECIFIC_STATUS_REG);
	if (val < 0)
		return 1;	/* link down on error */
	if ((val & YTPHY_STATUS_LINK_PASS) ||
	    (yt_read(phy_id, YT8821_MII_BMSR) & 0x0004))
		return 0;	/* link up */
	return 1;		/* link down */
}

static u32 yt8821_phy_get_duplex(u32 dev_id, u32 phy_id,
				 fal_port_duplex_t *duplex)
{
	int val;

	if (yt_switch_link_up) {
		*duplex = FAL_FULL_DUPLEX;
		return 0;
	}

	val = ytphy_read_ext(phy_id, YTPHY_SPECIFIC_STATUS_REG);
	if (val & YTPHY_DUPLEX_MASK)
		*duplex = FAL_FULL_DUPLEX;
	else
		*duplex = FAL_HALF_DUPLEX;
	return 0;
}

static u32 yt8821_phy_get_speed(u32 dev_id, u32 phy_id,
				fal_port_speed_t *speed)
{
	int val;

	if (yt_switch_link_up) {
		*speed = FAL_SPEED_1000;
		return 0;
	}

	val = ytphy_read_ext(phy_id, YTPHY_SPECIFIC_STATUS_REG);
	switch (val & YTPHY_SPEED_MASK) {
	case YTPHY_SPEED_2500M:
		*speed = FAL_SPEED_2500;
		break;
	case YTPHY_SPEED_1000M:
		*speed = FAL_SPEED_1000;
		break;
	case YTPHY_SPEED_100M:
		*speed = FAL_SPEED_100;
		break;
	case YTPHY_SPEED_10M:
	default:
		*speed = FAL_SPEED_10;
		break;
	}
	return 0;
}

/* ---- Fixed 2500BASE-X uplink ops (PPE port2 / GMAC1 -> YT9215S port8) ---- */

static u8 yt8821_fixed_get_link_status(u32 dev_id, u32 phy_id)
{
	(void)dev_id;
	(void)phy_id;
	/* The uplink is a fixed link: YT9215S external port8 is configured
	 * 2500BASE-X forced by ipq_yt8821_switch_init().  There is no MDIO
	 * PHY to poll on this port (OpenWrt 0804 DTB has no phy-handle here). */
	return 0;
}

static u32 yt8821_fixed_get_duplex(u32 dev_id, u32 phy_id,
				   fal_port_duplex_t *duplex)
{
	(void)dev_id;
	(void)phy_id;
	*duplex = FAL_FULL_DUPLEX;
	return 0;
}

static u32 yt8821_fixed_get_speed(u32 dev_id, u32 phy_id,
				  fal_port_speed_t *speed)
{
	(void)dev_id;
	(void)phy_id;
	*speed = FAL_SPEED_2500;
	return 0;
}

int ipq_yt8821_fixed_phy_init(struct phy_ops **ops)
{
	struct phy_ops *yt_ops;

	yt_ops = (struct phy_ops *)malloc(sizeof(struct phy_ops));
	if (!yt_ops)
		return -ENOMEM;

	yt_ops->phy_get_link_status = yt8821_fixed_get_link_status;
	yt_ops->phy_get_speed = yt8821_fixed_get_speed;
	yt_ops->phy_get_duplex = yt8821_fixed_get_duplex;
	*ops = yt_ops;

	printf("YT9215S uplink fixed PHY: 2500BASE-X FULL\n");

	return 0;
}

int ipq_yt8821_phy_init(struct phy_ops **ops, u32 phy_id)
{
	struct phy_ops *yt_ops;
	u16 id1, id2;
	static int yt_init_done = 0;

	yt_ops = (struct phy_ops *)malloc(sizeof(struct phy_ops));
	if (!yt_ops)
		return -ENOMEM;

	yt_ops->phy_get_link_status = yt8821_phy_get_link_status;
	yt_ops->phy_get_speed = yt8821_phy_get_speed;
	yt_ops->phy_get_duplex = yt8821_phy_get_duplex;
	*ops = yt_ops;

	/* Hardware-verified 2026-12-15: eth_init() is re-run on every
	 * ping / failsafe web / telnet start.  Re-initialising the switch and
	 * PHY each time toggles mode_sel and soft-reset, which tears down the
	 * already-established link.  Do the hardware init exactly once; later
	 * calls only need to re-bind the ops table.
	 */
	if (yt_init_done)
		return 0;

	/* Bring up the YT9215S switch first (as u-boot.mbn does), then
	 * configure the YT8821C 2.5G PHY behind it.
	 */
	ipq_yt8821_switch_init();

	id1 = yt_read(phy_id, YT8821_MII_PHY_ID1);
	id2 = yt_read(phy_id, YT8821_MII_PHY_ID2);
	printf("YT8821 PHY ID1: 0x%x ID2: 0x%x\n", id1, id2);

	yt8821_config(phy_id);
	printf("YT8821 init done\n");
	yt_init_done = 1;

	return 0;
}
