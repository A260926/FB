/**
 * jsPanel - tab docking extension
 *
 * Groups several existing jsPanels into one tab group. A group owns a single
 * floating rectangle: every member is rendered at that rectangle and only the
 * active member is visible. Panels are never re-created, so their DOM nodes,
 * form values and event listeners are preserved.
 *
 * Public API:
 *   jsPanel.tabs.join(panel, target)
 *   jsPanel.tabs.activate(panel)
 *   jsPanel.tabs.detach(panel)
 */

import {jsPanel} from '../../jspanel.js';

if (!jsPanel.tabs) {
    const TAB_HEIGHT = 26;

    // group membership, per panel: {group, originalRect, originals, listeners, closedCallback}
    const panelState = new WeakMap();
    // panels that were the last member of a group keep the rectangle they had
    // before joining so a later detach() can still restore it
    const pendingOriginalRect = new WeakMap();
    const groups = new Set();
    let groupCounter = 0;

    const resolve = value => (typeof value === 'string' ? document.getElementById(value) : value);
    const isPanel = value => !!value && value.nodeType === 1 && typeof value.classList !== 'undefined' && value.classList.contains('jsPanel');
    const isPresent = panel => isPanel(panel) && panel.isConnected;
    const isNormalized = panel => isPresent(panel) && panel.status === 'normalized';
    const groupOf = panel => {
        const state = panelState.get(panel);
        return state ? state.group : null;
    };
    const panelRect = panel => {
        const styles = window.getComputedStyle(panel);
        return {
            left: parseFloat(styles.left) || 0,
            top: parseFloat(styles.top) || 0,
            width: parseFloat(styles.width) || 0,
            height: parseFloat(styles.height) || 0,
        };
    };
    const applyRect = (panel, rect) => {
        panel.style.left = `${rect.left}px`;
        panel.style.top = `${rect.top}px`;
        panel.style.width = `${rect.width}px`;
        panel.style.height = `${rect.height}px`;
    };
    const cacheRect = (panel, rect) => {
        panel.currentData.width = `${rect.width}px`;
        panel.currentData.height = `${rect.height}px`;
        panel.currentData.left = `${rect.left}px`;
        panel.currentData.top = `${rect.top}px`;
    };
    const hasDockRelation = panel => !!panel.dockedTo || (panel.slaves && panel.slaves.size > 0);

    // A panel's pre-group floating rectangle. When a group dissolved, the
    // survivor's captured rectangle is kept in pendingOriginalRect and must
    // survive a later re-join, otherwise group geometry would leak into it.
    const takeOriginalRect = panel => {
        const pending = pendingOriginalRect.get(panel);
        pendingOriginalRect.delete(panel);
        return pending ? Object.assign({}, pending) : panelRect(panel);
    };

    function positionTabbar(group) {
        const tabbar = group.tabbar;
        if (!tabbar) {
            return;
        }
        if (group.status === 'minimized') {
            tabbar.style.display = 'none';
            return;
        }
        const rect = group.status === 'maximized' && group.maxRect ? group.maxRect : group.rect;
        // The tabbar shares the panel's containing block, so the panel rect is
        // used directly (computed left/top are already relative to it).
        let top = rect.top - TAB_HEIGHT;
        if (top < 0) {
            // No room above (typically a maximized group): sit below the header
            // so the panel controls stay clickable.
            const header = group.active && group.active.header ? group.active.header : null;
            top = rect.top + (header ? Math.ceil(header.getBoundingClientRect().height) : 40);
        }
        tabbar.style.display = 'flex';
        tabbar.style.left = `${rect.left}px`;
        tabbar.style.top = `${top}px`;
        tabbar.style.width = `${rect.width}px`;
        const zIndex = parseInt(group.active && group.active.style.zIndex, 10);
        tabbar.style.zIndex = String((Number.isFinite(zIndex) ? zIndex : 100) + 1);
    }

    function tabLabel(panel) {
        const title = panel.headertitle && panel.headertitle.textContent ? panel.headertitle.textContent.trim() : '';
        if (title) {
            return title;
        }
        return String(panel.options.headerTitle || panel.id);
    }

    function renderTabbar(group) {
        const tabbar = group.tabbar;
        if (!tabbar) {
            return;
        }
        tabbar.textContent = '';
        group.members.forEach(member => {
            const tab = document.createElement('div');
            tab.className = 'jsPanel-tab';
            tab.dataset.panelId = member.id;
            tab.textContent = tabLabel(member);
            tab.style.cssText =
                'box-sizing:border-box;padding:2px 8px;max-width:180px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;' +
                'border:1px solid #888;border-bottom:none;border-radius:3px 3px 0 0;background:#e6e6e6;color:#333;' +
                'font:12px/18px sans-serif;cursor:pointer;user-select:none;';
            tab.addEventListener('click', event => {
                event.preventDefault();
                event.stopPropagation();
                const state = panelState.get(member);
                if (state && state.group === group && !group.collapsed && group.status !== 'minimized') {
                    activateMember(group, member);
                }
            });
            tabbar.append(tab);
        });
        syncTabbar(group);
    }

    function syncTabbar(group) {
        if (!group.tabbar) {
            return;
        }
        group.tabbar.querySelectorAll('.jsPanel-tab').forEach(tab => {
            const active = group.active && tab.dataset.panelId === group.active.id;
            tab.classList.toggle('jsPanel-tab-active', !!active);
            tab.style.background = active ? '#ffffff' : '#e6e6e6';
            tab.style.fontWeight = active ? 'bold' : 'normal';
        });
    }

    function ensureTabbar(group) {
        if (group.tabbar) {
            return group.tabbar;
        }
        const parent = group.members[0].parentElement;
        const tabbar = document.createElement('div');
        tabbar.className = 'jsPanel-tabbar';
        tabbar.style.cssText =
            'position:' +
            (group.isWindow ? 'fixed' : 'absolute') +
            ';display:flex;align-items:flex-end;gap:2px;height:' +
            TAB_HEIGHT +
            'px;overflow:hidden;pointer-events:auto;';
        parent.append(tabbar);
        group.tabbar = tabbar;
        renderTabbar(group);
        positionTabbar(group);
        return tabbar;
    }

    function removeTabbar(group) {
        if (group.tabbar && group.tabbar.parentElement) {
            group.tabbar.parentElement.removeChild(group.tabbar);
        }
        group.tabbar = null;
    }

    function setControls(panel, status) {
        if (status === 'maximized') {
            panel.setControls(['.jsPanel-btn-maximize']);
        } else {
            panel.setControls(['.jsPanel-btn-normalize']);
        }
    }

    /**
     * Render all members at the group rectangle. Only the active member is
     * visible; inactive members keep their own DOM/styles untouched apart from
     * being hidden.
     */
    function applyGroupRect(group) {
        const active = group.active;
        group.members.forEach(member => {
            if (group.status === 'normalized') {
                member.status = 'normalized';
                if (member === active) {
                    member.style.display = '';
                    applyRect(member, group.rect);
                    cacheRect(member, group.rect);
                    setControls(member, 'normalized');
                } else {
                    member.style.display = 'none';
                }
            } else if (group.status === 'maximized') {
                member.status = 'maximized';
                if (member === active) {
                    member.style.display = '';
                    if (group.maxRect) {
                        applyRect(member, group.maxRect);
                    }
                    setControls(member, 'maximized');
                } else {
                    member.style.display = 'none';
                }
                cacheRect(member, group.rect);
            } else {
                member.status = 'minimized';
                member.style.display = 'none';
            }
        });
        positionTabbar(group);
        syncTabbar(group);
    }

    function activateMember(group, member) {
        if (group.collapsed || group.members.indexOf(member) < 0) {
            return false;
        }
        const previous = group.active;
        group.active = member;

        if (group.status === 'minimized') {
            // Switching pages of a minimized group must not make the group visible.
            if (previous && previous !== member) {
                previous.style.display = 'none';
            }
            member.style.display = 'none';
            member.status = 'minimized';
            group.minimizedPanel = member;
            syncTabbar(group);
            positionTabbar(group);
            return true;
        }

        if (previous && previous !== member) {
            previous.style.display = 'none';
        }
        member.style.display = '';
        if (group.status === 'maximized') {
            member.status = 'maximized';
            if (group.maxRect) {
                applyRect(member, group.maxRect);
            }
            cacheRect(member, group.rect);
            setControls(member, 'maximized');
        } else {
            group.status = 'normalized';
            member.status = 'normalized';
            applyRect(member, group.rect);
            cacheRect(member, group.rect);
            setControls(member, 'normalized');
        }
        member.front();
        syncTabbar(group);
        positionTabbar(group);
        return true;
    }

    function updateGroupRectFromPanel(group, panel) {
        if (group.collapsed || group.status !== 'normalized') {
            return;
        }
        group.rect = panelRect(panel);
        const active = group.active;
        if (active) {
            cacheRect(active, group.rect);
        }
        // Keep every member's status and visibility in sync with the group.
        applyGroupRect(group);
    }

    function resizeGroup(group, params) {
        let size = {width: `${group.rect.width}px`, height: `${group.rect.height}px`};
        let updateCache = true;
        let callback = false;
        params.forEach(value => {
            if (typeof value === 'string') {
                size = value;
            } else if (typeof value === 'object') {
                size = Object.assign(size, value);
            } else if (typeof value === 'boolean') {
                updateCache = value;
            } else if (typeof value === 'function') {
                callback = value;
            }
        });
        const representative = group.minimizedPanel || group.active;
        const values = jsPanel.pOsize(representative, size);
        group.rect.width = parseFloat(values.width);
        group.rect.height = parseFloat(values.height);
        if (group.status === 'minimized') {
            // Keep the minimized group hidden; only the stored normal rect
            // changes, so a later normalize restores the new size.
            cacheRect(representative, group.rect);
            if (callback) {
                callback.call(representative, representative, representative);
            }
            return representative;
        }
        const active = group.active;
        if (group.status === 'maximized') {
            group.status = 'normalized';
            group.maxRect = null;
        }
        if (group.status === 'normalized') {
            applyGroupRect(group);
        }
        if (updateCache) {
            cacheRect(active, group.rect);
        }
        if (typeof active.calcSizeFactors === 'function') {
            active.calcSizeFactors();
        }
        if (callback) {
            callback.call(active, active, active);
        }
        return active;
    }

    function repositionGroup(group, params) {
        const active = group.active;
        const state = panelState.get(active);
        if (!state) {
            return active;
        }
        const hasPosition = params.some(value => typeof value === 'string' || typeof value === 'object');
        if (group.status === 'minimized') {
            // Position the hidden representative at the stored group rect first
            // so the native engine computes offsets from a sane baseline, then
            // capture the result and hide it again.
            const representative = group.minimizedPanel || active;
            applyRect(representative, group.rect);
            if (hasPosition) {
                state.originals.reposition.apply(representative, params);
                const styles = window.getComputedStyle(representative);
                group.rect.left = parseFloat(styles.left) || 0;
                group.rect.top = parseFloat(styles.top) || 0;
                cacheRect(representative, group.rect);
            }
            representative.style.left = '-9999px';
            return representative;
        }
        if (group.status === 'maximized') {
            group.status = 'normalized';
            group.maxRect = null;
        }
        if (hasPosition) {
            state.originals.reposition.apply(active, params);
        }
        if (group.status === 'normalized') {
            const styles = window.getComputedStyle(active);
            group.rect.left = parseFloat(styles.left) || 0;
            group.rect.top = parseFloat(styles.top) || 0;
            group.rect.width = parseFloat(styles.width) || group.rect.width;
            group.rect.height = parseFloat(styles.height) || group.rect.height;
            cacheRect(active, group.rect);
            applyGroupRect(group);
        }
        return active;
    }

    function minimizeGroup(group, callback) {
        if (group.status === 'minimized') {
            return group.active;
        }
        const active = group.active;
        const state = panelState.get(active);
        group.statusBefore = group.status;
        // Native minimize operates on the visible representative. Its own
        // onbeforeminimize callback can still veto the action.
        group.members.forEach(member => {
            if (member !== active) {
                member.style.display = 'none';
            }
        });
        active.style.display = '';
        state.originals.minimize.call(active, callback);
        if (active.status !== 'minimized') {
            applyGroupRect(group);
            return active;
        }
        group.status = 'minimized';
        group.minimizedPanel = active;
        group.members.forEach(member => {
            member.status = 'minimized';
            member.style.display = 'none';
            // currentData stays at the last normal group rect for normalize().
            cacheRect(member, group.rect);
        });
        positionTabbar(group);
        syncTabbar(group);
        return active;
    }

    function maximizeGroup(group, callback) {
        const active = group.active;
        const state = panelState.get(active);
        group.statusBefore = group.status;
        // Restore the shared group rectangle before the native maximize reads
        // currentData to compute the maximized box.
        if (group.status === 'normalized') {
            cacheRect(active, group.rect);
        }
        group.members.forEach(member => {
            if (member !== active) {
                member.style.display = 'none';
            }
        });
        active.style.display = '';
        state.originals.maximize.call(active, callback);
        if (active.status !== 'maximized') {
            applyGroupRect(group);
            return active;
        }
        group.status = 'maximized';
        group.minimizedPanel = null;
        group.maxRect = {left: parseFloat(active.style.left) || 0, top: parseFloat(active.style.top) || 0, width: parseFloat(active.style.width) || 0, height: parseFloat(active.style.height) || 0};
        group.members.forEach(member => {
            if (member !== active) {
                member.status = 'maximized';
                member.style.display = 'none';
                // Keep each member's own cache at the normal group rect so its
                // later direct normalize() would also return there.
                cacheRect(member, group.rect);
            }
        });
        positionTabbar(group);
        syncTabbar(group);
        return active;
    }

    function normalizeGroup(group, callback) {
        if (group.status === 'normalized' && group.active && group.active.status === 'normalized') {
            return group.active;
        }
        const representative = group.minimizedPanel || group.active;
        const state = panelState.get(representative);
        if (!state) {
            return group.active;
        }
        group.statusBefore = group.status;
        // Native normalize restores currentData - point it at the last normal
        // group rectangle, not at the member's pre-group values.
        cacheRect(representative, group.rect);
        representative.snapped = false;
        if (typeof representative.removeMinimizedReplacement === 'function') {
            representative.removeMinimizedReplacement();
        }
        state.originals.normalize.call(representative, callback);
        if (representative.status !== 'normalized') {
            // A member's own onbeforenormalize callback vetoed the restore.
            applyGroupRect(group);
            return group.active;
        }
        group.status = 'normalized';
        group.maxRect = null;
        group.minimizedPanel = null;
        applyGroupRect(group);
        group.active.front();
        return group.active;
    }

    function removeMemberState(panel) {
        const state = panelState.get(panel);
        if (!state) {
            return;
        }
        panel.minimize = state.originals.minimize;
        panel.maximize = state.originals.maximize;
        panel.normalize = state.originals.normalize;
        panel.resize = state.originals.resize;
        panel.reposition = state.originals.reposition;
        document.removeEventListener('jspaneldragstop', state.listeners.dragStop);
        document.removeEventListener('jspanelresizestop', state.listeners.resizeStop);
        document.removeEventListener('jspanelclosed', state.listeners.closed);
        panelState.delete(panel);
    }

    function attachMember(group, panel, originalRect) {
        const originals = {
            minimize: panel.minimize,
            maximize: panel.maximize,
            normalize: panel.normalize,
            resize: panel.resize,
            reposition: panel.reposition,
        };
        const state = {
            group,
            originalRect: Object.assign({}, originalRect),
            originals,
            listeners: {},
        };
        panelState.set(panel, state);

        panel.minimize = callback => {
            const current = panelState.get(panel);
            if (!current || current.group !== group || group.collapsed) {
                return originals.minimize.call(panel, callback);
            }
            minimizeGroup(group, callback);
            return panel;
        };
        panel.maximize = callback => {
            const current = panelState.get(panel);
            if (!current || current.group !== group || group.collapsed) {
                return originals.maximize.call(panel, callback);
            }
            maximizeGroup(group, callback);
            return panel;
        };
        panel.normalize = callback => {
            const current = panelState.get(panel);
            if (!current || current.group !== group || group.collapsed) {
                return originals.normalize.call(panel, callback);
            }
            normalizeGroup(group, callback);
            return panel;
        };
        panel.resize = (...params) => {
            const current = panelState.get(panel);
            if (!current || current.group !== group || group.collapsed) {
                return originals.resize.apply(panel, params);
            }
            resizeGroup(group, params);
            return panel;
        };
        panel.reposition = (...params) => {
            const current = panelState.get(panel);
            if (!current || current.group !== group || group.collapsed) {
                return originals.reposition.apply(panel, params);
            }
            repositionGroup(group, params);
            return panel;
        };

        const dragStop = event => {
            if (event.panel !== panel) {
                return;
            }
            const current = panelState.get(panel);
            if (!current || current.group !== group || group.collapsed) {
                return;
            }
            if (group.status === 'maximized' && panel.status === 'normalized') {
                group.status = 'normalized';
                group.maxRect = null;
            }
            updateGroupRectFromPanel(group, panel);
        };
        const resizeStop = event => {
            if (event.panel !== panel) {
                return;
            }
            const current = panelState.get(panel);
            if (!current || current.group !== group || group.collapsed) {
                return;
            }
            if (group.status === 'maximized' && panel.status === 'normalized') {
                group.status = 'normalized';
                group.maxRect = null;
            }
            updateGroupRectFromPanel(group, panel);
        };
        state.listeners.dragStop = dragStop;
        state.listeners.resizeStop = resizeStop;
        document.addEventListener('jspaneldragstop', dragStop);
        document.addEventListener('jspanelresizestop', resizeStop);

        // Listen for the document-level close event instead of pushing onto
        // options.onclosed: onclosed callbacks run with Array#every semantics,
        // so an earlier callback returning a falsy value would stop ours.
        const closed = event => {
            if (event.detail !== panel.id) {
                return;
            }
            const current = panelState.get(panel);
            if (!current || current.group !== group) {
                return;
            }
            removeMember(group, panel, false);
        };
        state.listeners.closed = closed;
        document.addEventListener('jspanelclosed', closed);
    }

    function destroyGroup(group) {
        removeTabbar(group);
        groups.delete(group);
        group.members.forEach(member => removeMemberState(member));
        group.members = [];
        group.active = null;
    }

    function restorePanel(panel, rect) {
        if (!isPresent(panel)) {
            return;
        }
        if (typeof panel.removeMinimizedReplacement === 'function') {
            panel.removeMinimizedReplacement();
        }
        panel.style.display = '';
        applyRect(panel, rect);
        panel.status = 'normalized';
        cacheRect(panel, rect);
        setControls(panel, 'normalized');
        panel.front();
    }

    function collapseGroup(group) {
        const survivor = group.members[0];
        const state = panelState.get(survivor);
        const originalRect = state ? Object.assign({}, state.originalRect) : Object.assign({}, group.rect);
        const rect = Object.assign({}, group.rect);
        const maximized = group.status === 'maximized' && group.maxRect ? Object.assign({}, group.maxRect) : null;

        group.collapsed = true;
        removeTabbar(group);
        // Restore normal panel operations. The pre-group rectangle is kept so
        // detach() can still restore it later.
        removeMemberState(survivor);
        pendingOriginalRect.set(survivor, originalRect);
        groups.delete(group);
        group.members = [];
        group.active = null;

        survivor.style.display = '';
        if (group.status === 'minimized') {
            // The group was minimized when its second-to-last member left;
            // keeping the survivor minimized avoids revealing it. Its minimized
            // replacement stays in place so it can still be restored.
            cacheRect(survivor, rect);
            survivor.status = 'minimized';
            survivor.style.display = 'none';
        } else if (maximized) {
            // A group maximized when its second-to-last member leaves stays
            // maximized; currentData keeps the last normal group rectangle so
            // the survivor's own normalize() still works.
            cacheRect(survivor, rect);
            applyRect(survivor, maximized);
            survivor.status = 'maximized';
            setControls(survivor, 'maximized');
        } else {
            applyRect(survivor, rect);
            survivor.status = 'normalized';
            cacheRect(survivor, rect);
            setControls(survivor, 'normalized');
        }
        if (survivor.status !== 'minimized') {
            survivor.front();
        }
    }

    function removeMember(group, panel, restore) {
        const index = group.members.indexOf(panel);
        if (index < 0) {
            return false;
        }
        const state = panelState.get(panel);
        const originalRect = state ? Object.assign({}, state.originalRect) : null;

        group.members.splice(index, 1);
        if (group.minimizedPanel === panel) {
            group.minimizedPanel = null;
        }
        if (group.active === panel) {
            // Prefer the surviving member to the right, then the one to the left.
            group.active = group.members[index] || group.members[index - 1] || null;
        }
        removeMemberState(panel);
        pendingOriginalRect.delete(panel);

        if (group.members.length === 0) {
            destroyGroup(group);
        } else if (group.members.length === 1) {
            collapseGroup(group);
        } else {
            renderTabbar(group);
            applyGroupRect(group);
        }

        if (restore && originalRect) {
            restorePanel(panel, originalRect);
        }
        return true;
    }

    function createGroup(target) {
        const group = {
            id: `jsPanel-tabs-${groupCounter += 1}`,
            members: [],
            active: null,
            rect: panelRect(target),
            status: 'normalized',
            maxRect: null,
            minimizedPanel: null,
            tabbar: null,
            collapsed: false,
            isWindow: target.options.container === 'window',
        };
        groups.add(group);
        attachMember(group, target, takeOriginalRect(target));
        group.members.push(target);
        group.active = target;
        group.rect = panelRect(target);
        target.style.display = '';
        applyRect(target, group.rect);
        target.status = 'normalized';
        cacheRect(target, group.rect);
        setControls(target, 'normalized');
        ensureTabbar(group);
        target.front();
        positionTabbar(group);
        return group;
    }

    function addMember(group, panel) {
        const originalRect = takeOriginalRect(panel);
        attachMember(group, panel, originalRect);
        group.members.push(panel);
        const previous = group.active;
        if (previous && previous !== panel) {
            previous.style.display = 'none';
        }
        group.active = panel;
        group.status = 'normalized';
        panel.status = 'normalized';
        panel.style.display = '';
        applyRect(panel, group.rect);
        cacheRect(panel, group.rect);
        setControls(panel, 'normalized');
        renderTabbar(group);
        applyGroupRect(group);
        panel.front();
        positionTabbar(group);
        return true;
    }

    const join = (panelArg, targetArg) => {
        const panel = resolve(panelArg);
        const target = resolve(targetArg);

        if (!isPanel(panel) || !isPanel(target) || panel === target) {
            return false;
        }
        // Only existing, normalized panels may join.
        if (!isNormalized(panel) || !isNormalized(target)) {
            return false;
        }
        // All members must share a container.
        if (panel.parentElement !== target.parentElement) {
            return false;
        }
        // Existing master/slave dock relationships are left untouched.
        if (hasDockRelation(panel) || hasDockRelation(target)) {
            return false;
        }

        const targetGroup = groupOf(target);
        const panelGroup = groupOf(panel);

        if (targetGroup && targetGroup.status !== 'normalized') {
            return false;
        }
        // A collapsed group has already cleared every member's state, so
        // groupOf() never resolves it; only live groups are handled here.
        if (panelGroup && panelGroup !== targetGroup) {
            // A panel must never belong to two groups at the same time.
            return false;
        }
        if (panelGroup) {
            // Repeated join into the same group must not duplicate a member.
            activateMember(panelGroup, panel);
            return true;
        }
        if (!targetGroup) {
            createGroup(target);
        }
        return addMember(groupOf(target), panel);
    };

    const activate = panelArg => {
        const panel = resolve(panelArg);
        if (!isPanel(panel)) {
            return false;
        }
        const group = groupOf(panel);
        if (!group || group.collapsed || group.members.indexOf(panel) < 0) {
            return false;
        }
        return activateMember(group, panel);
    };

    const detach = panelArg => {
        const panel = resolve(panelArg);
        if (!isPanel(panel)) {
            return false;
        }
        const group = groupOf(panel);
        if (group) {
            return removeMember(group, panel, true);
        }
        if (pendingOriginalRect.has(panel)) {
            const originalRect = pendingOriginalRect.get(panel);
            pendingOriginalRect.delete(panel);
            restorePanel(panel, originalRect);
            return true;
        }
        return false;
    };

    jsPanel.tabs = {
        version: '1.0.0',
        join,
        activate,
        detach,
    };
}
