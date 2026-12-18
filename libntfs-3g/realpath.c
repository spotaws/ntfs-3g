/*
 * realpath.c - realpath() aware of device mapper
 * Originated from the util-linux project.
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#ifdef HAVE_SYS_STAT_H
#include <sys/stat.h>
#endif

#ifdef HAVE_LIMITS_H
#include <limits.h>
#endif
#ifdef HAVE_CTYPE_H
#include <ctype.h>
#endif

#include "param.h"
#include "realpath.h"

/* If there is no realpath() on the system, provide a dummy one. */
#ifndef HAVE_REALPATH
char *ntfs_realpath(const char *path, char *resolved_path)
{
       strncpy(resolved_path, path, PATH_MAX);
       resolved_path[PATH_MAX] = '\0';
       return resolved_path;
}
#endif


#ifdef linux

#ifndef NTFS_SYSFS_BLOCK
#define NTFS_SYSFS_BLOCK "/sys/block"
#endif
#ifndef NTFS_DEV_MAPPER
#define NTFS_DEV_MAPPER "/dev/mapper"
#endif

/*
 *     Mangle a device mapper name the way libdevmapper and udev do
 *
 *     The kernel (sysfs) holds the raw name, but the node in /dev/mapper
 *     is named with every character outside [A-Za-z0-9#+-.:=@_] (and
 *     the backslash) encoded as \xNN, which affects all non-ASCII names.
 *     Return the length of the mangled name, or 0 if it does not fit.
 */
static size_t mangle_dm_name(const char *name, char *out, size_t size)
{
	static const char hex[] = "0123456789abcdef";
	const unsigned char *s;
	size_t len;

	len = 0;
	for (s = (const unsigned char*)name; *s; s++) {
		if ((*s < 128 && isalnum(*s)) || strchr("#+-.:=@_", *s)) {
			if (len + 1 >= size)
				return 0;
			out[len++] = *s;
		} else {
			if (len + 4 >= size)
				return 0;
			out[len++] = '\\';
			out[len++] = 'x';
			out[len++] = hex[*s >> 4];
			out[len++] = hex[*s & 15];
		}
	}
	out[len] = '\0';
	return (len);
}

/*
 *     Check whether a /dev/mapper/<name> candidate exists and
 *     designates the same device as "dev" (the resolved /dev/dm-N)
 */
static int is_same_device(const char *candidate, const char *dev)
{
	char resolved[PATH_MAX + 1];
	struct stat st1;
	struct stat st2;
	int same;

	same = 0;
	if (ntfs_realpath(candidate, resolved)) {
		if (!strcmp(resolved, dev))
			same = 1;
		else if (!stat(resolved, &st1) && !stat(dev, &st2) && S_ISBLK(st1.st_mode) && S_ISBLK(st2.st_mode) && (st1.st_rdev == st2.st_rdev))
			same = 1;
	}
	return (same);
}

/*
 * Converts private "dm-N" names to "/dev/mapper/<name>"
 *
 * Since 2.6.29 (patch 784aae735d9b0bba3f8b9faef4c8b30df3bf0128) kernel sysfs
 * provides the real DM device names in /sys/block/<ptname>/dm/name
 *
 * The name in sysfs is not necessarily the one used in /dev/mapper (see
 * mangle_dm_name()), so the result is only used if it designates the
 * same device as "canonical" (already resolved). Otherwise NULL is
 * returned and the caller keeps "canonical", which is a valid path.
 */
static char *
canonicalize_dm_name(const char *ptname, char *canonical)
{
	FILE	*f;
	size_t	sz;
	char	name[MAPPERNAMELTH + 16];
	char    mangled[4*sizeof(name)];
	char    path[sizeof(mangled) + 32];
	char	*res = NULL;

	snprintf(path, sizeof(path), NTFS_SYSFS_BLOCK "/%s/dm/name", ptname);
	if (!(f = fopen(path, "r")))
		return NULL;

	/* read "<name>\n" from sysfs */
	if (fgets(name, sizeof(name), f) && (sz = strlen(name)) > 1) {
		name[sz - 1] = '\0';
		snprintf(path, sizeof(path), NTFS_DEV_MAPPER "/%s", name);
		if (strlen(path) <= PATH_MAX && is_same_device(path, canonical)) {
			res = strcpy(canonical, path);
		} else if (mangle_dm_name(name, mangled, sizeof(mangled))) {
			snprintf(path, sizeof(path), NTFS_DEV_MAPPER "/%s", mangled);
			if (strlen(path) <= PATH_MAX && is_same_device(path, canonical))
				res = strcpy(canonical, path);
		}
	}
	fclose(f);
	return res;
}

/*
 *		Canonicalize a device path
 *
 *	Workaround from "basinilya" for fixing device mapper paths.
 *
 *  Background (Phillip Susi, 2011-04-09)
 *	- ntfs-3g canonicalizes the device name so that if you mount with
 *	  /dev/mapper/foo, the device name listed in mtab is /dev/dm-n,
 *	  so you can not umount /dev/mapper/foo
 *	- umount won't even recognize and translate /dev/dm-n to the mount
 *	  point, apparently because of the '-' involved. Editing mtab and
 *	  removing the '-' allows you to umount /dev/dmn successfully.
 *
 *	This code restores the devmapper name after canonicalization,
 *	until a proper fix is implemented.
 */

char *ntfs_realpath_canonicalize(const char *path, char *canonical)
{
	char *p;

	if (path == NULL)
		return NULL;

	if (!ntfs_realpath(path, canonical))
		return NULL;

	p = strrchr(canonical, '/');
	if (p && strncmp(p, "/dm-", 4) == 0 && isdigit(*(p + 4))) {
		p = canonicalize_dm_name(p+1, canonical);
		if (p)
			return p;
	}

	return canonical;
}

#endif
