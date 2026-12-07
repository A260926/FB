import type EditorJS from '../../../../types/index';
import NoteTool from '../../fixtures/tools/NoteTool';
import RefTool from '../../fixtures/tools/RefTool';

/**
 * Structured clipboard protocol tests.
 *
 * The protocol itself is implemented in:
 *  - `src/components/utils/clipboard.ts` — payload parsing and reference rebinding
 *  - `src/components/modules/blockSelection.ts` — copy side
 *  - `src/components/modules/paste.ts` — paste side
 */

/**
 * Dispatches a paste event with the structured payload without waiting for the paste
 * to finish, so tests can simulate user actions while an async paste is in progress.
 *
 * @param target - element to dispatch the event on
 * @param payload - structured clipboard payload
 */
function dispatchStructuredPaste(target: HTMLElement, payload: object[]): void {
  const pasteEvent = Object.assign(new Event('paste', {
    bubbles: true,
    cancelable: true,
  }), {
    clipboardData: {
      getData: (type: string): string => {
        if (type === 'application/x-editor-js') {
          return JSON.stringify(payload);
        }

        return '';
      },
      types: [ 'application/x-editor-js' ],
    },
  });

  target.dispatchEvent(pasteEvent);
}

/**
 * Returns the last ce-block element of the editor
 *
 * @returns Cypress.Chainable
 */
function getLastBlock(): Cypress.Chainable {
  return cy.get('[data-cy=editorjs]').get('div.ce-block').last();
}

describe('Structured clipboard protocol', () => {
  context('copying', function () {
    it('should record stable source ids, order and reference declarations', function () {
      cy.createEditor({
        tools: {
          note: NoteTool,
        },
        data: {
          blocks: [
            {
              id: 'source-a',
              type: 'note',
              data: { text: 'First note', anchorId: 'outside-block' },
            },
            {
              id: 'source-b',
              type: 'note',
              data: { text: 'Second note', anchorId: 'source-a' },
            },
          ],
        },
      });

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .click()
        .type('{ctrl+A}')
        .type('{ctrl+A}')
        .copy()
        .then((clipboardData) => {
          cy.wait(0).then(() => {
            const data = JSON.parse(clipboardData['application/x-editor-js']);

            expect(data).to.have.length(2);
            expect(data[0].sourceId).to.eq('source-a');
            expect(data[1].sourceId).to.eq('source-b');
            expect(data[0].id).to.eq('source-a');
            expect(data[1].id).to.eq('source-b');
            expect(data[0].references.fields).to.deep.eq([ 'anchorId' ]);
            expect(data[1].references.fields).to.deep.eq([ 'anchorId' ]);
            expect(data[1].data.anchorId).to.eq('source-a');
          });
        });
    });
  });

  context('pasting', function () {
    it('should assign new ids to every pasted Block and rebind internal references', function () {
      cy.createEditor({
        tools: {
          note: NoteTool,
        },
      }).as('editorInstance');

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .click()
        .paste({
          // eslint-disable-next-line @typescript-eslint/naming-convention
          'application/x-editor-js': JSON.stringify([
            {
              sourceId: 'payload-a',
              tool: 'note',
              data: { text: 'Pasted note A', anchorId: 'payload-b' },
              references: { fields: [ 'anchorId' ] },
            },
            {
              sourceId: 'payload-b',
              tool: 'note',
              data: { text: 'Pasted note B', anchorId: 'payload-a' },
              references: { fields: [ 'anchorId' ] },
            },
          ]),
        });

      cy.get<EditorJS>('@editorInstance').then(async (editor) => {
        const saved = await editor.save();
        const pasted = saved.blocks.slice(-2);

        expect(pasted).to.have.length(2);

        const [ first, second ] = pasted;

        expect(first.id).to.not.eq('payload-a');
        expect(second.id).to.not.eq('payload-b');
        expect(first.data.anchorId).to.eq(second.id);
        expect(second.data.anchorId).to.eq(first.id);
      });
    });

    it('should keep references pointing outside the copied set as external', function () {
      cy.createEditor({
        tools: {
          note: NoteTool,
        },
      }).as('editorInstance');

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .click()
        .paste({
          // eslint-disable-next-line @typescript-eslint/naming-convention
          'application/x-editor-js': JSON.stringify([
            {
              sourceId: 'payload-a',
              tool: 'note',
              data: { text: 'Pasted note', anchorId: 'block-on-another-page' },
              references: { fields: [ 'anchorId' ] },
            },
          ]),
        });

      cy.get<EditorJS>('@editorInstance').then(async (editor) => {
        const saved = await editor.save();
        const pasted = saved.blocks[0];

        expect(pasted.data.anchorId).to.eq('block-on-another-page');
      });
    });

    it('should not guess a reconnection to a block with the same id rendered on the page', function () {
      cy.createEditor({
        tools: {
          note: NoteTool,
        },
        data: {
          blocks: [
            {
              id: 'external-block',
              type: 'note',
              data: { text: 'Existing block with the referenced id' },
            },
          ],
        },
      }).as('editorInstance');

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .click()
        .paste({
          // eslint-disable-next-line @typescript-eslint/naming-convention
          'application/x-editor-js': JSON.stringify([
            {
              sourceId: 'payload-a',
              tool: 'note',
              data: { text: 'Pasted note', anchorId: 'external-block' },
              references: { fields: [ 'anchorId' ] },
            },
          ]),
        });

      cy.get<EditorJS>('@editorInstance').then(async (editor) => {
        const saved = await editor.save();
        const pasted = saved.blocks[saved.blocks.length - 1];

        /**
         * The reference stays as an external id; it is not re-read as a page block.
         */
        expect(pasted.data.anchorId).to.eq('external-block');
      });
    });

    it('should rebind array references to the newly generated ids', function () {
      cy.createEditor({
        tools: {
          ref: RefTool,
        },
      }).as('editorInstance');

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .click()
        .paste({
          // eslint-disable-next-line @typescript-eslint/naming-convention
          'application/x-editor-js': JSON.stringify([
            {
              sourceId: 'payload-a',
              tool: 'ref',
              data: { label: 'Ref A', targets: [ 'payload-b', 'external-block' ] },
              references: { fields: [ 'targets' ] },
            },
            {
              sourceId: 'payload-b',
              tool: 'ref',
              data: { label: 'Ref B', targets: [ 'payload-a' ] },
              references: { fields: [ 'targets' ] },
            },
          ]),
        });

      cy.get<EditorJS>('@editorInstance').then(async (editor) => {
        const saved = await editor.save();
        const [ first, second ] = saved.blocks.slice(-2);

        expect(first.data.targets).to.include(second.id);
        expect(first.data.targets).to.include('external-block');
        expect(second.data.targets).to.eq([ first.id ]);
      });
    });

    it('should rebind mutual references between two different Tools', function () {
      cy.createEditor({
        tools: {
          note: NoteTool,
          ref: RefTool,
        },
      }).as('editorInstance');

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .click()
        .paste({
          // eslint-disable-next-line @typescript-eslint/naming-convention
          'application/x-editor-js': JSON.stringify([
            {
              sourceId: 'payload-note',
              tool: 'note',
              data: { text: 'Note pointing to a reference Block', anchorId: 'payload-ref' },
              references: { fields: [ 'anchorId' ] },
            },
            {
              sourceId: 'payload-ref',
              tool: 'ref',
              data: { label: 'Reference pointing back to the note', targets: [ 'payload-note' ] },
              references: { fields: [ 'targets' ] },
            },
          ]),
        });

      cy.get<EditorJS>('@editorInstance').then(async (editor) => {
        const saved = await editor.save();
        const [ note, ref ] = saved.blocks.slice(-2);

        expect(note.type).to.eq('note');
        expect(ref.type).to.eq('ref');

        expect(note.data.anchorId).to.eq(ref.id);
        expect(ref.data.targets).to.eq([ note.id ]);

        /**
         * Both Blocks report their internal resolutions in the saved output
         */
        expect(note.references?.[0]?.refs[0].status).to.eq('internal');
        expect(ref.references?.[0]?.refs[0].status).to.eq('internal');
      });
    });

    it('should keep references isolated between repeated pastes of the same payload', function () {
      cy.createEditor({
        tools: {
          note: NoteTool,
        },
      }).as('editorInstance');

      const payload = JSON.stringify([
        {
          sourceId: 'payload-a',
          tool: 'note',
          data: { text: 'Note A', anchorId: 'payload-b' },
          references: { fields: [ 'anchorId' ] },
        },
        {
          sourceId: 'payload-b',
          tool: 'note',
          data: { text: 'Note B', anchorId: 'payload-a' },
          references: { fields: [ 'anchorId' ] },
        },
      ]);

      const pasteOnce = (): Cypress.Chainable => getLastBlock()
        .click()
        .paste({
          // eslint-disable-next-line @typescript-eslint/naming-convention
          'application/x-editor-js': payload,
        });

      pasteOnce();
      pasteOnce();

      cy.get<EditorJS>('@editorInstance').then(async (editor) => {
        const saved = await editor.save();
        const blocks = saved.blocks.slice(-4);

        const ids = blocks.map((block) => block.id);

        expect(new Set(ids).size).to.eq(4);

        /**
         * Both pasted pairs keep their internal references within their own pair
         */
        expect(blocks[0].data.anchorId).to.eq(blocks[1].id);
        expect(blocks[1].data.anchorId).to.eq(blocks[0].id);
        expect(blocks[2].data.anchorId).to.eq(blocks[3].id);
        expect(blocks[3].data.anchorId).to.eq(blocks[2].id);
      });
    });
  });

  context('unsupported tools and payload validation', function () {
    it('should degrade an unavailable Tool to plain text', function () {
      cy.createEditor({}).as('editorInstance');

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .click()
        .paste({
          // eslint-disable-next-line @typescript-eslint/naming-convention
          'application/x-editor-js': JSON.stringify([
            {
              sourceId: 'payload-a',
              tool: 'missingTool',
              data: { text: 'Saved by another page' },
              plainText: 'Plain fallback',
              references: { fields: [] },
            },
          ]),
        });

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .last()
        .should('contain', 'Plain fallback');

      cy.get<EditorJS>('@editorInstance').then(async (editor) => {
        const saved = await editor.save();
        const pasted = saved.blocks[saved.blocks.length - 1];

        expect(pasted.type).to.eq('paragraph');
        expect(pasted.id).to.not.eq('payload-a');
      });
    });

    it('should mark referencing Blocks as unresolved when their target was degraded', function () {
      cy.createEditor({
        tools: {
          note: NoteTool,
        },
      });

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .click()
        .paste({
          // eslint-disable-next-line @typescript-eslint/naming-convention
          'application/x-editor-js': JSON.stringify([
            {
              sourceId: 'payload-a',
              tool: 'missingTool',
              data: { text: 'Unavailable block' },
              plainText: 'Degraded text',
              references: { fields: [] },
            },
            {
              sourceId: 'payload-b',
              tool: 'note',
              data: { text: 'Note referring to unavailable Block', anchorId: 'payload-a' },
              references: { fields: [ 'anchorId' ] },
            },
          ]),
        });

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .last()
        .should('have.class', 'ce-block--references-unresolved');
    });

    it('should degrade a Block whose reference declaration differs from the current Tool', function () {
      cy.createEditor({
        tools: {
          note: NoteTool,
        },
      }).as('editorInstance');

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .click()
        .paste({
          // eslint-disable-next-line @typescript-eslint/naming-convention
          'application/x-editor-js': JSON.stringify([
            {
              sourceId: 'payload-a',
              tool: 'note',
              data: { text: 'Old-version note', anchorId: 'payload-b' },
              plainText: 'Old-version plain text',
              /**
               * Declared fields do not match the current Tool declaration, so the entry cannot be interpreted
               */
              references: { fields: [ 'legacyAnchor' ] },
            },
          ]),
        });

      cy.get<EditorJS>('@editorInstance').then(async (editor) => {
        const saved = await editor.save();

        expect(saved.blocks[0].type).to.eq('paragraph');
        expect(saved.blocks[0].data.text).to.eq('Old-version plain text');
      });
    });

    it('should fall back to regular paste when the whole payload is invalid', function () {
      cy.createEditor({
        tools: {
          note: NoteTool,
        },
      });

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .click()
        .paste({
          // eslint-disable-next-line @typescript-eslint/naming-convention
          'application/x-editor-js': JSON.stringify([ { tool: 'note' }, { notATool: true } ]),
          // eslint-disable-next-line @typescript-eslint/naming-convention
          'text/plain': 'Fallback text',
        });

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .should('contain', 'Fallback text');
    });
  });

  context('asynchronous initialization', function () {
    it('should insert the whole batch only after every async Tool is ready', function () {
      const delayedTool = class DelayedTool {
        public static isReadOnlySupported = true;

        private readonly data: { text: string };

        constructor({ data }: { data: { text: string } }) {
          this.data = data ?? { text: '' };
        }

        public render(): Promise<HTMLElement> {
          return new Promise((resolve) => {
            setTimeout(() => {
              const wrapper = document.createElement('div');

              wrapper.className = 'ce-delayed';
              wrapper.textContent = this.data.text;
              resolve(wrapper);
            }, 150);
          });
        }

        public save(): { text: string } {
          return this.data;
        }
      };

      cy.createEditor({
        tools: {
          delayed: delayedTool,
        },
      });

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .click()
        .paste({
          // eslint-disable-next-line @typescript-eslint/naming-convention
          'application/x-editor-js': JSON.stringify([
            {
              sourceId: 'payload-a',
              tool: 'delayed',
              data: { text: 'Delayed block' },
              references: { fields: [] },
            },
          ]),
        });

      cy.get('[data-cy=editorjs]')
        .get('div.ce-delayed')
        .should('contain', 'Delayed block');
    });

    it('should not publish half of the batch while async Tools initialize', function () {
      const delayedTool = class DelayedTool {
        public static isReadOnlySupported = true;

        public render(): Promise<HTMLElement> {
          return new Promise((resolve) => {
            setTimeout(() => {
              const wrapper = document.createElement('div');

              wrapper.className = 'ce-delayed';
              resolve(wrapper);
            }, 100);
          });
        }

        public save(): object {
          return {};
        }
      };

      const config = {
        tools: {
          delayed: delayedTool,
        },
        onChange: (): void => {},
        data: {
          blocks: [
            { id: 'existing', type: 'paragraph', data: { text: 'Existing' } },
          ],
        },
      };

      cy.spy(config, 'onChange').as('onChange');

      cy.createEditor(config);

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .click()
        .paste({
          // eslint-disable-next-line @typescript-eslint/naming-convention
          'application/x-editor-js': JSON.stringify([
            { sourceId: 'a', tool: 'delayed', data: {}, references: { fields: [] } },
            { sourceId: 'b', tool: 'paragraph', data: { text: 'Second' }, references: { fields: [] } },
          ]),
        });

      /**
       * Once the batch is inserted, the first notification must describe the whole batch,
       * never a partial one.
       */
      cy.wait(300);
      cy.get('@onChange').should('have.been.called').then((stub) => {
        const events = (stub as unknown as { args: unknown[][] }).args[0]?.[1];

        expect(events).to.be.an('array');
        expect(events).to.have.length(2);
        expect(events.every((event) => (event as { type: string }).type === 'block-added')).to.be.true;
      });

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .should('have.length', 3);
    });

    it('should preserve payload order when async Tools initialize out of order', function () {
      const makeDelayedTool = (name: string, delay: number) => class {
        public static isReadOnlySupported = true;

        public render(): Promise<HTMLElement> {
          return new Promise((resolve) => {
            setTimeout(() => {
              const wrapper = document.createElement('div');

              wrapper.className = `ce-delayed-${name}`;
              wrapper.textContent = name;
              resolve(wrapper);
            }, delay);
          });
        }

        public save(): object {
          return {};
        }
      };

      cy.createEditor({
        tools: {
          slow: makeDelayedTool('slow', 120),
          fast: makeDelayedTool('fast', 30),
        },
      });

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .click()
        .paste({
          // eslint-disable-next-line @typescript-eslint/naming-convention
          'application/x-editor-js': JSON.stringify([
            { sourceId: 'a', tool: 'slow', data: {}, references: { fields: [] } },
            { sourceId: 'b', tool: 'fast', data: {}, references: { fields: [] } },
            { sourceId: 'c', tool: 'slow', data: {}, references: { fields: [] } },
          ]),
        });

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .then((blocks) => {
          expect(blocks).to.have.length(3);
          expect(blocks[0].querySelector('.ce-delayed-slow')).to.exist;
          expect(blocks[1].querySelector('.ce-delayed-fast')).to.exist;
          expect(blocks[2].querySelector('.ce-delayed-slow')).to.exist;
        });
    });

    it('should roll back the whole batch when a Tool initialization fails', function () {
      const failingTool = class FailingTool {
        public static isReadOnlySupported = true;

        public render(): HTMLElement {
          throw new Error('initialization failed');
        }

        public save(): object {
          return {};
        }
      };

      const workingTool = class WorkingTool {
        public static isReadOnlySupported = true;

        public render(): HTMLElement {
          const wrapper = document.createElement('div');

          wrapper.className = 'ce-working';
          wrapper.textContent = 'Working block';

          return wrapper;
        }

        public save(): object {
          return {};
        }
      };

      const config = {
        tools: {
          working: workingTool,
          failing: failingTool,
        },
        data: {
          blocks: [
            {
              id: 'existing-block',
              type: 'working',
              data: {},
            },
          ],
        },
        onChange: (): void => {},
      };

      cy.spy(config, 'onChange').as('onChange');

      cy.createEditor(config);

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .click()
        .paste({
          // eslint-disable-next-line @typescript-eslint/naming-convention
          'application/x-editor-js': JSON.stringify([
            { sourceId: 'a', tool: 'working', data: {}, references: { fields: [] } },
            { sourceId: 'b', tool: 'failing', data: {}, references: { fields: [] } },
          ]),
        });

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .should('have.length', 1)
        .and('contain', 'Working block');

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .should('have.attr', 'data-id', 'existing-block');

      /**
       * Failed batch must not reach change listeners
       */
      cy.wait(500);
      cy.get('@onChange').should('not.have.been.called');
    });
  });

  context('concurrent editing', function () {
    it('should insert at the anchor Block when the editor changes during an async paste', function () {
      const delayedTool = class DelayedTool {
        public static isReadOnlySupported = true;

        public render(): Promise<HTMLElement> {
          return new Promise((resolve) => {
            setTimeout(() => {
              const wrapper = document.createElement('div');

              wrapper.className = 'ce-delayed';
              wrapper.textContent = 'Pasted block';
              resolve(wrapper);
            }, 400);
          });
        }

        public save(): object {
          return {};
        }
      };

      cy.createEditor({
        tools: {
          delayed: delayedTool,
        },
        data: {
          blocks: [
            {
              id: 'anchor-block',
              type: 'paragraph',
              data: { text: 'Anchor block' },
            },
            {
              id: 'last-block',
              type: 'paragraph',
              data: { text: 'Last block' },
            },
          ],
        },
      });

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .first()
        .then(($block) => {
          /**
           * Dispatch the paste without waiting for it to finish
           */
          dispatchStructuredPaste($block[0], [
            {
              sourceId: 'payload-a',
              tool: 'delayed',
              data: {},
              references: { fields: [] },
            },
          ]);
        });

      /**
       * While the Tool is initializing, the user appends a Block.
       * The paste must still land right after the anchor Block (index 1),
       * not at the stale numeric index captured before the edit.
       */
      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .last()
        .click()
        .type('{enter}')
        .type('Typed during paste');

      cy.get('[data-cy=editorjs]')
        .get('div.ce-delayed')
        .should('contain', 'Pasted block');

      cy.get('[data-cy=editorjs]')
        .get('div.ce-block')
        .then((blocks) => {
          expect(blocks[0].textContent).to.contain('Anchor block');
          expect(blocks[1].textContent).to.contain('Pasted block');
          expect(blocks).to.have.length(4);
        });
    });
  });
});
