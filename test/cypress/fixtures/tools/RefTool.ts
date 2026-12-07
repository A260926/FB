import type {
  BlockTool,
  BlockToolConstructorOptions,
  PasteEvent,
  ToolboxConfig
} from '../../../../types';

/**
 * Data of the RefTool demo Block
 */
export interface RefToolData {
  /**
   * Label shown to the user
   */
  label: string;

  /**
   * Array of Block ids this Block refers to.
   * Declared in `referenceConfig`, so it takes part in the structured clipboard protocol.
   */
  targets: string[];
}

/**
 * Minimal Block Tool that references several Blocks by their ids.
 *
 * Demonstrates that reference fields can hold arrays and that several Blocks may
 * reference each other (mutual references with {@link NoteTool}).
 */
export default class RefTool implements BlockTool {
  /**
   * Toolbox entry
   */
  public static get toolbox(): ToolboxConfig {
    return {
      title: 'Reference',
      icon: '<svg></svg>',
    };
  }

  /**
   * Declare reference fields
   */
  public static get referenceConfig(): { fields: string[]; plainText: string } {
    return {
      fields: [ 'targets' ],
      plainText: 'label',
    };
  }

  /**
   * Sanitizer config: label is plain text
   */
  public static get sanitize(): { label: boolean } {
    return {
      label: false,
    };
  }

  /**
   * Saved data
   */
  private data: RefToolData;

  /**
   * @param options - constructor options
   */
  constructor({ data }: BlockToolConstructorOptions<RefToolData>) {
    this.data = {
      label: data?.label ?? '',
      targets: Array.isArray(data?.targets) ? data.targets : [],
    };
  }

  /**
   * Render the Tool
   */
  public render(): HTMLElement {
    const wrapper = document.createElement('div');

    wrapper.className = 'ce-ref';
    wrapper.dataset.targets = JSON.stringify(this.data.targets);

    const label = document.createElement('span');

    label.contentEditable = 'true';
    label.textContent = this.data.label;
    wrapper.appendChild(label);

    return wrapper;
  }

  /**
   * Extract Tool data
   *
   * @param element - rendered element
   */
  public save(element: HTMLElement): RefToolData {
    const label = element.querySelector('span');

    return {
      label: label?.textContent ?? '',
      targets: this.data.targets,
    };
  }

  /**
   * Handle pasted references
   *
   * @param event - paste event
   */
  public onPaste(event: PasteEvent): void {
    const detail = event.detail as unknown as { data?: unknown };

    if (detail.data instanceof HTMLElement) {
      this.data = {
        label: detail.data.textContent ?? '',
        targets: [],
      };
    }
  }
}
