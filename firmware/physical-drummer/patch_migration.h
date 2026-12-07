#ifndef PD_PATCH_MIGRATION_H
#define PD_PATCH_MIGRATION_H

#include "patch_manager.h"

/* Bring a patch read from the store up to PD_PATCH_VERSION.
 * Returns 0 = ok (possibly migrated in place), -1 = reject the patch
 * (bad magic, or a version newer than this firmware understands).
 * Range cleaning (clamping controls and geometry) is the manager's
 * job after migration; this step only reshapes the data. */
int patch_migrate(PDPatch *p);

#endif
