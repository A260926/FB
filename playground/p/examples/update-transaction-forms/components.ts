/**
 * Parent/child form components used by the update-transaction demo.
 *
 * `SettingsForm` is the parent component (the form being edited).
 * `SettingsInput` is a child form control that derives presentation from the
 * parent form while the property panel edits both at once.
 */
import {LitElement, html, css, PropertyValues} from 'lit';
import {customElement, property} from 'lit/decorators.js';

export type Theme = 'light' | 'dark';
export type Density = 'compact' | 'comfortable';

export interface FormUpdateLogEntry {
  component: string;
  theme: Theme;
  density: Density;
  value: string;
  changed: string[];
}

/** A sink shared by the components so the panel can render the update order. */
export class FormUpdateLog {
  entries: FormUpdateLogEntry[] = [];
  add(entry: FormUpdateLogEntry) {
    this.entries.push(entry);
  }
  clear() {
    this.entries = [];
  }
}

@customElement('settings-form')
export class SettingsForm extends LitElement {
  static styles = css`
    :host {
      display: block;
      border: 2px solid var(--border, #888);
      border-radius: 8px;
      padding: 12px;
      background: var(--surface, #fff);
      color: var(--ink, #111);
    }
    h2 {
      margin: 0 0 8px;
      font-size: 1rem;
    }
  `;

  @property() theme: Theme = 'light';
  @property() density: Density = 'comfortable';
  @property() title = 'Profile settings';

  /** Injected by the demo; parent writes its own update observations here. */
  log: FormUpdateLog | null = null;

  protected willUpdate(changedProperties: PropertyValues): void {
    // Apply the presentation derived from the (possibly transactional) state.
    const dark = this.theme === 'dark';
    this.style.setProperty('--surface', dark ? '#222' : '#fff');
    this.style.setProperty('--ink', dark ? '#eee' : '#111');
    this.style.setProperty('--border', dark ? '#666' : '#888');
    this.style.setProperty(
      '--control-padding',
      this.density === 'compact' ? '2px 6px' : '8px 12px'
    );
    this.log?.add({
      component: 'parent <settings-form>',
      theme: this.theme,
      density: this.density,
      value: this.title,
      changed: [...changedProperties.keys()].map(String),
    });
  }

  render() {
    return html`
      <h2>${this.title}</h2>
      <div>theme: <code>${this.theme}</code></div>
      <div>density: <code>${this.density}</code></div>
      <slot></slot>
    `;
  }
}

@customElement('settings-input')
export class SettingsInput extends LitElement {
  static styles = css`
    label {
      display: block;
      margin-top: 10px;
    }
    input {
      display: block;
      width: 100%;
      box-sizing: border-box;
      margin-top: 4px;
      padding: var(--control-padding, 8px 12px);
      background: var(--surface, #fff);
      color: var(--ink, #111);
      border: 1px solid var(--border, #888);
      border-radius: 6px;
    }
    .observed {
      font-size: 0.75rem;
      opacity: 0.75;
      margin-top: 4px;
    }
  `;

  @property() label = 'Display name';
  @property() value = '';

  /** The parent form this control reads presentation settings from. */
  form: SettingsForm | null = null;
  log: FormUpdateLog | null = null;

  /** The parent theme observed during the most recent update. */
  observedTheme: Theme | null = null;

  protected willUpdate(changedProperties: PropertyValues): void {
    // Read the parent *at update time*. Inside a coordinated transaction the
    // parent always updates first, so this is guaranteed to be the final
    // transaction value; outside a transaction the two components schedule
    // independently and the value can be stale.
    this.observedTheme = this.form?.theme ?? null;
    this.log?.add({
      component: 'child  <settings-input>',
      theme: this.observedTheme ?? 'light',
      density: this.form?.density ?? 'comfortable',
      value: this.value,
      changed: [...changedProperties.keys()].map(String),
    });
  }

  render() {
    return html`
      <label>
        ${this.label}
        <input .value=${this.value} @input=${this.#onInput} />
      </label>
      <div class="observed">
        child observed parent theme at update time:
        <code>${this.observedTheme ?? '(none)'}</code>
      </div>
    `;
  }

  #onInput = (event: Event) => {
    this.value = (event.target as HTMLInputElement).value;
    this.dispatchEvent(
      new CustomEvent('settings-input-change', {
        bubbles: true,
        detail: this.value,
      })
    );
  };
}
