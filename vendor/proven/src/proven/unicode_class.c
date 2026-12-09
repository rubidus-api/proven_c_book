/* SPDX-License-Identifier: MIT */
#include "proven/unicode.h"
#define UNI_CLASSES
#include "unicode_tables.h"
#include "unicode_set.h"

_Static_assert(UNI_VERSION_MAJOR == PROVEN_UNICODE_VERSION_MAJOR && UNI_VERSION_MINOR == PROVEN_UNICODE_VERSION_MINOR &&
               UNI_VERSION_UPDATE == PROVEN_UNICODE_VERSION_UPDATE, "unicode.h names the tables' version");

bool proven_cp_is_alphabetic(proven_u32 cp) { return uni_in(&uni_alphabetic, cp); }
bool proven_cp_is_uppercase(proven_u32 cp) { return uni_in(&uni_uppercase, cp); }
bool proven_cp_is_lowercase(proven_u32 cp) { return uni_in(&uni_lowercase, cp); }
bool proven_cp_is_whitespace(proven_u32 cp) { return uni_in_ranges(uni_white_space, sizeof uni_white_space / sizeof uni_white_space[0], cp); }
bool proven_cp_is_decimal(proven_u32 cp) { return uni_in_ranges(uni_decimal, sizeof uni_decimal / sizeof uni_decimal[0], cp); }
bool proven_cp_is_id_start(proven_u32 cp) { return uni_in(&uni_xid_start, cp); }
bool proven_cp_is_id_continue(proven_u32 cp) { return uni_in(&uni_xid_continue, cp); }
