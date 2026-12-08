/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Shared layout of the AF server command block, test protocol 0.1
 *  (#19, test 1: real-mode callback round trip).
 *
 *  The block lives in DOS memory, allocated by AFSRV.EXE. Real-mode
 *  clients find it with the INT 2Fh install check:
 *
 *      in:  AX = AFSRV_MPX_CHECK (DA00h)
 *      out: AL = FFh, BX = AFSRV_MPX_SIG ('AF'), ES:DI = command block
 *
 *  and call the server with a far call to entrySeg:entryOff. All fields
 *  are packed and little-endian; this header is used by 16-bit (OpenWatcom)
 *  and 32-bit (DJGPP) code alike, so it only uses fixed-size types.
 */

#ifndef AFSRV_H
#define AFSRV_H

#define AFSRV_MPX_CHECK 0xDA00u
#define AFSRV_MPX_SIG   0x4146u /* 'AF' */

#define AFSRV_MAGIC0 'A'
#define AFSRV_MAGIC1 'F'
#define AFSRV_MAGIC2 'S'
#define AFSRV_MAGIC3 'V'

#define AFSRV_VERSION 0x0001u /* test protocol 0.1 */

#define AFSRV_BLOCK_BYTES 4096u
#define AFSRV_STUB_OFFSET 0x0100u /* INT 2Fh stub */
#define AFSRV_GUARD_OFFSET 0x0200u /* rest of the block: never written */

/* Operations */
#define AF_OP_PING 0x0001u

/* Status codes */
#define AF_OK 0x0000u
#define AF_ERR_UNKNOWN_OP 0x0001u
#define AF_ERR_BUSY 0x0002u
#define AF_ERR_BAD_SIZE 0x0003u

#define AF_PING_XOR 0xA5C3E10Ful

#pragma pack(push, 1)
typedef struct {
	/* Header: written once by the server */
	char magic[4];                /* 00 "AFSV" */
	unsigned short version;       /* 04 */
	unsigned short blockSize;     /* 06 */
	unsigned short entryOff;      /* 08 real-mode callback */
	unsigned short entrySeg;      /* 0A */
	unsigned short stubOff;       /* 0C */
	unsigned short reserved0;     /* 0E */

	/* Batch state */
	volatile unsigned char busy;  /* 10 1 while the server runs */
	unsigned char flags;          /* 11 */
	unsigned short status;        /* 12 */
	unsigned short seq;           /* 14 set by the client, echoed */
	unsigned short seqOut;        /* 16 */
	unsigned long callCount;      /* 18 incremented per call */
	unsigned long reserved1;      /* 1C */

	/* One command (test protocol: no queue yet) */
	unsigned short op;            /* 20 */
	unsigned short size;          /* 22 bytes of this command */
	unsigned long token;          /* 24 */
	unsigned long reply;          /* 28 */
} AfSrvBlock;
#pragma pack(pop)

#define AF_PING_SIZE 12u /* op, size, token, reply */

#endif
