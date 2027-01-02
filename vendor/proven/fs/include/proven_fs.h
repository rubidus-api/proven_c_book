/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_FS_UMBRELLA_H
#define PROVEN_FS_UMBRELLA_H

/**
 * @file proven_fs.h
 * @brief Umbrella header for proven_fs: freestanding path utilities and hosted filesystem PAL.
 */

#include "proven/path.h"

#ifndef PROVEN_FREESTANDING
#include "proven/fs.h"
#include "proven/fs_scope.h"
#include "proven/fs_walk.h"
#include "proven/fs_ops.h"
#include "proven/fs_watch.h"
#endif

#endif /* PROVEN_FS_UMBRELLA_H */
