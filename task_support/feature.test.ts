import { describe, expect, test } from 'bun:test';
import React from 'react';
import TestRenderer, { act } from 'react-test-renderer';

import { useController } from '../src/useController.ts';
import { useCompositeController } from '../src/useCompositeController.ts';
import { useForm } from '../src/useForm.ts';

(globalThis as any).IS_REACT_ACT_ENVIRONMENT = true;

type BirthdayForm = { birthday: string; nickname: string };

const PARTS = ['year', 'month', 'day'] as const;
type Part = (typeof PARTS)[number];

const encodeBirthday = (value: string): readonly string[] =>
  value ? value.split('-') : ['', '', ''];

const decodeBirthday = (parts: Record<Part, string>) => {
  const { year, month, day } = parts;

  if (year === 'codec-throw') {
    throw new Error('codec blew up');
  }

  if (!year || !month || !day) {
    return { incomplete: true as const };
  }

  if (year.length !== 4) {
    return { invalid: true as const, errors: { year: 'Year must be 4 digits' } };
  }

  if (+month < 1 || +month > 12) {
    return {
      invalid: true as const,
      errors: { month: 'Month must be between 1 and 12' },
    };
  }

  return { value: `${year}-${month}-${day}` };
};

type ExampleOptions = {
  control: any;
  validate?: (value: string) => unknown;
  shouldUnregister?: boolean;
  encode?: (value: string) => readonly string[];
  decode?: (parts: Record<string, string>) => any;
  onState?: (result: any) => void;
};

/**
 * Example year/month/day input component.
 *
 * It presents one logical `birthday` field through three fragments. Mid-entry
 * input stays in the form control's draft; only a complete `decode` result is
 * published as the canonical value that `getValues`/`watch` observe.
 */
function BirthdayInputs(options: ExampleOptions) {
  const result = useCompositeController<
    BirthdayForm,
    'birthday',
    Part,
    BirthdayForm,
    string
  >({
    name: 'birthday',
    control: options.control,
    parts: PARTS,
    encode: options.encode ?? encodeBirthday,
    decode: (options.decode ?? decodeBirthday) as any,
    rules: options.validate ? { validate: options.validate } : undefined,
    shouldUnregister: options.shouldUnregister,
  });

  // Touch the tracked form state so the root subscription keeps it live.
  void result.fieldState.isDirty;
  void result.fieldState.isTouched;
  void result.fieldState.invalid;
  options.onState && options.onState(result);

  return React.createElement(
    React.Fragment,
    null,
    ...PARTS.map((part) =>
      React.createElement('input', {
        ...result.parts[part],
        key: part,
        'data-part': part,
      }),
    ),
  );
}


type Mounted = {
  form: any;
  api: any;
  values: () => BirthdayForm;
  inputs: () => any[];
  input: (part: Part) => any;
  rerender: () => Promise<void>;
  setShow: (show: boolean) => Promise<void>;
  unmount: () => Promise<void>;
};

async function mountBirthday(options: {
  defaultValues?: BirthdayForm;
  shouldUnregister?: boolean;
  mode?: 'onChange' | 'onSubmit' | 'onBlur';
  validate?: (value: string) => unknown;
  encode?: (value: string) => readonly string[];
  decode?: (parts: Record<string, string>) => any;
} = {}): Promise<Mounted> {
  const defaultValues = options.defaultValues ?? {
    birthday: '2000-01-02',
    nickname: '',
  };
  const encode = options.encode ?? encodeBirthday;
  const decode = options.decode ?? (decodeBirthday as any);

  let form: any;
  let api: any;
  let tree: any;
  let setVisible: (show: boolean) => void = () => {};

  const Inputs = () =>
    React.createElement(BirthdayInputs, {
      control: form.control,
      validate: options.validate,
      shouldUnregister: options.shouldUnregister,
      encode,
      decode,
      onState: (result: any) => {
        api = result;
      },
    });

  const Harness = () => {
    // useForm runs unconditionally on every render (hooks order is stable);
    // its control identity is stable for this component instance.
    form = useForm<BirthdayForm>({ defaultValues, mode: options.mode });
    const formState = form.formState;
    void formState.isDirty;
    void formState.dirtyFields;
    void formState.errors;
    void formState.touchedFields;

    const [visible, setVisibleState] = React.useState(true);
    setVisible = setVisibleState;

    // Conditionally render the composite component itself so hiding it
    // actually unmounts the hook and runs its unregister behaviour.
    return visible ? React.createElement(Inputs) : null;
  };

  await act(async () => {
    tree = TestRenderer.create(React.createElement(Harness));
  });

  const mounted: Mounted = {
    get form() {
      return form;
    },
    get api() {
      return api;
    },
    values: () => form.getValues(),
    inputs: () => tree.root.findAll((node: any) => node.type === 'input'),
    input: (part: Part) =>
      tree.root
        .findAll((node: any) => node.type === 'input')
        .find((node: any) => node.props['data-part'] === part),
    rerender: async () => {
      await act(async () => {
        tree.update(React.createElement(Harness));
      });
    },
    setShow: async (show: boolean) => {
      await act(async () => {
        setVisible(show);
      });
    },
    unmount: async () => {
      await act(async () => {
        tree.unmount();
      });
    },
  };

  return mounted;
}

async function typeInto(mounted: Mounted, part: Part, value: string) {
  await act(async () => {
    mounted.input(part).props.onChange({ target: { value } });
  });
}

async function blurPart(mounted: Mounted, part: Part) {
  await act(async () => {
    mounted.input(part).props.onBlur();
  });
}

describe('useCompositeController', () => {
  test('renders a year/month/day component from the encoded canonical value', async () => {
    const mounted = await mountBirthday();

    expect(mounted.input('year').props.value).toBe('2000');
    expect(mounted.input('month').props.value).toBe('01');
    expect(mounted.input('day').props.value).toBe('02');
    expect(mounted.form.getValues('birthday')).toBe('2000-01-02');
    expect(mounted.form.getFieldState('birthday').draftStatus).toBe('value');
    expect(mounted.api.fieldState.draftStatus).toBe('value');

    await mounted.unmount();
  });

  test('editing one fragment retains the canonical value and marks the draft incomplete', async () => {
    const mounted = await mountBirthday();

    await typeInto(mounted, 'day', '');

    expect(mounted.form.getValues('birthday')).toBe('2000-01-02');
    expect(mounted.form.watch('birthday')).toBe('2000-01-02');
    expect(mounted.form.getFieldState('birthday').draftStatus).toBe(
      'incomplete',
    );
    expect(mounted.api.fieldState.draftStatus).toBe('incomplete');

    await mounted.unmount();
  });

  test('fragment edits dirty the field even when the canonical value is unchanged', async () => {
    // Canonical normalization makes "1" and "01" decode to the same value.
    const mounted = await mountBirthday({
      encode: encodeBirthday,
      decode: (parts) => {
        const { year, month, day } = parts;
        if (!year || !month || !day) {
          return { incomplete: true as const };
        }
        return {
          value: `${year}-${String(+month).padStart(2, '0')}-${String(+day).padStart(2, '0')}`,
        };
      },
    });

    expect(mounted.form.formState.isDirty).toBe(false);
    expect(mounted.form.formState.dirtyFields).toEqual({});

    await typeInto(mounted, 'month', '1');

    expect(mounted.form.getValues('birthday')).toBe('2000-01-02');
    expect(mounted.form.formState.isDirty).toBe(true);
    expect(mounted.form.formState.dirtyFields).toEqual({ birthday: true });
    expect(mounted.form.getFieldState('birthday').isDirty).toBe(true);

    await typeInto(mounted, 'month', '01');

    expect(mounted.form.formState.isDirty).toBe(false);
    expect(mounted.form.formState.dirtyFields).toEqual({});

    await mounted.unmount();
  });

  test('blurring any fragment marks the logical field touched', async () => {
    const mounted = await mountBirthday();

    expect(mounted.form.getFieldState('birthday').isTouched).toBe(false);
    await blurPart(mounted, 'month');
    expect(mounted.form.getFieldState('birthday').isTouched).toBe(true);
    expect(mounted.api.fieldState.isTouched).toBe(true);

    await mounted.unmount();
  });

  test('trigger and handleSubmit fail while the draft is incomplete', async () => {
    const mounted = await mountBirthday();

    await typeInto(mounted, 'day', '');

    expect(mounted.form.formState.isValid).toBe(false);
    expect(await mounted.form.trigger()).toBe(false);
    expect(await mounted.form.trigger('birthday')).toBe(false);

    let submitted: BirthdayForm | undefined;
    await act(async () => {
      await mounted.form.handleSubmit((values: BirthdayForm) => {
        submitted = values;
      })();
    });

    // The retained canonical value is readable, but must not be submitted as
    // if it represented the half-edited draft.
    expect(submitted).toBe(undefined);
    expect(mounted.form.getValues('birthday')).toBe('2000-01-02');

    await mounted.unmount();
  });

  test('an invalid fragment reports a per-part error and blocks submission', async () => {
    const mounted = await mountBirthday();

    await typeInto(mounted, 'year', '20');

    expect(mounted.api.fieldState.draftStatus).toBe('invalid');
    expect(mounted.api.fieldState.draftErrors?.year).toBe(
      'Year must be 4 digits',
    );
    expect(mounted.form.getFieldState('birthday').invalid).toBe(true);
    expect(mounted.form.getFieldState('birthday').draftStatus).toBe('invalid');
    expect(await mounted.form.trigger()).toBe(false);

    let called = false;
    await act(async () => {
      await mounted.form.handleSubmit(() => {
        called = true;
      })();
    });
    expect(called).toBe(false);

    await mounted.unmount();
  });

  test('a complete draft submits the canonical value through handleSubmit', async () => {
    const mounted = await mountBirthday();

    await typeInto(mounted, 'year', '2024');
    await typeInto(mounted, 'month', '05');
    await typeInto(mounted, 'day', '06');

    expect(mounted.form.getValues('birthday')).toBe('2024-05-06');
    expect(mounted.form.getFieldState('birthday').draftStatus).toBe('value');
    expect(await mounted.form.trigger()).toBe(true);

    let submitted: BirthdayForm | undefined;
    await act(async () => {
      await mounted.form.handleSubmit((values: BirthdayForm) => {
        submitted = values;
      })();
    });

    expect(submitted).toEqual({ birthday: '2024-05-06', nickname: '' });

    await mounted.unmount();
  });

  test('a throwing codec leaves draft, values and state untouched', async () => {
    const mounted = await mountBirthday();

    const before = {
      values: mounted.values(),
      draftStatus: mounted.form.getFieldState('birthday').draftStatus,
      dirty: mounted.form.formState.isDirty,
      errors: mounted.form.formState.errors,
    };

    let thrown: Error | undefined;
    try {
      await typeInto(mounted, 'year', 'codec-throw');
    } catch (error) {
      thrown = error as Error;
    }

    expect(thrown?.message).toBe('codec blew up');
    expect(mounted.values()).toEqual(before.values);
    expect(mounted.form.getFieldState('birthday').draftStatus).toBe(
      before.draftStatus,
    );
    expect(mounted.form.formState.isDirty).toBe(before.dirty);
    expect(mounted.form.formState.errors).toEqual(before.errors);
    expect(mounted.input('year').props.value).toBe('2000');

    await mounted.unmount();
  });

  test('external setValue re-encodes fragments and ends the draft', async () => {
    const mounted = await mountBirthday();

    await typeInto(mounted, 'year', '20');
    expect(mounted.form.getFieldState('birthday').draftStatus).toBe('invalid');

    await act(async () => {
      mounted.form.setValue('birthday', '2030-03-04');
    });

    expect(mounted.input('year').props.value).toBe('2030');
    expect(mounted.input('month').props.value).toBe('03');
    expect(mounted.input('day').props.value).toBe('04');
    expect(mounted.form.getValues('birthday')).toBe('2030-03-04');
    expect(mounted.form.getFieldState('birthday').draftStatus).toBe('value');
    expect(mounted.form.getFieldState('birthday').invalid).toBe(false);

    await mounted.unmount();
  });

  test('setValue dirty and touched options still govern composite state', async () => {
    const mounted = await mountBirthday();

    await act(async () => {
      mounted.form.setValue('birthday', '2030-03-04');
    });
    expect(mounted.form.formState.isDirty).toBe(false);
    expect(mounted.form.getFieldState('birthday').isTouched).toBe(false);

    await act(async () => {
      mounted.form.setValue('birthday', '2031-04-05', {
        shouldDirty: true,
        shouldTouch: true,
      });
    });
    expect(mounted.form.formState.isDirty).toBe(true);
    expect(mounted.form.formState.dirtyFields).toEqual({ birthday: true });
    expect(mounted.form.getFieldState('birthday').isTouched).toBe(true);

    await mounted.unmount();
  });

  test('reset rebuilds fragments from the new default values and clears drafts', async () => {
    const mounted = await mountBirthday();

    await typeInto(mounted, 'year', '20');
    await blurPart(mounted, 'month');

    await act(async () => {
      mounted.form.reset({ birthday: '1999-12-31', nickname: '' });
    });

    expect(mounted.input('year').props.value).toBe('1999');
    expect(mounted.input('month').props.value).toBe('12');
    expect(mounted.input('day').props.value).toBe('31');
    expect(mounted.form.getValues('birthday')).toBe('1999-12-31');
    expect(mounted.form.getFieldState('birthday').draftStatus).toBe('value');
    expect(mounted.form.getFieldState('birthday').isDirty).toBe(false);
    expect(mounted.form.getFieldState('birthday').isTouched).toBe(false);

    await mounted.unmount();
  });

  test('reset keepValues keeps the current draft; keepDirtyValues keeps a dirty draft', async () => {
    const mounted = await mountBirthday();

    // Incomplete but edited -> dirty draft.
    await typeInto(mounted, 'day', '');

    await act(async () => {
      mounted.form.reset(
        { birthday: '1980-02-02', nickname: '' },
        { keepDirtyValues: true },
      );
    });

    expect(mounted.input('day').props.value).toBe('');
    expect(mounted.form.getFieldState('birthday').draftStatus).toBe(
      'incomplete',
    );

    await act(async () => {
      mounted.form.reset(
        { birthday: '1970-01-01', nickname: '' },
        { keepValues: true },
      );
    });

    expect(mounted.input('day').props.value).toBe('');
    expect(mounted.form.getFieldState('birthday').draftStatus).toBe(
      'incomplete',
    );

    await mounted.unmount();
  });

  test('shouldUnregister=false restores an unfinished draft after unmount/remount', async () => {
    const mounted = await mountBirthday({ shouldUnregister: false });

    await typeInto(mounted, 'day', '');
    expect(mounted.form.getFieldState('birthday').draftStatus).toBe(
      'incomplete',
    );

    await mounted.setShow(false);
    expect(mounted.form.getValues('birthday')).toBe('2000-01-02');

    await mounted.setShow(true);
    await mounted.rerender();

    expect(mounted.input('day').props.value).toBe('');
    expect(mounted.form.getFieldState('birthday').draftStatus).toBe(
      'incomplete',
    );

    await mounted.unmount();
  });

  test('shouldUnregister=true clears the canonical value and draft on unmount', async () => {
    const mounted = await mountBirthday({ shouldUnregister: true });

    await typeInto(mounted, 'year', '2021');
    expect(mounted.form.getValues('birthday')).toBe('2021-01-02');

    await mounted.setShow(false);

    expect(mounted.form.getValues('birthday')).toBe(undefined);
    expect(mounted.form.getFieldState('birthday').draftStatus).toBe('value');

    await mounted.setShow(true);
    await mounted.rerender();

    expect(mounted.input('year').props.value).toBe('');
    expect(mounted.form.getValues('birthday')).toBe(undefined);

    await mounted.unmount();
  });

  test('error focus targets the first invalid fragment in parts order', async () => {
    const mounted = await mountBirthday();

    // Both year and month are invalid; year is declared first.
    await typeInto(mounted, 'year', '20');
    await typeInto(mounted, 'month', '99');
    await mounted.rerender();

    const focusLog: string[] = [];
    for (const part of PARTS) {
      mounted.input(part).props.ref({ focus: () => focusLog.push(part) });
    }

    expect(await mounted.form.trigger('birthday', { shouldFocus: true })).toBe(
      false,
    );
    expect(focusLog).toEqual(['year']);

    await mounted.unmount();
  });

  test('incomplete drafts focus the first mounted fragment, not the last ref', async () => {
    const mounted = await mountBirthday();

    await typeInto(mounted, 'day', '');
    await mounted.rerender();

    const focusLog: string[] = [];
    // Register refs out of order: a "last registered ref" implementation
    // would focus year here.
    for (const part of ['day', 'month', 'year'] as Part[]) {
      mounted.input(part).props.ref({ focus: () => focusLog.push(part) });
    }

    expect(await mounted.form.trigger(undefined, { shouldFocus: true })).toBe(
      false,
    );
    expect(focusLog).toEqual(['year']);

    await mounted.unmount();
  });

  test('a stale async rule result cannot clear a newer decode error', async () => {
    let resolveStale: ((value?: unknown) => void) | undefined;
    let callCount = 0;

    const mounted = await mountBirthday({
      mode: 'onChange',
      validate: () => {
        callCount++;
        if (callCount === 1) {
          // Manual promise, resolved explicitly in the test.
          return new Promise((resolve) => {
            resolveStale = resolve;
          });
        }
        return true;
      },
    });

    // A complete edit starts async validation for 1980-01-02.
    await typeInto(mounted, 'year', '1980');
    expect(typeof resolveStale).toBe('function');

    // A newer, invalid draft arrives while validation is still pending.
    await typeInto(mounted, 'year', '19');
    expect(mounted.form.getFieldState('birthday').draftStatus).toBe('invalid');
    expect(mounted.form.getFieldState('birthday').error?.message).toBe(
      'Year must be 4 digits',
    );

    await act(async () => {
      resolveStale?.('rule rejected the previous value');
      await Promise.resolve();
    });

    // The old rule result must not clear or replace the newer decode error.
    expect(mounted.form.getFieldState('birthday').draftStatus).toBe('invalid');
    expect(mounted.form.getFieldState('birthday').error?.message).toBe(
      'Year must be 4 digits',
    );
    expect(await mounted.form.trigger()).toBe(false);

    let submitted = false;
    await act(async () => {
      await mounted.form.handleSubmit(() => {
        submitted = true;
      })();
    });
    expect(submitted).toBe(false);

    await mounted.unmount();
  });

  test('the existing useController and plain form values remain compatible', async () => {
    let form: any;
    let controller: any;

    const Harness = () => {
      // useForm is called unconditionally, as the rules of hooks require; the
      // returned control is stable across this component's renders.
      form = useForm<{ plain: string; other: string }>({
        defaultValues: { plain: 'a', other: '' },
      });
      const formState = form.formState;
      void formState.isDirty;
      void formState.touchedFields;
      void formState.errors;

      controller = useController({ control: form.control, name: 'plain' });
      void controller.fieldState.isDirty;

      return React.createElement(
        React.Fragment,
        null,
        React.createElement('input', { ...controller.field }),
        React.createElement('input', { ...form.register('other') }),
      );
    };

    let tree: any;
    await act(async () => {
      tree = TestRenderer.create(React.createElement(Harness));
    });

    expect(controller.field.value).toBe('a');
    expect(controller.fieldState.draftStatus).toBe('value');

    await act(async () => {
      controller.field.onChange('b');
    });
    expect(form.getValues('plain')).toBe('b');
    expect(controller.fieldState.isDirty).toBe(true);

    await act(async () => {
      controller.field.onBlur();
    });
    expect(controller.fieldState.isTouched).toBe(true);

    await act(async () => {
      form.setValue('other', 'x');
    });
    expect(form.getValues('other')).toBe('x');

    await act(async () => {
      tree.unmount();
    });
  });
});
