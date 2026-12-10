/*
   drbdmeta.c

   This file is part of DRBD by Philipp Reisner and Lars Ellenberg.

   Copyright (C) 2004-2008, LINBIT Information Technologies GmbH
   Copyright (C) 2004-2008, Philipp Reisner <philipp.reisner@linbit.com>
   Copyright (C) 2004-2008, Lars Ellenberg  <lars.ellenberg@linbit.com>

   drbd is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2, or (at your option)
   any later version.

   drbd is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with drbd; see the file COPYING.  If not, write to
   the Free Software Foundation, 675 Mass Ave, Cambridge, MA 02139, USA.

 */

/* have the <sys/....h> first, otherwise you get e.g. "redefined" types from
 * sys/types.h and other weird stuff */

/* Note: With WinDRBD integration, some of the low level I/O functions
 * have moved to drbdmeta_{linux,windrbd}.c
 */

#define _GNU_SOURCE
#define _XOPEN_SOURCE 600
#define _FILE_OFFSET_BITS 64

#include <sys/types.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/time.h>
#include <sys/wait.h>

#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <getopt.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>

#include <linux/major.h>
#include <linux/kdev_t.h>
#include <linux/drbd.h>		/* only use DRBD_MAGIC from here! */
#include <linux/fs.h>           /* for BLKFLSBUF */

#include "drbd_endian.h"
#include "drbdtool_common.h"
#include "drbd_strings.h"
#include "drbd_meta_data.h"

#include "drbdmeta_parser.h"

#include "config.h"
#include "drbdmeta.h"

typedef void (*dump_func)(
		const struct format *const cfg,
		const char *const buffer, const size_t length, const off_t offset, enum md_open_rc rc);

extern FILE* yyin;
YYSTYPE yylval;

int	force = 0;
int	quiet = 0;
int	verbose = 0;
static int quiet_suppressed = 0; /* counts confirmations suppressed by --force --quiet */
int	ignore_sanity_checks = 0;
int	dry_run = 0;
int     option_peer_max_bio_size = 0;
int     option_node_id = -1;
unsigned option_al_stripes = 1;
unsigned option_al_stripe_size_4k = 8;
unsigned option_al_stripes_used = 0;
unsigned option_bm_block_size = 0;
const char *option_bm_block_size_str = NULL;
uint64_t option_effective_size = 0;
uint64_t option_diskful_peer_mask = 0;
uint64_t option_peer_mask = 0;
uint64_t option_slot_mask = 0;
int	option_max_peers = -1;
const char *option_initial_current_uuid = NULL;
bool option_consistent = false;
bool option_uptodate = false;
bool option_peers_outdated = false;
bool option_rotate_uuids = false;
uint64_t option_start_offset = 0;
uint64_t option_max_extents = 0;
enum cbt_dump_mode {
	CBT_DUMP_MODE_DIRTY,
	CBT_DUMP_MODE_ZERO,
} option_cbt_dump_mode = CBT_DUMP_MODE_DIRTY;
/* thin_dump output to take the zero extents from, for the tests */
const char *option_thin_dump;
/* the data of the volume, for the zero extents of a dm-thin volume */
const char *option_data_device;

static uint64_t generate_random_uuid(void)
{
	int i;
	for (i = 0; i < 4; i++) {
		uint64_t val;
		get_random_bytes(&val, sizeof(val));
		val &= ~UINT64_C(1); /* bit 0 is reserved by the DRBD module */
		if (val != 0 && val != UUID_JUST_CREATED)
			return val;
	}
	fprintf(stderr, "Failed to generate a valid random UUID\n");
	exit(20);
}

/* for dump-superblock */
enum {
    DUMP_AUTO,
    DUMP_HEX,
    DUMP_BINARY,
    DUMP_JSON
} option_output_fmt;
bool option_output_fmt_seen = false;

enum initialize_bitmap_mode {
	/* Yes, I'm going to prefix these with IBM ;-) */

	IBM_ZEROOUT, /* ioctl, with fallback to pwrite */
	IBM_ZEROOUT_IOCTL_ONLY, /* ioctl or fail */
	IBM_ZEROOUT_PWRITE, /* do not even attempt the ioctl */

	/* MAYBE: allow to select BLKDISCARD, BLKDISCARDZEROES */

	IBM_SET_ALL, /* set (instead of clear) the whole bitmap area */
	IBM_SKIP, /* do not initialize bitmap area, leave as is */
};

enum initialize_bitmap_mode option_initialize_bitmap_mode = IBM_ZEROOUT;
bool option_initialize_bitmap_mode_seen = false;

/* Long options without a short equivalent. getopt_long() returns these values,
 * except for the flag-setting entries, which store OPT_FLAG_SET and return 0.
 */
enum metaopt_long_only {
	OPT_FLAG_SET = 1000,
	OPT_INITIAL_CURRENT_UUID,
	OPT_CONSISTENT,
	OPT_UPTODATE,
	OPT_PEERS_OUTDATED,
	OPT_ROTATE_UUIDS,
	OPT_VAR_LIB_DRBD,
	OPT_PEERS,
	OPT_BITMAP_SLOTS,
	OPT_MAX_PEERS,
	OPT_START_OFFSET,
	OPT_MAX_EXTENTS,
	OPT_MODE,
	OPT_THIN_DUMP,
	OPT_DATA_DEVICE,
};

struct option metaopt[] = {
    { "ignore-sanity-checks",  no_argument, &ignore_sanity_checks, OPT_FLAG_SET },
    { "dry-run",  no_argument, &dry_run, OPT_FLAG_SET },
    { "tentative", no_argument, &dry_run, OPT_FLAG_SET },
    { "force",  no_argument,    0, 'f' },
    { "quiet",  no_argument,    0, 'q' },
    { "verbose",  no_argument,    0, 'v' },
    { "peer-max-bio-size",  required_argument, NULL, 'p' },
    { "node-id",  required_argument, NULL, 'i' },
    { "effective-size",  required_argument, NULL, 'Z' },
    { "diskful-peers",  required_argument, NULL, 'D' },
    { "al-stripes",  required_argument, NULL, 's' },
    { "al-stripe-size-kB",  required_argument, NULL, 'z' },
    { "bitmap-block-size",  required_argument, NULL, 'B' },
    { "initialize-bitmap",  required_argument, NULL, 'b' },
    { "output-format",  required_argument, NULL, 'o' },
    { "initial-current-uuid", required_argument, NULL, OPT_INITIAL_CURRENT_UUID },
    { "consistent", no_argument, NULL, OPT_CONSISTENT },
    { "uptodate", no_argument, NULL, OPT_UPTODATE },
    { "peers-outdated", no_argument, NULL, OPT_PEERS_OUTDATED },
    { "rotate-uuids", no_argument, NULL, OPT_ROTATE_UUIDS },
    { "var-lib-drbd", required_argument, NULL, OPT_VAR_LIB_DRBD },
    { "peers", required_argument, NULL, OPT_PEERS },
    { "bitmap-slots", required_argument, NULL, OPT_BITMAP_SLOTS },
    { "max-peers", required_argument, NULL, OPT_MAX_PEERS },
    { "start-offset", required_argument, NULL, OPT_START_OFFSET },
    { "max-extents", required_argument, NULL, OPT_MAX_EXTENTS },
    { "mode", required_argument, NULL, OPT_MODE },
    { "thin-dump", required_argument, NULL, OPT_THIN_DUMP },
    { "data-device", required_argument, NULL, OPT_DATA_DEVICE },
    { NULL,     0,              0, 0 },
};

/* FIXME? should use sector_t and off_t, not long/uint64_t ... */

/* Note RETURN VALUES:
 * exit code convention: int vXY_something() and meta_blah return some negative
 * error code, usually -1, when failed, 0 for success.
 *
 * FIXME some of the return -1; probably should better be exit(something);
 * or some of the exit() should be rather some return?
 *
 * AND, the exit codes should follow some defined scheme.
 */

/*
 * confirmed_ex - ask for confirmation, optionally with a context preamble.
 *
 * context: informational message printed before the question; may be NULL.
 *          Suppressed when --force --quiet is in effect (auto-confirmed anyway).
 * question: the yes/no question itself.
 *
 * In force mode, auto-confirms. With --quiet, suppresses all output.
 * In interactive mode (no --force), context and question are always shown.
 */
bool confirmed_ex(const char *context, const char *question)
{
	const char yes[] = "yes";
	const ssize_t N = sizeof(yes);
	char *answer = NULL;
	size_t n = 0;
	bool ok;

	if (force && quiet) {
		quiet_suppressed++;
		return true;
	}

	if (context)
		fprintf(stderr, "\n%s\n", context);
	fprintf(stderr, "\n%s\n", question);

	if (force) {
		fprintf(stderr, "*** confirmation forced via --force option ***\n");
		return true;
	}

	if (!isatty(fileno(stdin))) {
		fprintf(stderr, "stdin not a TTY, not waiting for confirmation\n");
		return false;
	}

	fprintf(stderr, "[need to type '%s' to confirm] ", yes);
	ok = getline(&answer,&n,stdin) == N &&
		strncmp(answer,yes,N-1) == 0;
	free(answer);
	fprintf(stderr, "\n");

	return ok;
}

bool confirmed(const char *text)
{
	return confirmed_ex(NULL, text);
}

/*
 * FIXME
 *
 * when configuring a drbd device:
 *
 * Require valid drbd meta data at the respective location.  A meta data
 * block would only be created by the drbdmeta command.
 *
 * (How) do we want to implement this: A meta data block contains some
 * reference to the physical device it belongs. Refuse to attach not
 * corresponding meta data.
 *
 * THINK: put a checksum within the on-disk meta data block, too?
 *
 * When asked to create a new meta data block, the drbdmeta command
 * warns loudly if either the data device or the meta data device seem
 * to contain some data, and requires explicit confirmation anyways.
 *
 * See current implementation in check_for_existing_data below.
 *
 * XXX should also be done for meta-data != internal, i.e.  refuse to
 * create meta data blocks on a device that seems to be in use for
 * something else.
 *
 * Maybe with an external meta data device, we want to require a "meta
 * data device super block", which could also serve as TOC to the meta
 * data, once we have variable size meta data.  Other option could be a
 * /var/lib/drbd/md-toc plain file, and some magic block on every device
 * that serves as md storage.
 *
 * For certain content on the lower level device, we should refuse
 * always.  e.g. refuse to be created on top of a LVM2 physical volume,
 * or on top of swap space. This would require people to do an dd
 * if=/dev/zero of=device.  Protects them from shooting themselves,
 * and blaming us...
 */

/* reiserfs sb offset is 64k plus
 * align it to 4k, in case someone has unusual hard sect size (!= 512),
 * otherwise direct io will fail with EINVAL */
#define SO_MUCH (68*1024)

#define MD_AL_OFFSET_07        8
#define MD_AL_MAX_SECT_07     64
#define MD_BM_OFFSET_07        (MD_AL_OFFSET_07 + MD_AL_MAX_SECT_07)
#define MD_RESERVED_SECT_07    ( (uint64_t)(128ULL << 11) )
#define MD_BM_MAX_BYTE_07      ( (uint64_t)(MD_RESERVED_SECT_07 - MD_BM_OFFSET_07)*512 )
#if BITS_PER_LONG == 32
#define MD_BM_MAX_BYTE_FLEX    ( (uint64_t)(1ULL << (32-3)) )
#else
#define MD_BM_MAX_BYTE_FLEX    ( (uint64_t)(1ULL << (38-3)) )
#endif

#define DEFAULT_BM_BLOCK_SIZE  BM_BLOCK_SIZE_4k

#define DRBD_MD_MAGIC_06   (DRBD_MAGIC+2)
#define DRBD_MD_MAGIC_07   (DRBD_MAGIC+3)
#define DRBD_MD_MAGIC_08   (DRBD_MAGIC+4)
#define DRBD_MD_MAGIC_84_UNCLEAN   (DRBD_MAGIC+5)
#define DRBD_MD_MAGIC_09   (DRBD_MAGIC+6)

/* Meta data features which drbdmeta maintains correctly. Its own counterpart
 * of the DRBD module's DRBD_MD_FEATURES.
 */
#define DRBD_MD_FEATURES (DRBD_MDFF_DIVERGENCE_BITMAP | DRBD_MDFF_BITMAP_AUTHORITATIVE | \
			  DRBD_MDFF_CBT)

/*
 * }
 * end of should-be-shared
 */

/*
 * global variables and data types
 */

/* buffer_size has to be a multiple of 4096, and at least 32k.
 * Pending a "nice" implementation of replay_al_84 for striped activity log,
 * I chose a big buffer hopefully large enough to hold the whole activity log,
 * even with "large" number of stripes and stripe sizes.
 *
 * If you chose to change buffer_size, double check also fprintf_bm_chunk(),
 * and how it calculates its chunk size.
 */
const size_t buffer_size = 32 * 1024 * 1024;
size_t pagesize; /* = sysconf(_SC_PAGESIZE) */
int opened_odirect = 1;
void *on_disk_buffer = NULL;
int global_argc;
char **global_argv;
char *progname = NULL;

struct format_ops f_ops[];
/*
 * -- DRBD 0.6 --------------------------------------
 */

struct __packed md_on_disk_06 {
	be_u32 gc[GEN_CNT_SIZE];	/* generation counter */
	be_u32 magic;
};

void md_disk_06_to_cpu(struct md_cpu *cpu, const struct md_on_disk_06 *disk)
{
	int i;

	memset(cpu, 0, sizeof(*cpu));
	for (i = 0; i < GEN_CNT_SIZE; i++)
		cpu->gc[i] = be32_to_cpu(disk->gc[i].be);
	cpu->magic = be32_to_cpu(disk->magic.be);
	cpu->max_peers = 1;
}

void md_cpu_to_disk_06(struct md_on_disk_06 *disk, struct md_cpu *cpu)
{
	int i;

	for (i = 0; i < GEN_CNT_SIZE; i++)
		disk->gc[i].be = cpu_to_be32(cpu->gc[i]);
	disk->magic.be = cpu_to_be32(cpu->magic);
}

int v06_validate_md(struct format *cfg)
{
	if (cfg->md.magic != DRBD_MD_MAGIC_06) {
		fprintf(stderr, "v06 Magic number not found\n");
		return -1;
	}
	return 0;
}

/*
 * -- DRBD 0.7 --------------------------------------
 */
unsigned long bm_bytes(const struct md_cpu * const md, uint64_t sectors);

struct __packed md_on_disk_07 {
	be_u64 la_kb;		/* last agreed size. */
	be_u32 gc[GEN_CNT_SIZE];	/* generation counter */
	be_u32 magic;
	be_u32 md_size_kb;
	be_s32 al_offset;	/* signed sector offset to this block */
	be_u32 al_nr_extents;	/* important for restoring the AL */
	be_s32 bm_offset;	/* signed sector offset to the bitmap, from here */
	char reserved[8 * 512 - 48];
};

void md_disk_07_to_cpu(struct md_cpu *cpu, const struct md_on_disk_07 *disk)
{
	int i;

	memset(cpu, 0, sizeof(*cpu));
	cpu->effective_size = be64_to_cpu(disk->la_kb.be) << 1;
	for (i = 0; i < GEN_CNT_SIZE; i++)
		cpu->gc[i] = be32_to_cpu(disk->gc[i].be);
	cpu->magic = be32_to_cpu(disk->magic.be);
	cpu->md_size_sect = be32_to_cpu(disk->md_size_kb.be) << 1;
	cpu->al_offset = be32_to_cpu(disk->al_offset.be);
	cpu->al_nr_extents = be32_to_cpu(disk->al_nr_extents.be);
	cpu->bm_offset = be32_to_cpu(disk->bm_offset.be);
	cpu->bm_bytes_per_bit = BM_BLOCK_SIZE_4k;
	cpu->max_peers = 1;
	cpu->al_stripes = 1;
	cpu->al_stripe_size_4k = 8;
}

void md_cpu_to_disk_07(struct md_on_disk_07 *disk, const struct md_cpu * const cpu)
{
	int i;

	disk->la_kb.be = cpu_to_be64(cpu->effective_size >> 1);
	for (i = 0; i < GEN_CNT_SIZE; i++)
		disk->gc[i].be = cpu_to_be32(cpu->gc[i]);
	disk->magic.be = cpu_to_be32(cpu->magic);
	disk->md_size_kb.be = cpu_to_be32(cpu->md_size_sect >> 1);
	disk->al_offset.be = cpu_to_be32(cpu->al_offset);
	disk->al_nr_extents.be = cpu_to_be32(cpu->al_nr_extents);
	disk->bm_offset.be = cpu_to_be32(cpu->bm_offset);
	memset(disk->reserved, 0, sizeof(disk->reserved));
}

int is_valid_md(enum md_format f,
	const struct md_cpu * const md, const int md_index, const uint64_t ll_size)
{
	uint64_t md_size_sect;
	const char *v = f_ops[f].name;
	int al_size_sect;
	int n;

	ASSERT(f == DRBD_V07 || f == DRBD_V08 || f == DRBD_V09);

	if ((f == DRBD_V07 && md->magic != DRBD_MD_MAGIC_07) ||
	    (f == DRBD_V08 && md->magic != DRBD_MD_MAGIC_08
			  && md->magic != DRBD_MD_MAGIC_84_UNCLEAN) ||
	    (f == DRBD_V09 && md->magic != DRBD_MD_MAGIC_09)) {
		if (verbose >= 1)
			fprintf(stderr, "%s Magic number not found\n", v);
		return 0;
	}

	if (f == DRBD_V08 && md->bm_bytes_per_bit != BM_BLOCK_SIZE_4k) {
		fprintf(stderr, "%s unexpected bm_bytes_per_bit: %u (expected %u)\n",
			v, md->bm_bytes_per_bit, BM_BLOCK_SIZE_4k);
		return 0;
	}

	if (md->max_peers < 1 || md->max_peers > DRBD_PEERS_MAX - 1) {
		fprintf(stderr, "%s max-peers value %d out of bounds\n",
			v, md->max_peers);
		return 0;
	}
	if (md->node_id < -1 || md->node_id > DRBD_PEERS_MAX - 1) {
		fprintf(stderr, "%s device node-id value %d out of bounds\n",
			v, md->node_id);
		return 0;
	}
	for (n = 0; n < md->max_peers; n++) {
		if (md->peers[n].bitmap_index < -1 || md->peers[n].bitmap_index > DRBD_PEERS_MAX - 1) {
			fprintf(stderr, "%s peer device %d node-id value %d out of bounds\n",
				v, n, md->peers[n].bitmap_index);
			return 0;
		}
	}

	al_size_sect = md->al_stripes * md->al_stripe_size_4k * 8;

	switch(md_index) {
	default:
	case DRBD_MD_INDEX_INTERNAL:
	case DRBD_MD_INDEX_FLEX_EXT:
		if (md->al_offset != MD_AL_OFFSET_07) {
			fprintf(stderr, "%s Magic number (al_offset) not found\n", v);
			fprintf(stderr, "\texpected: %d, found %d\n",
				MD_AL_OFFSET_07, md->al_offset);
			return 0;
		}
		if (md->bm_offset != MD_AL_OFFSET_07 + al_size_sect) {
			fprintf(stderr, "%s bm_offset: expected %d, found %d\n", v,
				MD_AL_OFFSET_07 + al_size_sect, md->bm_offset);
			return 0;
		}
		break;
	case DRBD_MD_INDEX_FLEX_INT:
		if (md->al_offset != -al_size_sect) {
			fprintf(stderr, "%s al_offset: expected %d, found %d\n", v,
				-al_size_sect, md->al_offset);
			return 0;
		}

		md_size_sect = bm_bytes(md, ll_size >> 9) >> 9;
		md_size_sect = ALIGN(md_size_sect, 8);    /* align on 4K blocks */
		/* plus the "drbd meta data super block",
		 * and the activity log; unit still sectors */
		md_size_sect += MD_AL_OFFSET_07 + al_size_sect;

		if (md->bm_offset != -(int64_t)md_size_sect + MD_AL_OFFSET_07) {
			fprintf(stderr, "strange bm_offset %d (expected: "D64")\n",
					md->bm_offset, -(int64_t)md_size_sect + MD_AL_OFFSET_07);
			return 0;
		};
		if (md->md_size_sect != md_size_sect) {
			fprintf(stderr, "strange md_size_sect %u (expected: "U64")\n",
					md->md_size_sect, md_size_sect);
			if (f != DRBD_V07)
				return 0;
			/* else not an error,
			 * was inconsistently implemented in v07 */
		}
		break;
	}

	/* FIXME consistency check, effevtive_size < ll_device_size,
	 * no overlap with internal meta data,
	 * no overlap of flexible meta data offsets/sizes
	 * ...
	 */

	return 1; /* VALID */
}

/*
 * these stay the same for 0.8, too:
 */

struct al_sector_cpu {
	uint32_t magic;
	uint32_t tr_number;
	struct {
		uint32_t pos;
		uint32_t extent;
	} updates[62];
	uint32_t xor_sum;
};

struct __packed al_sector_on_disk {
	be_u32 magic;
	be_u32 tr_number;
	struct __packed {
		be_u32 pos;
		be_u32 extent;
	} updates[62];
	be_u32 xor_sum;
	be_u32 pad;
};

int v07_al_disk_to_cpu(struct al_sector_cpu *al_cpu, struct al_sector_on_disk *al_disk)
{
	uint32_t xor_sum = 0;
	int i;
	al_cpu->magic = be32_to_cpu(al_disk->magic.be);
	al_cpu->tr_number = be32_to_cpu(al_disk->tr_number.be);
	for (i = 0; i < 62; i++) {
		al_cpu->updates[i].pos = be32_to_cpu(al_disk->updates[i].pos.be);
		al_cpu->updates[i].extent = be32_to_cpu(al_disk->updates[i].extent.be);
		xor_sum ^= al_cpu->updates[i].extent;
	}
	al_cpu->xor_sum = be32_to_cpu(al_disk->xor_sum.be);
	return al_cpu->magic == DRBD_MAGIC &&
		al_cpu->xor_sum == xor_sum;
}

/*
 * -- DRBD 8.0, 8.2, 8.3 --------------------------------------
 */

struct __packed md_on_disk_08 {
	be_u64 effective_size;	/* last agreed size. */
	be_u64 uuid[UI_SIZE];   // UUIDs.
	be_u64 device_uuid;
	be_u64 reserved_u64_1;
	be_u32 flags;
	be_u32 magic;
	be_u32 md_size_sect;
	be_s32 al_offset;	/* signed sector offset to this block */
	be_u32 al_nr_extents;	/* important for restoring the AL */
	be_s32 bm_offset;	/* signed sector offset to the bitmap, from here */
	be_u32 bm_bytes_per_bit;
	be_u32 la_peer_max_bio_size; /* last peer max_bio_size */

	/* see al_tr_number_to_on_disk_sector() */
	be_u32 al_stripes;
	be_u32 al_stripe_size_4k;

	be_u32 reserved_u32[1];

	char reserved[8 * 512 - (8*(UI_SIZE+3)+4*11)];
};

void md_disk_08_to_cpu(struct md_cpu *cpu, const struct md_on_disk_08 *disk)
{
	int i;

	memset(cpu, 0, sizeof(*cpu));
	cpu->effective_size = be64_to_cpu(disk->effective_size.be);
	cpu->current_uuid = be64_to_cpu(disk->uuid[UI_CURRENT].be);
	cpu->peers[0].bitmap_uuid = be64_to_cpu(disk->uuid[UI_BITMAP].be);
	for (i = 0; i < HISTORY_UUIDS_V08; i++)
		cpu->history_uuids[i] =
			be64_to_cpu(disk->uuid[UI_HISTORY_START + i].be);
	cpu->device_uuid = be64_to_cpu(disk->device_uuid.be);
	cpu->flags = be32_to_cpu(disk->flags.be);
	cpu->magic = be32_to_cpu(disk->magic.be);
	cpu->md_size_sect = be32_to_cpu(disk->md_size_sect.be);
	cpu->al_offset = be32_to_cpu(disk->al_offset.be);
	cpu->al_nr_extents = be32_to_cpu(disk->al_nr_extents.be);
	cpu->bm_offset = be32_to_cpu(disk->bm_offset.be);
	cpu->bm_bytes_per_bit = be32_to_cpu(disk->bm_bytes_per_bit.be);
	cpu->la_peer_max_bio_size = be32_to_cpu(disk->la_peer_max_bio_size.be);
	cpu->max_peers = 1;
	cpu->al_stripes = be32_to_cpu(disk->al_stripes.be);
	cpu->al_stripe_size_4k = be32_to_cpu(disk->al_stripe_size_4k.be);

	/* not set? --> default to old fixed size activity log */
	if (cpu->al_stripes == 0 && cpu->al_stripe_size_4k == 0) {
		cpu->al_stripes = 1;
		cpu->al_stripe_size_4k = 8;
	}
}

void md_cpu_to_disk_08(struct md_on_disk_08 *disk, const struct md_cpu *cpu)
{
	int i;

	memset(disk, 0, sizeof(*disk));

	disk->effective_size.be = cpu_to_be64(cpu->effective_size);
	disk->uuid[UI_CURRENT].be = cpu_to_be64(cpu->current_uuid);
	disk->uuid[UI_BITMAP].be = cpu_to_be64(cpu->peers[0].bitmap_uuid);
	for (i = 0; i < HISTORY_UUIDS_V08; i++)
		disk->uuid[UI_HISTORY_START + i].be =
			cpu_to_be64(cpu->history_uuids[i]);
	disk->device_uuid.be = cpu_to_be64(cpu->device_uuid);
	disk->flags.be = cpu_to_be32(cpu->flags);
	disk->magic.be = cpu_to_be32(cpu->magic);
	disk->md_size_sect.be = cpu_to_be32(cpu->md_size_sect);
	disk->al_offset.be = cpu_to_be32(cpu->al_offset);
	disk->al_nr_extents.be = cpu_to_be32(cpu->al_nr_extents);
	disk->bm_offset.be = cpu_to_be32(cpu->bm_offset);
	disk->bm_bytes_per_bit.be = cpu_to_be32(cpu->bm_bytes_per_bit);
	disk->la_peer_max_bio_size.be = cpu_to_be32(cpu->la_peer_max_bio_size);
	disk->al_stripes.be = cpu_to_be32(cpu->al_stripes);
	disk->al_stripe_size_4k.be = cpu_to_be32(cpu->al_stripe_size_4k);
}

/*
 * -- DRBD 8.4 --------------------------------------
 */

/* from DRBD 8.4 linux/drbd/drbd_limits.h, DRBD_AL_EXTENTS_MAX */
#define AL_EXTENTS_MAX  65534

struct al_4k_cpu {
	uint32_t	magic;
	uint32_t	tr_number;
	uint32_t	crc32c;
	uint16_t	transaction_type;
	uint16_t	n_updates;
	uint16_t	context_size;
	uint16_t	context_start_slot_nr;
	uint32_t	__reserved[4];
	uint16_t	update_slot_nr[AL_UPDATES_PER_TRANSACTION];
	uint32_t	update_extent_nr[AL_UPDATES_PER_TRANSACTION];
	uint32_t	context[AL_CONTEXT_PER_TRANSACTION];
	uint32_t	is_valid;
};


/* --- */

int v84_al_disk_to_cpu(struct al_4k_cpu *al_cpu, struct al_transaction_on_disk *al_disk)
{
	unsigned crc = 0;
	unsigned i;

	al_cpu->magic                 = be32_to_cpu(al_disk->magic.be);
	al_cpu->tr_number             = be32_to_cpu(al_disk->tr_number.be);
	al_cpu->crc32c                = be32_to_cpu(al_disk->crc32c.be);
	al_cpu->transaction_type      = be16_to_cpu(al_disk->transaction_type.be);
	al_cpu->n_updates             = be16_to_cpu(al_disk->n_updates.be);
	al_cpu->context_size          = be16_to_cpu(al_disk->context_size.be);
	al_cpu->context_start_slot_nr = be16_to_cpu(al_disk->context_start_slot_nr.be);

	/* reserverd al_disk->__reserved[4] */

	for (i=0; i < AL_UPDATES_PER_TRANSACTION; i++)
		al_cpu->update_slot_nr[i] = be16_to_cpu(al_disk->update_slot_nr[i].be);
	for (i=0; i < AL_UPDATES_PER_TRANSACTION; i++)
		al_cpu->update_extent_nr[i] = be32_to_cpu(al_disk->update_extent_nr[i].be);
	for (i=0; i < AL_CONTEXT_PER_TRANSACTION; i++)
		al_cpu->context[i] = be32_to_cpu(al_disk->context[i].be);

	al_disk->crc32c.be = 0;
	crc = crc32c(crc, (void*)al_disk, 4096);
	al_cpu->is_valid = (al_cpu->magic == DRBD_AL_MAGIC && al_cpu->crc32c == crc);
	return al_cpu->is_valid;
}

/*
 * -- DRBD 9.0 --------------------------------------
 */
/* struct meta_data_on_disk_9 is in drbd_meta_data.h */

void md_disk_09_to_cpu(struct md_cpu *cpu, const struct meta_data_on_disk_9 *disk)
{
	int p, i;

	memset(cpu, 0, sizeof(*cpu));
	cpu->effective_size = be64_to_cpu(disk->effective_size.be);
	cpu->device_uuid = be64_to_cpu(disk->device_uuid.be);
	cpu->flags = be32_to_cpu(disk->flags.be);
	cpu->members = be64_to_cpu(disk->members.be);
	cpu->features = be64_to_cpu(disk->features.be);
	cpu->magic = be32_to_cpu(disk->magic.be);
	cpu->md_size_sect = be32_to_cpu(disk->md_size_sect.be);
	cpu->al_offset = be32_to_cpu(disk->al_offset.be);
	cpu->al_nr_extents = be32_to_cpu(disk->al_nr_extents.be);
	cpu->bm_offset = be32_to_cpu(disk->bm_offset.be);
	cpu->bm_bytes_per_bit = be32_to_cpu(disk->bm_bytes_per_bit.be);
	cpu->la_peer_max_bio_size = be32_to_cpu(disk->la_peer_max_bio_size.be);
	cpu->max_peers = be32_to_cpu(disk->bm_max_peers.be);
	cpu->node_id = be32_to_cpu(disk->node_id.be);
	cpu->al_stripes = be32_to_cpu(disk->al_stripes.be);
	cpu->al_stripe_size_4k = be32_to_cpu(disk->al_stripe_size_4k.be);

	if (cpu->max_peers > DRBD_PEERS_MAX - 1) {
		cpu->max_peers = DRBD_PEERS_MAX - 1;
	}

	cpu->current_uuid = be64_to_cpu(disk->current_uuid.be);
	for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
		cpu->peers[p].flags = be32_to_cpu(disk->peers[p].flags.be);
		cpu->peers[p].bitmap_index = be32_to_cpu(disk->peers[p].bitmap_index.be);
		cpu->peers[p].bitmap_uuid =
			be64_to_cpu(disk->peers[p].bitmap_uuid.be);
		cpu->peers[p].bitmap_dagtag =
			be64_to_cpu(disk->peers[p].bitmap_dagtag.be);

	}
	BUILD_BUG_ON(ARRAY_SIZE(cpu->history_uuids) != ARRAY_SIZE(disk->history_uuids));
	for (i = 0; i < ARRAY_SIZE(cpu->history_uuids); i++)
		cpu->history_uuids[i] = be64_to_cpu(disk->history_uuids[i].be);

	cpu->cbt.bitmap_index = -1;
	if (cpu->features & DRBD_MDFF_CBT) {
		cpu->cbt.id = be64_to_cpu(disk->cbt_bookmark.id.be);
		cpu->cbt.bitmap_uuid = be64_to_cpu(disk->cbt_bookmark.bitmap_uuid.be);
		cpu->cbt.bitmap_dagtag = be64_to_cpu(disk->cbt_bookmark.bitmap_dagtag.be);
		cpu->cbt.since = be64_to_cpu(disk->cbt_bookmark.since.be);
		cpu->cbt.flags = be32_to_cpu(disk->cbt_bookmark.flags.be);
		cpu->cbt.bitmap_index = be32_to_cpu(disk->cbt_bookmark.bitmap_index.be);
	}
}

void md_cpu_to_disk_09(struct meta_data_on_disk_9 *disk, const struct md_cpu *cpu)
{
	int p, i;

	memset(disk, 0, sizeof(*disk));
	disk->effective_size.be = cpu_to_be64(cpu->effective_size);
	disk->device_uuid.be = cpu_to_be64(cpu->device_uuid);
	disk->flags.be = cpu_to_be32(cpu->flags);
	disk->members.be = cpu_to_be64(cpu->members);
	/* Retain only the features drbdmeta understands in case features are
	 * added which require support from drbdmeta for correctness.
	 */
	disk->features.be = cpu_to_be64(cpu->features & DRBD_MD_FEATURES);
	disk->magic.be = cpu_to_be32(cpu->magic);
	disk->md_size_sect.be = cpu_to_be32(cpu->md_size_sect);
	disk->al_offset.be = cpu_to_be32(cpu->al_offset);
	disk->al_nr_extents.be = cpu_to_be32(cpu->al_nr_extents);
	disk->bm_offset.be = cpu_to_be32(cpu->bm_offset);
	disk->bm_bytes_per_bit.be = cpu_to_be32(cpu->bm_bytes_per_bit);
	disk->la_peer_max_bio_size.be = cpu_to_be32(cpu->la_peer_max_bio_size);
	disk->bm_max_peers.be = cpu_to_be32(cpu->max_peers);
	disk->node_id.be = cpu_to_be32(cpu->node_id);
	disk->al_stripes.be = cpu_to_be32(cpu->al_stripes);
	disk->al_stripe_size_4k.be = cpu_to_be32(cpu->al_stripe_size_4k);

	disk->current_uuid.be = cpu_to_be64(cpu->current_uuid);
	for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
		disk->peers[p].flags.be = cpu_to_be32(cpu->peers[p].flags);
		disk->peers[p].bitmap_index.be = cpu_to_be32(cpu->peers[p].bitmap_index);
		disk->peers[p].bitmap_uuid.be =
			cpu_to_be64(cpu->peers[p].bitmap_uuid);
		disk->peers[p].bitmap_dagtag.be =
			cpu_to_be64(cpu->peers[p].bitmap_dagtag);

	}
	BUILD_BUG_ON(ARRAY_SIZE(disk->history_uuids) != ARRAY_SIZE(cpu->history_uuids));
	for (i = 0; i < ARRAY_SIZE(disk->history_uuids); i++)
		disk->history_uuids[i].be = cpu_to_be64(cpu->history_uuids[i]);

	disk->cbt_bookmark.id.be = cpu_to_be64(cpu->cbt.id);
	disk->cbt_bookmark.bitmap_uuid.be = cpu_to_be64(cpu->cbt.bitmap_uuid);
	disk->cbt_bookmark.bitmap_dagtag.be = cpu_to_be64(cpu->cbt.bitmap_dagtag);
	disk->cbt_bookmark.since.be = cpu_to_be64(cpu->cbt.since);
	disk->cbt_bookmark.flags.be = cpu_to_be32(cpu->cbt.flags);
	disk->cbt_bookmark.bitmap_index.be = cpu_to_be32(cpu->cbt.bitmap_index);
}

/*
 * --------------------------------------------------
 */

/* pre declarations */
void m_get_gc(struct md_cpu *md, int node_id);
void m_show_gc(struct md_cpu *md, int node_id);
void m_set_gc(struct md_cpu *md, int node_id, char **argv, int argc);
int m_outdate_gc(struct md_cpu *md);
int m_invalidate_gc(struct md_cpu *md);
void m_get_uuid(struct md_cpu *md, int node_id);
void m_show_uuid(struct md_cpu *md, int node_id);
void m_set_uuid(struct md_cpu *md, int node_id, char **argv, int argc);
void m_get_v9_uuid(struct md_cpu *md, int node_id);
void m_show_v9_uuid(struct md_cpu *md, int node_id);
void m_set_v9_uuid(struct md_cpu *md, int node_id, char **argv, int argc);
int m_outdate_uuid(struct md_cpu *md);
int m_invalidate_uuid(struct md_cpu *md);
int m_invalidate_v9_uuid(struct md_cpu *md);

int generic_md_close(struct format *cfg);

int v06_md_cpu_to_disk(struct format *cfg);
int v06_md_disk_to_cpu(struct format *cfg);
int v06_parse(struct format *cfg, char **argv, int argc, int *ai);
int v06_md_open(struct format *cfg);
int v06_md_initialize(struct format *cfg, int do_disk_writes, int max_peers);

int v07_md_cpu_to_disk(struct format *cfg);
int v07_md_disk_to_cpu(struct format *cfg);
int v07_parse(struct format *cfg, char **argv, int argc, int *ai);
int v07_md_initialize(struct format *cfg, int do_disk_writes, int max_peers);

int v07_style_md_open(struct format *cfg);

int v08_md_open(struct format *cfg);
int v08_md_cpu_to_disk(struct format *cfg);
int v08_md_disk_to_cpu(struct format *cfg);
int v08_md_initialize(struct format *cfg, int do_disk_writes, int max_peers);
int v08_md_close(struct format *cfg);

int v09_md_disk_to_cpu(struct format *cfg);
int v09_md_cpu_to_disk(struct format *cfg);
int v09_md_initialize(struct format *cfg, int do_disk_writes, int max_peers);

struct format_ops f_ops[] = {
	[DRBD_V06] = {
		     .name = "v06",
		     .args = (char *[]){"minor", NULL},
		     .parse = v06_parse,
		     .open = v06_md_open,
		     .close = generic_md_close,
		     .md_initialize = v06_md_initialize,
		     .md_disk_to_cpu = v06_md_disk_to_cpu,
		     .md_cpu_to_disk = v06_md_cpu_to_disk,
		     .get_gi = m_get_gc,
		     .show_gi = m_show_gc,
		     .set_gi = m_set_gc,
		     .outdate_gi = m_outdate_gc,
		     .invalidate_gi = m_invalidate_gc,
		     },
	[DRBD_V07] = {
		     .name = "v07",
		     .args = (char *[]){"device", "index", NULL},
		     .parse = v07_parse,
		     .open = v07_style_md_open,
		     .close = generic_md_close,
		     .md_initialize = v07_md_initialize,
		     .md_disk_to_cpu = v07_md_disk_to_cpu,
		     .md_cpu_to_disk = v07_md_cpu_to_disk,
		     .get_gi = m_get_gc,
		     .show_gi = m_show_gc,
		     .set_gi = m_set_gc,
		     .outdate_gi = m_outdate_gc,
		     .invalidate_gi = m_invalidate_gc,
		     },
	[DRBD_V08] = {
		     .name = "v08",
		     .args = (char *[]){"device", "index", NULL},
		     .parse = v07_parse,
		     .open = v08_md_open,
		     .close = v08_md_close,
		     .md_initialize = v08_md_initialize,
		     .md_disk_to_cpu = v08_md_disk_to_cpu,
		     .md_cpu_to_disk = v08_md_cpu_to_disk,
		     .get_gi = m_get_uuid,
		     .show_gi = m_show_uuid,
		     .set_gi = m_set_uuid,
		     .outdate_gi = m_outdate_uuid,
		     .invalidate_gi = m_invalidate_uuid,
		     },
	[DRBD_V09] = {
		     .name = "v09",
		     .args = (char *[]){"device", "index", NULL},
		     .parse = v07_parse,
		     .open = v08_md_open,
		     .close = v08_md_close,
		     .md_initialize = v09_md_initialize,
		     .md_disk_to_cpu = v09_md_disk_to_cpu,
		     .md_cpu_to_disk = v09_md_cpu_to_disk,
		     .get_gi = m_get_v9_uuid,
		     .show_gi = m_show_v9_uuid,
		     .set_gi = m_set_v9_uuid,
		     .outdate_gi = m_outdate_uuid,
		     .invalidate_gi = m_invalidate_v9_uuid,
		     },
};

enum md_format format_version(const struct format *cfg)
{
	return (cfg->ops - f_ops);
}
static inline int is_v06(const struct format *cfg)
{
	return format_version(cfg) == DRBD_V06;
}
static inline int is_v07(const struct format *cfg)
{
	return format_version(cfg) == DRBD_V07;
}
static inline int is_v08(const struct format *cfg)
{
	return format_version(cfg) == DRBD_V08;
}
static inline int is_v09(const struct format *cfg)
{
	return format_version(cfg) == DRBD_V09;
}

/******************************************
  Commands we know about:
 ******************************************/

struct meta_cmd {
	const char *name;
	const char *args;
	int (*function) (struct format *, char **argv, int argc);
	int show_in_usage:1;
	int node_id_required:1;
	int modifies_md:1;
	int node_id_optional:1;
};
/* Global command pointer, to be able to change behavior in helper functions
 * based on which top-level command is being processed. */
static struct meta_cmd *command;

/* pre declarations */
int meta_get_gi(struct format *cfg, char **argv, int argc);
int meta_show_gi(struct format *cfg, char **argv, int argc);
int meta_dump_md(struct format *cfg, char **argv, int argc);
int meta_cbt_dump(struct format *cfg, char **argv, int argc);
int meta_dump_superblock(struct format *cfg, char **argv, int argc);
int meta_hex_dump_superblock(struct format *cfg, char **argv, int argc);
int meta_apply_al(struct format *cfg, char **argv, int argc);
int meta_restore_md(struct format *cfg, char **argv, int argc);
int meta_verify_dump_file(struct format *cfg, char **argv, int argc);
int meta_convert_dump(struct format *cfg, char **argv, int argc);
int meta_create_md(struct format *cfg, char **argv, int argc);
int meta_wipe_md(struct format *cfg, char **argv, int argc);
int meta_outdate(struct format *cfg, char **argv, int argc);
int meta_invalidate(struct format *cfg, char **argv, int argc);
int meta_set_gi(struct format *cfg, char **argv, int argc);
int meta_read_dev_uuid(struct format *cfg, char **argv, int argc);
int meta_write_dev_uuid(struct format *cfg, char **argv, int argc);
int meta_dstate(struct format *cfg, char **argv, int argc);
int meta_chk_offline_resize(struct format *cfg, char **argv, int argc);
int meta_forget_peer(struct format *cfg, char **argv, int argc);
int meta_repair_md(struct format *cfg, char **argv, int argc);

struct meta_cmd cmds[] = {
	{"get-gi", 0, meta_get_gi, 1, 1, 0},
	{"show-gi", 0, meta_show_gi, 1, 1, 0},
	{"dump-md", 0, meta_dump_md, 1, 0, 0},
	{"cbt-dump",
		"[--mode={dirty,zero}] "
		"[--start-offset {val}] "
		"[--max-extents {val}] "
		"[--data-device {device}]",
		meta_cbt_dump, 1, 0, 0},
	{"dump-superblock",
		"[--output-format={binary,hex,json}]",
		meta_dump_superblock, 1, 0, 0},
	{"hexdump-superblock", 0, meta_hex_dump_superblock, 1, 0, 0},
	{"restore-md",
		"file "
		"[--max-peers {val}] "
		"[--peers {val}]",
		meta_restore_md, 1, 0, 1},
	{"verify-dump", "file", meta_verify_dump_file, 1, 0, 0},
	{"convert-dump",
		"file "
		"[--peers {val}] "
		"[--bitmap-slots {val}] "
		"[--bitmap-block-size {val}]",
		meta_convert_dump, 1, 0, 0},
	{"apply-al", 0, meta_apply_al, 1, 0, 1},
	{"wipe-md", 0, meta_wipe_md, 1, 0, 1},
	{"outdate", 0, meta_outdate, 1, 0, 1},
	{"invalidate", 0, meta_invalidate, 1, 0, 1},
	{"dstate", 0, meta_dstate, 1, 0, 0},
	{"read-dev-uuid", 0,  meta_read_dev_uuid, 0, 0, 0},
	{"write-dev-uuid", "VAL", meta_write_dev_uuid, 0, 0, 1},
	/* FIXME: Get and set node and peer ids */
	{"set-gi", ":::VAL:VAL:...", meta_set_gi, 0, 1, 1},
	{"check-resize", 0, meta_chk_offline_resize, 1, 0, 1},
	{"create-md",
		"[--effective-size {val}] "
		"[--diskful-peers {val}] "
		"[--peer-max-bio-size {val}] "
		"[--al-stripes {val}] "
		"[--al-stripe-size-kB {val}] "
		"[--bitmap-block-size {val}] "
		"[--peers {val}] "
		"[--bitmap-slots {val}] "
		"[--initialize-bitmap={automatic,zeroout,pwrite,set-all,skip}] "
		"[--initial-current-uuid={generate,val}] "
		"[--consistent] "
		"[--uptodate] "
		"[--peers-outdated] "
		"[--rotate-uuids] "
		"{max_peers}",
		meta_create_md, 1, 0, 1},
	{"forget-peer", 0, meta_forget_peer, 1, 1, 1},
	{"repair-md", "[--node-id {val}] [--tentative]", meta_repair_md, 1, 0, 1, 1},
};

/*
 * generic helpers
 */

static inline bool is_power_of_2(unsigned long n)
{
	return n != 0 && (n & (n-1)) == 0;
}

#define PREAD(cfg,b,c,d) pread_or_die((cfg),(b),(c),(d), __func__ )
#define PWRITE(cfg,b,c,d) pwrite_or_die((cfg),(b),(c),(d), __func__ )

/* min may be defined already */
#define min_(x,y) ((x) < (y) ? (x) : (y))
#define min3(x,y,z) (min_(min_(x,y),z))

void validate_offsets_or_die(struct format *cfg, size_t count, off_t offset, const char* tag)
{
	off_t al_offset = cfg->md_offset + cfg->md.al_offset * 512LL;
	off_t bm_offset = cfg->md_offset + cfg->md.bm_offset * 512LL;
	off_t min_offset;
	off_t max_offset;

	if (al_offset != cfg->al_offset)
		fprintf(stderr, "%s: ambiguous al_offset: "U64" vs %llu\n",
			tag, cfg->al_offset, (unsigned long long)al_offset);
	if (bm_offset != cfg->bm_offset)
		fprintf(stderr, "%s: ambiguous bm_offset: "U64" vs %llu\n",
			tag, cfg->bm_offset, (unsigned long long)bm_offset);
	min_offset = min3(cfg->md_offset, al_offset, bm_offset);
	max_offset = min_offset + cfg->md.md_size_sect * 512LL;
	if (min_offset < 0)
		fprintf(stderr, "%s: negative minimum offset: %lld\n", tag, (long long)min_offset);

	/* If we wipe some old meta data block,
	 * that hopefully falls outside the range of the current meta data.
	 * Skip the range check below.  */
	if (offset != 0
	&&  (offset == cfg->wipe_fixed
	   ||offset == cfg->wipe_flex
	   ||offset == cfg->wipe_resize))
			return;

	if (offset < min_offset || (offset + count) > max_offset) {
		fprintf(stderr, "%s: offset+count ("U64"+%zu) not in meta data area range ["U64"; "U64"], aborted\n",
			tag, offset, count, min_offset, max_offset);
		if (ignore_sanity_checks) {
			fprintf(stderr, "Ignored due to --ignore-sanity-checks\n");
		} else {
			fprintf(stderr, "If you want to force this, tell me to --ignore-sanity-checks\n");
			exit(10);
		}
	}
}

size_t pwrite_with_limit_or_die(struct format *cfg, const void *buf, size_t count, off_t offset, off_t limit, const char* tag)
{
	if (offset >= limit) {
		fprintf(stderr,"confused in %s: offset (%llu) > limit (%llu)\n",
			tag, (unsigned long long)offset, (unsigned long long)limit);
		exit(10);
	}
	if (count > limit - offset) {
		fprintf(stderr,"in %s: truncating byte count from %lu to %lu\n", tag,
				(unsigned long)count,
				(unsigned long)(limit -offset));
		count = limit - offset;
	}
	pwrite_or_die(cfg, buf, count, offset, tag);
	return count;
}

void m_get_gc(struct md_cpu *md, int node_id __attribute((unused)))
{
	dt_print_gc(md->gc);
}

void m_show_gc(struct md_cpu *md, int node_id __attribute((unused)))
{
	dt_pretty_print_gc(md->gc);
}

void m_get_uuid(struct md_cpu *md, int node_id)
{
	uint64_t uuids[] = {
		[UI_CURRENT] = md->current_uuid,
		[UI_BITMAP] = md->peers[node_id].bitmap_uuid,
		[UI_HISTORY_START] = md->history_uuids[0],
		[UI_HISTORY_END] = md->history_uuids[1],
	};

	dt_print_uuids(uuids, md->flags);
}

void m_show_uuid(struct md_cpu *md, int node_id)
{
	uint64_t uuids[] = {
		[UI_CURRENT] = md->current_uuid,
		[UI_BITMAP] = md->peers[node_id].bitmap_uuid,
		[UI_HISTORY_START] = md->history_uuids[0],
		[UI_HISTORY_END] = md->history_uuids[1],
	};

	dt_pretty_print_uuids(uuids, md->flags);
}

void m_get_v9_uuid(struct md_cpu *md, int node_id)
{
	uint64_t uuids[] = {
		[UI_CURRENT] = md->current_uuid,
		[UI_BITMAP] = md->peers[node_id].bitmap_uuid,
		[UI_HISTORY_START] = md->history_uuids[0],
		[UI_HISTORY_END] = md->history_uuids[1],
	};

	dt_print_v9_uuids(uuids, md->flags, md->peers[node_id].flags);
}

void m_show_v9_uuid(struct md_cpu *md, int node_id)
{
	uint64_t uuids[] = {
		[UI_CURRENT] = md->current_uuid,
		[UI_BITMAP] = md->peers[node_id].bitmap_uuid,
		[UI_HISTORY_START] = md->history_uuids[0],
		[UI_HISTORY_END] = md->history_uuids[1],
	};

	dt_pretty_print_v9_uuids(uuids, md->flags, md->peers[node_id].flags);
}

int m_strsep_u32(char **s, uint32_t *val)
{
	char *t, *e;
	unsigned long v;

	if ((t = strsep(s, ":"))) {
		if (strlen(t)) {
			e = t;
			errno = 0;
			v = strtoul(t, &e, 0);
			if (*e != 0) {
				fprintf(stderr, "'%s' is not a number.\n", *s);
				exit(10);
			}
			if (errno) {
				fprintf(stderr, "'%s': ", *s);
				perror(0);
				exit(10);
			}
			if (v > 0xFFffFFffUL) {
				fprintf(stderr,
					"'%s' is out of range (max 0xFFffFFff).\n",
					*s);
				exit(10);
			}
			*val = (uint32_t)v;
		}
		return 1;
	}
	return 0;
}

int m_strsep_u64(char **s, uint64_t *val)
{
	char *t, *e;
	uint64_t v;

	if ((t = strsep(s, ":"))) {
		if (strlen(t)) {
			e = t;
			errno = 0;
			v = strto_u64(t, &e, 16);
			if (*e != 0) {
				fprintf(stderr, "'%s' is not a number.\n", *s);
				exit(10);
			}
			if (errno) {
				fprintf(stderr, "'%s': ", *s);
				perror(0);
				exit(10);
			}
			*val = v;
		}
		return 1;
	}
	return 0;
}

int m_strsep_bit(char **s, uint32_t *val, int mask)
{
	uint32_t d;
	int rv;

	d = *val & mask ? 1 : 0;

	rv = m_strsep_u32(s, &d);

	if (d > 1) {
		fprintf(stderr, "'%d' is not 0 or 1.\n", d);
		exit(10);
	}

	if (d)
		*val |= mask;
	else
		*val &= ~mask;

	return rv;
}

void m_set_gc(struct md_cpu *md, int node_id __attribute((unused)), char **argv, int argc __attribute((unused)))
{
	char **str;

	str = &argv[0];

	do {
		if (!m_strsep_bit(str, &md->gc[Flags], MDF_CONSISTENT)) break;
		if (!m_strsep_u32(str, &md->gc[HumanCnt])) break;
		if (!m_strsep_u32(str, &md->gc[TimeoutCnt])) break;
		if (!m_strsep_u32(str, &md->gc[ConnectedCnt])) break;
		if (!m_strsep_u32(str, &md->gc[ArbitraryCnt])) break;
		if (!m_strsep_bit(str, &md->gc[Flags], MDF_PRIMARY_IND)) break;
		if (!m_strsep_bit(str, &md->gc[Flags], MDF_CONNECTED_IND)) break;
		if (!m_strsep_bit(str, &md->gc[Flags], MDF_FULL_SYNC)) break;
	} while (0);
}

void m_set_uuid(struct md_cpu *md, int node_id, char **argv, int argc __attribute((unused)))
{
	char **str;
	int i;

	str = &argv[0];

	do {
		if (!m_strsep_u64(str, &md->current_uuid)) break;
		if (!m_strsep_u64(str, &md->peers[node_id].bitmap_uuid)) break;
		for (i = 0; i < HISTORY_UUIDS_V08; i++)
			if (!m_strsep_u64(str, &md->history_uuids[i])) return;
		if (!m_strsep_bit(str, &md->flags, MDF_CONSISTENT)) break;
		if (!m_strsep_bit(str, &md->flags, MDF_WAS_UP_TO_DATE)) break;
		if (!m_strsep_bit(str, &md->flags, MDF_PRIMARY_IND)) break;
		if (!m_strsep_bit(str, &md->flags, MDF_CONNECTED_IND)) break;
		if (!m_strsep_bit(str, &md->flags, MDF_FULL_SYNC)) break;
		if (!m_strsep_bit(str, &md->flags, MDF_PEER_OUT_DATED)) break;
		if (!m_strsep_bit(str, &md->flags, MDF_CRASHED_PRIMARY)) break;
	} while (0);
}

void m_set_v9_uuid(struct md_cpu *md, int node_id, char **argv, int argc __attribute((unused)))
{
	char **str;
	int i;

	str = &argv[0];

	do {
		if (!m_strsep_u64(str, &md->current_uuid)) break;
		if (!m_strsep_u64(str, &md->peers[node_id].bitmap_uuid)) break;
		for (i = 0; i < HISTORY_UUIDS_V08; i++)
			if (!m_strsep_u64(str, &md->history_uuids[i])) return;
		if (!m_strsep_bit(str, &md->flags, MDF_CONSISTENT)) break;
		if (!m_strsep_bit(str, &md->flags, MDF_WAS_UP_TO_DATE)) break;
		if (!m_strsep_bit(str, &md->flags, MDF_PRIMARY_IND)) break;
		if (!m_strsep_bit(str, &md->flags, MDF_CRASHED_PRIMARY)) break;
		if (!m_strsep_bit(str, &md->flags, MDF_AL_CLEAN)) break;
		if (!m_strsep_bit(str, &md->flags, MDF_AL_DISABLED)) break;
		if (!m_strsep_bit(str, &md->flags, MDF_PRIMARY_LOST_QUORUM)) break;
		if (!m_strsep_bit(str, &md->peers[node_id].flags, MDF_PEER_CONNECTED)) break;
		if (!m_strsep_bit(str, &md->peers[node_id].flags, MDF_PEER_OUTDATED)) break;
		if (!m_strsep_bit(str, &md->peers[node_id].flags, MDF_PEER_FENCING)) break;
		if (!m_strsep_bit(str, &md->peers[node_id].flags, MDF_PEER_FULL_SYNC)) break;
		if (!m_strsep_bit(str, &md->peers[node_id].flags, MDF_PEER_DEVICE_SEEN)) break;
		if (!m_strsep_bit(str, &md->peers[node_id].flags, MDF_PEER_DIVERGENCE_BITMAP)) break;
		if (!m_strsep_bit(str, &md->peers[node_id].flags, MDF_PEER_BITMAP_AUTHORITATIVE)) break;
	} while (0);
}

int m_outdate_gc(struct md_cpu *md __attribute((unused)))
{
	fprintf(stderr, "Can not outdate GC based meta data!\n");

	return 5;
}

int m_outdate_uuid(struct md_cpu *md)
{
	if ( !(md->flags & MDF_CONSISTENT) ) {
		return 5;
	}

	md->flags &= ~MDF_WAS_UP_TO_DATE;

	return 0;
}

int m_invalidate_gc(struct md_cpu *md)
{
	md->gc[Flags] &= ~MDF_CONSISTENT;
	md->gc[Flags] |= MDF_FULL_SYNC;

	return 5;
}

int m_invalidate_uuid(struct md_cpu *md)
{
	md->flags &= ~MDF_CONSISTENT;
	md->flags &= ~MDF_WAS_UP_TO_DATE;
	md->flags |= MDF_FULL_SYNC;

	return 0;
}

int m_invalidate_v9_uuid(struct md_cpu *md)
{
	int node_id;

	md->flags &= ~MDF_CONSISTENT;
	md->flags &= ~MDF_WAS_UP_TO_DATE;

	for (node_id = 0; node_id < DRBD_NODE_ID_MAX; node_id++) {
		md->peers[node_id].flags |= MDF_PEER_FULL_SYNC;
	}

	return 0;
}


/******************************************
 begin of v06 {{{
 ******************************************/

int v06_md_disk_to_cpu(struct format *cfg)
{
	PREAD(cfg, on_disk_buffer, sizeof(struct md_on_disk_06), cfg->md_offset);
	md_disk_06_to_cpu(&cfg->md, (struct md_on_disk_06*)on_disk_buffer);
	return v06_validate_md(cfg);
}

int v06_md_cpu_to_disk(struct format *cfg)
{
	if (v06_validate_md(cfg))
		return -1;
	md_cpu_to_disk_06(on_disk_buffer, &cfg->md);
	PWRITE(cfg, on_disk_buffer, sizeof(struct md_on_disk_06), cfg->md_offset);
	return 0;
}

int v06_parse(struct format *cfg, char **argv, int argc, int *ai)
{
	unsigned long minor;
	char *e;

	if (argc < 1) {
		fprintf(stderr, "Too few arguments for format\n");
		exit(20);
	}

	e = argv[0];
	minor = strtol(argv[0], &e, 0);
	if (*e != 0 || minor > 255UL) {
		fprintf(stderr, "'%s' is not a valid minor number.\n", argv[0]);
		exit(20);
	}
	if (asprintf(&e, "%s/drbd%lu", DRBD_LIB_DIR, minor) == -1) {
		fprintf(stderr, "asprintf() failed.\n");
		exit(20);
	};
	cfg->md_device_name = e;

	*ai += 1;

	return 0;
}

int v06_md_initialize(struct format *cfg,
		      int do_disk_writes __attribute((unused)),
		      int max_peers __attribute((unused)))
{
	cfg->md.gc[Flags] = 0;
	cfg->md.gc[HumanCnt] = 1;	/* THINK 0? 1? */
	cfg->md.gc[TimeoutCnt] = 1;
	cfg->md.gc[ConnectedCnt] = 1;
	cfg->md.gc[ArbitraryCnt] = 1;
	cfg->md.max_peers = 1;
	cfg->md.magic = DRBD_MD_MAGIC_06;
	return 0;
}

/******************************************
  }}} end of v06
 ******************************************/

static uint64_t max_usable_sectors(struct format *cfg)
{
	/* We currently have two possible layouts:
	 * external:
	 *   |----------- md_size_sect ------------------|
	 *   [ 4k superblock ][ activity log ][  Bitmap  ]
	 *   | al_offset == 8 |
	 *   | bm_offset = al_offset + X      |
	 *  ==> bitmap sectors = md_size_sect - bm_offset
	 *
	 * internal:
	 *            |----------- md_size_sect ------------------|
	 * [data.....][  Bitmap  ][ activity log ][ 4k superblock ]
	 *                        | al_offset < 0 |
	 *            | bm_offset = al_offset - Y |
	 *  ==> bitmap sectors = Y = al_offset - bm_offset
	 *
	 * There also used to be the fixed size internal meta data,
	 * which covers the last 128 MB of the device,
	 * and has the same layout as the "external:" above.
	 */
	if(cfg->md_index == DRBD_MD_INDEX_INTERNAL ||
	   cfg->md_index == DRBD_MD_INDEX_FLEX_INT) {
		/* for internal meta data, the available storage is limitted by
		 * the first meta data sector, even if the available bitmap
		 * space would support more. */
		return	min3(cfg->md_offset,
			     cfg->al_offset,
			     cfg->bm_offset ) >> 9;
	} else {
		/* For external meta data,
		 * we are limited by available on-disk bitmap space.
		 * Ok, and by the lower level storage device;
		 * which we don't know about here :-( */
		if (format_version(cfg) < DRBD_V09
		|| cfg->md_index >= 0) {
			ASSERT(cfg->md.bm_bytes_per_bit == BM_BLOCK_SIZE_4k);
		} else {
			ASSERT(is_power_of_2(cfg->md.bm_bytes_per_bit));
			ASSERT(cfg->md.bm_bytes_per_bit >= BM_BLOCK_SIZE_MIN);
			ASSERT(cfg->md.bm_bytes_per_bit <= BM_BLOCK_SIZE_MAX);
		}

		return
			/* bitmap sectors */
			(uint64_t)(cfg->md.md_size_sect - cfg->md.bm_offset)
			* 512	/* sector size */
			* 8	/* bits per byte */
			/ 64	/* 64 bit words, for interoperability */
			/ cfg->md.max_peers
			* 64	/* back to bits, per bitmap slot */
				/* storage bytes per bitmap bit;
				 * currently always 4096 */
			* cfg->md.bm_bytes_per_bit
			/ 512;	/* and back to sectors */;
	}
}
#undef min3
#undef min_

void re_initialize_md_offsets(struct format *cfg)
{
	uint64_t md_size_sect;
	int al_size_sect;

	/* These two are needed for bm_bytes()... Ensure sane defaults... */
	if (cfg->md.bm_bytes_per_bit == 0)
		cfg->md.bm_bytes_per_bit = option_bm_block_size ?: DEFAULT_BM_BLOCK_SIZE;
	if (cfg->md.max_peers == 0)
		cfg->md.max_peers = 1;

	al_size_sect = cfg->md.al_stripes * cfg->md.al_stripe_size_4k * 8;
	switch(cfg->md_index) {
	default:
		/* The meta data slot at a fixed index is exactly that: fixed.
		 * DRBD accepts one 32 KB activity log stripe and 4k per bitmap
		 * bit there, and nothing else, so write nothing else. */
		if (al_size_sect != MD_AL_MAX_SECT_07 ||
		    cfg->md.bm_bytes_per_bit != BM_BLOCK_SIZE_4k) {
			fprintf(stderr,
				"Meta data at index %d asks for an activity log of %u KB and\n"
				"%u bytes per bitmap bit.  The fixed size slot of an indexed\n"
				"meta data device takes only 32 KB and %u bytes per bitmap\n"
				"bit; DRBD would refuse to attach anything else.\n"
				"Use a meta data device of its own instead of an index.\n",
				cfg->md_index, al_size_sect / 2,
				cfg->md.bm_bytes_per_bit, BM_BLOCK_SIZE_4k);
			exit(10);
		}
		cfg->md.md_size_sect = MD_RESERVED_SECT_07;
		cfg->md.al_offset = MD_AL_OFFSET_07;
		cfg->md.bm_offset = cfg->md.al_offset + al_size_sect;
		cfg->bm_bytes = 512ULL * (cfg->md.md_size_sect - cfg->md.bm_offset);
		break;
	case DRBD_MD_INDEX_FLEX_EXT:
		/* just occupy the full device; unit: sectors */
		cfg->md.md_size_sect = cfg->bd_size >> 9;
		cfg->md.al_offset = MD_AL_OFFSET_07;
		cfg->md.bm_offset = cfg->md.al_offset + al_size_sect;
		cfg->bm_bytes = 512ULL * (cfg->md.md_size_sect - cfg->md.bm_offset);
		break;
	case DRBD_MD_INDEX_INTERNAL: /* only v07 */
		cfg->md.md_size_sect = MD_RESERVED_SECT_07;
		cfg->md.al_offset = MD_AL_OFFSET_07;
		cfg->md.bm_offset = MD_BM_OFFSET_07;
		cfg->bm_bytes = 512ULL * (cfg->md.md_size_sect - cfg->md.bm_offset);
		break;
	case DRBD_MD_INDEX_FLEX_INT:
		/* al size is still fixed */
		cfg->md.al_offset = -al_size_sect;

		/* we need (slightly less than) ~ this much bitmap sectors: */
		cfg->bm_bytes = bm_bytes(&cfg->md, cfg->bd_size >> 9);
		md_size_sect = cfg->bm_bytes >> 9;
		md_size_sect = ALIGN(md_size_sect, 8);    /* align on 4K blocks */
		if (md_size_sect > (MD_BM_MAX_BYTE_FLEX>>9)*cfg->md.max_peers) {
			fprintf(stderr, "Bitmap for that device got too large.\n");
			if (BITS_PER_LONG == 32)
				fprintf(stderr, "Maybe try a 64bit arch?\n");
			exit(10);
		}
		/* plus the "drbd meta data super block",
		 * and the activity log; unit still sectors */
		md_size_sect += MD_AL_OFFSET_07 + al_size_sect;
		cfg->md.md_size_sect = md_size_sect;
		cfg->md.bm_offset = -md_size_sect + MD_AL_OFFSET_07;
		break;
	}
	cfg->al_offset = cfg->md_offset + cfg->md.al_offset * 512LL;
	cfg->bm_offset = cfg->md_offset + cfg->md.bm_offset * 512LL;
	cfg->max_usable_sect = max_usable_sectors(cfg);

	if (verbose >= 2) {
		fprintf(stderr,"md_offset: "U64"\n", cfg->md_offset);
		fprintf(stderr,"al_offset: "U64" (%d)\n", cfg->al_offset, cfg->md.al_offset);
		fprintf(stderr,"bm_offset: "U64" (%d)\n", cfg->bm_offset, cfg->md.bm_offset);
		fprintf(stderr,"md_size_sect: "U32"\n", cfg->md.md_size_sect);
		fprintf(stderr,"max_usable_sect: "U64"\n", cfg->max_usable_sect);
		fprintf(stderr,"bm_bytes: "U64"\n", cfg->bm_bytes);
		fprintf(stderr,"bm_block_size: "U32"\n", cfg->md.bm_bytes_per_bit);
	}
}

void initialize_al(struct format *cfg)
{
	unsigned int mx = cfg->md.al_stripes * cfg->md.al_stripe_size_4k;
	size_t al_size = mx * 4096;
	memset(on_disk_buffer, 0x00, al_size);
	if (format_version(cfg) >= DRBD_V08) {
		/* DRBD <= 8.3 does not care if it is all zero,
		 * or otherwise wrong magic.
		 *
		 * For 8.4 and 9.0, we initialize to something that is
		 * valid magic, valid crc, and transaction_type = 0xffff.
		 *
		 * Even if this is a persistent memory device (NVDIMM), we
		 * still initialize it using the block device format. DRBD
		 * will overwrite it with the persistent memory format when
		 * it detects that it can use it as such.
		 */
		struct al_transaction_on_disk *al = on_disk_buffer;
		unsigned crc_be = 0;
		int i;
		for (i = 0; i < mx; i++, al++) {
			al->magic.be = cpu_to_be32(DRBD_AL_MAGIC);
			al->transaction_type.be = cpu_to_be16(AL_TR_INITIALIZED);
			/* crc calculated once */
			if (i == 0)
				crc_be = cpu_to_be32(crc32c(0, (void*)al, 4096));
			al->crc32c.be = crc_be;
		}
	}
	pwrite_or_die(cfg, on_disk_buffer, al_size, cfg->al_offset,
		"md_initialize_common:AL");
}

void check_for_existing_data(struct format *cfg);

static void init_bitmap_pwrite(struct format *cfg, const char clear_or_set)
{
	const size_t bitmap_bytes = ALIGN(cfg->bm_bytes, cfg->md_hard_sect_size);

	/* need to sector-align this for O_DIRECT.
	 * "sector" here means hard-sect size, which may be != 512.
	 * Note that even though ALIGN does round up, for sector sizes
	 * of 512, 1024, 2048, 4096 Bytes, this will be fully within
	 * the claimed meta data area, since we already align all
	 * "interesting" parts of that to 4kB */
	size_t bytes_left = bitmap_bytes;
	off_t bm_on_disk_off = cfg->bm_offset;
	unsigned int percent_done = 0;
	unsigned int percent_last_report = 0;
	size_t chunk;

	/* clear_or_set is 0 or 0xff */
	memset(on_disk_buffer, clear_or_set, buffer_size);
	for (;;) {
		chunk = buffer_size < bytes_left ? buffer_size : bytes_left;
		pwrite_or_die(cfg, on_disk_buffer,
			      chunk, bm_on_disk_off,
			      "md_initialize_common:BM");
		bm_on_disk_off += chunk;
		bytes_left -= chunk;
		if (bytes_left == 0)
			break;
		percent_done = 100*(bitmap_bytes-bytes_left)/bitmap_bytes;
		if (percent_done != percent_last_report) {
			fprintf(stderr,"\r%u%%", percent_done);
			percent_last_report = percent_done;
		}
	}
	if (percent_last_report)
		fprintf(stderr,"\r100%%\n");
}

static void zeroout_bitmap_pwrite(struct format *cfg)
{
	init_bitmap_pwrite(cfg, 0x00);
}

static void set_all_bitmap_pwrite(struct format *cfg)
{
	init_bitmap_pwrite(cfg, 0xff);
}

/* Which bitmap slots have anything out-of-sync?  Returns a mask of slot
 * numbers, not of peer node ids.
 *
 * Unlike the other bitmap helpers this one works on the meta data as found in
 * cfg->md, not on cfg->bm_offset and cfg->bm_bytes: it is used while converting
 * from one meta data flavour to an other, where the byte offsets of the format
 * we are converting *from* were never mapped. */
static uint64_t bitmap_dirty_slots(struct format *cfg)
{
	off_t bm_on_disk_off = cfg->md_offset + (int64_t)cfg->md.bm_offset * 512LL;
	/* The bitmap is the last thing in the meta data area, except with the
	 * flexible-size internal layout, where the activity log follows it. */
	int64_t on_disk_sect = cfg->md.al_offset < 0
		? (int64_t)cfg->md.al_offset - cfg->md.bm_offset
		: (int64_t)cfg->md.md_size_sect - cfg->md.bm_offset;
	/* the bits for the last agreed size, but never more than the bitmap
	 * area holds */
	uint64_t on_disk_bytes = (uint64_t)on_disk_sect * 512;
	uint64_t bytes_left = ALIGN(bm_bytes(&cfg->md, cfg->md.effective_size),
				    cfg->md_hard_sect_size);
	unsigned int slots = cfg->md.max_peers;
	uint64_t all_slots = (1ULL << slots) - 1;
	uint64_t dirty = 0;
	uint64_t word = 0;
	size_t chunk, i;

	if (bytes_left > on_disk_bytes)
		bytes_left = on_disk_bytes;

	while (bytes_left && dirty != all_slots) {
		chunk = buffer_size < bytes_left ? buffer_size : bytes_left;
		pread_or_die(cfg, on_disk_buffer, chunk, bm_on_disk_off,
			     "bitmap_dirty_slots");
		/* the slots are interleaved, one 32 bit word each */
		for (i = 0; i < chunk / sizeof(le_u32); i++, word++) {
			if (((le_u32 *)on_disk_buffer)[i].le)
				dirty |= 1ULL << (word % slots);
		}
		bm_on_disk_off += chunk;
		bytes_left -= chunk;
	}
	return dirty;
}

/* Which bitmap slots survive a conversion that keeps fewer of them?  Returns a
 * mask of slot numbers, empty if no peer has a bitmap slot at all.  "what"
 * names what is being converted, for the messages: meta data, or a dump.
 *
 * --peers names them by the peer that owns them, --bitmap-slots by
 * number.  A slot without an owner can only be named by number: forget-peer
 * clears the peer entry, and what stays behind is a slot that tracks from
 * day0, like every other slot no peer owns. */
static uint64_t keep_slots_mask(const struct md_cpu *md, unsigned int slots_left,
				const char *what)
{
	unsigned int slots = md->max_peers;
	uint64_t keep = 0;
	unsigned int n = 0;
	int p, slot;

	for (slot = 0; slot < DRBD_PEERS_MAX; slot++) {
		if (!(option_slot_mask & (1ULL << slot)))
			continue;
		if ((unsigned int)slot >= slots) {
			fprintf(stderr,
				"--bitmap-slots: this %s has %u bitmap slot%s,"
				" numbered 0 to %u\n",
				what, slots, slots == 1 ? "" : "s", slots - 1);
			exit(10);
		}
		keep |= 1ULL << slot;
		n++;
	}
	for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
		if (!(option_peer_mask & (1ULL << p)))
			continue;
		if (md->peers[p].bitmap_index < 0) {
			fprintf(stderr, "--peers: peer node id %d has no bitmap slot\n", p);
			exit(10);
		}
		keep |= 1ULL << md->peers[p].bitmap_index;
		n++;
	}
	if (n > slots_left) {
		fprintf(stderr,
			"%s: %u named, but only %u bitmap slot%s survives the conversion\n",
			option_slot_mask ? "--bitmap-slots" : "--peers",
			n, slots_left, slots_left == 1 ? "" : "s");
		exit(10);
	}
	if (keep)
		return keep;

	/* Nothing named: keep the slots that peers own, as long as the
	 * conversion has room for all of them.  Do not fall back to node id 0:
	 * that may well be this node itself, which has no bitmap slot. */
	for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
		if (md->peers[p].bitmap_index >= 0) {
			keep |= 1ULL << md->peers[p].bitmap_index;
			n++;
		}
	}
	if (n <= slots_left)
		return keep;

	fprintf(stderr, "This %s has %u bitmap slots in use, the conversion keeps %u:\n",
		what, n, slots_left);
	for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
		if (md->peers[p].bitmap_index >= 0)
			fprintf(stderr, "  peer node id %d owns bitmap slot %d\n",
				p, md->peers[p].bitmap_index);
	}
	fprintf(stderr,
		"Name the peer to keep with --peers, or its slot with\n"
		"--bitmap-slots.  \"drbdmeta dump-md\" shows what each slot tracks.\n");
	exit(10);
}

/* What DRBD 8.4 records about its one peer, taken from the v09 peer entry whose
 * bitmap slot survives.  A negative "keep" means no slot survives, and peer
 * entry 0 stands in for the peer we know nothing about.  The v09 peer flags
 * have no place of their own in v08: the super block flags carry them. */
static void md_09_to_08_peer(struct md_cpu *md, int keep)
{
	if (keep > 0)
		md->peers[0] = md->peers[keep];

	if (md->peers[0].flags & MDF_PEER_CONNECTED)
		md->flags |= MDF_CONNECTED_IND;

	if (md->peers[0].flags & MDF_PEER_FULL_SYNC)
		md->flags |= MDF_FULL_SYNC;

	if (md->peers[0].flags & MDF_PEER_OUTDATED)
		md->flags |= MDF_PEER_OUT_DATED;

	md->magic = DRBD_MD_MAGIC_08;
	md->max_peers = 1;
}

static unsigned int clear_surplus_bits(struct format *cfg);
static uint64_t bm_bits_used(uint64_t sectors, unsigned int bm_bytes_per_bit);

/* Write the bitmap area of meta data that is about to be written.
 *
 * "converted" only picks the wording: for meta data that create-md converts,
 * an all set bitmap means a full resync of a device that has data, while for
 * new meta data it is just the initial state. */
static void initialize_bitmap(struct format *cfg, enum initialize_bitmap_mode mode, bool converted)
{
	const size_t bitmap_kbytes = ALIGN(cfg->bm_bytes, cfg->md_hard_sect_size) >> 10;
	const char *which = converted ? "the new bitmap" : "bitmap";
	char ppb[10];

	ppsize(ppb, bitmap_kbytes);
	switch (mode) {
	case IBM_SKIP:
		fprintf(stderr, "SKIPPED initializing %s area\n", which);
		break;
	case IBM_ZEROOUT_IOCTL_ONLY:
	case IBM_ZEROOUT:
		fprintf(stderr, "initializing %s (%s) to all zero\n", which, ppb);
		if (zeroout_bitmap_fast(cfg) == 0)
			return;
		if (IBM_ZEROOUT_IOCTL_ONLY == mode) {
			fprintf(stderr, "fast zero-out failed, fallback disabled\n");
			exit(10);
		}
		/* fall through */
	case IBM_ZEROOUT_PWRITE:
		fprintf(stderr, "initializing %s (%s) to all zero using pwrite\n", which, ppb);
		zeroout_bitmap_pwrite(cfg);
		break;
	case IBM_SET_ALL:
		if (converted)
			fprintf(stderr, "marking the whole device out-of-sync in %s (%s)\n",
				which, ppb);
		else
			fprintf(stderr, "initializing %s (%s) to all set using pwrite\n",
				which, ppb);
		set_all_bitmap_pwrite(cfg);
		break;
	}
}

/* What md_convert_09_to_08() left for meta_create_md() to do to the bitmap
 * area, once the new offsets are known and all questions are answered.
 * IBM_SKIP: nothing, keep the bitmap as it is on disk. */
static enum initialize_bitmap_mode convert_initialize_bitmap_mode = IBM_SKIP;

static void initialize_bitmap_after_convert(struct format *cfg)
{
	enum initialize_bitmap_mode mode = convert_initialize_bitmap_mode;

	/* The user says what the bitmap of the converted meta data looks like,
	 * whether or not the conversion has an opinion of its own. */
	if (option_initialize_bitmap_mode_seen) {
		if (option_initialize_bitmap_mode == IBM_SKIP && mode != IBM_SKIP)
			fprintf(stderr,
				"skipping the bitmap initialization even though the bitmap\n"
				"geometry changed: the bitmap area holds stale bits now\n");
		mode = option_initialize_bitmap_mode;
	} else if (mode == IBM_SKIP) {
		/* keep the bitmap as it is on disk, and say nothing about it */
		return;
	}

	initialize_bitmap(cfg, mode, true);
	if (mode == IBM_SET_ALL && is_v09(cfg))
		clear_surplus_bits(cfg);
}

/* MAYBE DOES DISK WRITES!! */
int md_initialize_common(struct format *cfg, int do_disk_writes)
{
	cfg->md.al_nr_extents = 257;	/* arbitrary. */
	cfg->md.bm_bytes_per_bit = 0;   /* re_init below will override with default */

	re_initialize_md_offsets(cfg);

	if (!do_disk_writes)
		return 0;

	check_for_existing_data(cfg);

	/* do you want to initialize al to something more useful? */
	printf("initializing activity log\n");
	if (MD_AL_MAX_SECT_07*512 > buffer_size) {
		fprintf(stderr, "%s:%u: LOGIC BUG\n" , __FILE__ , __LINE__ );
		exit(111);
	}
	initialize_al(cfg);

	/* By default we initialize the bitmap to all 0 for the use case that someone
	 * might use set-gi to pretend that the backend devices are completely
	 * in sync. (I.e. thinly provisioned storage, all zeroes)
	 *
	 * In case the current UUID is left at UUID_JUST_CREATED, the kernel
	 * driver will set all bits to 1 when using it in a handshake...
	 */
	initialize_bitmap(cfg, option_initialize_bitmap_mode, false);

	return 0;
}

/******************************************
 begin of v07 {{{
 ******************************************/

uint64_t v07_style_md_get_byte_offset(const int idx, const uint64_t bd_size)
{
	uint64_t offset;

	switch(idx) {
	default: /* external, some index */
		offset = MD_RESERVED_SECT_07 * idx * 512;
		break;
	case DRBD_MD_INDEX_INTERNAL:
		offset = (bd_size & ~4095LLU)
		    - MD_RESERVED_SECT_07 * 512;
		break;
	case DRBD_MD_INDEX_FLEX_INT:
		/* sizeof(struct md_on_disk_07) == 4k
		 * position: last 4k aligned block of 4k size */
		offset  = bd_size - 4096LLU;
		offset &= ~4095LLU;
		break;
	case DRBD_MD_INDEX_FLEX_EXT:
		offset = 0;
		break;
	}
	return offset;
}

void printf_al_07(struct format *cfg, struct al_sector_on_disk *al_disk)
{
	struct al_sector_cpu al_cpu;
	unsigned s, i;
	unsigned max_slot_nr = 0;
	for (s = 0; s < MD_AL_MAX_SECT_07; s++) {
		int ok = v07_al_disk_to_cpu(&al_cpu, al_disk + s);
		printf("#     sector %2u { %s\n", s, ok ? "valid" : "invalid");
		printf("# \tmagic: 0x%08x\n", al_cpu.magic);
		printf("# \ttr: %10u\n", al_cpu.tr_number);
		for (i = 0; i < 62; i++) {
			printf("# \t%2u: %10u %10u\n", i,
				al_cpu.updates[i].pos,
				al_cpu.updates[i].extent);
			if (al_cpu.updates[i].pos > max_slot_nr &&
			    al_cpu.updates[i].pos != -1U)
				max_slot_nr = al_cpu.updates[i].pos;
		}
		printf("# \txor: 0x%08x\n", al_cpu.xor_sum);
		printf("#     }\n");
	}
	if (max_slot_nr >= cfg->md.al_nr_extents)
		printf(
		"### CAUTION: maximum slot number found in AL: %u\n"
		"### CAUTION: but 'super-block' al-extents is: %u\n",
		max_slot_nr, cfg->md.al_nr_extents);
}

void printf_al_84(struct format *cfg, struct al_transaction_on_disk *al_disk,
	unsigned block_nr_offset, unsigned N)
{
	struct al_4k_cpu al_cpu;
	unsigned b, i;
	unsigned max_slot_nr = 0;
	for (b = 0; b < N; b++) {
		int ok = v84_al_disk_to_cpu(&al_cpu, al_disk + b);
		if (!ok) {
			printf("#     block %2u { INVALID }\n", b + block_nr_offset);
			continue;
		}
		if (al_cpu.transaction_type == 0xffff) {
			printf("#     block %2u { INITIALIZED }\n", b + block_nr_offset);
			continue;
		}
		printf("#     block %2u {\n", b + block_nr_offset);
		printf("# \tmagic: 0x%08x\n", al_cpu.magic);
		printf("# \ttype: 0x%04x\n", al_cpu.transaction_type);
		printf("# \ttr: %10u\n", al_cpu.tr_number);
		printf("# \tactive set size: %u\n", al_cpu.context_size);
		if (al_cpu.context_size -1 > max_slot_nr)
			max_slot_nr = al_cpu.context_size -1;
		for (i = 0; i < AL_CONTEXT_PER_TRANSACTION; i++) {
			unsigned slot = al_cpu.context_start_slot_nr + i;
			if (al_cpu.context[i] == ~0U && slot >= al_cpu.context_size)
				continue;
			if (slot > max_slot_nr)
				max_slot_nr = slot;
			printf("# \t%2u: %10u %10u\n", i, slot, al_cpu.context[i]);
		}
		printf("# \tupdates: %u\n", al_cpu.n_updates);
		for (i = 0; i < AL_UPDATES_PER_TRANSACTION; i++) {
			if (i >= al_cpu.n_updates &&
			    al_cpu.update_slot_nr[i] == (uint16_t)(~0U))
				continue;
			printf("# \t%2u: %10u %10u\n", i,
				al_cpu.update_slot_nr[i],
				al_cpu.update_extent_nr[i]);
			if (al_cpu.update_slot_nr[i] > max_slot_nr)
				max_slot_nr = al_cpu.update_slot_nr[i];
		}
		printf("# \tcrc32c: 0x%08x\n", al_cpu.crc32c);
		printf("#     }\n");
	}
	if (max_slot_nr >= cfg->md.al_nr_extents)
		printf(
		"### CAUTION: maximum slot number found in AL: %u\n"
		"### CAUTION: but 'super-block' al-extents is: %u\n",
		max_slot_nr, cfg->md.al_nr_extents);
}

void printf_al_pmem(struct format *cfg, struct al_on_pmem *al_on_pmem)
{
	unsigned int nr_extents = cfg->md.al_nr_extents;
	int i;

	for (i = 0; i < nr_extents; i++) {
		uint32_t extent_nr = be32_to_cpu(al_on_pmem->slots[i].be);
		if (extent_nr == ~0U)
			printf("# slot[%u]:       FREE\n", i);
		else
			printf("# slot[%u]: %10u\n", i, extent_nr);
	}
}

void printf_al(struct format *cfg)
{
	off_t al_on_disk_off = cfg->al_offset;
	off_t al_size = cfg->md.al_stripes * cfg->md.al_stripe_size_4k * 4096;
	struct al_sector_on_disk *al_512_disk = on_disk_buffer;
	struct al_transaction_on_disk *al_4k_disk = on_disk_buffer;
	struct al_on_pmem *al_on_pmem = on_disk_buffer;
	unsigned block_nr_offset = 0;
	unsigned N;

	int is_al_84 = is_v09(cfg) ||
		(is_v08(cfg) &&
		(cfg->md.al_stripes != 1 || cfg->md.al_stripe_size_4k != 8));

	printf("# al {\n");

	while (al_size) {
		off_t chunk = al_size;
		if (chunk > buffer_size)
			chunk = buffer_size;
		ASSERT(chunk);
		pread_or_die(cfg, on_disk_buffer, chunk, al_on_disk_off, "printf_al");
		al_on_disk_off += chunk;
		al_size -= chunk;
		N = chunk/4096;

		/* FIXME
		 * we should introduce a new meta data "super block" magic, so we won't
		 * have the same super block with two different activity log
		 * transaction layouts */
		if (format_version(cfg) < DRBD_V08)
			printf_al_07(cfg, al_512_disk);

		/* pmem optimized format */
		else if (DRBD_AL_PMEM_MAGIC == be32_to_cpu(al_on_pmem->magic.be)) {
			printf_al_pmem(cfg, al_on_pmem);
			break;
		}

		/* looks like we have the new al format */
		else if (is_al_84 ||
			 DRBD_AL_MAGIC == be32_to_cpu(al_4k_disk[0].magic.be) ||
			 DRBD_AL_MAGIC == be32_to_cpu(al_4k_disk[1].magic.be)) {
			is_al_84 = 1;
			printf_al_84(cfg, al_4k_disk, block_nr_offset, N);
		}

		/* try the old al format anyways */
		else
			printf_al_07(cfg, al_512_disk);

		block_nr_offset += N;
		if (al_size && !is_al_84) {
			printf("### UNEXPECTED ACTIVITY LOG SIZE!\n");
		}
	}
	printf("# }\n");
}

/* One activity log extent represents 4M of storage,
 * FIXME this should go into drbd-headers as well.
 * if one bit corresponds to 4k:
 *                       4M / 4k / 8bit per byte
 * BM_BYTES_PER_AL_EXT_4k	(1UL << (22 - 12 - 3)) = 128 Byte.
 * Once we allow bytes_per_bit aka bm_block_size to be 1M,
 * we only have half a byte left, though!
 */
#define AL_EXTENT_SHIFT 22

struct al_cursor {
	unsigned i;
	uint32_t tr_number;
};

static int replay_al_07(struct format *cfg, uint32_t *hot_extent)
{
	unsigned int mx;
	struct al_sector_cpu al_cpu[MD_AL_MAX_SECT_07];
	unsigned char valid[MD_AL_MAX_SECT_07];

	struct al_sector_on_disk *al_disk = on_disk_buffer;

	unsigned b, i;

	int found_valid = 0;
	struct al_cursor oldest = { 0, };
	struct al_cursor newest = { 0, };

	/* Endian convert, validate, and find oldest to newest log range.
	 * In contrast to the 8.4 log format, this log format does NOT
	 * use all log space, but only as many sectors as absolutely necessary.
	 *
	 * We need to trust the "al_nr_extents" setting in the "super block".
	 */
#define AL_EXTENTS_PT 61
	/* mx = 1 + div_ceil(al_nr_extents, AL_EXTENTS_PT); */
	mx = 1 + (cfg->md.al_nr_extents + AL_EXTENTS_PT -1) / AL_EXTENTS_PT;
	for (b = 0; b < mx; b++) {
		valid[b] = v07_al_disk_to_cpu(al_cpu + b, al_disk + b);
		if (!valid[b])
		       continue;
		if (++found_valid == 1) {
			oldest.i = b;
			oldest.tr_number = al_cpu[b].tr_number;
			newest = oldest;
			continue;
		}

		d_expect(al_cpu[b].tr_number != oldest.tr_number);
		d_expect(al_cpu[b].tr_number != newest.tr_number);
		if ((int)al_cpu[b].tr_number - (int)oldest.tr_number < 0) {
			d_expect(oldest.tr_number - al_cpu[b].tr_number + b - oldest.i == mx);
			oldest.i = b;
			oldest.tr_number = al_cpu[b].tr_number;
		}
		if ((int)al_cpu[b].tr_number - (int)newest.tr_number > 0) {
			d_expect(al_cpu[b].tr_number - newest.tr_number == b - newest.i);
			newest.i = b;
			newest.tr_number = al_cpu[b].tr_number;
		}
	}

	if (!found_valid) {
		/* not even one transaction was valid.
		 * Has this ever been initialized correctly? */
		fprintf(stderr, "No usable activity log found.\n");
		/* with up to 8.3 style activity log, this is NOT an error. */
		return 0;
	}

	/* we do expect at most one corrupt transaction, and only in case
	 * things went wrong during transaction write. */
	if (found_valid != mx) {
		fprintf(stderr, "%u corrupt or uninitialized AL transactions found\n", mx - found_valid);
		fprintf(stderr, "You can safely ignore this if this node was cleanly stopped (no crash).\n");
	}

	/* Any other paranoia checks possible with this log format? */

	/* Ok, so we found valid update transactions.  Reconstruct the "active
	 * set" at the time of the newest transaction. */

	/* wrap around */
	if (newest.i < oldest.i)
		newest.i += mx;

	for (b = oldest.i; b <= newest.i; b++) {
		unsigned idx = b % mx;
		if (!valid[idx])
			continue;

		/* This loop processes both "context" and "update" information.
		 * There is only one update, on index 0,
		 * which is why this loop counts down. */
		for (i = AL_EXTENTS_PT; (int)i >= 0; i--) {
			unsigned slot = al_cpu[idx].updates[i].pos;
			if (al_cpu[idx].updates[i].extent == ~0U)
				continue;
			if (slot >= AL_EXTENTS_MAX) {
				fprintf(stderr, "slot number out of range: tr:%u slot:%u\n",
						idx, slot);
				continue;
			}
			hot_extent[slot] = al_cpu[idx].updates[i].extent;
		}
	}
	return found_valid;
}

static unsigned int al_tr_number_to_on_disk_slot(struct format *cfg, unsigned int b, unsigned int mx)
{
	const unsigned int stripes = cfg->md.al_stripes;
	const unsigned int stripe_size_4kB = cfg->md.al_stripe_size_4k;

	/* transaction number, modulo on-disk ring buffer wrap around */
	unsigned int t = b % mx;

	/* ... to aligned 4k on disk block */
	t = ((t % stripes) * stripe_size_4kB) + t/stripes;

	return t;
}


/* Expects the AL to be read into on_disk_buffer already.
 * Returns negative error code for non-interpretable data,
 * 0 for "just mark me clean, nothing more to do",
 * and positive if we have to apply something. */
static int replay_al_84(struct format *cfg, uint32_t *hot_extent)
{
	const unsigned int mx = cfg->md.al_stripes * cfg->md.al_stripe_size_4k;
	struct al_transaction_on_disk *al_disk = on_disk_buffer;
	struct al_4k_cpu *al_cpu = NULL;
	unsigned b, o, i;

	int found_valid = 0;
	int found_valid_updates = 0;
	struct al_cursor oldest = { 0, };
	struct al_cursor newest = { 0, };

	al_cpu = calloc(mx, sizeof(*al_cpu));
	if (!al_cpu) {
		fprintf(stderr, "Could not calloc(%u, sizeof(*al_cpu))\n", mx);
		exit(30); /* FIXME sane exit codes */
	}

	/* endian convert, validate, and find oldest to newest log range */
	for (b = 0; b < mx; b++) {
		o = al_tr_number_to_on_disk_slot(cfg, b, mx);
		if (!v84_al_disk_to_cpu(al_cpu + b, al_disk + o))
		       continue;
		++found_valid;
		if (al_cpu[b].transaction_type == AL_TR_INITIALIZED)
			continue;
		d_expect(al_cpu[b].transaction_type == AL_TR_UPDATE);
		if (++found_valid_updates == 1) {
			oldest.i = b;
			oldest.tr_number = al_cpu[b].tr_number;
			newest = oldest;
			continue;
		}
		d_expect(al_cpu[b].tr_number != oldest.tr_number);
		d_expect(al_cpu[b].tr_number != newest.tr_number);
		if ((int)al_cpu[b].tr_number - (int)oldest.tr_number < 0) {
			d_expect(oldest.tr_number - al_cpu[b].tr_number + b - oldest.i == mx);
			oldest.i = b;
			oldest.tr_number = al_cpu[b].tr_number;
		}
		if ((int)al_cpu[b].tr_number - (int)newest.tr_number > 0) {
			d_expect(al_cpu[b].tr_number - newest.tr_number == b - newest.i);
			newest.i = b;
			newest.tr_number = al_cpu[b].tr_number;
		}
	}

	if (!found_valid) {
		/* not even one transaction was valid.
		 * Has this ever been initialized correctly? */
		fprintf(stderr, "No usable activity log found. Do you need to create-md?\n");
		free(al_cpu);
		return -ENODATA;
	}

	/* we do expect at most one corrupt transaction, and only in case
	 * things went wrong during transaction write. */
	if (found_valid != mx)
		fprintf(stderr, "%u corrupt AL transactions found\n", mx - found_valid);

	if (!found_valid_updates) {
		int ret = 0;
		if (found_valid == mx) {
			/* nothing to do, all slots are valid AL_TR_INITIALIZED */
		} else if (!al_cpu[0].is_valid && found_valid == mx - 1) {
			/* this is only expected, in case the _first_ transaction
			 * somehow failed. */
		} else {
			/* Hmm. Some transactions are valid.
			 * Some are not.
			 * This is not expected. */
			/* FIXME how do we want to handle this? */
			fprintf(stderr, "No valid AL update transaction found.\n");
			ret = -EINVAL;
		}
		free(al_cpu);
		return ret;
	}

	/* FIXME what do we do
	 * about more than one corrupt transaction?
	 * about corrupt transaction in the middle of the oldest -> newest range? */

	/* Ok, so we found valid update transactions.  Reconstruct the "active
	 * set" at the time of the newest transaction. */

	/* wrap around */
	if (newest.i < oldest.i)
		newest.i += mx;

	for (b = oldest.i; b <= newest.i; b++) {
		unsigned idx = b % mx;
		if (!al_cpu[idx].is_valid || al_cpu[idx].transaction_type == AL_TR_INITIALIZED)
			continue;

		for (i = 0; i < AL_CONTEXT_PER_TRANSACTION; i++) {
			unsigned slot = al_cpu[idx].context_start_slot_nr + i;
			if (al_cpu[idx].context[i] == ~0U && slot >= al_cpu[idx].context_size)
				continue;
			if (slot >= AL_EXTENTS_MAX) {
				fprintf(stderr, "slot number out of range: tr:%u slot:%u\n",
						idx, slot);
				continue;
			}
			hot_extent[slot] = al_cpu[idx].context[i];
		}
		for (i = 0; i < AL_UPDATES_PER_TRANSACTION; i++) {
			unsigned slot = al_cpu[idx].update_slot_nr[i];
			if (i >= al_cpu[idx].n_updates && slot == (uint16_t)(~0U))
				continue;
			if (slot >= AL_EXTENTS_MAX) {
				fprintf(stderr, "update slot number out of range: tr:%u slot:%u\n",
						idx, slot);
				continue;
			}
			hot_extent[slot] = al_cpu[idx].update_extent_nr[i];
		}
	}
	free(al_cpu);
	return found_valid_updates;
}

/* Expects the AL to be read into on_disk_buffer already.
 * Returns negative error code for non-interpretable data,
 * 0 for "just mark me clean, nothing more to do",
 * and positive if we have to apply something. */
static int replay_al_pmem(struct format *cfg, uint32_t *hot_extent)
{
	struct al_on_pmem *al_on_pmem = on_disk_buffer;
	unsigned int nr_extents = cfg->md.al_nr_extents;
	unsigned int i;

	for (i = 0; i < nr_extents; i++)
		hot_extent[i] = be32_to_cpu(al_on_pmem->slots[i].be);

	/* AL format is always valid, so return a positive value */
	return 1;
}

/* for qsort below */
int cmp_u32(const void *p1, const void *p2)
{
	const unsigned a = *(unsigned *)p1;
	const unsigned b = *(unsigned *)p2;

	/* how best to deal with 32bit wrap? */
	return a < b ? -1 : a == b ? 0 : 1;
}

/* apparently we don't have that on linux? */
static int ilog2(unsigned long word)
{
	return BITS_PER_LONG - 1 - __builtin_clzl(word); /* C23: stdc_leading_zeros(word); */
}

/* bitmap layout
 *
 * bit numbers start at 0.
 * we have max_peers "slots".
 * we have a slot_index.
 *
 * classic max_peers = 1, single slot bitmap: just a simple bitstream.
 *
 * max_peers > 1: interleaved 32 bit words per peer slot.
 * on_disk_bit = (bit & ~31) * max_peers + slot_index * 32 + (bit & 31).
 * "on disk" BYTE offset is on_disk_bit / 8.
 *
 * set bits [36..43] for all slots with max_peers = 3 looks like:
 *
 * 0        8       16       24     31
 * 00000000 00000000 00000000 00000000
 * 00000000 00000000 00000000 00000000
 * 00000000 00000000 00000000 00000000
 *
 * 00001111 11110000 00000000 00000000
 * 00001111 11110000 00000000 00000000
 * 00001111 11110000 00000000 00000000
 *
 * 00000000 00000000 00000000 00000000
 * ...
 *
 * We want to do IO aligned to 4k (for direct IO).
 * If we do IO aligned to 4k * max_peers,
 * we will always have the same bit numbers for all slots.
 *
 * One activity log extent represens aligned 4 MiB.
 * Our bitmap granularity is a power of two multiple of 4k,
 * 4k to 1M, [4, 8, 16, 32, 64, 128, 256, 512, 1024]k.
 *
 * apply_al() sets the bits of an extent one 32bit word at a time:
 * it calculates a 32bit mask and applies it to the max_peers words.
 * At 4k an extent covers 32 full words per slot, at 128k one full word,
 * and for 256k and above a part of one word.
 */

struct extent_bit_range {
	// logical bit numbers [start, end[ within slot
	size_t bit_s; // inclusive start of range
	size_t bit_e; // exclusive end of range

	// byte offset relative to start of bitmap
	// to the first byte of the respective 32bit word of slot 0
	size_t on_disk_word32_pos_s;

	// *beyond* last byte of last 32bit word of last slot
	size_t on_disk_word32_pos_e;

	// aligned down to (4k * max_peers)
	size_t aligned_4k_x_max_peers_on_disk_pos;
};

static size_t round_down(size_t i, size_t  g)
{
	return i / g * g;
}

static void enr_to_bit_range(struct extent_bit_range *br, const uint64_t enr,
		const size_t bits_per_extent, const unsigned int max_peers,
		const size_t bm_bytes)
{
	br->bit_s = enr * bits_per_extent;
	br->bit_e = br->bit_s + bits_per_extent;

	br->on_disk_word32_pos_s = br->bit_s / 32 * max_peers * 4;
	br->on_disk_word32_pos_e = (br->bit_e  + 31)/ 32 * max_peers * 4;
	/* The last extent may end past the bitmap; that part holds only surplus bits. */
	if (br->on_disk_word32_pos_e > bm_bytes)
		br->on_disk_word32_pos_e = bm_bytes;

	br->aligned_4k_x_max_peers_on_disk_pos =
		round_down(br->on_disk_word32_pos_s, 4096 * max_peers);
}

/* Mask of the bits of the 32 bit word starting at bit that lie on the device. */
static uint32_t in_range_mask(uint64_t bit, uint64_t bm_bits)
{
	if (bit >= bm_bits)
		return 0;
	if (bm_bits - bit >= 32)
		return ~(uint32_t)0;
	return ~(uint32_t)0 >> (32 - (bm_bits - bit));
}

void apply_al(struct format *cfg, uint32_t *hot_extent)
{
	const size_t bm_bytes = ALIGN(cfg->bm_bytes, cfg->md_hard_sect_size);
	off_t bm_on_disk_off = cfg->bm_offset;
	size_t bm_on_disk_pos = 0;
	size_t chunk = 0;
	int i, j, k;

	/* at most AL_EXTENTS_MAX * 1024 bits * DRBD_PEERS_MAX slots,
	 * 65534 * 1024 * 32 == 2147418112, fits into 32bit. */
	unsigned additional_bits_set = 0;
	char ppb[10];

	/* how may bits will be affected by applying one extent */
	size_t bits_per_extent = 1UL << (AL_EXTENT_SHIFT - ilog2(cfg->md.bm_bytes_per_bit));
	unsigned int max_peers = cfg->md.max_peers;
	const uint64_t bm_bits = (cfg->md.effective_size + (cfg->md.bm_bytes_per_bit >> 9) - 1)
		/ (cfg->md.bm_bytes_per_bit >> 9);

	ASSERT_MSG(4 <= bits_per_extent && bits_per_extent <= 1024 && is_power_of_2(bits_per_extent),
		" bits_per_extent: %zd", bits_per_extent);
	ASSERT_MSG(1 <= max_peers && max_peers <= DRBD_PEERS_MAX, " max_peers: %u", max_peers);

	/* Now, actually apply this stuff to the on-disk bitmap.
	 * One AL extent covers at most 128 bytes of bitmap per slot,
	 * so we need to do some read/modify/write cycles here.
	 *
	 * Note that this can be slow due to the use of O_DIRECT,
	 * worst case it does 65534 (AL_EXTENTS_MAX) cycles of
	 *  - read up to buffer_size
	 *  - set the bits of one activity log extent
	 *  - write it back
	 * This implementation could optimized in various ways:
	 *  - don't use direct IO; has other drawbacks
	 *  - use aio with multiple buffers
	 *  - ...
	 */
	for (i = 0; i < AL_EXTENTS_MAX; i++) {
		struct extent_bit_range first_ex, last_ex, tmp_ex;


		/* hot_extent is sorted.
		 * If we reached "max uint32", we reached the end.
		 */
		if (hot_extent[i] == ~0U)
			break;

		/* find range of hot extents we can cover with one "buffer_size" bitmap IO */
		enr_to_bit_range(&first_ex, hot_extent[i], bits_per_extent, max_peers, bm_bytes);
		if (verbose >= 3)
			fprintf(stderr, "apply-al: %4d: %5d: [%zd..[%zd; [%zd..[%zd; %zd; peers %d; bits pe: %zd; bm_bytes: %zd\n",
				i, hot_extent[i],
				first_ex.bit_s,
				first_ex.bit_e,
				first_ex.on_disk_word32_pos_s,
				first_ex.on_disk_word32_pos_e,
				first_ex.aligned_4k_x_max_peers_on_disk_pos,
				max_peers, bits_per_extent, bm_bytes);

		if (first_ex.on_disk_word32_pos_s >= bm_bytes) {
			fprintf(stderr, "extent %u beyond end of bitmap! (%zd >= %zd)\n",
				hot_extent[i], first_ex.on_disk_word32_pos_s, bm_bytes);
			/* They are sorted. It won't get better.
			 * Could break or return error here,
			 * but I'll just print a warning, and skip, each of them. */
			continue;
		}

		for (j = i; j + 1 < AL_EXTENTS_MAX && hot_extent[j+1] != ~0U; j++) {
			enr_to_bit_range(&tmp_ex, hot_extent[j+1], bits_per_extent, max_peers, bm_bytes);
			if (verbose >= 3)
				fprintf(stderr, "       ?: %4d: %5d: [%zd..[%zd; [%zd..[%zd; %zd; peers %d; bits pe: %zd; bm_bytes: %zd\n",
					j+1, hot_extent[j+1],
					tmp_ex.bit_s,
					tmp_ex.bit_e,
					tmp_ex.on_disk_word32_pos_s,
					tmp_ex.on_disk_word32_pos_e,
					tmp_ex.aligned_4k_x_max_peers_on_disk_pos,
					max_peers, bits_per_extent, bm_bytes);
			/* the outer loop reports and skips it */
			if (tmp_ex.on_disk_word32_pos_s >= bm_bytes)
				break;
			if (tmp_ex.on_disk_word32_pos_e >= first_ex.aligned_4k_x_max_peers_on_disk_pos + buffer_size)
				break;
		}
		enr_to_bit_range(&last_ex, hot_extent[j], bits_per_extent, max_peers, bm_bytes);

		/* aligning end of buffer to 4k is good enough. */
		chunk =   ALIGN(last_ex.on_disk_word32_pos_e, 4096)
			- first_ex.aligned_4k_x_max_peers_on_disk_pos;

		/* read the bitmap for this range */
		bm_on_disk_pos = first_ex.aligned_4k_x_max_peers_on_disk_pos;
		ASSERT(chunk <= buffer_size);
		pread_or_die(cfg, on_disk_buffer, chunk, bm_on_disk_off + bm_on_disk_pos, "apply_al read bitmap chunk");

		/* change the bits */
		for (k = i; k <= j; k++) {
			enr_to_bit_range(&tmp_ex, hot_extent[k], bits_per_extent, max_peers, bm_bytes);

			ASSERT(tmp_ex.on_disk_word32_pos_s - bm_on_disk_pos < chunk);
			ASSERT(tmp_ex.on_disk_word32_pos_e - bm_on_disk_pos <= chunk);

			if (verbose >= 3)
				fprintf(stderr, "       !: %4d: %5d: (char*)bm+[%zd..[%zd\n",
					k, hot_extent[k],
					tmp_ex.on_disk_word32_pos_s, tmp_ex.on_disk_word32_pos_e);

			uint32_t *word32 = (uint32_t *)((char *)on_disk_buffer +
					(tmp_ex.on_disk_word32_pos_s - bm_on_disk_pos));
			size_t pos;

			for (pos = tmp_ex.on_disk_word32_pos_s; pos < tmp_ex.on_disk_word32_pos_e; pos += 4, word32++) {
				const uint64_t word_bit = pos / 4 / max_peers * 32;
				const unsigned lo = tmp_ex.bit_s > word_bit ? tmp_ex.bit_s - word_bit : 0;
				const unsigned hi = tmp_ex.bit_e < word_bit + 32 ? tmp_ex.bit_e - word_bit : 32;
				/* The buffer is little endian; hweight and |= do not care. */
				const uint32_t mask = cpu_to_le32(~(uint32_t)0 >> (32 - (hi - lo)) << lo);
				const uint32_t in_range = cpu_to_le32(in_range_mask(word_bit, bm_bits));

				additional_bits_set += generic_hweight32(mask & in_range & ~*word32);
				*word32 |= mask & in_range;
			}
		}

		/* write changes for this range */
		pwrite_or_die(cfg, on_disk_buffer, chunk, bm_on_disk_off + bm_on_disk_pos, "apply_al write bitmap chunk");
		i = j;
	}
	if (i != 0) {
		fprintf(stderr, "Marked additional %s as out-of-sync based on AL.\n",
		     ppsize(ppb, (unsigned long long)additional_bits_set * (cfg->md.bm_bytes_per_bit / 1024)));
	} else
		fprintf(stderr, "Nothing to do.\n");
}

/* Count the bits past the device end in each slot, adding to per_slot[] if
 * given; with "clear" also clear them, unless dry_run. */
static unsigned int surplus_bits(struct format *cfg, unsigned int *per_slot, bool clear)
{
	const unsigned int max_peers = cfg->md.max_peers;
	const uint64_t bm_bits = (cfg->md.effective_size + (cfg->md.bm_bytes_per_bit >> 9) - 1)
		/ (cfg->md.bm_bytes_per_bit >> 9);
	const size_t start = bm_bits / 32 * max_peers * 4;
	const size_t end = ALIGN(bm_bits, 64) / 8 * max_peers;
	const size_t read_pos = round_down(start, 4096);
	const size_t chunk = ALIGN(end, 4096) - read_pos;
	le_u32 *word = (le_u32 *)((char *)on_disk_buffer + (start - read_pos));
	unsigned int cleared = 0;
	size_t pos;

	/* A clipped size is not the one the bits on disk were written for. */
	if (cfg->effective_size_clipped) {
		if (clear)
			fprintf(stderr, "la-size-sect exceeds the data area: leaving the bitmap as it is\n");
		return 0;
	}
	if (!bm_bits || start >= end)
		return 0;

	ASSERT(chunk <= buffer_size);
	pread_or_die(cfg, on_disk_buffer, chunk, cfg->bm_offset + read_pos, "surplus_bits read");
	for (pos = start; pos < end; pos += 4, word++) {
		const uint32_t keep = in_range_mask(pos / 4 / max_peers * 32, bm_bits);
		const unsigned int n = generic_hweight32(le32_to_cpu(word->le) & ~keep);

		cleared += n;
		if (per_slot)
			per_slot[pos / 4 % max_peers] += n;
		word->le &= cpu_to_le32(keep);
	}
	if (clear && cleared && !dry_run)
		pwrite_or_die(cfg, on_disk_buffer, chunk, cfg->bm_offset + read_pos, "surplus_bits write");

	return cleared;
}

/* Clear the bits past the device end in each slot; with dry_run only count them.
 * DRBD since 9.1.12 counts them when it copies a slot. */
static unsigned int clear_surplus_bits(struct format *cfg)
{
	return surplus_bits(cfg, NULL, true);
}

int need_to_apply_al(struct format *cfg)
{
	switch (format_version(cfg)) {
	case DRBD_V06:
		return 0; /* there was no activity log in 0.6 */
	case DRBD_V07:
		return cfg->md.gc[Flags] & MDF_PRIMARY_IND;
	case DRBD_V08:
	case DRBD_V09:
		return cfg->md.flags & MDF_PRIMARY_IND;
	case DRBD_UNKNOWN:
		fprintf(stderr, "BUG in %s().\n", __FUNCTION__);
	}
	return 0;
}

/* Read the activity log and replay it into hot_extent[AL_EXTENTS_MAX]: the
 * numbers of its active extents, -1U for unused entries.  Returns what the
 * replay_al_*() functions return: negative for a log that cannot be
 * interpreted, 0 for nothing to apply, positive otherwise.  Sets *re_initialize
 * when the log has to be written in the current format. */
static int read_al(struct format *cfg, uint32_t *hot_extent, int *re_initialize)
{
	struct al_transaction_on_disk *al_4k_disk = on_disk_buffer;
	struct al_on_pmem *al_on_pmem = on_disk_buffer;
	off_t al_size;
	int err;

	al_size = cfg->md.al_stripes * cfg->md.al_stripe_size_4k * 4096;

	/* read in first chunk (which is actually the whole AL
	 * for old fixed size 32k activity log */
	pread_or_die(cfg, on_disk_buffer,
		al_size < buffer_size ? al_size : buffer_size,
		cfg->al_offset, "apply_al");

	/* init all extent numbers to -1U aka "unused" */
	memset(hot_extent, 0xff, AL_EXTENTS_MAX * sizeof(*hot_extent));

	/* replay al */
	if (is_v07(cfg))
		err = replay_al_07(cfg, hot_extent);

	/* FIXME
	 * we should introduce a new meta data "super block" magic, so we won't
	 * have the same super block with two different activity log
	 * transaction layouts */
	else if (DRBD_MD_MAGIC_84_UNCLEAN == cfg->md.magic ||
		 DRBD_MD_MAGIC_09 == cfg->md.magic ||
		 DRBD_AL_MAGIC == be32_to_cpu(al_4k_disk[0].magic.be) ||
		 DRBD_AL_MAGIC == be32_to_cpu(al_4k_disk[1].magic.be) ||
		 cfg->md.al_stripes != 1 || cfg->md.al_stripe_size_4k != 8) {
		if (DRBD_AL_PMEM_MAGIC == be32_to_cpu(al_on_pmem->magic.be)) {
			err = replay_al_pmem(cfg, hot_extent);
		} else {
			err = replay_al_84(cfg, hot_extent);
		}
	} else {
		/* try the old al format anyways, this may be the first time we
		* run after upgrading from < 8.4 to 8.4, and we need to
		* transparently "convert" the activity log format. */
		err = replay_al_07(cfg, hot_extent);
		*re_initialize = 1;
	}

	return err;
}

int v08_move_internal_md_after_resize(struct format *cfg);
int meta_apply_al(struct format *cfg, char **argv __attribute((unused)), int argc)
{
	uint32_t hot_extent[AL_EXTENTS_MAX];
	int need_to_update_md_flags = 0;
	int re_initialize_anyways = 0;
	int err;

	if (argc > 0)
		fprintf(stderr, "Ignoring additional arguments\n");

	if (format_version(cfg) < DRBD_V07) {
		fprintf(stderr, "apply-al only implemented for DRBD >= 0.7\n");
		return -1;
	}

	err = cfg->ops->open(cfg);
	if (err != VALID_MD_FOUND) {
		fprintf(stderr, "No valid meta data found\n");
		return -1;
	}

	/* Crashed as primary with the activity log disabled: it holds no record
	 * of the crash window, so replaying it cannot mark anything.
	 */
	/* MDF_PRIMARY_IND (need_to_apply_al()): a clean shutdown clears it,
	 * MDF_CRASHED_PRIMARY may stay set, so this runs once per crash.
	 */
	if (format_version(cfg) >= DRBD_V08 && need_to_apply_al(cfg) &&
	    (cfg->md.flags & (MDF_AL_DISABLED | MDF_CRASHED_PRIMARY)) ==
			     (MDF_AL_DISABLED | MDF_CRASHED_PRIMARY)) {
		fprintf(stderr, "Activity log was disabled, and this node did not stop cleanly as primary.\n"
				"Marking the whole device out-of-sync in all bitmap slots.\n");
		set_all_bitmap_pwrite(cfg);
		if (is_v09(cfg))
			clear_surplus_bits(cfg);
		need_to_update_md_flags = 1;
		re_initialize_anyways = 1;
		goto initialize_al_and_update_md_flags;
	}

	err = read_al(cfg, hot_extent, &re_initialize_anyways);

	if (err < 0) {
		/* ENODATA:
		 * most likely this is an uninitialized,
		 * or at least non-8.4-style activity log.
		 * Cannot do anything about that.
		 *
		 * EINVAL:
		 * Some valid 8.4 style INITIALIZED transactions found,
		 * but others have been corrupt, and no single "usable"
		 * update transaction was found.
		 * FIXME: what to do about that?
		 * We probably need some "FORCE" mode as well. */

		if (need_to_apply_al(cfg)) {
			/* 1, 2, 10, 20? FIXME sane exit codes! */
			if (err == -ENODATA)
				return 1;
			return 2;
		} else if (is_v08(cfg) || is_v09(cfg)) {
			fprintf(stderr, "Error ignored, no need to apply the AL\n");
			re_initialize_anyways = 1;
		}
	}

	/* do we need to actually apply it? */
	if (err > 0 && need_to_apply_al(cfg)) {
		/* process hot extents in order, to reduce disk seeks. */
		qsort(hot_extent, ARRAY_SIZE(hot_extent), sizeof(hot_extent[0]), cmp_u32);
		apply_al(cfg, hot_extent);
		need_to_update_md_flags = 1;
	}

	/* (Re-)initialize the activity log.
	 * This is needed on 8.4, and does not hurt on < 8.4.
	 * It may cause a "No usable activity log found" kernel message
	 * if it is attached to < 8.4, but that is cosmetic.
	 * We can skip this, if it was clean anyways (err == 0),
	 * or if we know that this is for 0.7.
	 */
 initialize_al_and_update_md_flags:
	if (re_initialize_anyways || (err > 0 && !is_v07(cfg)))
		initialize_al(cfg);

	if (format_version(cfg) >= DRBD_V08 &&
	    ((cfg->md.flags & MDF_AL_CLEAN) == 0 ||
	     cfg->md.magic != DRBD_MD_MAGIC_08))
		need_to_update_md_flags = 1;

	err = 0;
	if (need_to_update_md_flags) {
		/* Must not touch MDF_PRIMARY_IND.
		 * This flag is used in-kernel to determine which
		 * "wait-for-connection-timeout" is to be used.
		 * Maybe it is time to reconsider the concept or
		 * current implementation of "degr-wfc-timeout".
		 * RFC:
		 * If we set MDF_CRASHED_PRIMARY, in case MDF_PRIMARY_IND
		 * was set, and clear MDF_PRIMARY_IND here, we can then
		 * USE_DEGR_WFC_T as long as MDF_CRASHED_PRIMARY is set.
		 * Maybe that even results in better semantics.
		 */
		if (format_version(cfg) >= DRBD_V08)
			cfg->md.flags |= MDF_AL_CLEAN;
		if (is_v08(cfg))
			cfg->md.magic = DRBD_MD_MAGIC_08;

		err = cfg->ops->md_cpu_to_disk(cfg);
		err = cfg->ops->close(cfg) || err;
		if (err)
			fprintf(stderr, "update of super block flags failed\n");
	}

	return err;
}

unsigned long bm_bytes(const struct md_cpu * const md, uint64_t sectors)
{
	unsigned long long bm_bits;
	unsigned long sectors_per_bit = md->bm_bytes_per_bit >> 9;

	/* we announced 1 PiB as "supported" iirc. */
	ASSERT(sectors <= (1ULL << (50-9)));
	/* sectors_per_bit == 0 would trigger a division by zero.
	 * At some point we will want to store sectors_per_bit directly,
	 * and not bytes_per_bit.
	 * To keep sanity, we limit ourselves to tracking only power-of-two
	 * multiples of 4k */
	ASSERT(md->bm_bytes_per_bit >= BM_BLOCK_SIZE_MIN);
	ASSERT(md->bm_bytes_per_bit <= BM_BLOCK_SIZE_MAX);
	ASSERT(is_power_of_2(md->bm_bytes_per_bit));

	/* round up storage sectors to full "bitmap sectors per bit", then
	 * convert to number of bits needed, and round that up to 64bit words
	 * to ease interoperability between 32bit and 64bit architectures.
	 */
	bm_bits = (sectors + sectors_per_bit -1)/sectors_per_bit;
	bm_bits = ALIGN(bm_bits, 64);

	/* convert to bytes, multiply by number of peers,
	 * and, because we do all our meta data IO in 4k blocks,
	 * round up to full 4k
	 */
	return ALIGN(bm_bits / 8 * md->max_peers, 4096);
}

static bool fprintf_bm_eol(FILE *f, uint64_t i, int peer_nr, const char* indent)
{
	if ((i & 63) == peer_nr)
		return fprintf(f, "\n%s   # at %llukB\n%s   ", indent,
			       (128LLU * (i - peer_nr)), indent) >= 0;
	return fputc('\n', f) != EOF && fputs(indent, f) != EOF && fputs("   ", f) != EOF;
}

/* fprintf(f, " 0x%08X%08X;", hi, lo), without the cost of fprintf() for each
 * word of a bitmap without long runs */
static bool fprintf_bm_word(FILE *f, uint32_t hi, uint32_t lo)
{
	static const char hex[] = "0123456789ABCDEF";
	char buf[20] = " 0x";
	int k;

	for (k = 0; k < 8; k++) {
		buf[3 + k] = hex[(hi >> (28 - 4 * k)) & 15];
		buf[11 + k] = hex[(lo >> (28 - 4 * k)) & 15];
	}
	buf[19] = ';';
	return fwrite(buf, 1, sizeof(buf), f) == sizeof(buf);
}

/* le_u64, because we want to be able to hexdump it reliably
 * regardless of sizeof(long) */
/* 32 bit words of the bitmap area that belong to a slot; in v09 the padding of
 * the area to a full 4k block belongs to none. */
static uint64_t bm_words_in_slots(const struct format *cfg)
{
	const uint64_t area = cfg->bm_bytes / sizeof(le_u32);
	uint64_t slots;

	if (!is_v09(cfg))
		return area;
	slots = ALIGN(bm_bits_used(cfg->md.effective_size, cfg->md.bm_bytes_per_bit), 64)
		/ 32 * cfg->md.max_peers;
	return slots < area ? slots : area;
}

/* Where dump-md is in printing one bitmap slot.  The words of all slots
 * interleave on disk, so one read of the bitmap area serves every slot. */
struct bm_dump_slot {
	FILE *f;		/* NULL: dropped from this pass */
	bool in_memory;		/* f is an open_memstream() of text, len */
	bool failed;		/* a write to f failed; glibc sets no ferror() */
	char *text;
	size_t len;
	int peer_nr;
	unsigned int i;		/* in-buffer offset */
	uint64_t r;		/* real offset */
	uint64_t count;		/* 32 bit words in the current run */
	uint64_t bits_set;
	le_u32 cw;		/* current word for rl encoding */
	le_u32 lw;		/* low word for 64 bit output */
};

/* The text of the slots that wait in memory, projected to the whole area and
 * checked after each chunk; past it, they get a pass of their own. */
#define BM_DUMP_IN_MEMORY_MAX (64 << 20)

/* Print what the chunk in bm holds of one slot.  Returns when the slot is
 * complete, or with s->i where the next chunk continues. */
static void fprintf_bm_chunk(struct bm_dump_slot *s, const le_u32 *bm,
			     unsigned int n_buffer, unsigned int chunk_words,
			     uint64_t n, unsigned int max_peers, const char *indent)
{
	const int WPL = 8;
	const int peer_nr = s->peer_nr;
	FILE *f = s->f;
	unsigned int i = s->i;
	unsigned int j;
	uint64_t r = s->r;

	/*
	 * The code below is a bit "funky" (ugly, unreadable, not only) with
	 * the modulos, and implicit offset modulo continuation on buffer wrap.
	 * To work, it requires the "chunk size" that is read-in per iteration
	 * to be a multiple of max_peer_size * 8 bytes, or it will be seriously
	 * confused on buffer wrap.
	 * IO-size should be a multiple of 4k anyways (because of O_DIRECT),
	 * align on 4k * max_peers seems to be an easy enough fix for said confusion.
	 * If you change buffer_size, double check this hackish reasoning as well. */
	while (r < n && i < chunk_words) {
		ASSERT(i < n_buffer);
		if (s->count == 0)
			s->cw = bm[i];
		if (i % (WPL * max_peers) == peer_nr) {
			if (!s->count && !fprintf_bm_eol(f, r, peer_nr, indent))
				s->failed = true;

			/* j = i, because it may be continuation after buffer wrap */
			/* the buffer may extend past n, a run must not */
			for (j = i; j < n_buffer && r + (j - i) < n && s->cw.le == bm[j].le; j += max_peers)
				;
			unsigned int tmp = round_down(j / max_peers - i / max_peers, WPL);

			if (tmp > WPL) {
				s->count += tmp;
				r += tmp * max_peers;
				i += tmp * max_peers;
				if (j >= n_buffer && r < n)
					continue;
			}
			if (s->count) {
				if (fprintf(f, " "U64" times 0x%08X%08X;", s->count / 2,
					    le32_to_cpu(s->cw.le), le32_to_cpu(s->cw.le)) < 0)
					s->failed = true;
				s->bits_set += s->count * generic_hweight32(s->cw.le);
				s->count = 0;
				if (r >= n)
					break;
				/* i may not have advanced: print from here on */
				continue;
			}
		}
		ASSERT(i < n_buffer);
		if (((i / max_peers) & 1) == 0)
			s->lw = bm[i];
		else if (!fprintf_bm_word(f, le32_to_cpu(bm[i].le), le32_to_cpu(s->lw.le)))
			s->failed = true;
		s->bits_set += generic_hweight32(bm[i].le);
		r += max_peers;
		i += max_peers;
	}
	s->r = r;
	s->i = r < n ? i - chunk_words : i;
}

static void bm_dump_drop(struct bm_dump_slot *s)
{
	fclose(s->f);
	free(s->text);
	s->f = NULL;
	s->text = NULL;
}

/* Drop the slots in memory from this pass once their text, projected from the
 * done words of n to all of them, exceeds BM_DUMP_IN_MEMORY_MAX.  A slot whose
 * stream failed is dropped as well. */
static void bm_dump_in_memory(struct bm_dump_slot *slots, int nr, uint64_t done, uint64_t n)
{
	size_t total = 0;
	int k;

	for (k = 0; k < nr; k++) {
		if (!slots[k].in_memory || !slots[k].f)
			continue;
		if (fflush(slots[k].f) || ferror(slots[k].f) || slots[k].failed) {
			bm_dump_drop(&slots[k]);
			continue;
		}
		total += slots[k].len;
	}
	if ((double)total * n / done <= BM_DUMP_IN_MEMORY_MAX)
		return;
	for (k = 0; k < nr; k++)
		if (slots[k].in_memory && slots[k].f)
			bm_dump_drop(&slots[k]);
}

/* Print the bitmap slots in slots[] in one read of the bitmap area, each to
 * its own FILE. */
static void fprintf_bm_slots(struct format *cfg, struct bm_dump_slot *slots, int nr,
			     const char *indent)
{
	const unsigned int max_peers = cfg->md.max_peers;
	const uint64_t n = bm_words_in_slots(cfg);
	/* whole rows of all slots, see fprintf_bm_chunk() */
	const size_t max_chunk_size = round_down(buffer_size, 4096 * max_peers);
	const unsigned int chunk_words = max_chunk_size / sizeof(le_u32);
	off_t bm_on_disk_off = cfg->bm_offset;
	uint64_t chunk_start;
	int k;

	ASSERT(buffer_size >= DRBD_PEERS_MAX * 4096);
	ASSERT(max_chunk_size);

	for (k = 0; k < nr; k++) {
		slots[k].i = slots[k].peer_nr;
		slots[k].r = slots[k].peer_nr;
		slots[k].count = 0;
		slots[k].bits_set = 0;
		slots[k].cw.le = 0;
		slots[k].lw.le = 0;
		slots[k].failed = slots[k].f && fprintf(slots[k].f, "{") < 0;
	}

	for (chunk_start = 0; chunk_start < n; chunk_start += chunk_words) {
		uint64_t chunk = ALIGN((n - chunk_start) * sizeof(le_u32), cfg->md_hard_sect_size);

		if (chunk > max_chunk_size)
			chunk = max_chunk_size;
		pread_or_die(cfg, on_disk_buffer, chunk, bm_on_disk_off, "fprintf_bm_slots");
		bm_on_disk_off += chunk;

		for (k = 0; k < nr; k++)
			if (slots[k].f)
				fprintf_bm_chunk(&slots[k], on_disk_buffer, chunk / sizeof(le_u32),
						 chunk_words, n, max_peers, indent);
		bm_dump_in_memory(slots, nr, chunk_start + chunk / sizeof(le_u32), n);
	}

	for (k = 0; k < nr; k++)
		if (slots[k].f && fprintf(slots[k].f, "\n%s}\n", indent) < 0)
			slots[k].failed = true;
}

/* Print bitmap slot "peer_nr" of a bitmap area that is in memory rather than on
 * disk, the way fprintf_bm_slots() prints one that is on disk.  "n" counts the 32 bit
 * words of the whole area, which interleaves the slots word by word. */
static void fprintf_bm_mem(FILE *f, const le_u32 *bm, uint64_t n,
			   unsigned int max_peers, unsigned int peer_nr,
			   uint64_t *bits_set)
{
	const unsigned int WPL = 8;
	le_u32 cw;		/* current word for rl encoding */
	le_u32 lw = {0};	/* low word for 64 bit output */
	uint64_t bits = 0;
	uint64_t i, j, run;

	fprintf(f, "{");
	for (i = peer_nr; i < n; i += max_peers) {
		cw = bm[i];
		if ((i - peer_nr) % (WPL * max_peers) == 0) {
			fprintf_bm_eol(f, i, peer_nr, "");

			for (j = i; j < n && cw.le == bm[j].le; j += max_peers)
				;
			run = round_down((j - i) / max_peers, WPL);
			if (run > WPL) {
				fprintf(f, " %llu times 0x%08X%08X;",
					(unsigned long long)(run / 2),
					le32_to_cpu(cw.le), le32_to_cpu(cw.le));
				bits += run * generic_hweight32(cw.le);
				i += (run - 1) * max_peers;
				continue;
			}
		}
		if (((i - peer_nr) / max_peers) & 1)
			fprintf(f, " 0x%08X%08X;",
				le32_to_cpu(bm[i].le), le32_to_cpu(lw.le));
		else
			lw = bm[i];
		bits += generic_hweight32(bm[i].le);
	}
	fprintf(f, "\n}\n");
	*bits_set = bits;
}

void printf_bm(struct format *cfg)
{
	unsigned int surplus[DRBD_PEERS_MAX] = { 0 };
	struct bm_dump_slot slots[DRBD_PEERS_MAX] = { 0 };
	int max_peers = cfg->md.max_peers;
	bool ok;
	int i;

	switch (format_version(cfg)) {
	case DRBD_V06:
		return;
	case DRBD_V07:
	case DRBD_V08:
		printf("bm ");
		slots[0].f = stdout;
		fprintf_bm_slots(cfg, slots, 1, "");
		cfg->bits_set = slots[0].bits_set;
		break;
	case DRBD_V09:
		/* One count per slot, without the bits past the device end that the
		 * dump still shows in the last word; cfg->bits_set holds the last slot's. */
		ASSERT(max_peers <= DRBD_PEERS_MAX);
		surplus_bits(cfg, surplus, false);
		/* Slot 0 prints as it goes; the others wait in memory for their turn. */
		for (i = 0; i < max_peers; i++) {
			slots[i].peer_nr = i;
			slots[i].f = i ? open_memstream(&slots[i].text, &slots[i].len) : stdout;
			slots[i].in_memory = i && slots[i].f;
		}
		printf("bitmap[0] ");
		fprintf_bm_slots(cfg, slots, max_peers, "");
		for (i = 0; i < max_peers; i++) {
			if (i) {
				printf("bitmap[%d] ", i);
				ok = slots[i].f && !slots[i].failed && !ferror(slots[i].f);
				if (slots[i].f && fclose(slots[i].f))
					ok = false;
				if (ok)
					fwrite(slots[i].text, 1, slots[i].len, stdout);
				free(slots[i].text);
				if (!ok) {
					slots[i].f = stdout;
					slots[i].in_memory = false;
					fprintf_bm_slots(cfg, &slots[i], 1, "");
				}
			}
			printf("# bits-set[%d] "U64";\n", i, slots[i].bits_set - surplus[i]);
		}
		cfg->bits_set = slots[max_peers - 1].bits_set;
		break;
	case DRBD_UNKNOWN:
		fprintf(stderr, "BUG in %s().\n", __FUNCTION__);
	}
}

static void clip_effective_size_and_bm_bytes(struct format *cfg)
{
	if (cfg->md.effective_size > cfg->max_usable_sect) {
		printf("# la-size-sect was too big (%llu), truncated (%llu)!\n",
			(unsigned long long)cfg->md.effective_size,
			(unsigned long long)cfg->max_usable_sect);
		cfg->md.effective_size = cfg->max_usable_sect;
		cfg->effective_size_clipped = true;
	}
	cfg->bm_bytes = bm_bytes(&cfg->md, cfg->md.effective_size);
}

int is_apply_al_cmd(void)
{
	return command->function == &meta_apply_al;
}

/* A command that does not modify the meta data must not need write access to
 * the device: it may be a read-only snapshot. */
int is_read_only_cmd(void)
{
	return command && !command->modifies_md;
}

int v07_style_md_open(struct format *cfg)
{
	if (v07_style_md_open_device(cfg) < 0)
		exit(20);

	/* check_for_existing_data() wants to read that much,
	 * so having less than that doesn't make sense.
	 * It's only 68kB anyway! */
	if (cfg->bd_size < SO_MUCH) {
		fprintf(stderr, "%s is only %llu bytes. That's not enough.\n",
			cfg->md_device_name, (long long unsigned)cfg->bd_size);
		exit(10);
	}
	cfg->md_offset =
		v07_style_md_get_byte_offset(cfg->md_index, cfg->bd_size);
	if (cfg->md_offset > cfg->bd_size - 4096) {
		fprintf(stderr,
			"Device too small: expecting meta data block at\n"
			"byte offset %lld, but %s is only %llu bytes.\n",
			(signed long long)cfg->md_offset,
			cfg->md_device_name,
			(long long unsigned)cfg->bd_size);
		exit(10);
	}

	if (cfg->ops->md_disk_to_cpu(cfg)) {
		/* no valid meta data found.  but we want to initialize
		 * al_offset and bm_offset anyways, so check_for_existing_data
		 * has something to work with. */
		return NO_VALID_MD_FOUND;
	}

	cfg->al_offset = cfg->md_offset + cfg->md.al_offset * 512LL;
	cfg->bm_offset = cfg->md_offset + cfg->md.bm_offset * 512LL;
	cfg->max_usable_sect = max_usable_sectors(cfg);
	clip_effective_size_and_bm_bytes(cfg);

	cfg->bits_set = -1U;

	/* FIXME paranoia verify that unused bits and words are unset... */
	/* FIXME paranoia verify that unused bits and words are unset... */

	return VALID_MD_FOUND;
}

int v07_md_disk_to_cpu(struct format *cfg)
{
	struct md_cpu md;
	int ok;
	PREAD(cfg, on_disk_buffer, sizeof(struct md_on_disk_07), cfg->md_offset);
	md_disk_07_to_cpu(&md, (struct md_on_disk_07*)on_disk_buffer);
	ok = is_valid_md(DRBD_V07, &md, cfg->md_index, cfg->bd_size);
	if (ok)
		cfg->md = md;
	return ok ? 0 : -1;
}

int v07_md_cpu_to_disk(struct format *cfg)
{
	if (!is_valid_md(DRBD_V07, &cfg->md, cfg->md_index, cfg->bd_size))
		return -1;
	md_cpu_to_disk_07(on_disk_buffer, &cfg->md);
	PWRITE(cfg, on_disk_buffer, sizeof(struct md_on_disk_07), cfg->md_offset);
	return 0;
}

int v07_parse(struct format *cfg, char **argv, int argc, int *ai)
{
	long index;
	char *e;

	if (argc < 2) {
		fprintf(stderr, "Too few arguments for format\n");
		return -1;
	}

	cfg->md_device_name = strdup(argv[0]);
	if (!strcmp(argv[1],"internal")) {
		index =
		  is_v07(cfg) ? DRBD_MD_INDEX_INTERNAL
			      : DRBD_MD_INDEX_FLEX_INT;
	} else if (!strcmp(argv[1],"flex-external")) {
		index = DRBD_MD_INDEX_FLEX_EXT;
	} else if (!strcmp(argv[1],"flex-internal")) {
		index = DRBD_MD_INDEX_FLEX_INT;
	} else {
		e = argv[1];
		errno = 0;
		index = strtol(argv[1], &e, 0);
		if (*e != 0 || 0 > index || index > 255 || errno != 0) {
			fprintf(stderr, "'%s' is not a valid index number.\n", argv[1]);
			return -1;
		}
	}
	cfg->md_index = index;

	*ai += 2;

	return 0;
}

int v07_md_initialize(struct format *cfg, int do_disk_writes,
		      int max_peers __attribute((unused)))
{
	memset(&cfg->md, 0, sizeof(cfg->md));

	cfg->md.effective_size = 0;
	cfg->md.gc[Flags] = 0;
	cfg->md.gc[HumanCnt] = 1;	/* THINK 0? 1? */
	cfg->md.gc[TimeoutCnt] = 1;
	cfg->md.gc[ConnectedCnt] = 1;
	cfg->md.gc[ArbitraryCnt] = 1;
	cfg->md.max_peers = 1;
	cfg->md.magic = DRBD_MD_MAGIC_07;
	/* No striping in v07!
	 * But some parts of the common code expect these members to be properly initialized. */
	cfg->md.al_stripes = 1;
	cfg->md.al_stripe_size_4k = 8;

	return md_initialize_common(cfg, do_disk_writes);
}

/******************************************
  }}} end of v07
 ******************************************/
/******************************************
 begin of v08 {{{
 ******************************************/

/* if this returns with something != 0 in cfg->lk_bd.bd_size,
 * caller knows he must move the meta data to actually find it. */
void v08_check_for_resize(struct format *cfg)
{
	struct md_cpu md_test;
	off_t flex_offset;
	int found = 0;

	/* you should not call me if you already found something. */
	ASSERT(cfg->md.magic == 0);

	/* check for resized lower level device ... only check for drbd 8 */
	if (format_version(cfg) < DRBD_V08)
		return;
	if (cfg->md_index != DRBD_MD_INDEX_FLEX_INT)
		return;

	/* Do we know anything? Maybe it never was stored. */
	if (lk_bdev_load(cfg->minor, &cfg->lk_bd)) {
		if (verbose)
			fprintf(stderr, "no last-known offset information available.\n");
		return;
	}

	if (verbose) {
		fprintf(stderr, " last known info: %llu %s\n",
			(unsigned long long)cfg->lk_bd.bd_size,
			cfg->lk_bd.bd_name ?: "-unknown device name-");
		if (cfg->lk_bd.bd_uuid)
			fprintf(stderr, " last known uuid: "X64(016)"\n",
				cfg->lk_bd.bd_uuid);
	}

	/* I just checked that offset, nothing to see there. */
	if (cfg->lk_bd.bd_size == cfg->bd_size)
		return;

	flex_offset = v07_style_md_get_byte_offset(
		DRBD_MD_INDEX_FLEX_INT, cfg->lk_bd.bd_size);

	/* actually check that offset, if it is accessible. */
	/* If someone shrunk that device, I won't be able to read it! */
	if (flex_offset < cfg->bd_size) {
		void *on_disk_buf_old_location = on_disk_buffer + 4096;
		PREAD(cfg, on_disk_buf_old_location, 4096, flex_offset);
		if (is_v08(cfg)) {
			md_disk_08_to_cpu(&md_test, (struct md_on_disk_08*)on_disk_buf_old_location);
			found = is_valid_md(DRBD_V08, &md_test, DRBD_MD_INDEX_FLEX_INT, cfg->lk_bd.bd_size);
		} else if (is_v09(cfg)) {
			md_disk_09_to_cpu(&md_test, (struct meta_data_on_disk_9*)on_disk_buf_old_location);
			found = is_valid_md(DRBD_V09, &md_test, DRBD_MD_INDEX_FLEX_INT, cfg->lk_bd.bd_size);
		}
	}

	if (verbose) {
		fprintf(stderr, "While checking for internal meta data for drbd%u on %s,\n"
				"it appears that it may have been relocated.\n"
				"It used to be ", cfg->minor, cfg->md_device_name);
		if (cfg->lk_bd.bd_name &&
			strcmp(cfg->lk_bd.bd_name, cfg->md_device_name)) {
			fprintf(stderr, "on %s ", cfg->lk_bd.bd_name);
		}
		fprintf(stderr, "at byte offset %llu", (unsigned long long)flex_offset);

		if (!found) {
			fprintf(stderr, ", but I cannot find it now.\n");
			if (flex_offset >= cfg->bd_size)
				fprintf(stderr, "Device is too small now!\n");
		} else
			fprintf(stderr, ", and seems to still be valid.\n");
	}

	if (found) {
		if (cfg->lk_bd.bd_uuid && md_test.device_uuid != cfg->lk_bd.bd_uuid) {
			if (!(force && quiet))
				fprintf(stderr, "Last known and found uuid differ!?\n"
						X64(016)" != "X64(016)"\n",
						cfg->lk_bd.bd_uuid, cfg->md.device_uuid);
			if (!force) {
				found = 0;
				fprintf(stderr, "You may --force me to ignore that.\n");
			} else if (!(force && quiet))
				fprintf(stderr, "You --force'ed me to ignore that.\n");
			else
				quiet_suppressed++;
		}
	}
	if (found)
		cfg->md = md_test;
	return;
}

int v08_md_open(struct format *cfg) {
	int r = v07_style_md_open(cfg);
	if (r == VALID_MD_FOUND)
		return r;

	v08_check_for_resize(cfg);
	if (!cfg->lk_bd.bd_size || !cfg->md.magic)
		return NO_VALID_MD_FOUND;
	else
		return VALID_MD_FOUND_AT_LAST_KNOWN_LOCATION;
}

int v08_md_disk_to_cpu(struct format *cfg)
{
	struct md_cpu md;
	int ok;
	PREAD(cfg, on_disk_buffer, sizeof(struct md_on_disk_08), cfg->md_offset);
	md_disk_08_to_cpu(&md, (struct md_on_disk_08*)on_disk_buffer);
	ok = is_valid_md(DRBD_V08, &md, cfg->md_index, cfg->bd_size);
	if (ok)
		cfg->md = md;
	if (verbose >= 3 + !!ok && verbose <= 10)
		fprintf_hex(stderr, cfg->md_offset, on_disk_buffer, 4096);
	return ok ? 0 : -1;
}

int v08_md_cpu_to_disk(struct format *cfg)
{
	if (!is_valid_md(DRBD_V08, &cfg->md, cfg->md_index, cfg->bd_size))
		return -1;
	md_cpu_to_disk_08((struct md_on_disk_08 *)on_disk_buffer, &cfg->md);
	PWRITE(cfg, on_disk_buffer, sizeof(struct md_on_disk_08), cfg->md_offset);
	cfg->update_lk_bdev = 1;
	return 0;
}

int v08_md_initialize(struct format *cfg, int do_disk_writes,
		      int max_peers __attribute((unused)))
{
	size_t i;

	memset(&cfg->md, 0, sizeof(cfg->md));

	cfg->md.effective_size = 0;
	cfg->md.current_uuid = UUID_JUST_CREATED;
	cfg->md.peers[0].bitmap_uuid = 0;
	for (i = 0; i < ARRAY_SIZE(cfg->md.history_uuids); i++)
		cfg->md.history_uuids[i] = 0;
	cfg->md.flags = MDF_AL_CLEAN;
	cfg->md.max_peers = 1;
	cfg->md.magic = DRBD_MD_MAGIC_08;
	cfg->md.al_stripes = option_al_stripes;
	cfg->md.al_stripe_size_4k = option_al_stripe_size_4k;

	return md_initialize_common(cfg, do_disk_writes);
}

int v08_md_close(struct format *cfg)
{
	/* update last known info, if we changed anything,
	 * or if explicitly requested. */
	if (cfg->update_lk_bdev && !dry_run) {
		if (cfg->md_index != DRBD_MD_INDEX_FLEX_INT)
			lk_bdev_delete(cfg->minor);
		else {
			cfg->lk_bd.bd_size = cfg->bd_size;
			cfg->lk_bd.bd_uuid = cfg->md.device_uuid;
			cfg->lk_bd.bd_name = cfg->md_device_name;
			lk_bdev_save(cfg->minor, &cfg->lk_bd);
		}
	}
	return generic_md_close(cfg);
}

/******************************************
 begin of v09 {{{
 ******************************************/
int v09_md_disk_to_cpu(struct format *cfg)
{
	struct md_cpu md;
	int ok;
	PREAD(cfg, on_disk_buffer, sizeof(struct meta_data_on_disk_9), cfg->md_offset);
	md_disk_09_to_cpu(&md, (struct meta_data_on_disk_9*)on_disk_buffer);
	ok = is_valid_md(DRBD_V09, &md, cfg->md_index, cfg->bd_size);
	if (ok)
		cfg->md = md;
	if (verbose >= 3 + !!ok && verbose <= 10)
		fprintf_hex(stderr, cfg->md_offset, on_disk_buffer, 4096);
	return ok ? 0 : -1;
}

int v09_md_cpu_to_disk(struct format *cfg)
{
	if (!is_valid_md(DRBD_V09, &cfg->md, cfg->md_index, cfg->bd_size))
		return -1;
	md_cpu_to_disk_09((struct meta_data_on_disk_9 *)on_disk_buffer, &cfg->md);
	PWRITE(cfg, on_disk_buffer, sizeof(struct meta_data_on_disk_9), cfg->md_offset);
	cfg->update_lk_bdev = 1;
	return 0;
}

int v09_md_initialize(struct format *cfg, int do_disk_writes, int max_peers)
{
	int p, i;

	memset(&cfg->md, 0, sizeof(cfg->md));

	cfg->md.effective_size = 0;
	cfg->md.max_peers = max_peers;
	cfg->md.flags = MDF_AL_CLEAN;
	cfg->md.node_id = -1;
	cfg->md.magic = DRBD_MD_MAGIC_09;
	cfg->md.features = DRBD_MD_FEATURES;
	cfg->md.al_stripes = option_al_stripes;
	cfg->md.al_stripe_size_4k = option_al_stripe_size_4k;

	cfg->md.current_uuid = UUID_JUST_CREATED;
	for (i = 0; i < ARRAY_SIZE(cfg->md.history_uuids); i++)
		cfg->md.history_uuids[i] = 0;

	for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
		cfg->md.peers[p].bitmap_uuid = 0;
		cfg->md.peers[p].flags = 0;
		cfg->md.peers[p].bitmap_index = -1;
	}

	return md_initialize_common(cfg, do_disk_writes);
}

/******************************************
  }}} end of v09
 ******************************************/

/* How much data area a device of that size would leave, with the meta data
 * laid out the way this command lays it out. */
static uint64_t usable_sect_of(struct format *probe, uint64_t dev_size)
{
	probe->bd_size = dev_size;
	probe->md_offset = v07_style_md_get_byte_offset(probe->md_index, dev_size);
	re_initialize_md_offsets(probe);
	return probe->max_usable_sect;
}

/* How much bigger the device the meta data lives on would have to be to leave
 * room for "needed" sectors of data.  A bigger device needs a bigger bitmap,
 * and with external meta data the bitmap is all the device holds, so the two
 * sizes are unrelated: search for the smallest device that is big enough.
 * Returns 0 where growing the device does not help: the fixed size slot an
 * indexed meta data device holds stays the size it is.  Every size probed here
 * is one the layout accepts, being slightly above one that already is. */
static uint64_t missing_device_bytes(const struct format *cfg, uint64_t needed_sect)
{
	struct format probe = *cfg;
	int saved_verbose = verbose;
	uint64_t too_small = cfg->bd_size;
	uint64_t big_enough = cfg->bd_size;
	uint64_t missing = 0;
	int i;

	if (cfg->md_index >= 0)
		return 0;

	/* The layout re_initialize_md_offsets() dumps in verbose mode is the one
	 * this command writes, not the one of the device probed here. */
	verbose = 0;

	/* Adding the room that is missing covers it whatever the bitmap takes
	 * back, so this converges; it only overshoots. */
	for (i = 0; i < 4; i++) {
		uint64_t usable = usable_sect_of(&probe, big_enough);

		if (usable >= needed_sect)
			break;
		too_small = big_enough;
		big_enough += ALIGN((needed_sect - usable) * 512, 4096);
	}

	/* Usable data area grows with device size, so bisect for the smallest
	 * device that fits.  4k is the granularity of the meta data layout. */
	if (usable_sect_of(&probe, big_enough) >= needed_sect) {
		while (big_enough - too_small > 4096) {
			uint64_t mid = too_small + ALIGN((big_enough - too_small) / 2, 4096);

			if (usable_sect_of(&probe, mid) >= needed_sect)
				big_enough = mid;
			else
				too_small = mid;
		}
		missing = big_enough - cfg->bd_size;
	}
	verbose = saved_verbose;

	return missing;
}

/* The bitmap of the meta data about to be written claims room the data area
 * still uses.  State by how much, and name both ways out.  "bitmap" describes
 * the bitmap as the subject of the first sentence, "note" is an optional
 * sentence about the consequences, the caller states when to apply the hint
 * and what it refused. */
static void report_data_area_too_small(const struct format *cfg,
				       const char *bitmap, const char *note)
{
	bool internal = cfg->md_index == DRBD_MD_INDEX_INTERNAL ||
			cfg->md_index == DRBD_MD_INDEX_FLEX_INT;
	uint64_t usable = cfg->max_usable_sect;
	uint64_t agreed = cfg->md.effective_size;
	uint64_t excess = agreed - usable;
	/* always a multiple of 4k, so it needs no rounding of its own */
	uint64_t grow = missing_device_bytes(cfg, agreed) >> 9;
	/* Sizes that are not a whole kB would print as equal, and a
	 * difference of a single sector as no difference at all. */
	bool in_sect = (usable | agreed) & 1;
	const char *unit = in_sect ? "sectors" : "kB";

	if (!in_sect) {
		usable >>= 1;
		agreed >>= 1;
		excess >>= 1;
		grow >>= 1;
	}

	fprintf(stderr,
		"%s leaves room for only %llu %s of data,\n"
		"while the last agreed device size is %llu %s.\n",
		bitmap,
		(unsigned long long)usable, unit,
		(unsigned long long)agreed, unit);
	if (note)
		fprintf(stderr, "%s\n", note);
	fprintf(stderr,
		"You need to%s\n"
		"   * reduce the data area by at least %llu %s\n"
		"     (a DRBD device that is in use somewhere must not be truncated:\n"
		"     shrink the file system, or whatever else uses it, first)\n",
		grow ? " either" : "",
		(unsigned long long)excess,
		in_sect && excess == 1 ? "sector" : unit);
	if (grow)
		fprintf(stderr,
			"   * grow the %s device %s by at least %llu %s\n",
			internal ? "backing" : "meta data",
			cfg->md_device_name,
			(unsigned long long)grow, unit);
}

int meta_get_gi(struct format *cfg, char **argv __attribute((unused)), int argc)
{
	if (argc > 0) {
		fprintf(stderr, "Ignoring additional arguments\n");
	}

	if (cfg->ops->open(cfg))
		return -1;

	cfg->ops->get_gi(&cfg->md, option_node_id);

	return cfg->ops->close(cfg);
}

int meta_show_gi(struct format *cfg, char **argv __attribute((unused)), int argc)
{
	char ppb[10];

	if (argc > 0) {
		fprintf(stderr, "Ignoring additional arguments\n");
	}

	if (cfg->ops->open(cfg))
		return -1;

	// find the correct slot from node-id.

	cfg->ops->show_gi(&cfg->md, option_node_id);

	if (cfg->md.effective_size) {
		printf("last agreed size: %s (%llu sectors)\n",
		       ppsize(ppb, cfg->md.effective_size >> 1),
		       (unsigned long long)cfg->md.effective_size);
		printf("last agreed max bio size: %u Byte\n",
			       cfg->md.la_peer_max_bio_size);
#if 0
		/* FIXME implement count_bits() */
		printf("%u bits set in the bitmap [ %s out of sync ]\n",
		       cfg->bits_set, ppsize(ppb, cfg->bits_set * 4));
#endif
	} else {
		printf("zero size device -- never seen peer yet?\n");
	}

	return cfg->ops->close(cfg);
}

int meta_dstate(struct format *cfg, char **argv __attribute((unused)), int argc)
{
	if (argc > 0) {
		fprintf(stderr, "Ignoring additional arguments\n");
	}

	if (cfg->ops->open(cfg)) {
		fprintf(stderr, "No valid meta data found\n");
		return -1;
	}

	if(cfg->md.flags & MDF_CONSISTENT) {
		if(cfg->md.flags & MDF_WAS_UP_TO_DATE) {
			if (cfg->md.flags & MDF_PEER_OUT_DATED)
				printf("UpToDate\n");
			else
				printf("Consistent\n");
		} else {
			printf("Outdated\n");
		}
	} else {
		printf("Inconsistent\n");
	}

	return cfg->ops->close(cfg);
}

int meta_set_gi(struct format *cfg, char **argv, int argc)
{
	struct md_cpu tmp;
	int err;

	if (argc > 1) {
		fprintf(stderr, "Ignoring additional arguments\n");
	}
	if (argc < 1) {
		fprintf(stderr, "Required Argument missing\n");
		exit(10);
	}

	if (cfg->ops->open(cfg))
		return -1;

	tmp = cfg->md;
	cfg->ops->set_gi(&tmp, option_node_id, argv, argc);
	printf("previously ");
	cfg->ops->get_gi(&cfg->md, option_node_id);
	printf("set GI to  ");
	cfg->ops->get_gi(&tmp, option_node_id);

	if (!confirmed("Write new GI to disk?")) {
		printf("Operation canceled.\n");
		exit(0);
	}

	cfg->md = tmp;

	err = cfg->ops->md_cpu_to_disk(cfg);
	err = cfg->ops->close(cfg) || err;
	if (err)
		fprintf(stderr, "update failed\n");

	return err;
}

void print_dump_header()
{
	char time_str[60];
	time_t t = time(NULL);
	int i;

	strftime(time_str, sizeof(time_str), "%F %T %z [%s]", localtime(&t));
	printf("# DRBD meta data dump\n# %s\n# %s>",
		time_str, get_hostname());

	for (i=0; i < global_argc; i++)
		printf(" %s",global_argv[i]);
	printf("\n#\n\n");
}

char *pretty_peer_md_flags(char *inbuf, unsigned int buf_size, unsigned int flags, const char *first_sep, const char *sep)
{
	static const char *flag_name[32] = {
	/* MDF_PEER_CONNECTED   */ [0] = "connected",
	/* MDF_PEER_OUTDATED    */ [1] = "<=outdated",
	/* MDF_PEER_FENCING     */ [2] = "fencing",
	/* MDF_PEER_FULL_SYNC   */ [3] = "full-sync",
	/* MDF_PEER_DEVICE_SEEN */ [4] = "seen",
	/* MDF_PEER_DIVERGENCE_BITMAP */ [5] = "divergence",
	/* MDF_PEER_BITMAP_AUTHORITATIVE */ [6] = "authoritative",
	/* MDF_NODE_EXISTS      */ [16] = "exists",
	};

	char *buf = inbuf;
	int n = buf_size;
	int c;
	int i;
	const char *cur_sep = first_sep;

	*buf = '\0';
	for (i = 0; i < 32; i++) {
		unsigned int f = 1U << i;
		if ((flags & f) == 0)
			continue;

		if (flag_name[i])
			c = snprintf(buf, n, "%s%s", cur_sep, flag_name[i]);
		else
			c = snprintf(buf, n, "%s0x%x=?", cur_sep, f);
		cur_sep = sep;
		if (c < 0 || c >= n)
			break;
		buf += c;
		n -= c;
	}
	return inbuf;
}

/* The data generation identifiers of "md", as a dump of format "v" spells
 * them. */
static void print_dump_gi(FILE *f, const struct md_cpu *md, enum md_format v)
{
	int i;

	switch (v) {
	case DRBD_V06:
	case DRBD_V07:
		fprintf(f, "gc {\n   ");
		for (i = 0; i < GEN_CNT_SIZE; i++)
			fprintf(f, " %d;", md->gc[i]);
		fprintf(f, "\n}\n");
		break;
	case DRBD_V08:
		fprintf(f, "uuid {\n");
		fprintf(f, "    0x"X64(016)"; 0x"X64(016)"; 0x"X64(016)"; 0x"X64(016)";\n",
			md->current_uuid,
			md->peers[0].bitmap_uuid,
			md->history_uuids[0],
			md->history_uuids[1]);
		fprintf(f, "    flags 0x"X32(08)";\n", md->flags);
		fprintf(f, "}\n");
		break;
	case DRBD_V09:
		fprintf(f, "node-id %d;\n"
			   "current-uuid 0x"X64(016)";\n"
			   "flags 0x"X32(08)";\n"
			   "members 0x"X64(016)";\n"
			   "features 0x"X64(016)";\n",
			md->node_id, md->current_uuid, md->flags, md->members,
			md->features);
		for (i = 0; i < DRBD_NODE_ID_MAX; i++) {
			const struct peer_md_cpu *peer = &md->peers[i];
			char flag_buf[80];

			fprintf(f, "peer[%d] {\n"
				   "    bitmap-index %d;\n"
				   "    bitmap-uuid 0x"X64(016)";\n"
				   "    bitmap-dagtag 0x"X64(016)";\n"
				   "    flags 0x"X32(08)";%s\n"
				   "}\n",
				i, peer->bitmap_index,
				peer->bitmap_uuid,
				peer->bitmap_dagtag,
				peer->flags,
				pretty_peer_md_flags(flag_buf, sizeof(flag_buf),
					peer->flags, " # ", " | "));
		}
		fprintf(f, "history-uuids {");
		for (i = 0; i < ARRAY_SIZE(md->history_uuids); i++)
			fprintf(f, "%s0x"X64(016)";",
				i % 4 ? " " : "\n        ",
				md->history_uuids[i]);
		fprintf(f, "\n}\n");
		if (md->cbt.flags & CBT_BOOKMARK_IN_USE)
			fprintf(f, "cbt-bookmark {\n"
				   "    id 0x"X64(016)";\n"
				   "    bitmap-uuid 0x"X64(016)";\n"
				   "    bitmap-dagtag 0x"X64(016)";\n"
				   "    since %lld;\n"
				   "    flags 0x"X32(08)";\n"
				   "    bitmap-index %d;\n"
				   "}\n",
				md->cbt.id, md->cbt.bitmap_uuid, md->cbt.bitmap_dagtag,
				(long long)md->cbt.since, md->cbt.flags, md->cbt.bitmap_index);
		break;
	case DRBD_UNKNOWN:
		fprintf(stderr, "BUG in %s().\n", __FUNCTION__);
	}
}

/* The device size and the geometry of "md", as a dump of format "v" spells
 * them. */
static void print_dump_sizes(FILE *f, const struct md_cpu *md, enum md_format v)
{
	fprintf(f, "la-size-sect "U64";\n", md->effective_size);
	if (v < DRBD_V08)
		return;
	fprintf(f, "bm-byte-per-bit "U32";\n", md->bm_bytes_per_bit);
	fprintf(f, "device-uuid 0x"X64(016)";\n", md->device_uuid);
	fprintf(f, "la-peer-max-bio-size %d;\n", md->la_peer_max_bio_size);
	fprintf(f, "al-stripes "U32";\n", md->al_stripes);
	fprintf(f, "al-stripe-size-4k "U32";\n", md->al_stripe_size_4k);
}

int meta_dump_md(struct format *cfg, char **argv __attribute((unused)), int argc)
{
	int al_is_clean;
	int i;

	if (argc > 0) {
		fprintf(stderr, "Ignoring additional arguments\n");
	}

	i = cfg->ops->open(cfg);
	if (i == NO_VALID_MD_FOUND) {
		fprintf(stderr, "No valid meta data found\n");
		return -1;
	}

	al_is_clean =
		DRBD_MD_MAGIC_84_UNCLEAN != cfg->md.magic &&
		(cfg->md.flags & MDF_AL_CLEAN) != 0;

	if (!al_is_clean) {
		if (!(force && quiet))
			fprintf(stderr, "Found meta data is \"unclean\", please apply-al first\n");
		else
			quiet_suppressed++;
		if (!force)
			return -1;
	}

	print_dump_header();
	printf("version \"%s\";\n\n", cfg->ops->name);

	if (!al_is_clean)
		/* So we have been forced. Still cause a parse error for restore-md. */
		printf("This_is_an_unclean_meta_data_dump._Don't_trust_the_bitmap.\n"
			"# You should \"apply-al\" first, if you plan to restore this.\n\n");

	if (format_version(cfg) >= DRBD_V09)
		printf("max-peers %d;\n", cfg->md.max_peers);
	printf("# md_size_sect %llu\n", (long long unsigned)cfg->md.md_size_sect);

	if (i == VALID_MD_FOUND_AT_LAST_KNOWN_LOCATION) {
		printf("#\n"
		"### Device seems to have been resized!\n"
		"### dumping meta data from the last known position\n"
		"### current size of %s: %llu byte\n"
		"### expected position of meta data:\n",
		cfg->md_device_name, (unsigned long long)cfg->bd_size);

		printf("## md_offset %llu\n", (long long unsigned)cfg->md_offset);
		printf("## al_offset %llu\n", (long long unsigned)cfg->al_offset);
		printf("## bm_offset %llu\n", (long long unsigned)cfg->bm_offset);

		printf(
		"### last known size of %s: %llu byte\n"
		"### adjusted position of meta data:\n",
		cfg->lk_bd.bd_name ?: "-?-",
		(unsigned long long)cfg->lk_bd.bd_size);

		cfg->md_offset = v07_style_md_get_byte_offset(
			DRBD_MD_INDEX_FLEX_INT, cfg->lk_bd.bd_size);

		cfg->al_offset = cfg->md_offset + cfg->md.al_offset * 512LL;
		cfg->bm_offset = cfg->md_offset + cfg->md.bm_offset * 512LL;
		cfg->bm_bytes = bm_bytes(&cfg->md, cfg->md.effective_size);
	}
	printf("# md_offset %llu\n", (long long unsigned)cfg->md_offset);
	printf("# al_offset %llu\n", (long long unsigned)cfg->al_offset);
	printf("# bm_offset %llu\n", (long long unsigned)cfg->bm_offset);
	printf("\n");

	print_dump_gi(stdout, &cfg->md, format_version(cfg));

	if (format_version(cfg) >= DRBD_V07) {
		printf("# al-extents %u;\n", cfg->md.al_nr_extents);
		print_dump_sizes(stdout, &cfg->md, format_version(cfg));
		printf("# bm-bytes "U64";\n", cfg->bm_bytes);
		printf_bm(cfg); /* pretty prints the whole bitmap */
		if (format_version(cfg) < DRBD_V09)
			printf("# bits-set "U64";\n", cfg->bits_set);

		/* This is half assed, still. Hide it. */
		if (verbose >= 10)
			printf_al(cfg);
	}

	return cfg->ops->close(cfg);
}

/* cbt-dump finds no changed block tracking it can trust: back up everything */
#define CBT_DUMP_NO_TRACKING 50

/* The version of the JSON that cbt-dump prints */
#define CBT_DUMP_FORMAT 1

/* What a bit of the volume is to cbt-dump */
#define CBT_STATE_DIRTY 1	/* set in the changed block tracking slot */
#define CBT_STATE_ZERO 2	/* clear in the day0 bitmap: never written */

struct cbt_extents {
	uint64_t bm_bytes_per_bit;
	uint64_t volume_size;
	uint64_t emitted;
	bool full;		/* --max-extents reached */
};

/* Print the extent of bits [start, end) in "state", unless --max-extents is
 * reached; then print where the next page starts instead.  The extents cover
 * the volume without gaps, as the extents of ovirt-imageio do. */
static void cbt_put_extent(struct cbt_extents *x, uint64_t start, uint64_t end,
			   unsigned int state)
{
	uint64_t offset = start * x->bm_bytes_per_bit;
	uint64_t last = end * x->bm_bytes_per_bit;

	if (x->full)
		return;
	if (last > x->volume_size)
		last = x->volume_size;
	if (offset < option_start_offset)
		offset = option_start_offset;
	if (offset >= last)
		return;
	if (option_max_extents && x->emitted == option_max_extents) {
		printf("\n  ],\n  \"next-offset\": "U64"\n", offset);
		x->full = true;
		return;
	}
	printf("%s\n    { \"start\": "U64", \"length\": "U64,
	       x->emitted ? "," : "", offset, last - offset);
	if (option_cbt_dump_mode == CBT_DUMP_MODE_DIRTY)
		printf(", \"dirty\": %s, \"zero\": %s }",
		       state & CBT_STATE_DIRTY ? "true" : "false",
		       state & CBT_STATE_ZERO ? "true" : "false");
	else
		printf(", \"zero\": %s }", state & CBT_STATE_ZERO ? "true" : "false");
	x->emitted++;
}

/* The bitmap slot that the changed block tracking holds, or -1 */
static int cbt_bitmap_slot(const struct md_cpu *md)
{
	if (!(md->features & DRBD_MDFF_CBT) || !(md->cbt.flags & CBT_BOOKMARK_IN_USE))
		return -1;
	return md->cbt.bitmap_index;
}

/* The bitmap slots that hold the day0 bitmap: all that neither a peer nor the
 * changed block tracking holds.  They have a bit set for every write since the
 * meta data was created.  When a peer or the tracking frees a slot, the kernel
 * (since drbd-9.0.15) and forget-peer copy one of them into it, or set all its
 * bits when there is none.  So a slot that was freed when all were in use
 * claims that all was written; ANDing all of them gives what was not. */
static uint64_t day0_bitmap_slots(const struct md_cpu *md)
{
	uint64_t slots = (1ULL << md->max_peers) - 1;
	int p, s;

	for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
		s = md->peers[p].bitmap_index;
		if (s >= 0 && s < DRBD_PEERS_MAX)
			slots &= ~(1ULL << s);
	}
	s = cbt_bitmap_slot(md);
	if (s >= 0 && s < DRBD_PEERS_MAX)
		slots &= ~(1ULL << s);
	return slots;
}

/* The bits of the latest writes may not be on disk yet: a write sets them in
 * memory, and the kernel writes them out before their activity log extent
 * leaves the log.  The AL extents the activity log names, sorted, without
 * duplicates.  cbt_al_written() moves "pos" forward, so it must be called for
 * the bitmap words in ascending order. */
struct cbt_hot_al {
	uint32_t *ext;
	unsigned int n, pos;
};

/* Returns false when the activity log cannot tell. */
static bool cbt_hot_al_extents(struct format *cfg, uint64_t n_extents,
			       struct cbt_hot_al *hot)
{
	uint32_t *hot_extent;
	int re_initialize = 0;
	unsigned int n = 0;
	int i, err;

	if (cfg->md.flags & MDF_AL_DISABLED)
		return false;
	hot_extent = malloc(AL_EXTENTS_MAX * sizeof(*hot_extent));
	if (!hot_extent) {
		fprintf(stderr, "Out of memory\n");
		exit(20);
	}
	err = read_al(cfg, hot_extent, &re_initialize);
	if (err < 0) {
		free(hot_extent);
		return false;
	}
	for (i = 0; i < AL_EXTENTS_MAX; i++) {
		if (hot_extent[i] < n_extents)
			hot_extent[n++] = hot_extent[i];
	}
	qsort(hot_extent, n, sizeof(*hot_extent), cmp_u32);
	hot->n = 0;
	for (i = 0; i < (int)n; i++) {
		if (!hot->n || hot_extent[i] != hot_extent[hot->n - 1])
			hot_extent[hot->n++] = hot_extent[i];
	}
	hot->ext = hot_extent;
	hot->pos = 0;
	return true;
}

/* Is an AL extent in "hot" between first and last, both included? */
static bool cbt_al_hit(struct cbt_hot_al *hot, uint64_t first, uint64_t last)
{
	while (hot->pos < hot->n && hot->ext[hot->pos] < first)
		hot->pos++;
	return hot->pos < hot->n && hot->ext[hot->pos] <= last;
}

/* The bits of word k that lie in an AL extent of "hot" */
static uint32_t cbt_al_written(struct cbt_hot_al *hot,
			       uint64_t bm_bytes_per_bit, uint64_t k)
{
	uint64_t bit = k * 32;
	uint64_t first = (bit * bm_bytes_per_bit) >> AL_EXTENT_SHIFT;
	uint64_t last = ((bit + 32) * bm_bytes_per_bit - 1) >> AL_EXTENT_SHIFT;
	uint32_t written = 0;
	unsigned int b;

	if (!cbt_al_hit(hot, first, last))
		return 0;
	if (first == last)
		return ~0U;
	for (b = 0; b < 32; b++, bit++) {
		first = (bit * bm_bytes_per_bit) >> AL_EXTENT_SHIFT;
		last = ((bit + 1) * bm_bytes_per_bit - 1) >> AL_EXTENT_SHIFT;
		if (cbt_al_hit(hot, first, last))
			written |= 1U << b;
	}
	return written;
}

/* Print the volume as JSON extents.  --mode=dirty: each extent is "dirty" if
 * the changed block tracking slot of the meta data has it set, and "zero" if
 * the day0 bitmap has it clear.  Meant for the meta data in a snapshot that was
 * taken while I/O was suspended, after "drbdsetup cbt-flush".  --mode=zero:
 * only the "zero" flag, which needs no changed block tracking.
 */
int meta_cbt_dump(struct format *cfg, char **argv __attribute((unused)), int argc)
{
	const struct cbt_md_cpu *cbt = &cfg->md.cbt;
	const bool dirty_mode = option_cbt_dump_mode == CBT_DUMP_MODE_DIRTY;
	le_u32 const *bm = on_disk_buffer;
	struct cbt_extents x = { };
	unsigned int max_peers, n_day0 = 0, state = 0, nb, b, s;
	unsigned int day0[DRBD_PEERS_MAX];
	uint64_t bits, words, k, run_start = 0, n_al_extents = 0;
	uint64_t day0_slots;
	struct cbt_hot_al hot = { };
	struct cbt_thin *thin = NULL;
	off_t bm_off;
	size_t max_chunk, n_buffer = 0, i = 0;
	char since[sizeof("YYYY-MM-DDTHH:MM:SSZ")];
	time_t since_t;
	struct tm tm;

	if (argc > 0)
		fprintf(stderr, "Ignoring additional arguments\n");

	if (cfg->ops->open(cfg) == NO_VALID_MD_FOUND) {
		fprintf(stderr, "No valid meta data found\n");
		return -1;
	}
	if (!is_v09(cfg)) {
		fprintf(stderr, "%s needs v09 meta data\n",
			dirty_mode ? "Changed block tracking" : "The day0 bitmap");
		exit(CBT_DUMP_NO_TRACKING);
	}
	max_peers = cfg->md.max_peers;
	x.bm_bytes_per_bit = cfg->md.bm_bytes_per_bit;
	x.volume_size = cfg->md.effective_size * 512;
	bits = (x.volume_size + x.bm_bytes_per_bit - 1) / x.bm_bytes_per_bit;
	words = (bits + 31) / 32;

	if (dirty_mode) {
		if (!(cfg->md.features & DRBD_MDFF_CBT) || !(cbt->flags & CBT_BOOKMARK_IN_USE)) {
			fprintf(stderr, "No changed block tracking in this meta data\n");
			exit(CBT_DUMP_NO_TRACKING);
		}
		if (cbt->flags & CBT_BOOKMARK_INVALID) {
			fprintf(stderr, "The changed block tracking is invalid\n");
			exit(CBT_DUMP_NO_TRACKING);
		}
		if (!(cfg->md.flags & MDF_AL_CLEAN) && !(cbt->flags & CBT_BOOKMARK_FLUSHED)) {
			fprintf(stderr, "The bitmap was not flushed: take the snapshot while I/O is\n"
				"suspended, after \"drbdsetup cbt-flush\"\n");
			exit(CBT_DUMP_NO_TRACKING);
		}
		if (cbt->bitmap_index < 0 || (unsigned int)cbt->bitmap_index >= max_peers) {
			fprintf(stderr, "Bitmap index %d of the changed block tracking exceeds "
				"%u bitmap slots\n", cbt->bitmap_index, max_peers);
			exit(CBT_DUMP_NO_TRACKING);
		}
	}

	/* The thin mappings must belong to the data of the volume.  With
	 * internal meta data, that is the meta data device; with external
	 * meta data, only --data-device names it. */
	if (option_data_device && access(option_data_device, F_OK)) {
		fprintf(stderr, "--data-device %s: %m\n", option_data_device);
		exit(20);
	}
	if (option_thin_dump)
		thin = cbt_thin_open_file(option_thin_dump);
	else if (option_data_device)
		thin = cbt_thin_open_device(option_data_device);
	else if (cfg->md_index == DRBD_MD_INDEX_FLEX_INT)
		thin = cbt_thin_open_device(cfg->md_device_name);

	if (thin) {
		/* The thin pool knows what is zero, the bitmap is not needed */
	} else if (!dirty_mode && !(cfg->md.flags & MDF_AL_CLEAN) &&
		   !(cbt_bitmap_slot(&cfg->md) >= 0 && (cbt->flags & CBT_BOOKMARK_FLUSHED))) {
		/* Without a flush, count what the activity log names as written. */
		n_al_extents = (x.volume_size + (1ULL << AL_EXTENT_SHIFT) - 1) >> AL_EXTENT_SHIFT;
		if (!cbt_hot_al_extents(cfg, n_al_extents, &hot)) {
			fprintf(stderr, "The bitmap was not flushed, and the activity log cannot\n"
				"tell what is missing from it\n");
			exit(CBT_DUMP_NO_TRACKING);
		}
	}

	day0_slots = day0_bitmap_slots(&cfg->md);
	for (s = 0; s < max_peers; s++) {
		if (day0_slots & (1ULL << s))
			day0[n_day0++] = s;
	}
	if (thin)
		n_day0 = 0;
	else if (!n_day0)
		fprintf(stderr, "No bitmap slot holds the day0 bitmap: "
			"no extent is known to be zero\n");

	printf("{\n"
	       "  \"format\": %d,\n", CBT_DUMP_FORMAT);
	if (dirty_mode) {
		since_t = cbt->since;
		gmtime_r(&since_t, &tm);
		if (strftime(since, sizeof(since), "%Y-%m-%dT%H:%M:%SZ", &tm) == 0)
			since[0] = '\0';
		printf("  \"id\": \""X64(016)"\",\n"
		       "  \"since\": \"%s\",\n",
		       cbt->id, since);
	}
	printf("  \"volume-size\": "U64",\n"
	       "  \"extents\": [",
	       x.volume_size);

	/* The slots interleave word by word: word k of slot s is the 32 bit
	 * word k * max_peers + s of the bitmap area. Read the area in chunks
	 * of whole rows of all slots. */
	max_chunk = round_down(buffer_size, 4096 * max_peers);
	bm_off = cfg->bm_offset;
	k = option_start_offset / x.bm_bytes_per_bit / 32;
	bm_off += round_down(k * max_peers * sizeof(*bm), 4096 * max_peers);
	k = (bm_off - cfg->bm_offset) / sizeof(*bm) / max_peers;
	run_start = k * 32;
	for (; k < words && !x.full; k++, i += max_peers) {
		uint32_t dirty = 0, written = 0, zero;

		if (i >= n_buffer) {
			size_t chunk = max_chunk;
			uint64_t left = cfg->bm_bytes - (bm_off - cfg->bm_offset);

			if (chunk > left)
				chunk = ALIGN(left, cfg->md_hard_sect_size);
			pread_or_die(cfg, on_disk_buffer, chunk, bm_off, "cbt_dump");
			bm_off += chunk;
			n_buffer = chunk / sizeof(*bm);
			i = 0;
		}
		if (dirty_mode)
			dirty = le32_to_cpu(bm[i + cbt->bitmap_index].le);
		if (n_day0) {
			written = ~0U;
			for (s = 0; s < n_day0 && written; s++)
				written &= le32_to_cpu(bm[i + day0[s]].le);
			written |= cbt_al_written(&hot, x.bm_bytes_per_bit, k);
		}
		if (thin)
			zero = cbt_thin_zero(thin, x.bm_bytes_per_bit, k);
		else
			zero = n_day0 ? ~written : 0;

		if (dirty == (state & CBT_STATE_DIRTY ? ~0U : 0U) &&
		    zero == (state & CBT_STATE_ZERO ? ~0U : 0U))
			continue;
		nb = bits - k * 32 < 32 ? bits - k * 32 : 32;
		for (b = 0; b < nb; b++) {
			unsigned int st = (dirty >> b & 1 ? CBT_STATE_DIRTY : 0) |
					  (zero >> b & 1 ? CBT_STATE_ZERO : 0);

			if (st == state)
				continue;
			cbt_put_extent(&x, run_start, k * 32 + b, state);
			run_start = k * 32 + b;
			state = st;
		}
	}
	cbt_put_extent(&x, run_start, bits, state);
	if (!x.full)
		printf("%s]\n", x.emitted ? "\n  " : " ");
	printf("}\n");
	free(hot.ext);
	cbt_thin_close(thin);

	return cfg->ops->close(cfg);
}

/**
 * Writes a human-readable hex dump of the buffer to stdout
 */
void hex_dump_buffer(
	const struct format *const cfg,
	const char *const buffer, const size_t length, const off_t offset, enum md_open_rc rc)
{
	fprintf_hex(stdout, offset, buffer, length);
}

/**
 * Writes a binary dump of the buffer to stdout.
 */
void binary_dump_buffer(
	const struct format *const cfg,
	const char *const buffer, const size_t length, const off_t offset, enum md_open_rc rc)
{
	fwrite(buffer, length, 1, stdout);
}

/**
 * Writes a json representation of the buffer interpreted as drbd 9 super block data.
 */
void json_dump_buffer(
	const struct format *const cfg,
	const char *const buffer, const size_t length, const off_t offset, enum md_open_rc rc)
{
	struct md_on_disk_08 *md_on_disk_8 = (struct md_on_disk_08 *)buffer;
	struct meta_data_on_disk_9 *md_on_disk_9 = (struct meta_data_on_disk_9 *)buffer;
	struct md_cpu md;
	int i;

	const char *looks_like = NULL;
	char *nodename = "?";
	struct utsname utsname;
	time_t tmp;
	struct tm tm;
	char dump_time[sizeof("YYYY-MM-DD HH:MM:SS")];

	tmp = time(NULL);
	gmtime_r(&tmp, &tm);
	if (strftime(dump_time, sizeof(dump_time), "%F %T", &tm) == 0)
		dump_time[0] = '\0';

	if (uname(&utsname) >= 0)
		nodename = utsname.nodename;

	if (is_v08(cfg)) {
		md_disk_08_to_cpu(&md, md_on_disk_8);
		if (rc == NO_VALID_MD_FOUND) {
			struct md_cpu md_test;

			md_disk_09_to_cpu(&md_test, md_on_disk_9);
			if (is_valid_md(DRBD_V09, &md_test, cfg->md_index, cfg->bd_size))
				looks_like = f_ops[DRBD_V09].name;
		}
	} else if (is_v09(cfg)) {
		md_disk_09_to_cpu(&md, md_on_disk_9);
		if (rc == NO_VALID_MD_FOUND) {
			struct md_cpu md_test;

			md_disk_08_to_cpu(&md_test, md_on_disk_8);
			if (is_valid_md(DRBD_V08, &md_test, cfg->md_index, cfg->bd_size))
				looks_like = f_ops[DRBD_V08].name;
		}
	} else {
		fprintf(stderr, "json dump of superblock not implemented for %s\n", cfg->ops->name);
		exit(4);
	}

	printf("{\n");

	/* common to 8 and 9 */
	printf(
		"  \"effective_size\": "U64",\n"
		"  \"current_uuid\": \"0x"X64(016)"\",\n"
		"  \"device_uuid\": \"0x"X64(016)"\",\n"
		"  \"flags\": \"0x"X32(08)"\",\n"
		"  \"magic\": \"0x"X32(08)"\",\n"
		"  \"md_size_sect\": "U32",\n"
		"  \"al_offset\": "D32",\n"
		"  \"al_nr_extents\": "U32",\n"
		"  \"bm_offset\": "D32",\n"
		"  \"bm_bytes_per_bit\": "U32",\n"
		"  \"la_peer_max_bio_size\": "U32",\n"
		"  \"al_stripes\": "U32",\n"
		"  \"al_stripe_size_4k\": "U32",\n",

		md.effective_size,
		md.current_uuid,
		md.device_uuid,
		md.flags,
		md.magic,
		md.md_size_sect,
		md.al_offset,
		md.al_nr_extents,
		md.bm_offset,
		md.bm_bytes_per_bit,
		md.la_peer_max_bio_size,
		md.al_stripes,
		md.al_stripe_size_4k);

	if (is_v08(cfg)) {
		printf( "  \"peers\": [ { \"bitmap_uuid\": \"0x"X64(016)"\" } ],\n",
			md.peers[0].bitmap_uuid);
	} else {
		printf("  \"peers\": [");
		for (i = 0; i < DRBD_PEERS_MAX; i++) {
			printf(",\n    {"
				" \"bitmap_uuid\": \"0x"X64(016)"\", "
				" \"bitmap_dagtag\": "U64", "
				" \"flags\": \"0x"X32(08)"\", "
				" \"bitmap_index\": "D32", "
				" \"reserved_u32\": [ \"0x"X32(08)"\", \"0x"X32(08)"\" ] }"
				+ (i==0),
				md.peers[i].bitmap_uuid,
				md.peers[i].bitmap_dagtag,
				md.peers[i].flags,
				md.peers[i].bitmap_index,
				be32_to_cpu(md_on_disk_9->peers[i].reserved_u32[0].be),
				be32_to_cpu(md_on_disk_9->peers[i].reserved_u32[1].be)
			);
		}
		printf("\n  ],\n");

		/* Not in on disk order; so what. */
		printf( "  \"bm_max_peers\": "U32",\n"
			"  \"node_id\": "D32",\n"
			"  \"members\": \"0x"X64(016)"\",\n"
			"  \"features\": \"0x"X64(016)"\",\n"
			"  \"reserved_u64\": [ "
			    "\"0x"X64(016)"\", "
			    "\"0x"X64(016)"\" "
			  "],\n"
			"  \"reserved_u32\": [ \"0x"X32(08)"\", \"0x"X32(08)"\" ],\n",

			md.max_peers,
			md.node_id,
			md.members,
			md.features,
			be64_to_cpu(md_on_disk_9->reserved_u64[0].be),
			be64_to_cpu(md_on_disk_9->reserved_u64[1].be),
			be32_to_cpu(md_on_disk_9->reserved_u32[0].be),
			be32_to_cpu(md_on_disk_9->reserved_u32[1].be));
	}

	if (is_v08(cfg)) {
		BUILD_BUG_ON(HISTORY_UUIDS_V08 != 2);
		printf( "  \"history_uuids\": [\n"
			"    \"0x"X64(016)"\", " "\"0x"X64(016)"\"\n"
			"  ],\n",
			md.history_uuids[0], md.history_uuids[1]);
	} else {
		BUILD_BUG_ON(HISTORY_UUIDS != 32);
		printf( "  \"history_uuids\": [\n"
			"    \"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\",\n"
			"    \"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\",\n"
			"    \"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\",\n"
			"    \"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\",\n"
			"    \"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\",\n"
			"    \"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\",\n"
			"    \"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\",\n"
			"    \"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\", " "\"0x"X64(016)"\"\n"
			"  ],\n",
			md.history_uuids[0], md.history_uuids[1], md.history_uuids[2], md.history_uuids[3],
			md.history_uuids[4], md.history_uuids[5], md.history_uuids[6], md.history_uuids[7],
			md.history_uuids[8], md.history_uuids[9], md.history_uuids[10], md.history_uuids[11],
			md.history_uuids[12], md.history_uuids[13], md.history_uuids[14], md.history_uuids[15],
			md.history_uuids[16], md.history_uuids[17], md.history_uuids[18], md.history_uuids[19],
			md.history_uuids[20], md.history_uuids[21], md.history_uuids[22], md.history_uuids[23],
			md.history_uuids[24], md.history_uuids[25], md.history_uuids[26], md.history_uuids[27],
			md.history_uuids[28], md.history_uuids[29], md.history_uuids[30], md.history_uuids[31]);
		printf( "  \"cbt_bookmark\": { "
			"\"id\": \"0x"X64(016)"\", "
			"\"bitmap_uuid\": \"0x"X64(016)"\", "
			"\"bitmap_dagtag\": "U64", "
			"\"since\": %lld, "
			"\"flags\": \"0x"X32(08)"\", "
			"\"bitmap_index\": "D32" },\n",
			md.cbt.id, md.cbt.bitmap_uuid, md.cbt.bitmap_dagtag,
			(long long)md.cbt.since, md.cbt.flags, md.cbt.bitmap_index);
	}

	/* just double check that padding is all zero, if it is not, spit it out */
	size_t start, end;
	int non_zero = 0;
	if (is_v08(cfg)) {
		/* It is defined as it is :shrug: */
		start = offsetof(typeof(*md_on_disk_8),reserved);
		end = start + sizeof(md_on_disk_8->reserved);
	} else {
		BUILD_BUG_ON(offsetof(typeof(*md_on_disk_9),padding_start) !=
			     offsetof(typeof(*md_on_disk_9),cbt_bookmark) + sizeof(md_on_disk_9->cbt_bookmark));
		start = offsetof(typeof(*md_on_disk_9),padding_start);
		end = offsetof(typeof(*md_on_disk_9),padding_end);
	}
	printf("  \"padding\": {");
	for (i = start; i < end; i++)
		non_zero += !!buffer[i];
	if (non_zero == 0) {
		printf(" \"start\": %zu, \"end\": %zu, \"non-zero\": { } },\n",
			start, end);
	} else {
		int skip_comma = 1;
		printf("\n"
			"    \"start\": %zu,\n"
			"    \"end\": %zu,\n"
			"    \"non-zero\": {",
			start, end);
		for (i = start; i < end; i++) {
			unsigned char c = buffer[i];
			if (c == 0)
				continue;
			printf(",\n      \"%u\": \"0x%02x\"" + skip_comma,
				i, c);
			skip_comma = 0;
		}
		printf("\n    }\n  },\n");
	}
	printf( "  \"#meta\": {\n"
		"    \"dump_time_utc\": \"%sZ\",\n"
		"    \"dump_host\": \"%s\",\n"
		"    \"md_device_name\": \"%s\",\n"
		"    \"dump_offset\": "U64",\n"
		"    \"bd_size\": "U64",\n"
		"    \"dumped_as\": \"%s\",\n"
		"    \"looks_like\": \"%s\",\n"
		"    \"valid\": \"%s\"\n"
		"  }\n",
		dump_time,
		nodename,
		cfg->md_device_name,
		offset,
		cfg->bd_size,
		cfg->ops->name,
		looks_like ? looks_like : rc == NO_VALID_MD_FOUND ? "UNKNOWN" : cfg->ops->name,
		rc == VALID_MD_FOUND ? "VALID_MD_FOUND" :
		rc == VALID_MD_FOUND_AT_LAST_KNOWN_LOCATION ? "VALID_MD_FOUND_AT_LAST_KNOWN_LOCATION" :
		"NO_VALID_MD_FOUND"
		);
	printf("}\n");
}

/**
 * Writes a dump of the location where the DRBD superblock is assumed to be
 * to stdout using the specified dump function
 */
int meta_generic_dump_superblock(struct format *cfg, dump_func dump_impl)
{
	off_t offset;
	int open_rc;

	/* Always open meta data, even if it is in use
	 * Drop O_EXCL in v07_style_md_open_device() */
	force = true;

	open_rc = cfg->ops->open(cfg);
	const char *md_buffer = (char *) on_disk_buffer;
	offset = cfg->md_offset;
	if (open_rc == VALID_MD_FOUND_AT_LAST_KNOWN_LOCATION) {
		/* What follows is ugly global knowledge :-/
		 * "I know^W hope that we read it into the other offset
		 * of our global buffer, and it is still unclobbered"
		 */
		offset = v07_style_md_get_byte_offset(
			DRBD_MD_INDEX_FLEX_INT, cfg->lk_bd.bd_size);
		md_buffer = &md_buffer[4096];
	}

	dump_impl(cfg, md_buffer, 4096, offset, open_rc);

	/* ignore problems during "close" */
	cfg->ops->close(cfg);

	/*
	 * If we had any problems while accessing the device,
	 * we would have exited already.
	 *
	 * Return value will be converted to exit code 0 or 1 by main,
	 * need explicit exit call for special exit codes.
	 */
	if (open_rc != VALID_MD_FOUND) {
		exit(open_rc == VALID_MD_FOUND_AT_LAST_KNOWN_LOCATION ? 2 : 3);
	}
	return 0;
}

/*
 * Writes a representation of the "drbd superblock" to stdout,
 * depending on option_output_fmt.
 * bin: always write a binary dump.
 * hex: always write a hex dump.
 * auto:
 * If stdout is a terminal, writes a hex dump,
 * otherwise (pipe, file, ...) write a binary dump.
 * json:
 * interpret the data as good as we can,
 * and write a json represenation.
 */
int meta_dump_superblock(struct format *cfg, char **argv __attribute((unused)), int argc)
{
	if (argc > 0) {
		fprintf(stderr, "Ignoring additional arguments\n");
	}

	dump_func dump_impl = binary_dump_buffer;

	if ((option_output_fmt == DUMP_AUTO && isatty(STDOUT_FILENO) == 1)
	||   option_output_fmt == DUMP_HEX)
		dump_impl = hex_dump_buffer;
	else if (option_output_fmt == DUMP_JSON)
		dump_impl = json_dump_buffer;

	return meta_generic_dump_superblock(cfg, dump_impl);
}

int meta_hex_dump_superblock(struct format *cfg, char **argv __attribute((unused)), int argc)
{
	if (argc > 0) {
		fprintf(stderr, "Ignoring additional arguments\n");
	}

	return meta_generic_dump_superblock(cfg, &hex_dump_buffer);
}

void md_parse_error(int expected_token, int seen_token,const char *etext)
{
	if (!etext) {
		switch(expected_token) {
		/* leading space indicates to strip off "expected" below */
		default : etext = " invalid/unexpected token!"; break;
		case 0  : etext = "end of file"; break;
		case ';': etext = "semicolon (;)"; break;
		case '{': etext = "opening brace ({)"; break;
		case '}': etext = "closing brace (})"; break;
		case '[': etext = "opening bracket ([)"; break;
		case ']': etext = "closing bracket (])"; break;
		case TK_BM:
			etext = "keyword 'bm'"; break;
		case TK_BITMAP:
			etext = "keyword 'bitmap'"; break;
		case TK_BM_BYTE_PER_BIT:
			etext = "keyword 'bm-byte-per-bit'"; break;
		case TK_DEVICE_UUID:
			etext = "keyword 'device-uuid'"; break;
		case TK_FLAGS:
			etext = "keyword 'flags'"; break;
		case TK_GC:
			etext = "keyword 'gc'"; break;
		case TK_LA_SIZE:
			etext = "keyword 'la-size-sect'"; break;
		case TK_TIMES:
			etext = "keyword 'times'"; break;
		case TK_UUID:
			etext = "keyword 'uuid'"; break;
		case TK_VERSION:
			etext = "keyword 'version'"; break;
		case TK_NODE_ID:
			etext = "keyword 'node-id'"; break;
		case TK_CURRENT_UUID:
			etext = "keyword 'current-uuid'"; break;
		case TK_BITMAP_UUID:
			etext = "keyword 'bitmap-uuid'"; break;
		case TK_BITMAP_DAGTAG:
			etext = "keyword 'bitmap-dagtag'"; break;
		case TK_PEER:
			etext = "keyword 'peer'"; break;
		case TK_HASH:
			etext = "keyword 'hash'"; break;
		case TK_MAX_PEERS:
			etext = "keyword 'max-peers'"; break;
		case TK_NUM:
			etext = "number ([0-9], up to 20 digits)"; break;
		case TK_STRING:
			etext = "short quoted string "
				"(\"..up to 20 characters, no newline..\")";
				break;
		case TK_U32:
			etext = "an 8-digit hex number"; break;
		case TK_U64:
			etext = "a 16-digit hex number"; break;
		}
	}
	fflush(stdout);
	fprintf(stderr,"Parse error in line %u: %s%s",
		yylineno, etext,
		(etext[0] == ' ' ? ":" : " expected")
		);

	switch(seen_token) {
	case 0:
		fprintf(stderr, ", but end of file encountered\n"); break;

	case   1 ...  58: /* ord(';') == 58 */
	case  60 ... 122: /* ord('{') == 123 */
	case 124:         /* ord('}') == 125 */
	case 126 ... 257:
		/* oopsie. these should never be returned! */
		fprintf(stderr, "; got token value %u (this should never happen!)\n", seen_token); break;
		break;

	case TK_INVALID_CHAR:
		fprintf(stderr,"; got invalid input character '\\x%02x' [%c]\n",
			(unsigned char)yylval.txt[0], yylval.txt[0]);
		break;
	case ';': case '{': case '}':
		fprintf(stderr, ", not '%c'\n", seen_token); break;
	case TK_NUM:
	case TK_U32:
	case TK_U64:
		fprintf(stderr, ", not some number\n"); break;
	case TK_INVALID:
		/* already reported by scanner */
		fprintf(stderr,"\n"); break;
	default:
		fprintf(stderr, ", not '%s'\n", yylval.txt);
	}
	exit(10);
}

static void EXP(int expected_token) {
	int tok = yylex();
	if (tok != expected_token)
		md_parse_error(expected_token, tok, NULL);
}

/* Whole rows of all slots, so that a window starts with word 0 of slot 0 and
 * with a low half, and stays 4k aligned on disk. */
static int bm_window_words(int max_peers)
{
	return round_down(buffer_size, 4096 * max_peers) / sizeof(le_u32);
}

static int64_t assign_32_of_64bit(int64_t i, uint64_t value, int max_peers)
{
	le_u32 *bm = on_disk_buffer;

	if (i >= bm_window_words(max_peers))
		return i; // Do no advance i after leaving the window

	if (i >= 0) { // only assign data, while within the window
		if (((i / max_peers) & 1) == 0)
			bm[i].le = cpu_to_le32((uint32_t) value); // little endian low word => lower address
		else
			bm[i].le = cpu_to_le32((uint32_t) (value >> 32));
	}

	return i + max_peers;
}

/* Where the bitmap slots of the dump end up in the meta data we write.  Plain
 * restore-md keeps them where they are; --max-peers drops or adds slots. */
static struct {
	int dump_max_peers;
	int target[DRBD_PEERS_MAX];	/* dump slot -> our slot, -1 to drop it */
	int source;			/* our slot the added ones copy, -1 for none */
	uint64_t new_slots;		/* our slots the dump has no section for */
} bitmap_slot_map;

/* Read the "bitmap[dump_slot]" section of the dump into bitmap slot
 * target_slot of the meta data we are about to write.  A negative target_slot
 * consumes the section without keeping it: --max-peers drops that slot. */
int64_t parse_bitmap_window_one_peer(struct format *cfg, int window, int dump_slot,
				     int target_slot, int parse_only)
{
	unsigned int max_peers = cfg->md.max_peers;
	le_u32 *bm = on_disk_buffer;
	int drop = parse_only || target_slot < 0;
	int64_t start = target_slot < 0 ? 0 : target_slot;
	uint64_t value;
	int64_t window_words = bm_window_words(max_peers);
	/* 32 bit words of the bitmap area per 64 bit word of one slot */
	int64_t step = max_peers * (sizeof(value) / sizeof(*bm));
	int64_t i, times, skip;

	i = start - (int64_t)window * window_words;

	if (format_version(cfg) < DRBD_V09)
		EXP(TK_BM);
	else {
		EXP(TK_BITMAP); EXP('[');
		EXP(TK_NUM); EXP(']');
		if (yylval.u64 != dump_slot) {
			fprintf(stderr, "Parse error in line %u: "
				"Expected peer slot %d but found %d\n",
				yylineno, dump_slot, (int)yylval.u64);
			exit(10);
		}
	}
	EXP('{');

	while(1) {
		int tok = yylex();
		switch(tok) {
		case TK_U64:
			EXP(';');
			/* NOTE:
			 * even though this EXP(';'); already advanced
			 * to the next token, yylval will *not* be updated
			 * for * ';', so it is still valid.
			 *
			 * This seemed to be the least ugly way to implement a
			 * "parse_only" functionality without ugly if-branches
			 * or the maintenance nightmare of code duplication */
			if (drop) {
				i += step;
				break;
			}
			value = yylval.u64;

			i = assign_32_of_64bit(i, value, max_peers);
			i = assign_32_of_64bit(i, value, max_peers);
			break;
		case TK_NUM:
			times = yylval.u64;
			if (times < 1) {
				fprintf(stderr, "Parse error in line %u: "
					"repeat count %lld is not positive\n",
					yylineno, (long long)times);
				exit(10);
			}
			EXP(TK_TIMES);
			EXP(TK_U64);
			EXP(';');
			if (drop) {
				/* Stop at the window end, as a kept slot does;
				 * then times * step cannot overflow. */
				skip = i < window_words ? (window_words - i + step - 1) / step : 0;
				i += (times < skip ? times : skip) * step;
				break;
			}
			value = yylval.u64;
			/* Step over the repeats that lie before the window, and stop
			 * at its end: each window parses the whole dump again. */
			if (i < 0) {
				skip = (-i + step - 1) / step;
				if (skip > times)
					skip = times;
				i += skip * step;
				times -= skip;
			}
			while (times-- > 0 && i < window_words) {
				i = assign_32_of_64bit(i, value, max_peers);
				i = assign_32_of_64bit(i, value, max_peers);
			}
			break;
		case '}':
			goto break_loop;
		default:
			md_parse_error(0 /* ignored, since etext is set */,
				       tok, "repeat count, 16-digit hex number, or closing brace (})");
			goto break_loop;
		}
	}
break_loop:
	/* A slot we only skip over is not stopped at the window end. */
	if (i - start > window_words)
		return window_words;
	return i - start;
}

int64_t parse_bitmap_window(struct format *cfg, int window, int parse_only)
{
	unsigned int max_peers = cfg->md.max_peers;
	le_u32 *bm = on_disk_buffer;
	const le_u32 all_set = { .le = cpu_to_le32(~0U) };
	int64_t words = 0, w;
	int s, t, g;

	if (format_version(cfg) < DRBD_V09)
		return parse_bitmap_window_one_peer(cfg, window, 0, 0, parse_only);

	/* Slots the dump does not fill keep whatever the previous window left
	 * in the buffer, unless we clear it here. */
	if (!parse_only)
		memset(on_disk_buffer, 0x00, buffer_size);

	for (s = 0; s < bitmap_slot_map.dump_max_peers; s++) {
		w = parse_bitmap_window_one_peer(cfg, window, s,
						 bitmap_slot_map.target[s], parse_only);
		if (w > words)
			words = w;
	}

	if (parse_only || !bitmap_slot_map.new_slots)
		return words;

	/* Slots that --max-peers added have no section in the dump.  Give them
	 * what a day0 slot of the dump holds; with no day0 slot to copy, all
	 * bits are the only honest answer, as for a peer that forget-peer
	 * dropped. */
	for (t = 0; t < (int)max_peers; t++) {
		if (!(bitmap_slot_map.new_slots & (1ULL << t)))
			continue;
		for (g = 0; (int64_t)g * max_peers < words; g++)
			bm[g * max_peers + t] = bitmap_slot_map.source < 0 ?
				all_set : bm[g * max_peers + bitmap_slot_map.source];
	}

	return words;
}

void parse_bitmap(struct format *cfg, int parse_only)
{
	le_u32 *bm = on_disk_buffer;
	off_t bm_max_on_disk_off;
	long start_pos;
	int start_lineno;
	int window = 0;
	int64_t words;
	int window_words = bm_window_words(cfg->md.max_peers);
	off_t window_off;

	start_pos = ftell(yyin) - my_yy_unscaned_characters();
	start_lineno = yylineno;

	bm_max_on_disk_off = cfg->bm_offset + ALIGN(cfg->bm_bytes, 4096);

	do {
		fseek(yyin, start_pos, SEEK_SET);
		yyrestart(yyin);
		yylineno = start_lineno;

		words = parse_bitmap_window(cfg, window, parse_only);
		/* Every window parses each section up to its closing brace, so
		 * one window checks the whole dump. */
		if (parse_only)
			break;
		window_off = cfg->bm_offset + (off_t)window * window_words * sizeof(*bm);

		if (words > 0) {
			size_t s = words * sizeof(*bm);
			size_t c;

			memset(bm + words, 0x00, buffer_size - s);
			/* need to sector-align this for O_DIRECT. to be
			 * generic, maybe we even need to PAGE align it? */
			s = ALIGN(s, cfg->md_hard_sect_size);
			/* A dump longer than the bitmap area can fill a window
			 * that starts at its end. */
			c = window_off >= bm_max_on_disk_off ? 0 :
				pwrite_with_limit_or_die(cfg, on_disk_buffer,
				      s, window_off,
				      bm_max_on_disk_off,
				      "meta_restore_md");
			if (s != c) {
				fprintf(stderr, "Bitmap info too large, truncated!\n");
				break;
			}
		}

		window++;
	} while (words == window_words);
}

static int day0_peer_id(struct format *cfg, int own_id);

/* Work out where the bitmap slots of the dump go, once every peer entry of the
 * dump has been read.  Without --max-peers they stay where they are. */
static void map_bitmap_slots(struct format *cfg)
{
	int dump_max = bitmap_slot_map.dump_max_peers;
	int max_peers = cfg->md.max_peers;
	int owner[DRBD_PEERS_MAX];
	int highest = dump_max > max_peers ? dump_max : max_peers;
	uint64_t keep = 0;
	int day0, n_keep = 0;
	int p, s, t;

	for (s = 0; s < DRBD_PEERS_MAX; s++) {
		bitmap_slot_map.target[s] = s < dump_max ? s : -1;
		owner[s] = -1;
	}
	bitmap_slot_map.source = -1;
	bitmap_slot_map.new_slots = 0;

	if (!is_v09(cfg))
		return;

	if ((cfg->md.cbt.flags & CBT_BOOKMARK_IN_USE) && max_peers != dump_max) {
		fprintf(stderr, "This dump has a changed block tracking slot (%d), which\n"
			"--max-peers cannot move. Stop the tracking first\n"
			"(\"drbdsetup cbt-stop\").\n", cfg->md.cbt.bitmap_index);
		exit(10);
	}

	for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
		s = cfg->md.peers[p].bitmap_index;
		if (s < 0)
			continue;
		if (s >= highest) {
			fprintf(stderr,
				"peer node id %d owns bitmap slot %d, but there are only %d\n",
				p, s, highest);
			exit(10);
		}
		owner[s] = p;
	}

	for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
		if (!(option_peer_mask & (1ULL << p)))
			continue;
		if (cfg->md.peers[p].bitmap_index < 0) {
			fprintf(stderr, "--peers: peer node id %d has no bitmap slot"
				" in this dump\n", p);
			exit(10);
		}
	}

	if (max_peers >= dump_max) {
		/* The slots of the dump keep their number.  Whoever owns one we
		 * add has not seen our data: give it the day0 UUID. */
		day0 = day0_peer_id(cfg, cfg->md.node_id);
		for (t = dump_max; t < max_peers; t++) {
			bitmap_slot_map.new_slots |= 1ULL << t;
			p = owner[t];
			if (p < 0 || day0 < 0 || cfg->md.peers[p].bitmap_uuid)
				continue;
			cfg->md.peers[p].bitmap_uuid = cfg->md.peers[day0].bitmap_uuid;
			cfg->md.peers[p].bitmap_dagtag = cfg->md.peers[day0].bitmap_dagtag;
		}
		/* Slots no peer owns all track from day0, so any of them serves
		 * as the source; take the first. */
		for (s = 0; s < dump_max; s++) {
			if (owner[s] < 0) {
				bitmap_slot_map.source = s;
				break;
			}
		}
		if (bitmap_slot_map.new_slots) {
			if (max_peers - dump_max == 1)
				fprintf(stderr, "adding bitmap slot %d, ", dump_max);
			else
				fprintf(stderr, "adding bitmap slots %d to %d, ",
					dump_max, max_peers - 1);
			if (bitmap_slot_map.source < 0)
				fprintf(stderr, "all out of sync: no day0 slot to copy\n");
			else
				fprintf(stderr, "as a copy of day0 slot %d\n",
					bitmap_slot_map.source);
		}
		return;
	}

	/* Fewer slots than the dump has: the ones no peer owns go first, and
	 * only as far as the owned ones need the room. */
	for (s = 0; s < dump_max; s++) {
		if (owner[s] < 0)
			continue;
		if (option_peer_mask && !(option_peer_mask & (1ULL << owner[s])))
			continue;
		keep |= 1ULL << s;
		n_keep++;
	}
	if (n_keep > max_peers) {
		fprintf(stderr,
			"This dump has %d bitmap slots in use, --max-peers keeps %d:\n",
			n_keep, max_peers);
		for (s = 0; s < dump_max; s++) {
			if (keep & (1ULL << s))
				fprintf(stderr, "  peer node id %d owns bitmap slot %d\n",
					owner[s], s);
		}
		fprintf(stderr,
			"Name the peers to keep with --peers.  \"drbdmeta dump-md\" shows\n"
			"what each slot tracks.\n");
		exit(10);
	}

	/* Room the owned slots leave over is better spent on slots the dump
	 * has than on slots that come out all set.  Those all track from day0,
	 * so it does not matter which of them stays. */
	for (s = 0; s < dump_max && n_keep < max_peers; s++) {
		if (owner[s] < 0) {
			keep |= 1ULL << s;
			n_keep++;
		}
	}

	for (s = 0, t = 0; s < dump_max; s++) {
		p = owner[s];
		if (keep & (1ULL << s)) {
			bitmap_slot_map.target[s] = t;
			if (p >= 0)
				cfg->md.peers[p].bitmap_index = t;
			if (s != t && p >= 0)
				fprintf(stderr, "bitmap slot %d of peer node id %d becomes slot %d\n",
					s, p, t);
			else if (s != t)
				fprintf(stderr, "bitmap slot %d, which no peer owns, becomes slot %d\n",
					s, t);
			t++;
			continue;
		}
		bitmap_slot_map.target[s] = -1;
		if (p >= 0) {
			fprintf(stderr, "dropping bitmap slot %d of peer node id %d\n", s, p);
			cfg->md.peers[p].bitmap_index = -1;
		}
	}
	for (; t < max_peers; t++) {
		bitmap_slot_map.new_slots |= 1ULL << t;
		fprintf(stderr, "bitmap slot %d comes out all out of sync: the dump has\n"
			"no slot left that no peer owns\n", t);
	}
}

/* The "max-peers" line of a v09 dump.  The slot count it names indexes arrays
 * of DRBD_PEERS_MAX entries, so it has to be in range before anything looks at
 * it. */
static unsigned int parse_dump_max_peers(void)
{
	EXP(TK_MAX_PEERS); EXP(TK_NUM); EXP(';');
	if (yylval.u64 < 1 || yylval.u64 > DRBD_PEERS_MAX) {
		fprintf(stderr, "Parse error in line %u: "
			"max-peers "U64" out of range (1 to %d)\n",
			yylineno, yylval.u64, DRBD_PEERS_MAX);
		exit(10);
	}
	return yylval.u64;
}

/* Read everything a dump of format "v" says about the meta data into "md",
 * except the "version" and "max-peers" lines the caller has read already, and
 * the bitmap sections that follow. */
static void parse_dump_md(struct md_cpu *md, enum md_format v)
{
	char slots_seen[DRBD_NODE_ID_MAX] = { 0, };
	int cur_slot;
	int i, token;

	if (v < DRBD_V08) {
		EXP(TK_GC); EXP('{');
		for (i = 0; i < GEN_CNT_SIZE; i++) {
			EXP(TK_NUM); EXP(';');
			md->gc[i] = yylval.u64;
		}
		EXP('}');
	} else if (v == DRBD_V08) {
		EXP(TK_UUID); EXP('{');
		EXP(TK_U64); EXP(';');
		md->current_uuid = yylval.u64;
		EXP(TK_U64); EXP(';');
		md->peers[0].bitmap_uuid = yylval.u64;
		for (i = 0; i < HISTORY_UUIDS_V08; i++) {
			EXP(TK_U64); EXP(';');
			md->history_uuids[i] = yylval.u64;
		}
		EXP(TK_FLAGS); EXP(TK_U32); EXP(';');
		md->flags = (uint32_t)yylval.u64;
		EXP('}');
	} else /* >= 09 */ {
		EXP(TK_NODE_ID);
		EXP(TK_NUM); EXP(';');
		md->node_id = yylval.u64;
		EXP(TK_CURRENT_UUID);
		EXP(TK_U64); EXP(';');
		md->current_uuid = yylval.u64;
		EXP(TK_FLAGS); EXP(TK_U32); EXP(';');
		md->flags = (uint32_t)yylval.u64;
		token = yylex();
		if (token == TK_MEMBERS) {
			EXP(TK_U64);
			EXP(';');
			md->members = yylval.u64;
			token = yylex();
		} else {
			md->members = 0;
		}
		if (token == TK_FEATURES) {
			EXP(TK_U64);
			EXP(';');
			md->features = yylval.u64;
			token = yylex();
		} else {
			md->features = 0;
		}
		for (i = 0; i < DRBD_NODE_ID_MAX; i++) {
			if (token != TK_PEER)
				EXP(TK_PEER);
			token = 0; /* 0 != TK_PEER */
			EXP('[');
			EXP(TK_NUM); EXP(']');
			cur_slot = yylval.u64;
			if (cur_slot < 0 || cur_slot >= DRBD_NODE_ID_MAX) {
				fprintf(stderr, "Parse error in line %u: "
					"Slot %d out of range\n",
					yylineno, cur_slot);
				exit(10);
			}
			if (slots_seen[cur_slot]) {
				fprintf(stderr, "Parse error in line %u: "
					"Peer slot %d defined multiple times\n",
					yylineno, cur_slot);
				exit(10);
			}
			slots_seen[cur_slot] = 1;
			EXP('{');
			EXP(TK_BITMAP_INDEX);
			EXP(TK_NUM); EXP(';');
			md->peers[cur_slot].bitmap_index = yylval.u64;
			EXP(TK_BITMAP_UUID); EXP(TK_U64); EXP(';');
			md->peers[cur_slot].bitmap_uuid = yylval.u64;
			EXP(TK_BITMAP_DAGTAG); EXP(TK_U64); EXP(';');
			md->peers[cur_slot].bitmap_dagtag = yylval.u64;
			EXP(TK_FLAGS); EXP(TK_U32); EXP(';');
			md->peers[cur_slot].flags = (uint32_t)yylval.u64;
			EXP('}');
		}
		EXP(TK_HISTORY_UUIDS); EXP('{');
		for (i = 0; i < ARRAY_SIZE(md->history_uuids); i++) {
			EXP(TK_U64); EXP(';');
			md->history_uuids[i] = yylval.u64;
		}
		EXP('}');
		token = yylex();
		md->cbt.bitmap_index = -1;
		if (token == TK_CBT_BOOKMARK) {
			EXP('{');
			EXP(TK_ID); EXP(TK_U64); EXP(';');
			md->cbt.id = yylval.u64;
			EXP(TK_BITMAP_UUID); EXP(TK_U64); EXP(';');
			md->cbt.bitmap_uuid = yylval.u64;
			EXP(TK_BITMAP_DAGTAG); EXP(TK_U64); EXP(';');
			md->cbt.bitmap_dagtag = yylval.u64;
			EXP(TK_SINCE); EXP(TK_NUM); EXP(';');
			md->cbt.since = yylval.u64;
			EXP(TK_FLAGS); EXP(TK_U32); EXP(';');
			md->cbt.flags = (uint32_t)yylval.u64;
			EXP(TK_BITMAP_INDEX); EXP(TK_NUM); EXP(';');
			md->cbt.bitmap_index = yylval.u64;
			EXP('}');
			token = yylex();
		}
		if (token != TK_LA_SIZE)
			md_parse_error(TK_LA_SIZE, token, NULL);
	}

	if (v < DRBD_V09)
		EXP(TK_LA_SIZE);
	EXP(TK_NUM); EXP(';');
	md->effective_size = yylval.u64;
	if (v < DRBD_V08) {
		md->bm_bytes_per_bit = BM_BLOCK_SIZE_4k;
		return;
	}

	EXP(TK_BM_BYTE_PER_BIT); EXP(TK_NUM); EXP(';');
	md->bm_bytes_per_bit = yylval.u64;
	/* Check whether the value of bm_bytes_per_bit is
	 * a power-of-two multiple of 4k. */
	if (!is_power_of_2(yylval.u64)
	|| yylval.u64 < BM_BLOCK_SIZE_MIN
	|| yylval.u64 > BM_BLOCK_SIZE_MAX) {
		fprintf(stderr, "Invalid value for bm-byte-per-bit: "
			"value must be a power-of-two in [4k .. 1M]\n");
		exit(10);
	}
	if (v < DRBD_V09 && yylval.u64 != BM_BLOCK_SIZE_4k) {
		fprintf(stderr, "Invalid value for bm-byte-per-bit: "
			"'%s' meta data supports only %u\n",
			f_ops[v].name, BM_BLOCK_SIZE_4k);
		exit(10);
	}
	EXP(TK_DEVICE_UUID); EXP(TK_U64); EXP(';');
	md->device_uuid = yylval.u64;
	EXP(TK_LA_BIO_SIZE); EXP(TK_NUM); EXP(';');
	md->la_peer_max_bio_size = yylval.u64;

	EXP(TK_AL_STRIPES); EXP(TK_NUM); EXP(';');
	md->al_stripes = yylval.u64;
	EXP(TK_AL_STRIPE_SIZE_4K); EXP(TK_NUM); EXP(';');
	md->al_stripe_size_4k = yylval.u64;
}

int verify_dumpfile_or_restore(struct format *cfg, char **argv, int argc, int parse_only)
{
	unsigned int laid_out_for;	/* bytes per bitmap bit of the layout */
	unsigned int old_bm_bytes_per_bit = 0;
	int old_max_peers = -1;
	int new_max_peers = 1;
	bool al_differs;
	int err;

	if (argc > 0) {
		yyin = fopen(argv[0],"r");
		if(yyin == NULL) {
			fprintf(stderr, "open of '%s' failed.\n",argv[0]);
			exit(20);
		}
	}

	if (!parse_only) {
		if (cfg->ops->open(cfg) != NO_VALID_MD_FOUND) {
			old_max_peers = cfg->md.max_peers;
			old_bm_bytes_per_bit = cfg->md.bm_bytes_per_bit;
			if (!confirmed("Valid meta-data in place, overwrite?"))
				return -1;
		} else {
			ASSERT(!is_v06(cfg));
		}
	}

	EXP(TK_VERSION); EXP(TK_STRING);
	if(strcmp(yylval.txt,cfg->ops->name)) {
		fprintf(stderr,"dump is '%s' you requested '%s'.\n",
			yylval.txt,cfg->ops->name);
		exit(10);
	}
	EXP(';');
	if (is_v09(cfg)) {
		new_max_peers = parse_dump_max_peers();
		bitmap_slot_map.dump_max_peers = new_max_peers;
		if (option_max_peers != -1)
			new_max_peers = option_max_peers;
	}

	cfg->ops->md_initialize(cfg, 0, new_max_peers);
	laid_out_for = cfg->md.bm_bytes_per_bit;
	if (!parse_only) {
		fprintf(stderr, "reinitializing\n");
		if (old_max_peers < new_max_peers &&
		    cfg->md_index != DRBD_MD_INDEX_FLEX_INT) {
			printf("Meta data needs more space now, since max_peers\n"
			       "is bigger than in existing meta_data. (%d -> %d)\n",
			       old_max_peers, new_max_peers);
		}

		check_for_existing_data(cfg);
	}


	parse_dump_md(&cfg->md, format_version(cfg));

	al_differs = option_al_stripes != cfg->md.al_stripes ||
		     option_al_stripe_size_4k != cfg->md.al_stripe_size_4k;

	if (al_differs && option_al_stripes_used) {
		fprintf(stderr, "override activity log striping from commandline\n");
		cfg->md.al_stripes = option_al_stripes;
		cfg->md.al_stripe_size_4k = option_al_stripe_size_4k;
	}
	/* md_initialize() laid the meta data out for the default number of
	 * bytes per bitmap bit, and for the activity log geometry the command
	 * line asks for.  Where the dump says otherwise, the bitmap needs a
	 * different amount of room, and the offsets move with it. */
	if (al_differs || laid_out_for != cfg->md.bm_bytes_per_bit) {
		if (verbose >= 2)
			fprintf(stderr, "adjusting activity-log and bitmap offsets\n");
		re_initialize_md_offsets(cfg);
	}

	map_bitmap_slots(cfg);

	/* More bitmap slots, or fewer bytes per bit, need more bitmap, which
	 * with internal meta data takes that space from the data area.
	 * Truncating a device a file system still believes is larger is not
	 * ours to decide. */
	if ((option_max_peers != -1 ||
	     (old_bm_bytes_per_bit && old_bm_bytes_per_bit != cfg->md.bm_bytes_per_bit)) &&
	    cfg->md.effective_size > cfg->max_usable_sect) {
		char bitmap[80];

		snprintf(bitmap, sizeof(bitmap),
			 "A bitmap of %u slot%s at %u bytes per bit",
			 cfg->md.max_peers, cfg->md.max_peers == 1 ? "" : "s",
			 cfg->md.bm_bytes_per_bit);
		report_data_area_too_small(cfg, bitmap, NULL);
		fprintf(stderr, "Restore refused.\n");
		exit(10);
	}

	clip_effective_size_and_bm_bytes(cfg);
	parse_bitmap(cfg, parse_only);

	/* there should be no trailing garbage in the input file */
	EXP(0);

	if (parse_only) {
		printf("input file parsed ok\n");
		return 0;
	}

	if (is_v09(cfg)) {
		unsigned int surplus = clear_surplus_bits(cfg);

		if (surplus)
			fprintf(stderr, "Cleared %u bitmap bits past the device end\n", surplus);
	}

	/* The dump carries no activity log, and its flags may say al-clean:
	 * whatever is in the AL area belongs to an older generation.
	 */
	if (format_version(cfg) >= DRBD_V07)
		initialize_al(cfg);

	err = cfg->ops->md_cpu_to_disk(cfg);
	err = cfg->ops->close(cfg) || err;
	if (err) {
		fprintf(stderr, "Writing failed\n");
		return -1;
	}

	printf("Successfully restored meta data\n");

	return 0;
}

int meta_restore_md(struct format *cfg, char **argv, int argc)
{
	return verify_dumpfile_or_restore(cfg,argv,argc,0);
}

int meta_verify_dump_file(struct format *cfg, char **argv, int argc)
{
	return verify_dumpfile_or_restore(cfg,argv,argc,1);
}

/*
 * convert-dump: read a dump, write a dump of the format named on the command
 * line.  A dump holds one bitmap section per slot, while the meta data
 * interleaves the slots word by word.  Dropping a slot or changing the bitmap
 * block size is therefore a matter of re-writing those sections, and the
 * out-of-sync state survives -- which converting the meta data in place cannot
 * offer, because the bitmap area moves and the bits change meaning.
 *
 * The device is never opened.  What the target meta data has room for is for
 * restore-md to decide, which is the step that knows the device.
 */
struct dump_conv {
	enum md_format from;
	enum md_format to;
	struct md_cpu md;		/* the dump we read, then the one we write */
	unsigned int src_max_peers;
	unsigned int src_bm_bytes_per_bit;
	uint64_t src_bm_bits;		/* bits per slot that describe something */
	uint64_t dst_bm_bits;
	uint64_t src_slot_words;	/* 32 bit words of one source slot */
	uint64_t dst_words;		/* 32 bit words of the whole target area */
	le_u32 *src_slot;
	le_u32 *dst_bm;
	int target[DRBD_PEERS_MAX];	/* dump slot -> target slot, -1 to drop */
	int owner[DRBD_PEERS_MAX];	/* peer node id per slot, as the dump has it */
	uint64_t dropped_dirty;		/* dropped slots that track something */
};

/* How many bits of a bitmap slot describe something, as opposed to padding the
 * area out to a full 4k block. */
static uint64_t bm_bits_used(uint64_t sectors, unsigned int bm_bytes_per_bit)
{
	unsigned long sectors_per_bit = bm_bytes_per_bit >> 9;

	return (sectors + sectors_per_bit - 1) / sectors_per_bit;
}

/* Set target bits "from" up to "to", stopping at "limit": rounding a source bit
 * up to a whole target bit reaches past the last bit that describes something,
 * and the padding behind it must stay clear. */
static void bm_set_range(le_u32 *bm, unsigned int stride, uint64_t from, uint64_t to,
			 uint64_t limit)
{
	if (to > limit)
		to = limit;
	while (from < to) {
		unsigned int b = from % 32;
		unsigned int n = to - from < 32 - b ? to - from : 32 - b;
		uint32_t mask = n == 32 ? ~0U : ((1U << n) - 1) << b;

		bm[from / 32 * stride].le |= cpu_to_le32(mask);
		from += n;
	}
}

/* Fill bitmap slot "target" of the target area from the source slot we just
 * read.  One rule covers both directions: a target bit is set if any source bit
 * covering the same byte range is set.  A finer target repeats every source bit
 * and loses nothing; a coarser target or-s them together, which can only add
 * out-of-sync, never drop it. */
static void resample_bitmap_slot(struct dump_conv *c, int target)
{
	const le_u32 *src = c->src_slot;
	le_u32 *dst = c->dst_bm + target;
	unsigned int stride = c->md.max_peers;
	unsigned int src_bpb = c->src_bm_bytes_per_bit;
	unsigned int dst_bpb = c->md.bm_bytes_per_bit;
	uint64_t lim = c->dst_bm_bits;
	uint64_t words = (c->src_bm_bits + 31) / 32;
	uint64_t bit, w;
	unsigned int k, b;

	if (words > c->src_slot_words)
		words = c->src_slot_words;

	if (dst_bpb <= src_bpb) {
		k = src_bpb / dst_bpb;
		for (w = 0; w < words; w++) {
			uint32_t v = le32_to_cpu(src[w].le);

			if (!v)
				continue;
			if (v == ~0U && (w + 1) * 32 <= c->src_bm_bits) {
				bm_set_range(dst, stride, w * 32 * k, (w + 1) * 32 * k, lim);
				continue;
			}
			for (b = 0; b < 32; b++) {
				bit = w * 32 + b;
				if (bit >= c->src_bm_bits)
					break;
				if (v & (1U << b))
					bm_set_range(dst, stride, bit * k, (bit + 1) * k, lim);
			}
		}
	} else {
		k = dst_bpb / src_bpb;
		for (w = 0; w < words; w++) {
			uint32_t v = le32_to_cpu(src[w].le);

			if (!v)
				continue;
			if (v == ~0U && (w + 1) * 32 <= c->src_bm_bits) {
				bm_set_range(dst, stride, w * 32 / k,
					     ((w + 1) * 32 - 1) / k + 1, lim);
				continue;
			}
			for (b = 0; b < 32; b++) {
				bit = w * 32 + b;
				if (bit >= c->src_bm_bits)
					break;
				if (v & (1U << b))
					bm_set_range(dst, stride, bit / k, bit / k + 1, lim);
			}
		}
	}
}

/* Read one bitmap section of the dump into c->src_slot. */
static void parse_dump_bitmap_slot(struct dump_conv *c, int slot)
{
	le_u32 *bm = c->src_slot;
	uint64_t i = 0;
	uint64_t value;
	uint64_t times;
	uint64_t room;

	memset(bm, 0x00, c->src_slot_words * sizeof(*bm));

	if (c->from < DRBD_V09)
		EXP(TK_BM);
	else {
		EXP(TK_BITMAP); EXP('[');
		EXP(TK_NUM); EXP(']');
		if ((int)yylval.u64 != slot) {
			fprintf(stderr, "Parse error in line %u: "
				"Expected peer slot %d but found %d\n",
				yylineno, slot, (int)yylval.u64);
			exit(10);
		}
	}
	EXP('{');

	while (1) {
		int tok = yylex();

		switch (tok) {
		case TK_U64:
			EXP(';');
			/* EXP(';') advanced the scanner, but yylval still holds
			 * what the 16 digit hex number scanned to. */
			times = 1;
			break;
		case TK_NUM:
			times = yylval.u64;
			EXP(TK_TIMES); EXP(TK_U64); EXP(';');
			break;
		case '}':
			return;
		default:
			md_parse_error(0 /* ignored, since etext is set */,
				       tok, "repeat count, 16-digit hex number, or closing brace (})");
			return;
		}
		value = yylval.u64;
		/* Beyond the bitmap area the dump only has padding.  Trim the
		 * repeat count without multiplying: 2 * times can wrap. */
		room = i < c->src_slot_words ? (c->src_slot_words - i) / 2 : 0;
		if (times > room)
			times = room;
		while (times--) {
			bm[i++].le = cpu_to_le32((uint32_t)value);
			bm[i++].le = cpu_to_le32((uint32_t)(value >> 32));
		}
	}
}

static void convert_dump_bitmap(struct dump_conv *c)
{
	unsigned int slots = c->from < DRBD_V09 ? 1 : c->src_max_peers;
	uint64_t w;
	int s, t;

	for (s = 0; s < (int)slots; s++) {
		parse_dump_bitmap_slot(c, s);
		t = c->target[s];
		if (t >= 0) {
			resample_bitmap_slot(c, t);
			continue;
		}
		for (w = 0; w < c->src_slot_words && w * 32 < c->src_bm_bits; w++) {
			if (le32_to_cpu(c->src_slot[w].le) & in_range_mask(w * 32, c->src_bm_bits)) {
				c->dropped_dirty |= 1ULL << s;
				break;
			}
		}
	}
}

/* Which bitmap slot of the dump survives, and what the target meta data says
 * about the peer that owns it. */
static void convert_dump_slots(struct dump_conv *c)
{
	unsigned int slots = c->src_max_peers;
	uint64_t keep;
	int keep_owner;
	int keep_slot = -1;
	int p, s;

	/* md_09_to_08_peer() below overwrites peer entry 0, so take down who
	 * owns what while the dump still says so. */
	for (s = 0; s < DRBD_PEERS_MAX; s++) {
		c->target[s] = -1;
		c->owner[s] = -1;
	}
	for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
		s = c->md.peers[p].bitmap_index;
		if (s >= 0 && c->owner[s] < 0)
			c->owner[s] = p;
	}

	if (c->to == c->from) {
		for (s = 0; s < (int)slots; s++)
			c->target[s] = s;
		return;
	}

	/* DRBD 8.4 and older know one bitmap slot, and 4k per bit. */
	keep = keep_slots_mask(&c->md, 1, "dump");
	for (s = 0; s < (int)slots; s++) {
		if (keep & (1ULL << s)) {
			keep_slot = s;
			break;
		}
	}
	keep_owner = keep_slot >= 0 ? c->owner[keep_slot] : -1;
	if (keep_slot >= 0) {
		c->target[keep_slot] = 0;
		if (slots > 1) {
			if (keep_owner >= 0)
				fprintf(stderr, "keeping bitmap slot %d of peer node id %d\n",
					keep_slot, keep_owner);
			else
				fprintf(stderr, "keeping bitmap slot %d, which no peer owns\n",
					keep_slot);
		}
	}

	md_09_to_08_peer(&c->md, keep_owner);
	c->md.bm_bytes_per_bit = BM_BLOCK_SIZE_4k;
}

static bool kept_any_slot(const struct dump_conv *c)
{
	int s;

	for (s = 0; s < DRBD_PEERS_MAX; s++) {
		if (c->target[s] >= 0)
			return true;
	}
	return false;
}

/* Name the out-of-sync state that does not fit through the conversion.  Whether
 * there is anywhere left to put it is the caller's question. */
static void report_dropped_slots(struct dump_conv *c)
{
	int s;

	for (s = 0; s < (int)c->src_max_peers; s++) {
		if (!(c->dropped_dirty & (1ULL << s)))
			continue;
		if (c->owner[s] >= 0)
			fprintf(stderr,
				"dropping the out-of-sync bits of peer node id %d (bitmap slot %d)\n",
				c->owner[s], s);
		else
			fprintf(stderr,
				"dropping the out-of-sync bits of bitmap slot %d, which no peer owns\n",
				s);
	}
}

static void print_converted_dump(struct dump_conv *c)
{
	uint64_t bits_set, slot_words;
	int t;

	print_dump_header();
	printf("version \"%s\";\n\n", f_ops[c->to].name);
	if (c->to >= DRBD_V09)
		printf("max-peers %d;\n\n", c->md.max_peers);

	print_dump_gi(stdout, &c->md, c->to);
	print_dump_sizes(stdout, &c->md, c->to);
	printf("# bm-bytes "U64";\n", c->dst_words * sizeof(le_u32));

	if (c->to < DRBD_V09) {
		printf("bm ");
		fprintf_bm_mem(stdout, c->dst_bm, c->dst_words, 1, 0, &bits_set);
		printf("# bits-set "U64";\n", bits_set);
		return;
	}
	/* as dump-md, without the padding that belongs to no slot */
	slot_words = ALIGN(c->dst_bm_bits, 64) / 32 * c->md.max_peers;
	if (slot_words > c->dst_words)
		slot_words = c->dst_words;
	for (t = 0; t < (int)c->md.max_peers; t++) {
		printf("bitmap[%d] ", t);
		fprintf_bm_mem(stdout, c->dst_bm, slot_words,
			       c->md.max_peers, t, &bits_set);
		printf("# bits-set[%d] "U64";\n", t, bits_set);
	}
}

/* The dump names its own format; the command line names the one to write. */
static enum md_format parse_dump_format(void)
{
	enum md_format v;

	EXP(TK_VERSION); EXP(TK_STRING);
	for (v = DRBD_V06; v <= DRBD_V09; v++) {
		if (!strcmp(yylval.txt, f_ops[v].name)) {
			EXP(';');
			return v;
		}
	}
	fprintf(stderr, "dump is '%s', which is no meta data format I know.\n",
		yylval.txt);
	exit(10);
}

int meta_convert_dump(struct format *cfg, char **argv, int argc)
{
	uint64_t src_bm_bytes;
	struct dump_conv c;
	uint64_t src_words;
	int p, s;

	if (argc < 1) {
		fprintf(stderr, "convert-dump needs the dump to convert as an argument\n");
		exit(20);
	}
	yyin = fopen(argv[0], "r");
	if (yyin == NULL) {
		fprintf(stderr, "open of '%s' failed.\n", argv[0]);
		exit(20);
	}

	memset(&c, 0, sizeof(c));
	c.to = format_version(cfg);
	c.from = parse_dump_format();

	if (c.from != c.to && !(c.from == DRBD_V09 && c.to == DRBD_V08)) {
		fprintf(stderr, "Refusing to convert a '%s' dump to '%s'.\n"
			"convert-dump writes the format of the dump it reads, or "
			"converts 'v09' to 'v08'.\n",
			f_ops[c.from].name, f_ops[c.to].name);
		exit(10);
	}

	if (c.from == c.to && (option_peer_mask || option_slot_mask)) {
		fprintf(stderr, "convert-dump: --peers and --bitmap-slots say which bitmap slots\n"
			"to keep where the conversion drops some.  A '%s' dump written as\n"
			"'%s' keeps them all, so there is nothing to choose\n",
			f_ops[c.from].name, f_ops[c.to].name);
		exit(10);
	}

	c.src_max_peers = 1;
	if (c.from >= DRBD_V09)
		c.src_max_peers = parse_dump_max_peers();
	for (p = 0; p < DRBD_NODE_ID_MAX; p++)
		c.md.peers[p].bitmap_index = -1;
	c.md.max_peers = c.src_max_peers;

	parse_dump_md(&c.md, c.from);

	for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
		s = c.md.peers[p].bitmap_index;
		if (s >= (int)c.src_max_peers) {
			fprintf(stderr,
				"peer node id %d owns bitmap slot %d, but this dump has %u\n",
				p, s, c.src_max_peers);
			exit(10);
		}
	}

	c.src_bm_bytes_per_bit = c.md.bm_bytes_per_bit;
	c.src_bm_bits = bm_bits_used(c.md.effective_size, c.src_bm_bytes_per_bit);
	src_bm_bytes = bm_bytes(&c.md, c.md.effective_size);
	src_words = src_bm_bytes / sizeof(le_u32);
	c.src_slot_words = (src_words + c.src_max_peers - 1) / c.src_max_peers;

	convert_dump_slots(&c);
	if (option_bm_block_size)
		c.md.bm_bytes_per_bit = option_bm_block_size;

	c.dst_bm_bits = bm_bits_used(c.md.effective_size, c.md.bm_bytes_per_bit);
	c.dst_words = bm_bytes(&c.md, c.md.effective_size) / sizeof(le_u32);

	c.src_slot = calloc(c.src_slot_words, sizeof(le_u32));
	c.dst_bm = calloc(c.dst_words, sizeof(le_u32));
	if (!c.src_slot || !c.dst_bm) {
		fprintf(stderr, "Out of memory for a bitmap of %llu and %llu bytes\n",
			(unsigned long long)(c.src_slot_words * 4),
			(unsigned long long)(c.dst_words * 4));
		exit(20);
	}

	convert_dump_bitmap(&c);

	/* there should be no trailing garbage in the input file */
	EXP(0);

	report_dropped_slots(&c);
	if (c.dropped_dirty && !kept_any_slot(&c)) {
		fprintf(stderr,
			"No peer of this dump owns a bitmap slot, so there is nobody to\n"
			"attribute the out-of-sync bits to.  Name the slot to keep with\n"
			"--bitmap-slots.  \"drbdmeta dump-md\" shows what each slot tracks.\n"
			"Conversion refused.\n");
		exit(10);
	}

	print_converted_dump(&c);

	free(c.src_slot);
	free(c.dst_bm);
	return 0;
}

void md_convert_07_to_08(struct format *cfg)
{
	int i,j;
	/*
	 * FIXME
	 * what about the UI_BITMAP, and the Activity Log?
	 * how to bring them over for internal meta data?
	 *
	 * maybe just refuse to convert anything that is not
	 * "clean"? how to detect that?
	 *
	 * FIXME: if I am a crashed R_PRIMARY, or D_INCONSISTENT,
	 * or Want-Full-Sync or the like,
	 * refuse, and indicate how to solve this */

	printf("Converting meta data...\n");

	//if (!cfg->bits_counted) count_bits(cfg);
	/* FIXME:
	 * if this is "internal" meta data, and I have bits set,
	 * either move the bitmap into the newly expected place,
	 * or refuse, and indicate how to solve this */

	/* KB <-> sectors is done in the md disk<->cpu functions.
	 * We only need to adjust the magic here. */
	cfg->md.magic = DRBD_MD_MAGIC_08;

	// The MDF Flags are (nearly) the same in 07 and 08
	cfg->md.flags = cfg->md.gc[Flags];

	cfg->md.current_uuid =
		(uint64_t)(cfg->md.gc[HumanCnt] & 0xffff) << 48 |
		(uint64_t)(cfg->md.gc[TimeoutCnt] & 0xffff) << 32 |
		(uint64_t)((cfg->md.gc[ConnectedCnt]+cfg->md.gc[ArbitraryCnt])
		       & 0xffff) << 16 |
		(uint64_t)0xbabe;
	cfg->md.peers[0].bitmap_uuid = (uint64_t)0;

	for (i = cfg->bits_set ? UI_BITMAP : UI_HISTORY_START, j = 1;
		i <= UI_HISTORY_END ; i++, j++) {
		if (i == UI_BITMAP)
			cfg->md.peers[0].bitmap_uuid = cfg->md.current_uuid - j*0x10000;
		else
			cfg->md.history_uuids[i - UI_HISTORY_START] =
				cfg->md.current_uuid - j*0x10000;
	}

	/* unconditionally re-initialize offsets,
	 * not necessary if fixed size external,
	 * necessary if flex external or internal */
	re_initialize_md_offsets(cfg);

	if (!is_valid_md(DRBD_V08, &cfg->md, cfg->md_index, cfg->bd_size)) {
		fprintf(stderr, "Conversion failed.\nThis is a bug :(\n");
		exit(111);
	}
}

void md_convert_08_to_07(struct format *cfg)
{
	/*
	 * FIXME
	 * what about the UI_BITMAP, and the Activity Log?
	 * how to bring them over for internal meta data?
	 *
	 * maybe just refuse to convert anything that is not
	 * "clean"? how to detect that?
	 *
	 * FIXME: if I am a crashed R_PRIMARY, or D_INCONSISTENT,
	 * or Want-Full-Sync or the like,
	 * refuse, and indicate how to solve this */

	printf("Converting meta data...\n");
	//if (!cfg->bits_counted) count_bits(cfg);
	/* FIXME:
	 * if this is "internal" meta data, and I have bits set,
	 * either move the bitmap into the newly expected place,
	 * or refuse, and indicate how to solve this */

	/* KB <-> sectors is done in the md disk<->cpu functions.
	 * We only need to adjust the magic here. */
	cfg->md.magic = DRBD_MD_MAGIC_07;

	/* FIXME somehow generate GCs in a sane way */
	/* FIXME convert the flags? */
	printf("Conversion v08 -> v07 is BROKEN!\n"
		"Be prepared to manually intervene!\n");
	/* FIXME put some more helpful text here, indicating what exactly is to
	 * be done to make this work as expected. */

	/* unconditionally re-initialize offsets,
	 * not necessary if fixed size external,
	 * necessary if flex external or internal */
	re_initialize_md_offsets(cfg);

	if (!is_valid_md(DRBD_V07, &cfg->md, cfg->md_index, cfg->bd_size)) {
		fprintf(stderr, "Conversion failed.\nThis is a bug :(\n");
		exit(111);
	}
}

void md_convert_08_to_09(struct format *cfg)
{
	uint64_t bitmap_uuid = cfg->md.peers[0].bitmap_uuid;
	uint32_t peer_flags = 0;
	int p;

	if (cfg->md.flags & MDF_CONNECTED_IND)
		peer_flags |= MDF_PEER_CONNECTED;

	if (cfg->md.flags & MDF_FULL_SYNC)
		peer_flags |= MDF_PEER_FULL_SYNC;

	if (cfg->md.flags & MDF_PEER_OUT_DATED)
		peer_flags |= MDF_PEER_OUTDATED;

	/* v08 knows one peer, and no node ids: not the one of that peer, and
	 * not its own.  What it says about its peer holds for every peer we may
	 * get -- none of them has seen our data -- so give it to all of them.
	 * Our own entry is never read as a peer.  The bitmap slot stays
	 * unassigned: DRBD 9 hands it to the peer that connects first. */
	for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
		cfg->md.peers[p].bitmap_uuid = bitmap_uuid;
		cfg->md.peers[p].flags = peer_flags;
		cfg->md.peers[p].bitmap_index = -1;
	}

	cfg->md.flags &= ~(MDF_CONNECTED_IND | MDF_FULL_SYNC | MDF_PEER_OUT_DATED);

	/* DRBD 8.4 recognizes a crashed primary by MDF_PRIMARY_IND when it
	 * attaches; DRBD 9 only by MDF_CRASHED_PRIMARY, which it writes while
	 * primary.  Without it, DRBD 9 does not resync the activity log
	 * extents of the crash window. */
	if (cfg->md.flags & MDF_PRIMARY_IND)
		cfg->md.flags |= MDF_CRASHED_PRIMARY;

	cfg->md.node_id = -1;
	cfg->md.magic = DRBD_MD_MAGIC_09;
	/* The peer entries above are ours, so the flags in them are current. */
	cfg->md.features = DRBD_MD_FEATURES;
	re_initialize_md_offsets(cfg);

	if (!is_valid_md(DRBD_V09, &cfg->md, cfg->md_index, cfg->bd_size)) {
		fprintf(stderr, "Conversion failed.\nThis is a bug :(\n");
		exit(111);
	}
}

void md_convert_09_to_08(struct format *cfg)
{
	/* DRBD 8.4 and older know one bitmap slot of 4k per bit. With any other
	 * geometry the bits of this bitmap describe other blocks than the bits
	 * of the v08 bitmap do, and for more than one peer slot the bitmap area
	 * also moves. */
	unsigned int max_peers = cfg->md.max_peers;
	bool convert_bitmap = cfg->md.bm_bytes_per_bit != BM_BLOCK_SIZE_4k ||
			      max_peers != 1;
	/* v08 keeps one slot */
	uint64_t keep_slots = keep_slots_mask(&cfg->md, 1, "meta data");
	uint64_t dirty = convert_bitmap && !option_initialize_bitmap_mode_seen ?
			 bitmap_dirty_slots(cfg) : 0;
	int slot_owner[DRBD_PEERS_MAX];	/* peer node id per slot, before we move any */
	bool out_of_sync;
	int keep = -1;
	int p, slot;

	for (slot = 0; slot < DRBD_PEERS_MAX; slot++)
		slot_owner[slot] = -1;
	for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
		slot = cfg->md.peers[p].bitmap_index;

		if (slot < 0 || slot_owner[slot] >= 0)
			continue;
		slot_owner[slot] = p;
		if ((keep_slots & (1ULL << slot)) && keep < 0)
			keep = p;
	}

	/* Only the slots that are kept decide.  Unless none is: then there is
	 * nobody to attribute out-of-sync bits to, and dropping them silently
	 * is not an option. */
	out_of_sync = keep_slots ? !!(dirty & keep_slots) : dirty != 0;

	/* Whatever the v08 meta data still knows about a peer belongs to the
	 * one that keeps its bitmap slot. */
	md_09_to_08_peer(&cfg->md, keep);

	if (convert_bitmap) {
		if (cfg->md.bm_bytes_per_bit != BM_BLOCK_SIZE_4k)
			fprintf(stderr,
				"Bitmap block size %u is not supported by DRBD 8.4 and older,\n",
				cfg->md.bm_bytes_per_bit);
		if (max_peers != 1)
			fprintf(stderr,
				"Bitmap slots for %u peers are not supported by DRBD 8.4 and older,\n",
				max_peers);
		fprintf(stderr, "re-creating the bitmap with %u bytes per bit.\n",
			BM_BLOCK_SIZE_4k);

		if (max_peers != 1) {
			for (slot = 0; slot < (int)max_peers; slot++) {
				if (!(keep_slots & (1ULL << slot)))
					continue;
				if (slot_owner[slot] >= 0)
					fprintf(stderr, "keeping bitmap slot %d of peer node id %d\n",
						slot, slot_owner[slot]);
				else
					fprintf(stderr, "keeping bitmap slot %d, which no peer owns\n",
						slot);
			}
		}
		for (slot = 0; !out_of_sync && slot < (int)max_peers; slot++) {
			if (!(dirty & (1ULL << slot)) || (keep_slots & (1ULL << slot)))
				continue;
			if (slot_owner[slot] >= 0)
				fprintf(stderr,
					"dropping the out-of-sync bits of peer node id %d (bitmap slot %d)\n",
					slot_owner[slot], slot);
			else
				fprintf(stderr,
					"dropping the out-of-sync bits of bitmap slot %d, which no peer owns\n",
					slot);
		}

		cfg->md.bm_bytes_per_bit = BM_BLOCK_SIZE_4k;

		if (out_of_sync && !option_initialize_bitmap_mode_seen &&
		    !confirmed("A few out-of-sync blocks become a resync of the whole device.\n"
			       "Bring the device in sync while still running DRBD 9 instead,\n"
			       "then convert the meta data.\n"
			       "Mark the whole device out of sync?")) {
			printf("Operation cancelled.\n");
			exit(1);
		}

		/* The new bitmap area is not zero: it may reach into the former
		 * data area, or into the middle of the old bitmap. */
		convert_initialize_bitmap_mode = out_of_sync ? IBM_SET_ALL : IBM_ZEROOUT;
	}

	re_initialize_md_offsets(cfg);

	if (cfg->md.effective_size > cfg->max_usable_sect) {
		char bitmap[80];

		/* Only reachable via the bm_bytes_per_bit conversion above:
		 * dropping the peers can only give space back. */
		snprintf(bitmap, sizeof(bitmap), "The %u byte bitmap",
			 cfg->md.bm_bytes_per_bit);
		report_data_area_too_small(cfg, bitmap,
			"DRBD 8.4 would refuse to attach that, or truncate the device.");
		fprintf(stderr,
			"Reducing the data area means resizing the DRBD device, which\n"
			"takes DRBD 9: do it before you convert the meta data.\n"
			"Conversion refused.\n");
		exit(10);
	}

	if (!is_valid_md(DRBD_V08, &cfg->md, cfg->md_index, cfg->bd_size)) {
		fprintf(stderr, "Conversion failed.\nThis is a bug :(\n");
		exit(111);
	}
}

void convert_md(struct format *cfg, enum md_format from)
{
	enum md_format to = format_version(cfg);

	switch(to) {
	default:
	case DRBD_UNKNOWN:
	case DRBD_V06:
		fprintf(stderr, "BUG in %s() %d.\n", __FUNCTION__, __LINE__);
		exit(10);
	case DRBD_V07:
		switch(from) {
		case DRBD_V09:
			fprintf(stderr, "Refusing to convert v09 meta data to v07.\n");
			exit(10);
		case DRBD_V08:
			md_convert_08_to_07(cfg);
		case DRBD_V07:
			break;
		case DRBD_V06:
		case DRBD_UNKNOWN:
		default:
			fprintf(stderr, "BUG in %s() %d.\n", __FUNCTION__, __LINE__);
			exit(10);
		}
		break;
	case DRBD_V08:
		switch(from) {
		default:
		case DRBD_UNKNOWN:
		case DRBD_V06:
			fprintf(stderr, "BUG in %s() %d.\n", __FUNCTION__, __LINE__);
			exit(10);
		case DRBD_V07:
			md_convert_07_to_08(cfg);
		case DRBD_V08:
			break;
		case DRBD_V09:
			md_convert_09_to_08(cfg);
		}
		break;
	case DRBD_V09:
		switch(from) {
		default:
		case DRBD_UNKNOWN:
		case DRBD_V06:
			fprintf(stderr, "BUG in %s() %d.\n", __FUNCTION__, __LINE__);
			exit(10);
		case DRBD_V07:
			md_convert_07_to_08(cfg);
		case DRBD_V08:
			md_convert_08_to_09(cfg);
		case DRBD_V09:
			;
		}
	}
}

/* if on the physical device we find some data we can interpret,
 * print some informational message about what we found,
 * and what we think how much room it needs.
 *
 * look into /usr/share/misc/magic for inspiration
 * also consider e.g. xfsprogs/libdisk/fstype.c,
 * and of course the linux kernel headers...
 */
struct fstype_s {
	const char * type;
	unsigned long long bnum, bsize;
};

int may_be_extX(const char *data, struct fstype_s *f)
{
	unsigned int size;
	if (le16_to_cpu(*(uint16_t*)(data+0x438)) == 0xEF53) {
		if ( (le32_to_cpu(*(data+0x45c)) & 4) == 4 )
			f->type = "ext3 filesystem";
		else
			f->type = "ext2 filesystem";
		f->bnum  = le32_to_cpu(*(uint32_t*)(data+0x404));
		size     = le32_to_cpu(*(uint32_t*)(data+0x418));
		f->bsize = size == 0 ? 1024 :
			size == 1 ? 2048 :
			size == 2 ? 4096 :
			4096; /* DEFAULT */
		return 1;
	}
	return 0;
}

int may_be_xfs(const char *data, struct fstype_s *f)
{
	if (be32_to_cpu(*(uint32_t*)(data+0)) == 0x58465342) {
		f->type = "xfs filesystem";
		f->bsize = be32_to_cpu(*(uint32_t*)(data+4));
		f->bnum  = be64_to_cpu(*(uint64_t*)(data+8));
		return 1;
	}
	return 0;
}

int may_be_reiserfs(const char *data, struct fstype_s *f)
{
	if (strncmp("ReIsErFs",data+0x10034,8) == 0 ||
	    strncmp("ReIsEr2Fs",data+0x10034,9) == 0) {
		f->type = "reiser filesystem";
		f->bnum  = le32_to_cpu(*(uint32_t*)(data+0x10000));
		f->bsize = le16_to_cpu(*(uint16_t*)(data+0x1002c));
		return 1;
	}
	return 0;
}

int may_be_jfs(const char *data, struct fstype_s *f)
{
	if (strncmp("JFS1",data+0x8000,4) == 0) {
		f->type = "JFS filesystem";
		f->bnum = le64_to_cpu(*(uint64_t*)(data+0x8008));
		f->bsize = le32_to_cpu(*(uint32_t*)(data+0x8018));
		return 1;
	}
	return 0;
}

/* really large block size,
 * will always refuse */
#define REFUSE_BSIZE	0xFFFFffffFFFF0000LLU
#define ERR_BSIZE	0xFFFFffffFFFF0001LLU
#define REFUSE_IT()	do { f->bnum = 1; f->bsize = REFUSE_BSIZE; } while(0)
#define REFUSE_IT_ERR()	do { f->bnum = 1; f->bsize = ERR_BSIZE; } while(0)
int may_be_swap(const char *data, struct fstype_s *f)
{
	int looks_like_swap =
		strncmp(data+(1<<12)-10, "SWAP-SPACE", 10) == 0 ||
		strncmp(data+(1<<12)-10, "SWAPSPACE2", 10) == 0 ||
		strncmp(data+(1<<13)-10, "SWAP-SPACE", 10) == 0 ||
		strncmp(data+(1<<13)-10, "SWAPSPACE2", 10) == 0;
	if (looks_like_swap) {
		f->type = "swap space signature";
		REFUSE_IT();
		return 1;
	}
	return 0;
}

#define N_ERR_LINES 4
#define MAX_ERR_LINE_LEN 1024

static void close_fd(int *fd)
{
	if (*fd >= 0) {
		close(*fd);
		*fd = -1;
	}
}

int guessed_size_from_pvs(struct fstype_s *f, char *dev_name)
{
	char buf_in[200];
	char *buf_err[N_ERR_LINES];
	ssize_t c;
	unsigned long long bnum;
	int pipes[3][2] = {{-1, -1}, {-1, -1}, {-1, -1}};
	int err_lines = 0;
	FILE *child_err = NULL;
	int i;
	int ret = 0;
	pid_t pid;

	buf_err[0] = calloc(N_ERR_LINES, MAX_ERR_LINE_LEN);
	if (!buf_err[0])
		return 0;
	for (i = 1; i < N_ERR_LINES; i++)
		buf_err[i] = buf_err[i-1] + MAX_ERR_LINE_LEN;

	for (i = 0; i < 3; i++) {
		if (pipe(pipes[i]))
			goto out;
	}

	pid = fork();
	if (pid < 0)
		goto out;

	setenv("dev_name", dev_name, 1);
	if (pid == 0) {
		/* child */
		char *argv[] = {
			"sh", "-vxc",
			"pvs -vvv --readonly --noheadings --nosuffix --units s -o pv_size"
			" --config \"devices { write_cache_state=0 filter = [ 'a|$dev_name|', 'r|.|' ] scan_lvs = 1 }\"",
			NULL,
		};
		close(pipes[0][1]); /* close unused pipe ends */
		close(pipes[1][0]);
		close(pipes[2][0]);

		dup2(pipes[0][0],0); /* map to expected stdin/out/err */
		dup2(pipes[1][1],1);
		dup2(pipes[2][1],2);

		close(0); /* we do not use stdin */
		execvp(argv[0], argv);
		_exit(0);
	}
	/* parent */
	close_fd(&pipes[0][0]); /* close unused pipe ends */
	close_fd(&pipes[1][1]);
	close_fd(&pipes[2][1]);

	close_fd(&pipes[0][1]); /* we do not use stdin in child */

	/* We use blocking IO on pipes. This could deadlock,
	 * If the child process would do something unexpected.
	 * We do know the behaviour of pvs, though,
	 * and expect only a few bytes on stdout,
	 * and quite a few debug messages on stderr.
	 *
	 * First drain stderr, keeping the last N_ERR_LINES,
	 * then read stdout. */
	child_err = fdopen(pipes[2][0], "r");
	if (child_err) {
		char *b;

		pipes[2][0] = -1; /* child_err owns this fd now */
		do {
			err_lines = (err_lines + 1) % N_ERR_LINES;
			b = fgets(buf_err[err_lines], MAX_ERR_LINE_LEN, child_err);
		} while (b);
	}

	c = read(pipes[1][0], buf_in, sizeof(buf_in)-1);
	if (c > 0) {
		buf_in[c] = 0;
		if (1 == sscanf(buf_in, " %llu\n", &bnum)) {
			f->bnum = bnum;
			f->bsize = 512;
			ret = 1;
		}
	}
	if (!ret) {
		for (i = 0; i < N_ERR_LINES; i++) {
			char *b = buf_err[(err_lines + i) % N_ERR_LINES];
			if (b[0] == 0)
				continue;
			fprintf(stderr, "pvs stderr:%s", b);
		}
		fprintf(stderr, "\n");
	}

out:
	for (i = 0; i < 3; i++) {
		close_fd(&pipes[i][0]);
		close_fd(&pipes[i][1]);
	}
	if (child_err)
		fclose(child_err);
	free(buf_err[0]);
	return ret;
}

int may_be_LVM(const char *data, struct fstype_s *f, char *dev_name)
{
	if (strncmp("LVM2",data+0x218,4) == 0) {
		f->type = "LVM2 physical volume signature";
		if (!guessed_size_from_pvs(f, dev_name))
			REFUSE_IT_ERR();
		return 1;
	}
	return 0;
}

/* XXX should all this output go to stderr? */
void check_for_existing_data(struct format *cfg)
{
	struct fstype_s f;
	size_t i;
	uint64_t fs_kB;
	uint64_t max_usable_kB;

	PREAD(cfg, on_disk_buffer, SO_MUCH, 0);

	for (i = 0; i < SO_MUCH/sizeof(long); i++) {
		if (((long*)(on_disk_buffer))[i] != 0LU) break;
	}
	/* all zeros? no message */
	if (i == SO_MUCH/sizeof(long)) return;

	f.type = "some data";
	f.bnum = 0;
	f.bsize = 0;

/* FIXME add more detection magic.
 * Or, rather, use some lib.
 */

	(void)(
	may_be_swap     (on_disk_buffer,&f) ||
	may_be_LVM      (on_disk_buffer,&f, cfg->md_device_name) ||

	may_be_extX     (on_disk_buffer,&f) ||
	may_be_xfs      (on_disk_buffer,&f) ||
	may_be_jfs      (on_disk_buffer,&f) ||
	may_be_reiserfs (on_disk_buffer,&f)
	);

	/* FIXME
	 * some of the messages below only make sense for internal meta data.
	 * for external meta data, we now only checked the meta-disk.
	 * we should still check the actual lower level storage area for
	 * existing data, too, and give appropriate warnings when it would
	 * appear to be truncated by too small external meta data */

	printf("md_offset %llu\n", (long long unsigned)cfg->md_offset);
	printf("al_offset %llu\n", (long long unsigned)cfg->al_offset);
	printf("bm_offset %llu\n", (long long unsigned)cfg->bm_offset);

	printf("\nFound %s\n", f.type);

	/* FIXME overflow check missing!
	 * relevant for ln2(bsize) + ln2(bnum) >= 64, thus only for
	 * device sizes of more than several exa byte.
	 * seems irrelevant to me for now.
	 */
	fs_kB = ((f.bsize * f.bnum) + (1<<10)-1) >> 10;
	max_usable_kB = max_usable_sectors(cfg) >> 1;

	if (f.bnum) {
		if (cfg->md_index >= 0 ||
		    cfg->md_index == DRBD_MD_INDEX_FLEX_EXT) {
			printf("\nThis would corrupt existing data.\n");
			if (ignore_sanity_checks) {
				printf("\nIgnoring sanity check on user request.\n\n");
				return;
			}
			printf(
"If you want me to do this, you need to zero out the first part\n"
"of the device (destroy the content).\n"
"You should be very sure that you mean it.\n"
"Operation refused.\n\n");
			exit(40); /* FIXME sane exit code! */
		}

		if (f.bsize < REFUSE_BSIZE)
			printf("%12llu kB data area apparently used\n", (unsigned long long)fs_kB);
		printf("%12llu kB left usable by current configuration\n", (unsigned long long)max_usable_kB);

		if (f.bsize == ERR_BSIZE)
			printf(
"Could not determine the size of the actually used data area.\n\n");
		if (f.bsize >= REFUSE_BSIZE) {
			printf(
"Device size would be truncated, which\n"
"would corrupt data and result in\n"
"'access beyond end of device' errors.\n");
			if (ignore_sanity_checks) {
				printf("\nIgnoring sanity check on user request.\n\n");
				return;
			}
			printf(
"If you want me to do this, you need to zero out the first part\n"
"of the device (destroy the content).\n"
"You should be very sure that you mean it.\n"
"Operation refused.\n\n");
			exit(40); /* FIXME sane exit code! */
		}

		/* looks like file system data */
		if (fs_kB > max_usable_kB) {
			uint64_t grow_kB = missing_device_bytes(cfg, fs_kB << 1) >> 10;

			printf(
"\nDevice size would be truncated, which\n"
"would corrupt data and result in\n"
"'access beyond end of device' errors.\n"
"You need to either\n"
"   * use external meta data (recommended)\n"
"   * shrink that filesystem by at least %llu kB first\n",
				(unsigned long long)(fs_kB - max_usable_kB));
			if (grow_kB)
				printf(
"   * grow %s by at least %llu kB\n",
					cfg->md_device_name,
					(unsigned long long)grow_kB);
			printf(
"   * zero out the device (destroy the filesystem)\n"
"Operation refused.\n\n");
			exit(40); /* FIXME sane exit code! */
		} else {
			printf(
"\nEven though it looks like this would place the new meta data into\n"
"unused space, you still need to confirm, as this is only a guess.\n");
		}
	} else
		printf("\n ==> This might destroy existing data! <==\n");

	if (!confirmed("Do you want to proceed?")) {
		printf("Operation canceled.\n");
		exit(1); // 1 to avoid online resource counting
	}
}

/* tries to guess what is in the on_disk_buffer */
enum md_format detect_md(struct md_cpu *md, const uint64_t ll_size, int index_format)
{
	struct md_cpu md_test;
	enum md_format have = DRBD_UNKNOWN;

	md_disk_07_to_cpu(&md_test, (struct md_on_disk_07*)on_disk_buffer);
	if (is_valid_md(DRBD_V07, &md_test, index_format, ll_size)) {
		have = DRBD_V07;
		*md = md_test;
	}

	md_disk_08_to_cpu(&md_test, (struct md_on_disk_08*)on_disk_buffer);
	if (is_valid_md(DRBD_V08, &md_test, index_format, ll_size)) {
		have = DRBD_V08;
		*md = md_test;
	}

	md_disk_09_to_cpu(&md_test, (struct meta_data_on_disk_9*)on_disk_buffer);
	if (is_valid_md(DRBD_V09, &md_test, index_format, ll_size)) {
		have = DRBD_V09;
		*md = md_test;
	}

	return have;
}

void check_internal_md_flavours(struct format * cfg) {
	struct md_cpu md_now;
	off_t fixed_offset, flex_offset;
	enum md_format have = DRBD_UNKNOWN;
	int fixed = 0; /* as opposed to flex */

	ASSERT( cfg->md_index == DRBD_MD_INDEX_INTERNAL ||
		cfg->md_index == DRBD_MD_INDEX_FLEX_INT );

	fixed_offset = v07_style_md_get_byte_offset(
		DRBD_MD_INDEX_INTERNAL, cfg->bd_size);
	flex_offset = v07_style_md_get_byte_offset(
		DRBD_MD_INDEX_FLEX_INT, cfg->bd_size);

	/* printf("%lld\n%lld\n%lld\n", (long long unsigned)cfg->bd_size,
	   (long long unsigned)fixed_offset, (long long unsigned)flex_offset); */
	if (0 <= fixed_offset && fixed_offset < (off_t)cfg->bd_size - 4096) {
		struct md_cpu md_test;
		/* ... v07 fixed-size internal meta data? */
		PREAD(cfg, on_disk_buffer, 4096, fixed_offset);

		md_disk_07_to_cpu(&md_test,
			(struct md_on_disk_07*)on_disk_buffer);
		if (is_valid_md(DRBD_V07, &md_test, DRBD_MD_INDEX_INTERNAL, cfg->bd_size)) {
			have = DRBD_V07;
			fixed = 1;
			md_now = md_test;
		}
	}

	if (have == DRBD_UNKNOWN) {
		PREAD(cfg, on_disk_buffer, 4096, flex_offset);
		have = detect_md(&md_now, cfg->bd_size, DRBD_MD_INDEX_FLEX_INT);
	}

	if (have == DRBD_UNKNOWN)
		return;

	char *create_md_context;
	if (asprintf(&create_md_context,
		     "You want me to create a %s%s style %s internal meta data block.\n"
		     "There appears to be a %s %s internal meta data block\n"
		     "already in place on %s at byte offset %llu",
		     cfg->ops->name,
		     (is_v07(cfg) && cfg->md_index == DRBD_MD_INDEX_FLEX_INT) ? "(plus)" : "",
		     cfg->md_index == DRBD_MD_INDEX_FLEX_INT ? "flexible-size" : "fixed-size",
		     f_ops[have].name, fixed ? "fixed-size" : "flexible-size",
		     cfg->md_device_name,
		     fixed ? (long long unsigned)fixed_offset : (long long unsigned)flex_offset) < 0)
		create_md_context = NULL;

	if (format_version(cfg) == have) {
		if (have != DRBD_V07
		&& (cfg->md.al_stripes != option_al_stripes
		||  cfg->md.al_stripe_size_4k != option_al_stripe_size_4k)) {
			if (confirmed_ex(create_md_context, "Do you want to change the activity log stripe settings *only*?")) {
				fprintf(stderr,
					"Sorry, not yet fully implemented\n"
					"Try dump-md > dump.txt; restore-md -s x -z y dump.txt\n");
				exit(30);
				/*
				 *  ???
				 * cfg->md.al_stripes = option_al_stripes;
				 * cfg->md.al_stripe_size_4k = option_al_stripe_size_4k;
				 * re_initialize_md_offsets(cfg);
				 * return;
				 *  ???
				 */
			}
			/* context was shown (or suppressed in quiet mode); don't repeat it */
			create_md_context = NULL;
		}
		if (!confirmed_ex(create_md_context, "Do you really want to overwrite the existing meta-data?")) {
			printf("Operation cancelled.\n");
			exit(1); // 1 to avoid online resource counting
		}
		cfg->md.magic = 0;
	} else {
		char msg[160];

		snprintf(msg, 160, "Valid %s meta-data found, convert to %s?",
			 f_ops[have].name, cfg->ops->name);
		if (confirmed_ex(create_md_context, msg)) {
			cfg->md = md_now;
			convert_md(cfg, have);
		} else {
			snprintf(msg, 160, "So you want me to replace the %s meta-data\n"
				 "with newly initialized %s meta-data?",
				 f_ops[have].name, cfg->ops->name);
			if (!confirmed(msg)) {
				printf("Operation cancelled.\n");
				exit(1); // 1 to avoid online resource counting
			}
			cfg->md.magic = 0;
		}
	}
	free(create_md_context);

	/* we have two "internal" layouts:
	 * v07 "fixed" internal:
	 * | data .... |MD super block |AL | bitmap                      |
	 * v07 "plus", v08, v09 "flexible" internal:
	 * | data ....                  |    bitmap  |AL |MD super block |
	 * If we change from one layout to the other,
	 * we want to wipe the former MD super block
	 * after successful conversion.
	 */
	/* we convert from v07 "fixed" to flexible internal, we wipe the "fixed" offset */
	if (have == DRBD_V07 && fixed && cfg->md_index == DRBD_MD_INDEX_FLEX_INT)
		cfg->wipe_fixed = fixed_offset;
	/* we convert from "flexible" to v07 fixed, we wipe the "flexible" offset */
	else if ((have != DRBD_V07 || fixed == 0) && (is_v07(cfg) && cfg->md_index == DRBD_MD_INDEX_INTERNAL))
		cfg->wipe_flex = flex_offset;
}

void wipe_after_convert(struct format *cfg)
{
	memset(on_disk_buffer, 0x00, 4096);
	if (cfg->wipe_fixed)
		pwrite_or_die(cfg, on_disk_buffer, 4096, cfg->wipe_fixed,
			"wipe fixed-size v07 internal md");
	if (cfg->wipe_flex)
		pwrite_or_die(cfg, on_disk_buffer, 4096, cfg->wipe_flex,
			"wipe flexible-size internal md");
}

void check_external_md_flavours(struct format * cfg) {
	struct md_cpu md_now;
	enum md_format have = DRBD_UNKNOWN;
	char msg[160];

	ASSERT( cfg->md_index >= 0 ||
		cfg->md_index == DRBD_MD_INDEX_FLEX_EXT );

	if (cfg->md.magic) {
		if (!confirmed("Valid meta data seems to be in place.\n"
				"Do you really want to overwrite?")) {
			printf("Operation cancelled.\n");
			exit(1);
		}
		cfg->md.magic = 0;
		return;
	}

	PREAD(cfg, on_disk_buffer, 4096, cfg->md_offset);
	have = detect_md(&md_now, cfg->bd_size, DRBD_MD_INDEX_FLEX_EXT);

	if (have == DRBD_UNKNOWN)
		return;

	snprintf(msg, 160, "Valid %s meta-data found, convert to %s?",
		 f_ops[have].name, cfg->ops->name);
	if (confirmed(msg)) {
		cfg->md = md_now;
		convert_md(cfg, have);
	} else {
		snprintf(msg, 160, "So you want me to replace the %s meta-data\n"
			 "with newly initialized %s meta-data?",
			 f_ops[have].name, cfg->ops->name);
		if (confirmed(msg)) {
			cfg->md.magic = 0;
			return;
		}

		printf("Operation cancelled.\n");
		exit(1);
	}
}

/* ok, so there is no valid meta data at the end of the device,
 * but there is valid internal meta data at the "last known"
 * position.  Move the stuff.
 * Areas may overlap:
 * |--...~//~[BITMAP][AL][SB]|     <<- last known
 * |--.......~//~[BITMAP][AL][SB]| <<- what it should look like now
 * So we move it in chunks.
 */
int v08_move_internal_md_after_resize(struct format *cfg)
{
	struct md_cpu md_old;
	off_t old_offset;
	off_t old_bm_offset;
	off_t cur_offset;
	off_t last_chunk_size;
	int err;

	ASSERT(format_version(cfg) >= DRBD_V08);
	ASSERT(cfg->md_index == DRBD_MD_INDEX_FLEX_INT);
	ASSERT(cfg->lk_bd.bd_size <= cfg->bd_size);

	/* we just read it in v08_check_for_resize().
	 * no need to do it again, but ASSERT this. */
	md_old = cfg->md;
	ASSERT(is_valid_md(format_version(cfg), &md_old, DRBD_MD_INDEX_FLEX_INT, cfg->lk_bd.bd_size));
	old_offset = v07_style_md_get_byte_offset(DRBD_MD_INDEX_FLEX_INT, cfg->lk_bd.bd_size);

	/* fix AL and bitmap offsets, populate byte offsets for the new location */
	re_initialize_md_offsets(cfg);

	fprintf(stderr, "Moving the internal meta data to its proper location\n");

	if (verbose >= 2) {
		fprintf(stderr,"old md_offset: "U64"\n", old_offset);
		fprintf(stderr,"old al_offset: %llu (%d)\n", old_offset + md_old.al_offset * 512LL, md_old.al_offset);
		fprintf(stderr,"old bm_offset: %llu (%d)\n", old_offset + md_old.bm_offset * 512LL, md_old.bm_offset);

		fprintf(stderr,"new md_offset: "U64"\n", cfg->md_offset);
		fprintf(stderr,"new al_offset: "U64" (%d)\n", cfg->al_offset, cfg->md.al_offset);
		fprintf(stderr,"new bm_offset: "U64" (%d)\n", cfg->bm_offset, cfg->md.bm_offset);

		fprintf(stderr,"md_size_sect: "U32"\n", cfg->md.md_size_sect);
		fprintf(stderr,"max_usable_sect: "U64"\n", cfg->max_usable_sect);
	}

	/* FIXME
	 * If the new meta data area overlaps the old "super block",
	 * and we crash before we successfully wrote the new super block,
	 * but after we overwrote the old, we are out of luck!
	 * But I don't want to write the new superblock early, either.
	 */

	/* move activity log, fixed size immediately preceeding the "super block". */
	cur_offset = old_offset + md_old.al_offset * 512LL;
	PREAD(cfg, on_disk_buffer, old_offset - cur_offset, cur_offset);
	PWRITE(cfg, on_disk_buffer, old_offset - cur_offset, cfg->al_offset);

	/* The AL is of fixed size.
	 * The new bitmap is larger; its extra portion covers newly-added device
	 * sectors. Use md_old.bm_offset (the old, smaller bitmap's offset) so
	 * that old bitmap byte 0 maps to new bitmap byte 0, preserving the
	 * bit-to-sector correspondence. The extra trailing bytes of the new
	 * bitmap (for new sectors) are initialised to all-dirty below. */
	old_bm_offset = old_offset + (off_t)md_old.bm_offset * 512LL;

	/* move bitmap, in chunks, peel off from the end. */
	cur_offset = old_offset + md_old.al_offset * 512LL - buffer_size;
	while (cur_offset > old_bm_offset) {
		PREAD(cfg, on_disk_buffer, buffer_size, cur_offset);
		PWRITE(cfg, on_disk_buffer, buffer_size,
				cfg->bm_offset + (cur_offset - old_bm_offset));
		cur_offset -= buffer_size;
	}

	/* Adjust for last, possibly partial buffer. */
	last_chunk_size = buffer_size - (old_bm_offset - cur_offset);
	PREAD(cfg, on_disk_buffer, last_chunk_size, old_bm_offset);
	PWRITE(cfg, on_disk_buffer, last_chunk_size, cfg->bm_offset);

	/* The trailing portion of the new bitmap covers newly-added sectors.
	 * By default we leave it as-is: the DRBD module's heuristics during
	 * attach and resize will set those bits to the appropriate state.
	 * The --initialize-bitmap option overrides this if the user wants
	 * an explicit initial state (e.g. -b set-all to force a resync). */
	if (option_initialize_bitmap_mode != IBM_SKIP) {
		off_t old_bm_bytes = (off_t)(md_old.al_offset - md_old.bm_offset) * 512LL;
		off_t trail_start  = cfg->bm_offset + old_bm_bytes;
		off_t trail_end    = cfg->bm_offset + (off_t)cfg->bm_bytes;
		off_t trail_off    = trail_start;
		int fill = (option_initialize_bitmap_mode == IBM_SET_ALL) ? 0xff : 0x00;

		memset(on_disk_buffer, fill, buffer_size);
		while (trail_off < trail_end) {
			off_t chunk = trail_end - trail_off;
			if (chunk > (off_t)buffer_size)
				chunk = buffer_size;
			PWRITE(cfg, on_disk_buffer, chunk, trail_off);
			trail_off += chunk;
		}
	}

	/* fix bitmap offset in meta data,
	 * and rewrite the "super block" */
	re_initialize_md_offsets(cfg);

	err = cfg->ops->md_cpu_to_disk(cfg);

	if (!err)
		printf("Internal drbd meta data successfully moved.\n");

	if (!err) {
		/* Ensure new metadata reaches stable storage before wiping
		 * the old region.  Without this, a crash between the two
		 * writes could leave the old superblock zeroed while the
		 * new one has not yet made it to disk. */
		flush_meta_data(cfg);
	}

	if (!err && old_offset < cfg->bm_offset) {
		/* Wipe the entire old metadata region (bitmap, AL, and
		 * superblock) so stale data cannot be mistaken for valid
		 * metadata by a future tool invocation.
		 * Safety cap: stop at cfg->bm_offset in case the new and
		 * old regions are unusually close (cannot happen for any
		 * positive device growth, but be defensive). */
		off_t wipe_off = old_offset + (off_t)md_old.bm_offset * 512LL;
		off_t wipe_end = old_offset + 4096;

		if (wipe_end > cfg->bm_offset)
			wipe_end = cfg->bm_offset;

		memset(on_disk_buffer, 0, buffer_size);
		while (wipe_off < wipe_end) {
			off_t chunk = wipe_end - wipe_off;
			if (chunk > (off_t)buffer_size)
				chunk = buffer_size;
			cfg->wipe_resize = wipe_off;
			PWRITE(cfg, on_disk_buffer, chunk, wipe_off);
			wipe_off += chunk;
		}
		printf("Old meta data region zeroed.\n");
	}

	err = cfg->ops->close(cfg) || err;
	if (err)
		fprintf(stderr, "operation failed\n");

	return err;
}

/* A create-md that converts keeps the activity log geometry of the meta data it
 * converts.  Where the command line asks for another one, lay the meta data out
 * for that instead.  The activity log sits next to the bitmap, so a different
 * geometry moves the bitmap, and with internal meta data it also takes its room
 * from the data area.  Returns whether the activity log has to be re-created.
 */
static bool convert_al_geometry(struct format *cfg)
{
	bool bitmap_moves, dirty;

	if (cfg->md.al_stripes == option_al_stripes &&
	    cfg->md.al_stripe_size_4k == option_al_stripe_size_4k)
		return false;

	/* The bitmap of the meta data being converted still lies where that meta
	 * data had it; read it while its offsets are still the ones on disk.  It
	 * is only left in place if nothing else moved it already. */
	bitmap_moves = convert_initialize_bitmap_mode == IBM_SKIP;
	dirty = bitmap_moves && bitmap_dirty_slots(cfg) != 0;

	cfg->md.al_stripes = option_al_stripes;
	cfg->md.al_stripe_size_4k = option_al_stripe_size_4k;
	re_initialize_md_offsets(cfg);

	if (cfg->md.effective_size > cfg->max_usable_sect) {
		char al[80];

		snprintf(al, sizeof(al), "An activity log of %u stripe%s of %u KB",
			 cfg->md.al_stripes, cfg->md.al_stripes == 1 ? "" : "s",
			 cfg->md.al_stripe_size_4k * 4);
		report_data_area_too_small(cfg, al, NULL);
		fprintf(stderr, "Conversion refused.\n");
		exit(10);
	}

	fprintf(stderr, "re-creating the activity log with %u stripe%s of %u KB\n",
		cfg->md.al_stripes, cfg->md.al_stripes == 1 ? "" : "s",
		cfg->md.al_stripe_size_4k * 4);

	if (bitmap_moves) {
		if (dirty && !option_initialize_bitmap_mode_seen &&
		    !confirmed("The activity log takes its room next to the bitmap, so another\n"
			       "geometry moves the bitmap, and the out-of-sync blocks it tracks\n"
			       "become a resync of the whole device.  Without --al-stripes and\n"
			       "--al-stripe-size the conversion keeps them.\n"
			       "Mark the whole device out of sync?")) {
			printf("Operation cancelled.\n");
			exit(1);
		}
		convert_initialize_bitmap_mode = dirty ? IBM_SET_ALL : IBM_ZEROOUT;
	}

	return true;
}

int meta_create_md(struct format *cfg, char **argv, int argc)
{
	int err = 0;
	int max_peers = 1;
	int i;
	bool converted = false;
	bool initialize_al_area = false;

	if (is_v09(cfg)) {
		if (argc < 1) {
			fprintf(stderr, "USAGE: %s MINOR v09 ... create-md MAX_PEERS\n"
				"\n"
				"  MAX_PEERS argument missing\n", progname);
			exit(20);
		} else if (argc > 1)
			fprintf(stderr, "Ignoring additional arguments\n");

		max_peers = m_strtoll(argv[0], 1);
	} else if (argc > 0)
		fprintf(stderr, "Ignoring additional arguments\n");

	if (max_peers < 1 || max_peers > DRBD_PEERS_MAX - 1) {
		fprintf(stderr, "MAX_PEERS argument not in allowed range 1 .. %d.\n", DRBD_PEERS_MAX - 1);
		exit(20);
	}

	err = cfg->ops->open(cfg);

	/* Suggest to move existing meta data after offline resize.  Though, if
	 * you --force create-md, you probably mean it, so we don't even ask.
	 * If you want to automatically move it, use check-resize.
	 */
	if (err == VALID_MD_FOUND_AT_LAST_KNOWN_LOCATION) {
		if (option_al_stripes_used) {
			if (option_al_stripes != cfg->md.al_stripes
			||  option_al_stripe_size_4k != cfg->md.al_stripe_size_4k) {
				fprintf(stderr, "Cannot move after offline resize and change AL-striping at the same time, yet.\n");
				exit(20);
			}
		}
		if (!force &&
		    confirmed("Move internal meta data from last-known position?\n")) {
			/* Maybe we want to use some library that provides detection of
			 * fs/partition/usage types? */
			check_for_existing_data(cfg);
			return v08_move_internal_md_after_resize(cfg);
		}
		/* else: reset cfg->md, it needs to be re-initialized below */
		memset(&cfg->md, 0, sizeof(cfg->md));
	}

	/* the offset of v07 fixed-size internal meta data is different from
	 * the offset of the flexible-size v07 ("plus") and v08 (default)
	 * internal meta data.
	 * to avoid the situation where we would have "valid" meta data blocks
	 * of different versions at different offsets, we also need to check
	 * the other format, and the other offset.
	 *
	 * on a request to create v07 fixed-size internal meta data, we also
	 * check flex-internal v08 [and v07 (plus)] at the other offset.
	 *
	 * on a request to create v08 flex-internal meta data (or v07 plus, for
	 * that matter), we also check the same offset for the respective other
	 * flex-internal format version, as well as the v07 fixed-size internal
	 * meta data offset for its flavor of meta data.
	 */
	if (cfg->md_index == DRBD_MD_INDEX_INTERNAL ||
	    cfg->md_index == DRBD_MD_INDEX_FLEX_INT)
		check_internal_md_flavours(cfg);
	else
		check_external_md_flavours(cfg);

	if (!cfg->md.magic) /* not converted: initialize */
		/* calls check_for_existing_data() internally */
		err = cfg->ops->md_initialize(cfg, 1, max_peers); /* Clears on disk AL implicitly */
	else {
		if (format_version(cfg) >= DRBD_V09 && max_peers != 1)
			printf("Warning: setting max_peers to 1 instead of %d\n\n",
			       max_peers);
		converted = true;
		err = 0; /* we have successfully converted something */

		if (option_al_stripes_used)
			initialize_al_area = convert_al_geometry(cfg);

		check_for_existing_data(cfg);
	}

	/* When converting, keep what we know; still, explicit command line flags win. */
	if (!converted || option_peer_max_bio_size)
		cfg->md.la_peer_max_bio_size = option_peer_max_bio_size;

	if (!converted || option_effective_size)
		cfg->md.effective_size = option_effective_size;

	for (i = 0; i < DRBD_PEERS_MAX; i++) {
		if (option_diskful_peer_mask & (1ULL<<i))
			cfg->md.peers[i].flags |= MDF_PEER_DEVICE_SEEN;
	}

	if (option_initial_current_uuid) {
		if (strcmp(option_initial_current_uuid, "generate") == 0) {
			cfg->md.current_uuid = generate_random_uuid();
		} else {
			char *end;
			cfg->md.current_uuid = strtoull(option_initial_current_uuid, &end, 16);
			if (*end != '\0') {
				fprintf(stderr, "--initial-current-uuid: expected 'generate' or a hex value, got '%s'\n",
					option_initial_current_uuid);
				exit(10);
			}
			cfg->md.current_uuid &= ~UINT64_C(1); /* bit 0 is reserved by the DRBD module */
			if (cfg->md.current_uuid == 0) {
				fprintf(stderr, "--initial-current-uuid: value must not be zero\n");
				exit(10);
			}
		}
	}

	if (option_consistent || option_uptodate) {
		if (cfg->md.current_uuid == UUID_JUST_CREATED)
			cfg->md.current_uuid = generate_random_uuid();
	}

	if (option_consistent)
		cfg->md.flags |= MDF_CONSISTENT;

	if (option_uptodate)
		cfg->md.flags |= MDF_CONSISTENT | MDF_WAS_UP_TO_DATE;

	if (option_peers_outdated) {
		int p;
		for (p = 0; p < DRBD_NODE_ID_MAX; p++)
			cfg->md.peers[p].flags |= MDF_PEER_OUTDATED;
	}

	if (option_rotate_uuids) {
		uint64_t rotate_val;
		int p;
		if (cfg->md.current_uuid == UUID_JUST_CREATED)
			cfg->md.current_uuid = generate_random_uuid();
		rotate_val = cfg->md.current_uuid;
		for (p = 0; p < DRBD_NODE_ID_MAX; p++)
			cfg->md.peers[p].bitmap_uuid = rotate_val;
		cfg->md.history_uuids[0] = rotate_val;
		cfg->md.current_uuid = generate_random_uuid();
	}

	/* FIXME
	 * if this converted fixed-size 128MB internal meta data
	 * to flexible size, we'd need to move the AL and bitmap
	 * over to the new location!
	 * But the upgrade procedure in such case is documented to first get
	 * the previous DRBD into "clean" L_ESTABLISHED R_SECONDARY/R_SECONDARY, so AL
	 * and bitmap should be empty anyways.
	 */

	/* The conversion may have changed the bitmap geometry, in which case the
	 * bitmap has to be re-created before the new super block claims it. */
	if (converted) {
		if (initialize_al_area)
			initialize_al(cfg);
		initialize_bitmap_after_convert(cfg);
	}

	printf("Writing meta data...\n");
	err = err || cfg->ops->md_cpu_to_disk(cfg); // <- short circuit
	if (!err)
		wipe_after_convert(cfg);
	err = cfg->ops->close(cfg)          || err; // <- close always
	if (err)
		fprintf(stderr, "operation failed\n");
	else
		printf("New drbd meta data block successfully created.\n");

	return err;
}

int meta_wipe_md(struct format *cfg, char **argv __attribute((unused)), int argc)
{
	int virgin, err;
	if (argc > 0) {
		fprintf(stderr, "Ignoring additional arguments\n");
	}

	virgin = cfg->ops->open(cfg);
	if (virgin) {
		fprintf(stderr,"There appears to be no drbd meta data to wipe out?\n");
		return 0;
	}

	if (!confirmed("Do you really want to wipe out the DRBD meta data?")) {
		printf("Operation cancelled.\n");
		exit(1);
	}

	printf("Wiping meta data...\n");
	memset(on_disk_buffer, 0, 4096);
	PWRITE(cfg, on_disk_buffer, 4096, cfg->md_offset);

	err = cfg->ops->close(cfg);
	if (err)
		fprintf(stderr, "operation failed\n");
	else
		printf("DRBD meta data block successfully wiped out.\n");

	/* delete last-known bdev info, it is of no use now. */
	lk_bdev_delete(cfg->minor);

	return err;
}

int meta_outdate(struct format *cfg, char **argv __attribute((unused)), int argc)
{
	int err;

	if (argc > 0) {
		fprintf(stderr, "Ignoring additional arguments\n");
	}

	if (cfg->ops->open(cfg))
		return -1;

	if (cfg->ops->outdate_gi(&cfg->md)) {
		fprintf(stderr, "Device is inconsistent.\n");
		exit(5);
	}

	err = cfg->ops->md_cpu_to_disk(cfg);
	err = cfg->ops->close(cfg)          || err; // <- close always
	if (err)
		fprintf(stderr, "update failed\n");

	return err;
}

int meta_invalidate(struct format *cfg, char **argv __attribute((unused)), int argc)
{
	int err;

	if (argc > 0) {
		fprintf(stderr, "Ignoring additional arguments\n");
	}

	if (cfg->ops->open(cfg))
		return -1;

	cfg->ops->invalidate_gi(&cfg->md);
	err = cfg->ops->md_cpu_to_disk(cfg);
	err = cfg->ops->close(cfg)          || err; // <- close always
	if (err)
		fprintf(stderr, "update failed\n");

	return err;
}

int meta_read_dev_uuid(struct format *cfg, char **argv __attribute((unused)), int argc)
{
	if (argc > 0) {
		fprintf(stderr, "Ignoring additional arguments\n");
	}

	if (cfg->ops->open(cfg))
		return -1;

	printf(X64(016)"\n",cfg->md.device_uuid);

	return cfg->ops->close(cfg);
}

int meta_write_dev_uuid(struct format *cfg, char **argv, int argc)
{
	int err;

	if (argc > 1) {
		fprintf(stderr, "Ignoring additional arguments\n");
	}
	if (argc < 1) {
		fprintf(stderr, "Required Argument missing\n");
		exit(10);
	}

	if (cfg->ops->open(cfg))
		return -1;

	cfg->md.device_uuid = strto_u64(argv[0],NULL,16);

	err = cfg->ops->md_cpu_to_disk(cfg);
	err = cfg->ops->close(cfg) || err;
	if (err)
		fprintf(stderr, "update failed\n");

	return err;
}

void print_usage_and_exit()
{
	char **args;
	size_t i;

	printf
	    ("\nUSAGE: %s [--force] [--quiet] DEVICE FORMAT [FORMAT ARGS...] COMMAND [CMD ARGS...]\n",
	     progname);

	printf("\nFORMATS:\n");
	for (i = DRBD_V06; i < DRBD_UNKNOWN; i++) {
		printf("  %s", f_ops[i].name);
		if ((args = f_ops[i].args)) {
			while (*args) {
				printf(" %s", *args++);
			}
		}
		printf("\n");
	}

	printf("\nCOMMANDS:\n");
	for (i = 0; i < ARRAY_SIZE(cmds); i++) {
		if (!cmds[i].show_in_usage)
			continue;
		printf("  %s%s %s\n", cmds[i].name,
		       cmds[i].node_id_required ? " --node-id {val}" : "",
		       cmds[i].args ? cmds[i].args : "");
	}

	exit(20);
}

int parse_format(struct format *cfg, char **argv, int argc, int *ai)
{
	enum md_format f;

	if (argc < 1) {
		fprintf(stderr, "Format identifier missing\n");
		return -1;
	}

	for (f = DRBD_V06; f < DRBD_UNKNOWN; f++) {
		if (!strcmp(f_ops[f].name, argv[0]))
			break;
	}
	if (f == DRBD_UNKNOWN) {
		fprintf(stderr, "Unknown format '%s'.\n", argv[0]);
		return -1;
	}

	(*ai)++;

	cfg->ops = f_ops + f;
	return cfg->ops->parse(cfg, argv + 1, argc - 1, ai);
}


static enum drbd_disk_state drbd_str_disk(const char *str)
{
	/* drbd 8.4 and earlier provide "Local/Remote"
	 * drbd 9. only "Local". */
	const char *slash = strchr(str, '/');
	size_t len;
	int n;

	if (slash)
		len = slash - str;
	else
		len = strlen(str);

	for (n = 0; n < drbd_disk_state_names.size; n++) {
		if (drbd_disk_state_names.names[n] &&
		    !strncmp(str, drbd_disk_state_names.names[n], len))
			return (enum drbd_disk_state)n;
	}
	if (!strcmp(str, "Unconfigured"))
		return D_DISKLESS;

	fprintf(stderr, "Unexpected output from drbdsetup >%s<\n", str);
	exit(20);
}


int is_attached(int minor)
{
	char minor_string[7], result[40];
	char *argv[] = { "drbdsetup", "dstate", minor_string, NULL };
	int pipes[2];
	pid_t pid;
	int rr, exitcode;

	if (pipe(pipes)) {
		perror("drbdsetup pipe");
		exit(20);
	}

	snprintf(minor_string, ARRAY_SIZE(minor_string), "%d", minor);

	pid = fork();
	if (pid == -1) {
		perror("fork for drbdsetup");
		exit(20);
	}
	if (pid == 0) {
		FILE *f = freopen("/dev/null", "w", stderr);
		if (!f)
			fprintf(stderr, "freopen(/dev/null) failed\n");

		close(pipes[0]);
		dup2(pipes[1], 1);

		execvp(argv[0], argv);
		fprintf(stderr, "Can not exec drbdsetup\n");
		exit(20);
	}
	close(pipes[1]);

	rr = read(pipes[0], result, ARRAY_SIZE(result));
	close(pipes[0]);
	waitpid(pid, &exitcode, 0);
	if (WEXITSTATUS(exitcode) == 20 || WEXITSTATUS(exitcode) == 10)
		return 0; /* 20 == no module; 10 == no minor */

	if (rr < 1) {
		perror("read from drbdsetup\n");
		exit(20);
	}
	result[rr-1] = 0;

	return drbd_str_disk(result) > D_DISKLESS ? 1 : 0;
}

int meta_chk_offline_resize(struct format *cfg, char **argv, int argc)
{
	int err;

	err = cfg->ops->open(cfg);

	/* this is first, so that lk-bdev-info files are removed/updated
	 * if we find valid meta data in the expected place. */
	if (err == VALID_MD_FOUND) {
		/* create, delete or update the last known info
		 * If it is not internal meta data,
		 * remove the "last known block device" info file.
		 * Otherwise, try to load it, and,
		 * if necessary, try to update it.
		 */
		if (cfg->md_index != DRBD_MD_INDEX_FLEX_INT)
			lk_bdev_delete(cfg->minor);
		if (lk_bdev_load(cfg->minor, &cfg->lk_bd) < 0
		||  cfg->lk_bd.bd_size != cfg->bd_size
		||  cfg->lk_bd.bd_uuid != cfg->md.device_uuid)
		{
			cfg->update_lk_bdev = 1;
		}
		return cfg->ops->close(cfg);
	} else if (err == NO_VALID_MD_FOUND) {
		if (format_version(cfg) < DRBD_V08 || cfg->md_index != DRBD_MD_INDEX_FLEX_INT) {
			fprintf(stderr, "Operation only supported for >= v8 internal meta data\n");
			return -1;
		}
		fprintf(stderr, "no suitable meta data found :(\n");
		return -1; /* sorry :( */
	}
	/* VALID_MD_FOUND_AT_LAST_KNOWN_LOCATION */

	ASSERT(format_version(cfg) >= DRBD_V08);
	ASSERT(cfg->md_index == DRBD_MD_INDEX_FLEX_INT);
	ASSERT(cfg->lk_bd.bd_size);
	ASSERT(cfg->md.magic);

	return v08_move_internal_md_after_resize(cfg);
}

static bool is_day0_peer(struct format *cfg, int peer_index, int own_id)
{
	if (peer_index == own_id)
		return false;

	/* Only totally unused slots definitely contain the day0 UUID. The
	 * divergence flag means nothing without a bitmap; 9.2.20 set it there. */
	return cfg->md.peers[peer_index].bitmap_index == -1 &&
		!(cfg->md.peers[peer_index].flags & ~MDF_PEER_DIVERGENCE_BITMAP);
}

static int count_day0_uuid(struct format *cfg, int own_id, uint64_t uuid)
{
	int p, count = 0;

	for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
		if (is_day0_peer(cfg, p, own_id) &&
		    (cfg->md.peers[p].bitmap_uuid & ~UUID_PRIMARY) == uuid)
			count++;
	}
	return count;
}

/* Pick the day0 slot as drbd_day0_node_id() in the kernel does: the UUID that
 * most day0 slots hold, ignoring 0, and of equally many the older one.
 * Returns a slot with that UUID, else one at 0, else -1. */
static int day0_peer_id(struct format *cfg, int own_id)
{
	int p, count, best = -1, best_count = 0, unset = -1;
	uint64_t uuid;

	for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
		if (!is_day0_peer(cfg, p, own_id))
			continue;
		uuid = cfg->md.peers[p].bitmap_uuid & ~UUID_PRIMARY;
		if (!uuid) {
			if (unset == -1)
				unset = p;
			continue;
		}
		count = count_day0_uuid(cfg, own_id, uuid);
		if (best == -1 || count > best_count ||
		    (count == best_count &&
		     cfg->md.peers[p].bitmap_dagtag < cfg->md.peers[best].bitmap_dagtag)) {
			best = p;
			best_count = count;
		}
	}
	return best != -1 ? best : unset;
}

/* Copy bitmap slot "from" of the on-disk bitmap to slot "to", or set all bits
 * of "to" when "from" is negative. */
static void copy_bitmap_slot_pwrite(struct format *cfg, int from, int to)
{
	const unsigned int max_peers = cfg->md.max_peers;
	const size_t max_chunk = round_down(buffer_size, 4096 * max_peers);
	const size_t bitmap_bytes = ALIGN(cfg->bm_bytes, cfg->md_hard_sect_size);
	le_u32 *bm = on_disk_buffer;
	off_t bm_off = cfg->bm_offset;
	size_t bytes_left = bitmap_bytes;
	size_t chunk, i;

	/* The slots interleave word by word, see meta_cbt_dump(). */
	while (bytes_left) {
		chunk = max_chunk < bytes_left ? max_chunk : bytes_left;
		pread_or_die(cfg, on_disk_buffer, chunk, bm_off, "copy_bitmap_slot");
		for (i = 0; i + max_peers <= chunk / sizeof(*bm); i += max_peers)
			bm[i + to].le = from < 0 ? ~0U : bm[i + from].le;
		pwrite_or_die(cfg, on_disk_buffer, chunk, bm_off, "copy_bitmap_slot");
		bm_off += chunk;
		bytes_left -= chunk;
	}
}

int meta_forget_peer(struct format *cfg, char **argv, int argc)
{
	uint64_t day0_slots;
	int day0_p;
	int err;
	int to_index, from_index = -1, s;

	if (!is_v09(cfg)) {
		fprintf(stderr, "forget-peer is only supported for v09 meta data\n");
		return 10;
	}

	err = cfg->ops->open(cfg);
	if (err)
		return -1;

	if (option_node_id == cfg->md.node_id) {
		fprintf(stderr, "node-id %d is this node's own node-id, not a peer\n",
			option_node_id);
		cfg->ops->close(cfg);
		return 10;
	}

	day0_p = day0_peer_id(cfg, cfg->md.node_id);

	/* Like clear_peer_slot() in the kernel: the freed bitmap slot becomes
	 * a day0 slot, so it has to track all writes since day0.  Copy a slot
	 * that does, found while the freed one is still taken, or set all bits
	 * when there is none. */
	to_index = cfg->md.peers[option_node_id].bitmap_index;
	if (is_v09(cfg) && to_index >= 0 && (unsigned int)to_index < cfg->md.max_peers) {
		day0_slots = day0_bitmap_slots(&cfg->md);
		for (s = 0; s < (int)cfg->md.max_peers; s++) {
			if (day0_slots & (1ULL << s)) {
				from_index = s;
				break;
			}
		}
		if (from_index >= 0)
			fprintf(stderr, "Copying day0 bitmap slot %d to the freed slot %d\n",
				from_index, to_index);
		else
			fprintf(stderr, "No day0 bitmap slot to copy: setting all bits "
				"of the freed slot %d\n", to_index);
		copy_bitmap_slot_pwrite(cfg, from_index, to_index);
		if (from_index < 0)
			clear_surplus_bits(cfg);
	}

	cfg->md.peers[option_node_id].bitmap_index = -1;
	cfg->md.peers[option_node_id].flags = 0;
	if (day0_p > -1) {
		cfg->md.peers[option_node_id].bitmap_uuid = cfg->md.peers[day0_p].bitmap_uuid;
		cfg->md.peers[option_node_id].bitmap_dagtag = cfg->md.peers[day0_p].bitmap_dagtag;
	} else {
		cfg->md.peers[option_node_id].bitmap_uuid = 0;
		cfg->md.peers[option_node_id].bitmap_dagtag = 0;
	}

	cfg->ops->md_cpu_to_disk(cfg);
	err = cfg->ops->close(cfg) || err;
	if (err)
		fprintf(stderr, "update failed\n");

	return err;
}

int meta_repair_md(struct format *cfg, char **argv, int argc)
{
	int day0_p;
	uint64_t day0_uuid;
	int own_id;
	int p;
	int err;
	bool clear_own;
	bool dirty = false;
	unsigned int surplus = 0;

	err = cfg->ops->open(cfg);
	if (err == VALID_MD_FOUND_AT_LAST_KNOWN_LOCATION) {
		if (v08_move_internal_md_after_resize(cfg) == 0)
			err = cfg->ops->open(cfg);
	}
	if (err != VALID_MD_FOUND) {
		fprintf(stderr, "No valid meta data found\n");
		return -1;
	}

	if (is_v09(cfg)) {
		surplus = clear_surplus_bits(cfg);
		if (surplus)
			fprintf(stderr, "%s %u bitmap bits past the device end\n",
				dry_run ? "Found" : "Cleared", surplus);
	}

	/* Before its first attach the meta data carries no node id yet, so
	 * drbdadm passes the one from the configuration. */
	own_id = cfg->md.node_id;
	clear_own = is_v09(cfg);
	if (clear_own && option_node_id != -1) {
		if (own_id == -1) {
			own_id = option_node_id;
		} else if (own_id != option_node_id) {
			fprintf(stderr, "Node id %d of the meta data differs from --node-id=%d\n",
				own_id, option_node_id);
			clear_own = false;
		}
	}

	/* No node tracks itself. A bitmap UUID in its own slot, as written by
	 * "set-gi --node-id <self>", makes a sync source never finish a resync. */
	if (clear_own && own_id >= 0 && cfg->md.peers[own_id].bitmap_uuid) {
		fprintf(stderr, "Own peer slot %d has bitmap UUID 0x"X64(016)", expected 0\n",
			own_id, cfg->md.peers[own_id].bitmap_uuid);
		cfg->md.peers[own_id].bitmap_uuid = 0;
		cfg->md.peers[own_id].bitmap_dagtag = 0;
		dirty = true;
	}

	day0_p = day0_peer_id(cfg, own_id);
	if (day0_p >= 0 && cfg->md.peers[day0_p].bitmap_uuid) {
		day0_uuid = cfg->md.peers[day0_p].bitmap_uuid;

		for (p = 0; p < DRBD_NODE_ID_MAX; p++) {
			uint64_t bitmap_uuid = cfg->md.peers[p].bitmap_uuid;

			/* A slot at 0 gets the current UUID at the next UUID rotation. */
			if (!is_day0_peer(cfg, p, own_id) || !bitmap_uuid ||
			    (bitmap_uuid & ~UUID_PRIMARY) == (day0_uuid & ~UUID_PRIMARY))
				continue;
			fprintf(stderr, "Peer slot %d has \"day0\" UUID 0x"X64(016)", "
					"expected 0x"X64(016)"\n",
					p, bitmap_uuid, day0_uuid);
			cfg->md.peers[p].bitmap_uuid = day0_uuid;
			cfg->md.peers[p].bitmap_dagtag = cfg->md.peers[day0_p].bitmap_dagtag;
			dirty = true;
		}
	}

	if (!dry_run && dirty) {
		fprintf(stderr, "Repairing metadata\n");
		cfg->ops->md_cpu_to_disk(cfg);
	}
	err = cfg->ops->close(cfg);
	if (err) {
		fprintf(stderr, "update failed\n");
		return err;
	}

	if (dry_run && (dirty || surplus))
		return -1;

	return 0;
}

/* CALL ONLY ONCE as long as on_disk_buffer is global! */
struct format *new_cfg()
{
	int err;
	struct format *cfg;

	errno = 0;
	pagesize = sysconf(_SC_PAGESIZE);
	if (errno) {
		perror("could not determine pagesize");
		exit(20);
	}
	cfg = calloc(1, sizeof(struct format));
	if (!cfg) {
		fprintf(stderr, "could not calloc() cfg\n");
		exit(20);
	}
	err = posix_memalign(&on_disk_buffer, pagesize, ALIGN(buffer_size, pagesize));
	if (err) {
		fprintf(stderr, "could not posix_memalign() on_disk_buffer\n");
		exit(20);
	}
	return cfg;
}

static enum initialize_bitmap_mode check_ibm_arg(const char *arg)
{
	const char * const initialize_bitmap_mode_names[] = {
		[IBM_ZEROOUT] = "automatic",
		[IBM_ZEROOUT_IOCTL_ONLY] = "zeroout",
		[IBM_ZEROOUT_PWRITE] = "pwrite",
		[IBM_SET_ALL] = "set-all",
		[IBM_SKIP] = "skip",
	};
	enum initialize_bitmap_mode i;
	char *sep = " |";

	for (i = IBM_ZEROOUT; i <= IBM_SKIP; i++) {
		if (0==strcmp(arg, initialize_bitmap_mode_names[i]))
			return i;
	}
	fprintf(stderr, "invalid initialize-bitmap mode \"%s\", should be one of", arg);
	for (i = IBM_ZEROOUT; i <= IBM_SKIP; i++)
		fprintf(stderr, "%c%s", sep[i != IBM_ZEROOUT], initialize_bitmap_mode_names[i]);
	fprintf(stderr, "\n");
	exit(10);
}

static uint64_t node_mask_from_arg(const char *arg)
{
	uint64_t result = 0;
	long long tmp = 0;
	int base = 10;
	char *endptr;

	/* If it starts with 0x, we take it as a mask given in hex.
	 * Otherwise, it is a comma separated list of node ids.
	 *
	 * Is an explicit zero node mask useful?  Technically, it is valid.
	 * Because, well, that's been the default...
	 */
	if (!arg)
		return 0;

	if (arg[0] == '0' && arg[1] == 'x') {
		base = 16;
		arg += 2;
	}

	for (;;) {
		tmp = strtoll(arg, &endptr, base);
		if (base == 16)
			result = tmp;
		else if (0 <= tmp && tmp < DRBD_NODE_ID_MAX)
			result |= 1ULL<<tmp;
		else
			break;

		if (endptr[0] == '\0')
			return result;

		if (endptr[0] != ',' || base != 10)
			break;

		arg = endptr + 1;
		continue;
	}

	fprintf(stderr, "invalid node list / mask value '%s'\n", arg);
	exit(10);
}

static void require_v09_create_md_option(bool option_set, const char *option_name,
					  struct format *cfg)
{
	if (!option_set)
		return;
	if (command->function != &meta_create_md) {
		fprintf(stderr, "The --%s option is only allowed with create-md\n", option_name);
		exit(10);
	}
	if (!is_v09(cfg)) {
		fprintf(stderr, "--%s is not supported with '%s'\n", option_name, cfg->ops->name);
		exit(10);
	}
}

int main(int argc, char **argv)
{
	struct format *cfg;
	size_t i;
	int ai, rv;
	bool minor_attached = false;

	if (argv == NULL || argc < 1) {
		fputs("drbdmeta: Nonexistent or empty arguments array, aborting.\n", stderr);
		abort();
	}

	initialize_logging();

#if 1
	if (sizeof(struct md_on_disk_07) != 4096) {
		fprintf(stderr, "Where did you get this broken build!?\n"
				"sizeof(md_on_disk_07) == %lu, should be 4096\n",
				(unsigned long)sizeof(struct md_on_disk_07));
		exit(111);
	}
	if (sizeof(struct md_on_disk_08) != 4096) {
		fprintf(stderr, "Where did you get this broken build!?\n"
				"sizeof(md_on_disk_08) == %lu, should be 4096\n",
				(unsigned long)sizeof(struct md_on_disk_08));
		exit(111);
	}
	if (sizeof(struct meta_data_on_disk_9) != 4096) {
		fprintf(stderr, "Where did you get this broken build!?\n"
				"sizeof(meta_data_on_disk_9) == %lu, should be 4096\n",
				(unsigned long)sizeof(struct meta_data_on_disk_9));
		exit(111);
	}
#if 0
	printf("v07: al_offset: %u\n", (int)&(((struct md_on_disk_07*)0)->al_offset));
	printf("v07: bm_offset: %u\n", (int)&(((struct md_on_disk_07*)0)->bm_offset));
	printf("v08: al_offset: %u\n", (int)&(((struct md_on_disk_08*)0)->al_offset));
	printf("v08: bm_offset: %u\n", (int)&(((struct md_on_disk_08*)0)->bm_offset));
	exit(0);
#endif
#endif

	if ((progname = strrchr(argv[0], '/'))) {
		argv[0] = ++progname;
	} else {
		progname = argv[0];
	}

	if (argc < 4)
		print_usage_and_exit();

	/* so dump_md can write a nice header */
	global_argc = argc;
	global_argv = argv;

	/* Check for options (e.g. --force) */
	while (1) {
	    int c = getopt_long(argc, argv, make_optstring(metaopt), metaopt, 0);

	    if (c == -1)
		break;

	    switch (c) {
	    case 0:
		break;
	    case 'f':
		force = 1;
		break;
	    case 'q':
		quiet = 1;
		break;
	    case 'v':
		verbose++;
		break;
	    case 'p':
		    option_peer_max_bio_size = m_strtoll(optarg, 1);
		    if (option_peer_max_bio_size < 0 ||
			option_peer_max_bio_size > 1024 * 1024) {
			    fprintf(stderr, "peer-max-bio-size out of range (0...1M)\n");
			    exit(10);
		    }
		    break;
	    case 'i':
		    option_node_id = m_strtoll(optarg, 1);
		    if (option_node_id < 0 || option_node_id > (DRBD_PEERS_MAX - 1)) {
			    fprintf(stderr, "node-id out of range (0...%d)\n", DRBD_PEERS_MAX - 1);
			    exit(10);
		    }
		    break;
	    case 'o':
		    if (strcmp(optarg, "auto") == 0)
			option_output_fmt = DUMP_AUTO;
		    else if (strcmp(optarg, "hex") == 0)
			option_output_fmt = DUMP_HEX;
		    else if (strcmp(optarg, "bin") == 0)
			option_output_fmt = DUMP_BINARY;
		    else if (strcmp(optarg, "json") == 0)
			option_output_fmt = DUMP_JSON;
		    else {
			    fprintf(stderr, "Unknown output format '%s'\n", optarg);
			    exit(10);
		    }
		    option_output_fmt_seen = true;
		    break;
	    case 's':
		    option_al_stripes = m_strtoll(optarg, 1);
		    option_al_stripes_used = 1;
		    break;
	    case 'z':
		    option_al_stripe_size_4k = m_strtoll(optarg, 'k')/4;
		    option_al_stripes_used = 1;
		    break;
	    case 'Z':
		    option_effective_size = m_strtoll(optarg, 's');
		    break;
	    case 'D':
		    option_diskful_peer_mask = node_mask_from_arg(optarg);
		    break;
	    case 'b':
		    option_initialize_bitmap_mode = check_ibm_arg(optarg);
		    option_initialize_bitmap_mode_seen = true;
		    break;
	    case 'B':
		    option_bm_block_size_str = optarg;
		    option_bm_block_size = m_strtoll(optarg, '1') ?: DEFAULT_BM_BLOCK_SIZE;
		    break;
	    case OPT_INITIAL_CURRENT_UUID:
		option_initial_current_uuid = optarg;
		break;
	    case OPT_CONSISTENT:
		option_consistent = true;
		break;
	    case OPT_UPTODATE:
		option_uptodate = true;
		break;
	    case OPT_PEERS_OUTDATED:
		option_peers_outdated = true;
		break;
	    case OPT_ROTATE_UUIDS:
		option_rotate_uuids = true;
		break;
	    case OPT_VAR_LIB_DRBD:
		drbd_lib_dir_override = optarg;
		break;
	    case OPT_PEERS:
		option_peer_mask = node_mask_from_arg(optarg);
		break;
	    case OPT_BITMAP_SLOTS:
		option_slot_mask = node_mask_from_arg(optarg);
		break;
	    case OPT_MAX_PEERS:
		option_max_peers = m_strtoll(optarg, 1);
		if (option_max_peers < 1 || option_max_peers > DRBD_PEERS_MAX) {
			fprintf(stderr, "--max-peers: out of range (1 to %d)\n",
				DRBD_PEERS_MAX);
			exit(20);
		}
		break;
	    case OPT_START_OFFSET:
		option_start_offset = m_strtoll(optarg, 1);
		break;
	    case OPT_MAX_EXTENTS:
		option_max_extents = m_strtoll(optarg, 1);
		break;
	    case OPT_MODE:
		if (!strcmp(optarg, "dirty"))
			option_cbt_dump_mode = CBT_DUMP_MODE_DIRTY;
		else if (!strcmp(optarg, "zero"))
			option_cbt_dump_mode = CBT_DUMP_MODE_ZERO;
		else {
			fprintf(stderr, "--mode: dirty or zero, not \"%s\"\n", optarg);
			exit(20);
		}
		break;
	    case OPT_THIN_DUMP:
		option_thin_dump = optarg;
		break;
	    case OPT_DATA_DEVICE:
		option_data_device = optarg;
		break;
	    default:
		print_usage_and_exit();
		break;
	    }
	}

	// Next argument to process is specified by optind...
	ai = optind;

	cfg = new_cfg();
	cfg->drbd_dev_name = argv[ai++];

	if (parse_format(cfg, argv + ai, argc - ai, &ai)) {
		/* parse has already printed some error message */
		exit(20);
	}

	if (ai >= argc) {
		fprintf(stderr, "command missing\n");
		exit(20);
	}

	for (i = 0; i < ARRAY_SIZE(cmds); i++) {
		if (!strcmp(cmds[i].name, argv[ai])) {
			command = cmds + i;
			break;
		}
	}
	if (command == NULL) {
		fprintf(stderr, "Unknown command '%s'.\n", argv[ai]);
		exit(20);
	}
	ai++;

	/*
	 * Command "repair-md" does not modify the metadata if
	 * --tentative/--dry-run is given.
	 */
	if (command->function == &meta_repair_md && dry_run)
		command->modifies_md = 0;

	/* does exit() unless we acquired the lock.
	 * unlock happens implicitly when the process dies,
	 * but may be requested implicitly
	 */
	if (strcmp(cfg->drbd_dev_name, "-")) {
		cfg->minor = dt_minor_of_dev(cfg->drbd_dev_name);
		if (cfg->minor < 0) {
			fprintf(stderr, "Cannot determine minor device number of "
					"drbd device '%s'",
				cfg->drbd_dev_name);
			exit(20);
		}
		cfg->lock_fd = dt_lock_drbd(cfg->minor);

		/* check whether this is in use */
		minor_attached = is_attached(cfg->minor);
		if (minor_attached && command->modifies_md) {
			fprintf(stderr, "Device '%s' is configured!\n",
				cfg->drbd_dev_name);
			exit(20);
		}
	} else {
		cfg->minor = -1;
		cfg->lock_fd = -1;
	}

	if (option_output_fmt_seen &&
	    command->function != &meta_dump_superblock) {
		fprintf(stderr, "The -o|--output-format option is only allowed with dump-superblock\n");
		exit(10);
	}

	if (option_peer_max_bio_size &&
	    command->function != &meta_create_md) {
		fprintf(stderr, "The --peer-max-bio-size option is only allowed with create-md\n");
		exit(10);
	}

	if (option_bm_block_size) {
		if (command->function != &meta_create_md &&
		    command->function != &meta_convert_dump) {
			/* TODO: restore-md */
			fprintf(stderr, "The --bitmap-block-size option is only allowed with create-md and convert-dump\n");
			exit(10);
		}
		if (!is_v09(cfg)) {
			fprintf(stderr,
			    "bitmap-block-size not supported with '%s'\n",
			    cfg->ops->name);
			exit(10);
		}
		if (!is_power_of_2(option_bm_block_size) ||
		    option_bm_block_size < BM_BLOCK_SIZE_MIN ||
		    option_bm_block_size > BM_BLOCK_SIZE_MAX) {
			fprintf(stderr,
			    "bitmap-block-size must be a power of 2 within [4k .. 1M], not '%s'\n",
			    option_bm_block_size_str);
			exit(10);
		}
	}

	if (option_al_stripes_used &&
	    command->function != &meta_create_md &&
	    command->function != &meta_restore_md) {
		fprintf(stderr, "The --al-stripe* options are only allowed with create-md and restore-md\n");
		exit(10);
	}

	if (option_effective_size &&
	    command->function != &meta_create_md) {
		fprintf(stderr, "The -Z|--effective-size option is only allowed with create-md\n");
		exit(10);
	}

	if (option_diskful_peer_mask &&
	    command->function != &meta_create_md) {
		fprintf(stderr, "The -D|--diskful-peers option is only allowed with create-md\n");
		exit(10);
	}

	if (option_peer_mask &&
	    command->function != &meta_create_md &&
	    command->function != &meta_restore_md &&
	    command->function != &meta_convert_dump) {
		fprintf(stderr, "The --peers option is only allowed with create-md, restore-md and convert-dump\n");
		exit(10);
	}

	if (option_slot_mask &&
	    command->function != &meta_create_md &&
	    command->function != &meta_convert_dump) {
		fprintf(stderr, "The --bitmap-slots option is only allowed with create-md and convert-dump\n");
		exit(10);
	}

	if (option_max_peers != -1 &&
	    command->function != &meta_restore_md) {
		fprintf(stderr, "The --max-peers option is only allowed with restore-md\n");
		exit(10);
	}

	if (option_peer_mask && option_max_peers == -1 &&
	    command->function == &meta_restore_md) {
		fprintf(stderr, "restore-md: --peers says which bitmap slots to keep when\n"
			"--max-peers drops some.  Without it there is nothing to choose\n");
		exit(10);
	}

	if (option_peer_mask && option_slot_mask) {
		fprintf(stderr, "Name either peers or bitmap slots to keep, not both\n");
		exit(10);
	}

	/* The first one is `!!(char*)`; the other are simple bool flags */
	require_v09_create_md_option(!!option_initial_current_uuid, "initial-current-uuid", cfg);
	require_v09_create_md_option(option_consistent, "consistent", cfg);
	require_v09_create_md_option(option_uptodate, "uptodate", cfg);
	require_v09_create_md_option(option_peers_outdated, "peers-outdated", cfg);
	require_v09_create_md_option(option_rotate_uuids, "rotate-uuids", cfg);

	/* at some point I'd like to go for this: (16*1024*1024/4) */
	if ((uint64_t)option_al_stripes * option_al_stripe_size_4k > (buffer_size/4096)) {
		    fprintf(stderr, "invalid (too large) al-stripe* settings\n");
		    exit(10);
	}
	if (option_al_stripes * option_al_stripe_size_4k < 32/4) {
		    fprintf(stderr, "invalid (too small) al-stripe* settings\n");
		    exit(10);
	}

	if (option_node_id != -1 && !command->node_id_required && !command->node_id_optional) {
		fprintf(stderr, "The %s command does not accept the --node-id option\n",
			command->name);
		exit(10);
	}

	/* Hope this is sufficcient for backward compat */
	if (!is_v09(cfg) && command->node_id_required) {
		if (option_node_id == -1)
			option_node_id = 0;
		else if (option_node_id != 0)
			fprintf(stderr, "Not v09, implicitly set --node-id = 0\n");
	}

	if (option_node_id == -1 && command->node_id_required) {
		fprintf(stderr, "The %s command requires the --node-id option\n",
			command->name);
		exit(10);
	}

	rv = command->function(cfg, argv + ai, argc - ai);
	if (minor_attached)
		fprintf(stderr, "# Output might be stale, since minor %d is attached\n", cfg->minor);
	if (quiet_suppressed)
		fprintf(stderr, "# --force --quiet: %d confirmation(s) suppressed and auto-confirmed\n",
			quiet_suppressed);

	return rv;
	/* and if we want an explicit free,
	 * this would be the place for it.
	 * free(cfg->md_device_name), free(cfg) ...
	 */
}
