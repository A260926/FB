import {execute} from './checks.mjs';
await import('../test/multi-group.test.mjs');
await execute(["memberships", "edit-selection", "membership-update", "filter-sort", "collapse-virtual", "legacy"]);
