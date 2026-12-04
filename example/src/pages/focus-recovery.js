import { useState } from 'react';
import {
  Menu,
  MenuButton,
  MenuItem,
  MenuDivider,
  SubMenu,
  FocusableItem
} from '@szhsin/react-menu';

/**
 * Focus recovery demo for `focusRecovery="nearest"`.
 *
 * The permission menu is driven by a "scheme" state. Switching schemes in a
 * single operation simultaneously:
 *   - removes the focused entry (`documents` / 文档管理),
 *   - disables another entry (`settings` / 系统设置),
 *   - reorders surviving entries (`reports` / 报表中心 moves before `dashboard`),
 *   - inserts a new entry (`policy` / 策略中心).
 *
 * With `focusRecovery="nearest"` the menu stays open and keyboard focus is
 * handed to `reports` (the first available old sibling after `documents` in
 * the pre-update order). The page also includes a portal `SubMenu` with a
 * `FocusableItem` input so deep-focus branch invalidation can be tried.
 */

const styles = {
  page: {
    maxWidth: 960,
    margin: '0 auto',
    padding: '32px 20px 80px',
    color: '#1f2933',
    fontFamily:
      '-apple-system, BlinkMacSystemFont, "Segoe UI", "PingFang SC", "Hiragino Sans GB", "Microsoft YaHei", sans-serif'
  },
  title: { fontSize: 28, margin: '0 0 8px' },
  subtitle: { fontSize: 15, lineHeight: 1.7, color: '#52606d', margin: '0 0 24px' },
  card: {
    border: '1px solid #e4e7eb',
    borderRadius: 12,
    background: '#fff',
    boxShadow: '0 4px 16px rgba(15, 23, 42, 0.06)',
    padding: 24,
    marginBottom: 20
  },
  toolbar: { display: 'flex', flexWrap: 'wrap', gap: 12, alignItems: 'center', marginBottom: 20 },
  button: {
    appearance: 'none',
    border: '1px solid #cbd2d9',
    background: '#fff',
    color: '#1f2933',
    borderRadius: 8,
    padding: '9px 16px',
    fontSize: 14,
    cursor: 'pointer'
  },
  buttonPrimary: {
    borderColor: '#2563eb',
    background: '#2563eb',
    color: '#fff'
  },
  buttonActive: {
    borderColor: '#2563eb',
    boxShadow: '0 0 0 2px rgba(37, 99, 235, 0.25)'
  },
  badge: {
    display: 'inline-block',
    borderRadius: 999,
    padding: '3px 10px',
    fontSize: 12,
    fontWeight: 600,
    background: '#e0e7ff',
    color: '#3730a3',
    marginLeft: 8
  },
  grid: { display: 'grid', gridTemplateColumns: 'repeat(auto-fit, minmax(280px, 1fr))', gap: 20 },
  panelTitle: { fontSize: 16, margin: '0 0 10px' },
  list: { margin: 0, paddingLeft: 20, lineHeight: 1.9, fontSize: 14, color: '#3e4c59' },
  log: {
    fontFamily: 'ui-monospace, SFMono-Regular, Menlo, Consolas, monospace',
    fontSize: 13,
    background: '#0f172a',
    color: '#d7e3f4',
    borderRadius: 8,
    padding: '12px 14px',
    minHeight: 44,
    whiteSpace: 'pre-wrap',
    lineHeight: 1.7
  },
  input: {
    width: '100%',
    boxSizing: 'border-box',
    border: '1px solid #cbd2d9',
    borderRadius: 6,
    padding: '6px 8px',
    fontSize: 14,
    outline: 'none'
  },
  hint: { fontSize: 13, color: '#7b8794', lineHeight: 1.7, margin: '12px 0 0' }
};

const FULL_LOG =
  '初始方案：A 仪表盘、B 文档管理、C 系统设置、D 报表中心、高级权限(portal)、审计日志';
const RESTRICTED_LOG =
  '已应用受限方案（同一次提交）：\n' +
  '  · 删除 B 文档管理\n' +
  '  · 禁用 C 系统设置\n' +
  '  · D 报表中心移动到 A 仪表盘之前\n' +
  '  · 新增 E 策略中心\n' +
  '  · 禁用「高级权限」portal 子菜单分支\n' +
  '焦点规则：按更新前顺序从 B 向后找 → C 已禁用 → 聚焦 D 报表中心';

const PermissionMenu = ({ scheme, onApply }) => {
  // Pressing `R` while a top-level menu entry has focus applies the restricted
  // scheme without moving focus to an external toolbar button.
  const handleMenuKeyDown = (e) => {
    if (scheme !== 'full' || e.key?.toLowerCase() !== 'r') return;
    const target = e.target;
    if (
      target?.classList?.contains('szh-menu__item') &&
      !target.classList.contains('szh-menu__item--focusable')
    ) {
      e.preventDefault();
      onApply('restricted');
    }
  };

  // Activating the in-menu action keeps the menu open (WAI-ARIA style custom
  // keepOpen) and runs the same one-shot permission transition.
  const handleInMenuApply = (event) => {
    event.keepOpen = true;
    onApply('restricted');
  };

  const advancedChildren = (
    <>
      <MenuItem key="adv-users">用户管理</MenuItem>
      <MenuItem key="adv-roles">角色配置</MenuItem>
      <FocusableItem key="adv-note">
        {({ ref }) => (
          <input
            ref={ref}
            type="text"
            aria-label="权限备注"
            placeholder="输入权限备注…"
            style={styles.input}
          />
        )}
      </FocusableItem>
      <SubMenu key="adv-audit" label="审计策略" portal>
        <MenuItem key="adv-login">登录审计</MenuItem>
        <MenuItem key="adv-operate">操作审计</MenuItem>
      </SubMenu>
    </>
  );

  return (
    <Menu
      aria-label="权限切换菜单"
      menuButton={<MenuButton>权限菜单</MenuButton>}
      focusRecovery="nearest"
      onKeyDown={handleMenuKeyDown}
    >
      {scheme === 'full' ? (
        <>
          <MenuItem key="dashboard">仪表盘（A）</MenuItem>
          <MenuItem key="documents">文档管理（B，试着把焦点停在这里）</MenuItem>
          <MenuItem key="settings">系统设置（C）</MenuItem>
          <MenuItem key="reports">报表中心（D）</MenuItem>
          <SubMenu key="advanced" label="高级权限（portal 子菜单）" portal>
            {advancedChildren}
          </SubMenu>
          <MenuItem key="audit">审计日志</MenuItem>
          <MenuDivider />
          <MenuItem key="apply-restricted" onClick={handleInMenuApply}>
            应用受限方案（删项 / 禁用 / 重排）
          </MenuItem>
        </>
      ) : (
        <>
          <MenuItem key="reports">报表中心（D，新顺序第一）</MenuItem>
          <MenuItem key="dashboard">仪表盘（A，被 D 超过）</MenuItem>
          <MenuItem key="policy">策略中心（E，本次新增）</MenuItem>
          <MenuItem key="settings" disabled>
            系统设置（C，已禁用）
          </MenuItem>
          <SubMenu key="advanced" label="高级权限（分支已禁用）" portal disabled>
            {advancedChildren}
          </SubMenu>
          <MenuItem key="audit">审计日志</MenuItem>
          <MenuDivider />
          <MenuItem key="apply-full" onClick={() => onApply('full')}>
            恢复完整方案
          </MenuItem>
        </>
      )}
    </Menu>
  );
};

const FocusRecoveryPage = () => {
  const [scheme, setScheme] = useState('full');

  const applyScheme = (next) => {
    setScheme(next);
  };

  return (
    <main style={styles.page}>
      <h1 style={styles.title}>
        focusRecovery=&quot;nearest&quot; 焦点接续演示
        <span style={styles.badge}>@szhsin/react-menu</span>
      </h1>
      <p style={styles.subtitle}>
        导航菜单会随着工具权限与组件挂载状态即时变化。开启{' '}
        <code>focusRecovery=&quot;nearest&quot;</code>{' '}
        后，已聚焦的菜单项或子菜单分支在同一次提交中被移除 / 禁用时，菜单保持打开， 焦点按
        <strong>更新前的同级顺序</strong>交给其后第一个更新后仍可用的旧项；
        后面没有就倒着找前面的旧项；都没有则留在菜单容器。同次更新新插入的项不插队。
      </p>

      <section style={styles.card}>
        <div style={styles.toolbar}>
          <button
            type="button"
            style={{
              ...styles.button,
              ...(scheme === 'full' ? styles.buttonPrimary : null),
              ...(scheme === 'full' ? styles.buttonActive : null)
            }}
            // Prevent the toolbar click from moving focus out of the open menu
            // so the recovery can be observed from a keyboard-established focus.
            onMouseDown={(e) => e.preventDefault()}
            onClick={() => applyScheme('full')}
          >
            完整权限方案
          </button>
          <button
            type="button"
            style={{
              ...styles.button,
              ...(scheme === 'restricted' ? styles.buttonPrimary : null),
              ...(scheme === 'restricted' ? styles.buttonActive : null)
            }}
            onMouseDown={(e) => e.preventDefault()}
            onClick={() => applyScheme('restricted')}
          >
            应用受限方案（一次操作：删除 + 禁用 + 重排 + 新增）
          </button>
          <button
            type="button"
            style={styles.button}
            onMouseDown={(e) => e.preventDefault()}
            onClick={() => applyScheme('full')}
          >
            重置
          </button>
          <span style={{ fontSize: 13, color: '#52606d' }}>
            当前方案：<strong>{scheme === 'full' ? '完整权限' : '受限权限'}</strong>
          </span>
        </div>

        <PermissionMenu scheme={scheme} onApply={applyScheme} />

        <p style={styles.hint}>
          推荐操作：用键盘打开菜单（Tab 到「权限菜单」后按 Enter / 方向键）， 用 ↓
          把焦点移到「文档管理（B）」，然后点击上方「应用受限方案」按钮 （或在菜单项上按{' '}
          <code>R</code> 键）。预期焦点直接落到「报表中心（D）」， 之后方向键按新的 DOM 顺序移动。
        </p>
        <p style={styles.hint}>
          深层分支：打开「高级权限」portal 子菜单，把焦点放进「权限备注」输入框，
          再应用受限方案——失效的整条 portal
          分支会关闭，焦点在最近仍存活的根菜单层级接续到「审计日志」。
        </p>
      </section>

      <section style={styles.grid}>
        <div style={styles.card}>
          <h2 style={styles.panelTitle}>本次提交发生了什么</h2>
          <div style={styles.log}>{scheme === 'full' ? FULL_LOG : RESTRICTED_LOG}</div>
        </div>

        <div style={styles.card}>
          <h2 style={styles.panelTitle}>规则要点</h2>
          <ul style={styles.list}>
            <li>候选顺序取更新前的同级顺序，候选只看更新后仍挂载且未禁用的旧节点。</li>
            <li>沿用 React key 对应的现存节点身份，无需业务 ID。</li>
            <li>同次更新新插入的项不参与本次接续。</li>
            <li>焦点原本在菜单外、或应用已把焦点显式移到外部控件时，不主动移焦。</li>
            <li>菜单关闭 / 卸载时不发起接续；失效分支的延迟打开、关闭动作会被清除。</li>
            <li>
              不传 <code>focusRecovery</code> 时保持原有归焦方式（回落到菜单容器）。
            </li>
          </ul>
        </div>
      </section>
    </main>
  );
};

export default FocusRecoveryPage;
