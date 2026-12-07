/**
 * Demo: a property panel edits a parent <settings-form> and its child
 * <settings-input> at the same time.
 *
 * With "batch edits" enabled the panel wraps the two assignments in an update
 * transaction: intermediate values never reach either component, the parent
 * updates before the child, and the child observes the parent's final value.
 * Turning the toggle off shows the default, independent microtask scheduling.
 */
import {LitElement, html, css, ReactiveElement} from 'lit';
import {customElement, state, query} from 'lit/decorators.js';
import {
  SettingsForm,
  SettingsInput,
  FormUpdateLog,
  Theme,
  Density,
} from './components.js';

@customElement('transaction-form-demo')
export class TransactionFormDemo extends LitElement {
  static styles = css`
    :host {
      display: grid;
      grid-template-columns: 240px 1fr;
      gap: 16px;
      font-family: system-ui, sans-serif;
      padding: 16px;
    }
    .panel {
      border: 1px solid #bbb;
      border-radius: 8px;
      padding: 12px;
    }
    .panel label {
      display: block;
      margin-bottom: 10px;
    }
    .panel select,
    .panel input {
      width: 100%;
      box-sizing: border-box;
      margin-top: 4px;
      padding: 6px;
    }
    button {
      padding: 8px 12px;
      margin-top: 4px;
      border-radius: 6px;
      border: 1px solid #888;
      cursor: pointer;
    }
    button.primary {
      background: #1a73e8;
      color: white;
      border-color: #1a73e8;
    }
    .log {
      font-family: ui-monospace, monospace;
      font-size: 0.78rem;
      white-space: pre-wrap;
      margin-top: 12px;
      border-top: 1px solid #ccc;
      padding-top: 8px;
    }
    .mode {
      font-weight: 600;
    }
    .mode.transaction {
      color: #137333;
    }
    .mode.plain {
      color: #b06000;
    }
  `;

  @state() private useTransaction = true;
  @state() private theme: Theme = 'light';
  @state() private density: Density = 'comfortable';
  @state() private name = 'Ada Lovelace';
  @state() private logLines: string[] = [];

  @query('settings-form') private form!: SettingsForm;
  @query('settings-input') private input!: SettingsInput;

  private readonly log = new FormUpdateLog();

  protected firstUpdated(): void {
    this.form.log = this.log;
    this.input.log = this.log;
    this.input.form = this.form;
  }

  private renderLog() {
    this.logLines = this.log.entries.map(
      (entry) =>
        `${entry.component}  theme=${entry.theme} density=${entry.density}` +
        ` value=${JSON.stringify(entry.value)} changed=[${entry.changed.join(', ')}]`
    );
  }

  /**
   * One panel "apply" action edits the parent (theme/density) and the child
   * (display name) together. The parent is first written through an
   * intermediate value to prove the child never observes it.
   */
  async #apply() {
    this.log.clear();
    const nextTheme: Theme = this.theme === 'light' ? 'dark' : 'light';
    const nextDensity: Density =
      this.density === 'comfortable' ? 'compact' : 'comfortable';
    const nextName =
      this.name === 'Ada Lovelace' ? 'Grace Hopper' : 'Ada Lovelace';

    const edit = () => {
      // Intermediate parent value: the child must never see 'light' when the
      // final value is 'dark' (or vice versa).
      this.form.theme = this.form.theme === 'light' ? 'dark' : 'light';
      this.form.theme = nextTheme;
      this.form.density = nextDensity;
      this.input.value = nextName;
    };

    if (this.useTransaction) {
      await ReactiveElement.runInUpdateTransaction(edit);
    } else {
      edit();
    }
    // Wait for every participating element to converge before reading logs.
    await Promise.all([this.form.updateComplete, this.input.updateComplete]);
    this.theme = nextTheme;
    this.density = nextDensity;
    this.name = nextName;
    this.renderLog();
  }

  render() {
    return html`
      <section class="panel">
        <div class="mode ${this.useTransaction ? 'transaction' : 'plain'}">
          Mode:
          ${this.useTransaction ? 'update transaction' : 'plain assignments'}
        </div>
        <label>
          <input
            type="checkbox"
            .checked=${this.useTransaction}
            @change=${(e: Event) =>
              (this.useTransaction = (e.target as HTMLInputElement).checked)}
          />
          batch parent + child edits transactionally
        </label>
        <button class="primary" @click=${this.#apply}>Apply panel edits</button>
        <p>
          Each click flips the theme/density and swaps the display name. Watch
          the order below: the parent always logs first inside a transaction,
          and the child logs the parent's final theme.
        </p>
      </section>

      <section class="panel">
        <settings-form .theme=${this.theme} .density=${this.density}>
          <settings-input .value=${this.name}></settings-input>
        </settings-form>
        <div class="log">${this.logLines.join('\n') || '(no edits yet)'}</div>
      </section>
    `;
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'transaction-form-demo': TransactionFormDemo;
    'settings-form': SettingsForm;
    'settings-input': SettingsInput;
  }
}
