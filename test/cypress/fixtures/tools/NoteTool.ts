import type {
  BlockTool,
  BlockToolConstructorOptions,
  ToolboxConfig
} from '../../../../types';

/**
 * Data of the NoteTool demo Block
 */
export interface NoteToolData {
  /**
   * Text of the note
   */
  text: string;

  /**
   * ID of the Block this note is anchored to.
   * This field is declared in `referenceConfig` and takes part in the structured clipboard protocol.
   */
  anchorId?: string;
}

/**
 * Minimal Block Tool that references another Block by its id.
 *
 * Together with {@link RefTool} it demonstrates mutual references: two Blocks of
 * different Tools can point to each other through their `referenceConfig` fields.
 */
export default class NoteTool implements BlockTool {
  /**
   * Toolbox entry so the Tool can be inserted from the Toolbox
   */
  public static get toolbox(): ToolboxConfig {
    return {
      title: 'Note',
      icon: '<svg></svg>',
    };
  }

  /**
   * Declare reference fields of the saved data
   */
  public static get referenceConfig(): { fields: string[] } {
    return {
      fields: [ 'anchorId' ],
    };
  }

  /**
   * Sanitize the text field only
   */
  public static get sanitize(): { text: { b: true; i: true } } {
    return {
      text: {
        b: true,
        i: true,
      },
    };
  }

  /**
   * Saved data
   */
  private data: NoteToolData;

  /**
   * Rendered element
   */
  private element: HTMLElement | null = null;

  /**
   * @param options - constructor options
   */
  constructor({ data }: BlockToolConstructorOptions<NoteToolData>) {
    this.data = {
      text: data?.text ?? '',
      anchorId: data?.anchorId,
    };
  }

  /**
   * Render the Tool
   */
  public render(): HTMLElement {
    this.element = document.createElement('div');

    this.element.className = 'ce-note';
    this.element.contentEditable = 'true';
    this.element.dataset.anchorId = this.data.anchorId ?? '';
    this.element.textContent = this.data.text;

    return this.element;
  }

  /**
   * Extract Tool data
   *
   * @param element - rendered element
   */
  public save(element: HTMLElement): NoteToolData {
    return {
      text: element.textContent ?? '',
      anchorId: this.data.anchorId,
    };
  }
}
