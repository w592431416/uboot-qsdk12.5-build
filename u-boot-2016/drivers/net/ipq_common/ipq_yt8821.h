/*
 * Motorcomm YT8821 2.5G Ethernet PHY support for IPQ5332 / Xiaomi BE3600.
 *
 * Adapted from the U-Boot mainline drivers/net/phy/motorcomm.c YT8821 support
 * (Frank Sae <Frank.Sae@motor-comm.com>, merged 2024-09) into the QSDK 12.5
 * private PHY framework (phy_info_t / struct phy_ops / ipq_mdio_read).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 */

#ifndef _IPQ_YT8821_H_
#define _IPQ_YT8821_H_

/* struct phy_ops is defined here; include it before any declaration that
 * uses it (ipq_yt8821_phy_init), otherwise GCC treats it as a local
 * declaration inside the parameter list and -Werror turns that into an error. */
#include "ipq_phy.h"

/* Standard MII registers */
#define YT8821_MII_BMCR			0x00
#define YT8821_MII_BMSR			0x01
#define YT8821_MII_PHY_ID1		0x02
#define YT8821_MII_PHY_ID2		0x03

/* Motorcomm PHY ID */
#define PHY_ID_YT8821			0x4f51ea19

/* Extended register access (page window) */
#define YTPHY_PAGE_SELECT		0x1E
#define YTPHY_PAGE_DATA			0x1F

/* Register space select */
#define YTPHY_REG_SPACE_SELECT_REG	0xA000
#define YTPHY_RSSR_SPACE_MASK		0x0002
#define YTPHY_RSSR_FIBER_SPACE		0x0002
#define YTPHY_RSSR_UTP_SPACE		0x0000

/* Chip config register */
#define YT8531_CHIP_CONFIG_REG		0xA001
#define YT8531_CCR_SW_RST		0x8000
#define YTPHY_CCR_MODE_SEL_MASK		0x0007
#define YT8821_CHIP_MODE_AUTO_BX2500_SGMII 0
#define YT8821_CHIP_MODE_FORCE_BX2500	1

/* Sleep control */
#define YT8531_EXTREG_SLEEP_CONTROL1_REG	0x0027
#define YT8531_ESC1R_SLEEP_SW			0x8000

/* Specific status register */
#define YTPHY_SPECIFIC_STATUS_REG	0x11
#define YTPHY_DUPLEX_MASK		0x2000	/* BIT(13) */
#define YTPHY_SPEED_MASK		0xC200	/* GENMASK(15,14) | BIT(9) */
#define YTPHY_SPEED_10M			0x0000
#define YTPHY_SPEED_100M		0x4000	/* 0x1 << 14 */
#define YTPHY_SPEED_1000M		0x8000	/* 0x2 << 14 */
#define YTPHY_SPEED_2500M		0x0200	/* BIT(9) */

/* SerDes / fiber side */
#define YT8821_SDS_EXT_CSR_CTRL_REG		0x0023
#define YT8821_SDS_EXT_CSR_VCO_LDO_EN		0x8000	/* BIT(15) */
#define YT8821_SDS_EXT_CSR_VCO_BIAS_LPF_EN	0x0100	/* BIT(8) */

/* UTP side */
#define YT8821_UTP_EXT_PI_CTRL_REG		0x0056
#define YT8821_UTP_EXT_PI_TX_CLK_SEL_AFE		0x0010	/* BIT(4) */
#define YT8821_UTP_EXT_PI_RX_CLK_3_SEL_AFE		0x0008	/* BIT(3) */
#define YT8821_UTP_EXT_PI_RX_CLK_2_SEL_AFE		0x0004	/* BIT(2) */
#define YT8821_UTP_EXT_PI_RX_CLK_1_SEL_AFE		0x0002	/* BIT(1) */
#define YT8821_UTP_EXT_PI_RX_CLK_0_SEL_AFE		0x0001	/* BIT(0) */

#define YT8821_UTP_EXT_VCT_CFG6_CTRL_REG		0x0097
#define YT8821_UTP_EXT_FECHO_AMP_TH_HUGE		0xFF00	/* GENMASK(15,8), shf=8 */

#define YT8821_UTP_EXT_ECHO_CTRL_REG			0x0336
#define YT8821_UTP_EXT_TRACE_LNG_GAIN_THR_1000		0x7F00	/* GENMASK(14,8), shf=8 */

#define YT8821_UTP_EXT_GAIN_CTRL_REG			0x0340
#define YT8821_UTP_EXT_TRACE_MED_GAIN_THR_1000		0x007F	/* GENMASK(6,0), shf=0 */

#define YT8821_UTP_EXT_RPDN_CTRL_REG			0x034E
#define YT8821_UTP_EXT_RPDN_BP_FFE_LNG_2500		0x8000	/* BIT(15) */
#define YT8821_UTP_EXT_RPDN_BP_FFE_SHT_2500		0x0080	/* BIT(7) */
#define YT8821_UTP_EXT_RPDN_IPR_SHT_2500		0x007F	/* GENMASK(6,0) */

#define YT8821_UTP_EXT_TH_20DB_2500_CTRL_REG		0x036A
#define YT8821_UTP_EXT_TH_20DB_2500			0xFFFF

#define YT8821_UTP_EXT_TRACE_CTRL_REG			0x0372
#define YT8821_UTP_EXT_TRACE_LNG_GAIN_THE_2500		0x7F00	/* GENMASK(14,8), shf=8 */
#define YT8821_UTP_EXT_TRACE_MED_GAIN_THE_2500		0x007F	/* GENMASK(6,0), shf=0 */

#define YT8821_UTP_EXT_ALPHA_IPR_CTRL_REG		0x0374
#define YT8821_UTP_EXT_ALPHA_SHT_2500			0x7F00	/* GENMASK(14,8), shf=8 */
#define YT8821_UTP_EXT_IPR_LNG_2500			0x007F	/* GENMASK(6,0) */

#define YT8821_UTP_EXT_PLL_CTRL_REG			0x0450
#define YT8821_UTP_EXT_PLL_SPARE_CFG			0x00FF	/* GENMASK(7,0) */

#define YT8821_UTP_EXT_DAC_IMID_CH_2_3_CTRL_REG		0x0466
#define YT8821_UTP_EXT_DAC_IMID_CH_3_10_ORG		0x7F00	/* GENMASK(14,8) */
#define YT8821_UTP_EXT_DAC_IMID_CH_2_10_ORG		0x007F	/* GENMASK(6,0) */

#define YT8821_UTP_EXT_DAC_IMID_CH_0_1_CTRL_REG		0x0467
#define YT8821_UTP_EXT_DAC_IMID_CH_1_10_ORG		0x7F00
#define YT8821_UTP_EXT_DAC_IMID_CH_0_10_ORG		0x007F

#define YT8821_UTP_EXT_DAC_IMSB_CH_2_3_CTRL_REG		0x0468
#define YT8821_UTP_EXT_DAC_IMSB_CH_3_10_ORG		0x7F00
#define YT8821_UTP_EXT_DAC_IMSB_CH_2_10_ORG		0x007F

#define YT8821_UTP_EXT_DAC_IMSB_CH_0_1_CTRL_REG		0x0469
#define YT8821_UTP_EXT_DAC_IMSB_CH_1_10_ORG		0x7F00
#define YT8821_UTP_EXT_DAC_IMSB_CH_0_10_ORG		0x007F

#define YT8821_UTP_EXT_MU_COARSE_FR_CTRL_REG		0x04B3
#define YT8821_UTP_EXT_MU_COARSE_FR_F_FFE		0x7000	/* GENMASK(14,12), shf=12 */
#define YT8821_UTP_EXT_MU_COARSE_FR_F_FBE		0x0700	/* GENMASK(10,8), shf=8 */

#define YT8821_UTP_EXT_MU_FINE_FR_CTRL_REG		0x04B5
#define YT8821_UTP_EXT_MU_FINE_FR_F_FFE			0x7000
#define YT8821_UTP_EXT_MU_FINE_FR_F_FBE			0x0700

#define YT8821_UTP_EXT_VGA_LPF1_CAP_CTRL_REG		0x04D2
#define YT8821_UTP_EXT_VGA_LPF1_CAP_OTHER		0x00F0	/* GENMASK(7,4) */
#define YT8821_UTP_EXT_VGA_LPF1_CAP_2500		0x000F	/* GENMASK(3,0) */

#define YT8821_UTP_EXT_VGA_LPF2_CAP_CTRL_REG		0x04D3
#define YT8821_UTP_EXT_VGA_LPF2_CAP_OTHER		0x00F0
#define YT8821_UTP_EXT_VGA_LPF2_CAP_2500		0x000F

#define YT8821_UTP_EXT_TXGE_NFR_FR_THP_CTRL_REG		0x0660
#define YT8821_UTP_EXT_NFR_TX_ABILITY			0x0008	/* BIT(3) */

/* Link status bits in specific status reg */
#define YTPHY_STATUS_LINK_PASS			0x0400
#define YTPHY_LINK_UP_TIMEOUT			1000

/*
 * YT9215S 5-port switch register access window.
 *
 * i-version: align with the mainline Linux yt921x DSA driver (v6.19), which
 * is the driver the OpenWrt RD15 ports use to bring these exact LAN ports up
 * at ~910 Mb/s.  The SMI window is a 2-register interface encoded by bit1
 * (ADDR/DATA) and bit0 (WRITE/READ) of the MII register number:
 *   ADDR  + WRITE = MII reg 0   : write hi16 then lo16 to the SAME reg 0
 *   DATA  + WRITE = MII reg 2   : write hi16 then lo16 to the SAME reg 2
 *   DATA  + READ  = MII reg 3   : read  hi16 then lo16 from the SAME reg 3
 *
 * The earlier reverse-engineered version used four distinct regs
 * (0=addr_hi, 1=addr_lo, 2=data_hi, 3=data_lo).  If the silicon implements the
 * mainline "write twice to one reg" latching, that older scheme put the low
 * half-words into the wrong (READ-window) registers and every switch register
 * write silently failed -- which is exactly the "LAN dead while PHY alive"
 * symptom.  Keep the old macro names as aliases for compatibility.
 */
#define YT_SW_MDIO_ADDR			0x1d
#define YT_SW_REG_ADDR_WR		0	/* ADDR|WRITE: write hi then lo */
#define YT_SW_REG_DATA_WR		2	/* DATA|WRITE: write hi then lo */
#define YT_SW_REG_DATA_RD		3	/* DATA|READ : read  hi then lo */
#define YT_SW_REG_PAGE_HI		YT_SW_REG_ADDR_WR
#define YT_SW_REG_PAGE_LO		YT_SW_REG_ADDR_WR
#define YT_SW_REG_DATA_HI		YT_SW_REG_DATA_WR
#define YT_SW_REG_DATA_LO		YT_SW_REG_DATA_WR

/* YT9215S init sequence: internal ports I_P0..I_P4, external E_P0/E_P1 */
#define YT_SW_REG_IP0			0x00080100
#define YT_SW_REG_IP1			0x00080104
#define YT_SW_REG_IP2			0x00080108
#define YT_SW_REG_IP3			0x0008010c
#define YT_SW_REG_IP4			0x00080110
#define YT_SW_REG_EP0			0x00080120
#define YT_SW_REG_SERDES		0x00080394
#define YT_SW_REG_EP0_START		0x00080028
#define YT_SW_REG_EP0_SPEED		0x0008008c
#define YT_SW_REG_EP1_SPEED		0x00080090

/* YT9215S CPU/uplink port + VLAN registers.
 * Offsets/bit layout verified against Linux mainline
 * drivers/net/dsa/yt921x.c (YT921X_EXT_CPU_PORT / VLANn_CTRL). */
#define YT_SW_REG_EXT_CPU_PORT		0x0008000c
#define YT_SW_EXT_CPU_PORT_TAG_EN	0x8000	/* BIT(15) - DSA tag, NOT used in U-Boot */
#define YT_SW_EXT_CPU_PORT_EN		0x4000	/* BIT(14) - enable external CPU port */
#define YT_SW_EXT_CPU_PORT_PORT(x)	((x) & 0xf)

#define YT_SW_REG_VLAN_CTRL(n)		(0x000188000 + 8 * (n))
#define YT_SW_VLAN_CTRL_PORT(p)		(1u << ((p) + 7))	/* GENMASK(17,7) */
#define YT_SW_REG_VLAN_CTRL1(n)		(0x000188004 + 8 * (n))
#define YT_SW_VLAN_CTRL1_UNTAG_PORT(p)	(1u << ((p) + 8))	/* GENMASK(18,8) */

#define YT_SW_REG_PORT_VLAN_CTRL(p)	(0x000230010 + 4 * (p))
#define YT_SW_REG_PORT_VLAN_CTRL1(p)	(0x000230080 + 4 * (p))

/* YT9215S port isolation, flooding and CPU-copy registers.
 *
 * These are the pieces mainline Linux sets in yt921x_dsa_setup() /
 * yt921x_port_setup() / yt921x_bridge_flags().  Without them the LAN PHY
 * LEDs light up but ARP/DHCP frames never reach the CPU/uplink port:
 * "LED on but no IP" -- exactly the BE3600 symptom. */
#define YT_SW_REG_PORT_ISOLATION(p)	(0x000180294 + 4 * (p))
#define YT_SW_PORT_ISOLATION_BLOCKn(p)	(1u << (p))

#define YT_SW_REG_FILTER_UNK_UCAST	0x000180508
#define YT_SW_REG_FILTER_UNK_MCAST	0x00018050c
#define YT_SW_REG_FILTER_MCAST		0x000180510
#define YT_SW_REG_FILTER_BCAST		0x000180514
#define YT_SW_FILTER_PORTS_M		0x7ffu		/* GENMASK(10, 0) */
#define YT_SW_FILTER_PORTn(p)		(1u << (p))

#define YT_SW_REG_CPU_COPY		0x000180690
#define YT_SW_CPU_COPY_TO_EXT_CPU	0x00000001u	/* BIT(0) */

void ipq_yt8821_switch_init(void);
int ipq_yt8821_phy_init(struct phy_ops **ops, u32 phy_id);
/* PPE port2 / GMAC1 uplink to YT9215S port8: fixed 2500BASE-X FULL,
 * no MDIO PHY.  Mirrors OpenWrt 0804 DTB "phy-mode=2500base-x" +
 * "fixed-link { speed = <2500>; full-duplex; }". */
int ipq_yt8821_fixed_phy_init(struct phy_ops **ops);

#endif /* _IPQ_YT8821_H_ */
